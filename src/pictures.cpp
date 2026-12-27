// license:BSD-3-Clause
//============================================================
//
//  pictures.cpp - pictures and descriptions of the games
//
//============================================================

#include "pictures.h"
#include "disc.h"
#include "files.h"
#include "image.h"
#include "log.h"

#include "rapidjson/include/rapidjson/document.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstring>


namespace {

constexpr char const *ARCADEDB = "https://adb.arcadeitalia.net/";
constexpr char const *LIBRETRO = "https://raw.githubusercontent.com/libretro-thumbnails/";

constexpr std::size_t MAX_JSON = 2U << 20;
constexpr std::size_t MAX_PICTURE = 24U << 20;
constexpr std::size_t MAX_VIDEO = 96U << 20;
constexpr std::size_t KEEP_PICTURES = 90;
constexpr int ONLY_THERE = 1;              // as the width of a video: to have it on the console, not to read it

constexpr auto SETTLE_TIME = std::chrono::milliseconds(150);
constexpr auto ARCADEDB_TIME = std::chrono::milliseconds(100);  // between two requests
constexpr auto ARCADEDB_CALM = std::chrono::milliseconds(700);  // for what is not the selected game's

// a server hangs up now and then: asked again at once, and only after a few
// failures in a row left alone, longer each time
constexpr std::chrono::milliseconds TRY_AGAIN[] = { std::chrono::milliseconds(300), std::chrono::milliseconds(1200) };
constexpr std::chrono::seconds OFFLINE_TIMES[] = { std::chrono::seconds(5), std::chrono::seconds(20), std::chrono::seconds(60) };

// in the place of what does not exist.  An empty file was left by versions
// that took some failures for an answer: that is asked for once more.
constexpr char const *NOT_THERE = "-";

struct shot_names
{
	char const *folder;                 // in <home>/media/<system>
	char const *field;                  // in ArcadeDB's answer
	char const *libretro;               // libretro-thumbnails' folder
	bool screen;                        // a screenshot: goes in a television's proportions
};

constexpr shot_names SHOTS[unsigned(front_shot::COUNT) + 1] = {
		{ "snap",    "url_image_ingame",  "Named_Snaps",    true },
		{ "title",   "url_image_title",   "Named_Titles",   true },
		{ "marquee", "url_image_marquee", nullptr,          false },
		{ "cabinet", "url_image_cabinet", nullptr,          false },
		{ "flyer",   "url_image_flyer",   nullptr,          false },
		{ "box",     nullptr,             "Named_Boxarts",  false },
		{ "video",   "url_video_shortplay", nullptr,        false } };


// ArcadeDB sends its texts gzipped, asked or not
bool gunzip(std::string &data, std::size_t limit)
{
	if ((data.size() < 2) || std::memcmp(data.data(), "\x1f\x8b", 2))
		return true;
	z_stream stream;
	std::memset(&stream, 0, sizeof(stream));
	if (inflateInit2(&stream, 16 + MAX_WBITS) != Z_OK)
		return false;
	stream.next_in = reinterpret_cast<Bytef *>(data.data());
	stream.avail_in = uInt(data.size());
	std::string plain;
	int result = Z_OK;
	while ((result == Z_OK) && (plain.size() <= limit))
	{
		char buffer[16384];
		stream.next_out = reinterpret_cast<Bytef *>(buffer);
		stream.avail_out = sizeof(buffer);
		result = inflate(&stream, Z_NO_FLUSH);
		plain.append(buffer, sizeof(buffer) - stream.avail_out);
	}
	inflateEnd(&stream);
	if (result != Z_STREAM_END)
		return false;
	data = std::move(plain);
	return true;
}


std::string escape(std::string_view text)
{
	static constexpr char const *HEX = "0123456789ABCDEF";
	std::string result;
	for (char const ch : text)
	{
		unsigned char const byte = static_cast<unsigned char>(ch);
		if (((byte | 0x20) >= 'a' && (byte | 0x20) <= 'z') || ((byte >= '0') && (byte <= '9')) || std::strchr("-_.~/", ch))
			result.push_back(ch);
		else
			result.append({ '%', HEX[byte >> 4], HEX[byte & 15] });
	}
	return result;
}

} // anonymous namespace


std::vector<std::string> thumbnail_names(std::string const &file)
{
	std::string name = file;
	for (char &ch : name)
		if (std::strchr("&*/:`<>?\\|\"", ch))
			ch = '_';
	std::vector<std::string> names{ name };

	// "SLUS_203.12.Title": without the number
	std::size_t start = 0, length = 0;
	if (!find_serial(name, &start, &length).empty() && !start)
		if (std::size_t const title = name.find_first_not_of(" ._-", length); title != std::string::npos)
			names.push_back(name = name.substr(title));

	// other lists write the regions differently, or not at all
	std::string const bare(trim(std::string_view(name).substr(0, name.find_first_of("([", 1))));
	for (char const *region : { " (USA, Europe)", " (USA)", " (World)", " (Europe)", " (Japan, USA)", " (Japan)" })
		if (!bare.empty() && (bare + region != name))
			names.push_back(bare + region);
	return names;
}


pictures::pictures(std::string home, bool italian, fetcher fetch)
	: m_home(std::move(home))
	, m_italian(italian)
	, m_fetch(std::move(fetch))
	, m_thread([this] () { run(); })
{
}


pictures::~pictures()
{
	{
		std::lock_guard<std::mutex> guard(m_lock);
		m_stop = true;
		m_abandon = true;
	}
	m_wake.notify_all();
	m_thread.join();
}


void pictures::set_sources(std::map<std::string, picture_source> sources)
{
	std::lock_guard<std::mutex> guard(m_lock);
	m_sources = std::move(sources);
}


//============================================================
//  what the screen asks for, every frame
//============================================================

pictures::request pictures::make_request(front_game const &game, front_shot shot, int max_width, int max_height)
{
	std::string const &key = game.key();
	std::string::size_type const colon = key.find(':');
	return { key, game.art, game.file, game.title, (colon == std::string::npos) ? std::string() : key.substr(colon + 1), game.vertical, game.kind == front_kind::HANDHELD, shot, true, max_width, max_height };
}


// with the lock held, like all that follow until run()
pictures::picture &pictures::entry(request const &what)
{
	auto found = std::find_if(m_pictures.begin(), m_pictures.end(), [&what] (picture const &p) { return p.what == what; });
	if (found == m_pictures.end())
	{
		m_pictures.emplace_front();
		m_pictures.front().what = what;
		if (m_pictures.size() > KEEP_PICTURES)
			m_pictures.pop_back();
		m_wake.notify_all();
		return m_pictures.front();
	}
	m_pictures.splice(m_pictures.begin(), m_pictures, found);
	found->what.network = what.network;
	if (clock::now() >= found->retry_at)
	{
		found->retry_at = clock::time_point::max();
		found->next = step::NETWORK;
		m_wake.notify_all();
	}
	return *found;
}


front_card pictures::get(front_game const &game, front_shot shot, int max_width, int max_height)
{
	request what = make_request(game, shot, max_width, max_height);
	front_card card;

	std::lock_guard<std::mutex> guard(m_lock);
	picture const &p = entry(what);
	if (!(m_wanted == what))
	{
		m_wanted = std::move(what);
		m_wanted_since = clock::now();
		m_wake.notify_all();
	}

	card.state = p.state;
	card.image = p.image;
	if (game.art == "mame")
	{
		auto const about = m_descriptions.find(game.file);
		if (about != m_descriptions.end())
		{
			card.genre = about->second.genre;
			card.players = about->second.players;
		}
	}
	return card;
}


front_card pictures::look(front_game const &game, front_shot shot, int max_width, int max_height, bool network)
{
	request what = make_request(game, shot, max_width, max_height);
	what.network = network;
	front_card card;
	std::lock_guard<std::mutex> guard(m_lock);
	picture const &p = entry(what);
	card.state = p.state;
	card.image = p.image;
	m_gathering.push_back(std::move(what));
	return card;
}


std::shared_ptr<std::string const> pictures::video(front_game const &game, front_card::picture &state)
{
	request what = make_request(game, front_shot::COUNT, 0, 0);
	std::lock_guard<std::mutex> guard(m_lock);
	picture const &p = entry(what);
	state = p.state;
	m_gathering.push_back(std::move(what));
	return p.video;
}


void pictures::expect_video(front_game const &game)
{
	request what = make_request(game, front_shot::COUNT, ONLY_THERE, 0);
	std::lock_guard<std::mutex> guard(m_lock);
	entry(what);
	m_gathering.push_back(std::move(what));
}


void pictures::end_frame()
{
	std::lock_guard<std::mutex> guard(m_lock);
	bool const same = (m_gathering.size() == m_around.size()) && std::equal(m_gathering.begin(), m_gathering.end(), m_around.begin(), [] (request const &a, request const &b) { return (a == b) && (a.network == b.network); });
	if (!same)
	{
		m_around.swap(m_gathering);
		// videos are large: kept only while they are looked at
		m_pictures.remove_if([this] (picture const &p) { return (p.what.shot == front_shot::COUNT) && !is_asked(p.what); });
		if (!m_downloading.empty() && std::none_of(m_around.begin(), m_around.end(), [this] (request const &r) { return (r.shot == front_shot::COUNT) && (r.id == m_downloading); }))
			m_abandon = true;
		m_wake.notify_all();
	}
	// another game's video, fetched ahead of time, makes way
	if (!m_downloading.empty() && (m_downloading != m_wanted.id) && is_waiting())
		m_abandon = true;
	m_gathering.clear();
}


bool pictures::is_asked(request const &what) const
{
	return (m_wanted == what) || std::any_of(m_around.begin(), m_around.end(), [&what] (request const &r) { return r == what; });
}


// what to do next: the console first, for all of them, and the selected game
// before those around it
bool pictures::choose(request &what, step &where)
{
	for (step const wanted : { step::CONSOLE, step::NETWORK })
	{
		auto const waits =
				[this, wanted, &what, &where] (request const &asked)
				{
					for (picture &p : m_pictures)
						if (p.what == asked)
						{
							if ((p.next != wanted) || ((wanted == step::NETWORK) && !asked.network))
								return false;
							p.next = step::NOTHING;
							what = asked;
							where = wanted;
							return true;
						}
					return false;
				};
		if (!m_wanted.id.empty() && waits(m_wanted))
			return true;
		// the selected game's, then what only dresses its cabinet, then the others'
		auto const turn = [this] (request const &asked) { return (asked.id != m_wanted.id) ? 2 : ((asked.shot == front_shot::TITLE) || (asked.shot == front_shot::FLYER)) ? 1 : 0; };
		for (int const now : { 0, 1, 2 })
			for (request const &asked : m_around)
				if ((turn(asked) == now) && waits(asked))
					return true;
	}
	return false;
}


// the selected game has something to download
bool pictures::is_waiting() const
{
	return std::any_of(m_around.begin(), m_around.end(),
			[this] (request const &asked)
			{
				return asked.network && (asked.id == m_wanted.id)
						&& std::any_of(m_pictures.begin(), m_pictures.end(), [&asked] (picture const &p) { return (p.what == asked) && (p.next == step::NETWORK); });
			});
}


//============================================================
//  the working thread
//============================================================

void pictures::run()
{
	std::unique_lock<std::mutex> guard(m_lock);
	while (!m_stop)
	{
		request what;
		step where;
		if (!choose(what, where))
		{
			m_wake.wait(guard);
			continue;
		}
		guard.unlock();
		if (where == step::CONSOLE)
			search(what);
		else
			fetch(what);
		guard.lock();
	}
}


void pictures::publish(request const &what, front_card::picture state, std::shared_ptr<front_image const> image, step next, std::shared_ptr<std::string const> video)
{
	std::lock_guard<std::mutex> guard(m_lock);
	for (picture &p : m_pictures)
	{
		if (p.what == what)
		{
			p.state = state;
			p.image = std::move(image);
			p.video = std::move(video);
			p.next = next;
			p.retry_at = (state == front_card::picture::OFFLINE) ? std::max(m_offline_until, clock::now() + OFFLINE_TIMES[0]) : clock::time_point::max();
			break;
		}
	}
}


// nobody waits for it any more: it is asked for when they come back
void pictures::again_later(request const &what)
{
	std::lock_guard<std::mutex> guard(m_lock);
	for (picture &p : m_pictures)
		if (p.what == what)
			p.next = step::NETWORK;
}


// waits until the selection has stayed where it is for a moment
bool pictures::settled(request const &what)
{
	std::unique_lock<std::mutex> guard(m_lock);
	clock::time_point const since = m_wanted_since;
	while (!m_stop && is_asked(what) && (m_wanted_since == since))
		if (m_wake.wait_until(guard, since + SETTLE_TIME) == std::cv_status::timeout)
			return !m_stop && is_asked(what) && (m_wanted_since == since);
	return false;
}


picture_source pictures::source_of(request const &what)
{
	std::lock_guard<std::mutex> guard(m_lock);
	auto const source = m_sources.find(what.art);
	return (source != m_sources.end()) ? source->second : picture_source();
}


// the number of the game's disc, which takes reading it
std::string pictures::serial_of(request const &what)
{
	if (what.path.empty() || source_of(what).serial_address.empty())
		return std::string();
	{
		std::lock_guard<std::mutex> guard(m_lock);
		auto const known = m_serials.find(what.path);
		if (known != m_serials.end())
			return known->second;
	}
	std::string const serial = disc_serial(what.path);
	log_line("pictures: %s is %s", what.path.c_str(), serial.empty() ? "a disc without a serial number" : serial.c_str());
	std::lock_guard<std::mutex> guard(m_lock);
	return m_serials[what.path] = serial;
}


std::string pictures::cache_path(request const &what, char const *extension) const
{
	return m_home + "/media/" + what.art + "/" + SHOTS[unsigned(what.shot)].folder + "/" + what.file + extension;
}


// a screenshot takes a television's proportions, whatever its pixels were
std::shared_ptr<front_image const> pictures::prepare(request const &what, std::string const &data) const
{
	std::shared_ptr<front_image const> const image = decode_image(data);
	if (!image)
		return nullptr;
	double ratio = double(image->width) / image->height;
	if (SHOTS[unsigned(what.shot)].screen && (ratio < 3.0) && !what.natural)
		ratio = what.vertical ? (3.0 / 4.0) : (4.0 / 3.0);
	int width = what.max_width, height = int(std::lround(what.max_width / ratio));
	if (height > what.max_height)
	{
		height = what.max_height;
		width = int(std::lround(what.max_height * ratio));
	}
	return resize_image(*image, std::clamp(width, 1, what.max_width), std::clamp(height, 1, what.max_height));
}


std::shared_ptr<front_image const> pictures::find(request const &what, bool &known_missing)
{
	std::vector<std::string> paths{ cache_path(what, ".png"), cache_path(what, ".jpg") };
	if (what.shot == front_shot::BOX)
	{
		std::vector<std::string> const covers = source_of(what).covers;
		std::string const serial = covers.empty() ? std::string() : serial_of(what);
		for (std::string const &name : { what.file, serial })
			for (std::string const &folder : covers)
				for (char const *extension : { ".png", ".jpg" })
					if (!name.empty())
						paths.push_back(folder + "/" + name + extension);
	}
	known_missing = false;
	for (std::size_t i = 0; i < paths.size(); i++)
	{
		std::string data;
		if (!read_file(paths[i], data, MAX_PICTURE))
			continue;
		if (auto image = prepare(what, data))
			return image;
		known_missing = known_missing || (!i && !data.empty());     // a note, or nothing we can show
	}
	return nullptr;
}


// a file as it is: whether it can be played is seen when it is
std::shared_ptr<std::string const> pictures::find_video(request const &what, bool &known_missing)
{
	auto data = std::make_shared<std::string>();
	std::string const path = cache_path(what, ".mp4");
	known_missing = false;
	if (!is_file(path))
		return nullptr;
	if (what.max_width == ONLY_THERE)
		return data;
	if (!read_file(path, *data, MAX_VIDEO))
	{
		log_line("video: %s cannot be read, or is larger than %u MB", path.c_str(), unsigned(MAX_VIDEO >> 20));
		known_missing = true;
		return nullptr;
	}
	known_missing = *data == NOT_THERE;
	return (known_missing || data->empty()) ? nullptr : data;
}


pictures::result pictures::download(std::string const &url, std::size_t limit, std::string &data)
{
	bool const arcadedb = !url.compare(0, std::strlen(ARCADEDB), ARCADEDB);
	for (std::size_t attempt = 0; ; attempt++)
	{
		{
			std::unique_lock<std::mutex> guard(m_lock);
			if (clock::now() < m_offline_until)
				return result::OFFLINE;
			// a small server: one thing at a time, and not in a hurry
			clock::time_point next = arcadedb ? (m_asked_arcadedb + (m_calm ? ARCADEDB_CALM : ARCADEDB_TIME)) : clock::now();
			if (attempt)
				next = std::max(next, clock::now() + TRY_AGAIN[attempt - 1]);
			m_wake.wait_until(guard, next, [this] () { return bool(m_abandon); });
			if (m_abandon)
				return result::OFFLINE;
			if (arcadedb)
				m_asked_arcadedb = clock::now();
		}
		int status = 0;
		std::string error;
		data.clear();
		bool const answered = m_fetch && m_fetch(url, limit, m_abandon, status, data, error);
		if (!answered && m_abandon)
			return result::OFFLINE;
		bool const nothing = answered && ((status == 404) || (status == 410));
		if (nothing || (answered && (status == 200) && gunzip(data, limit)))
		{
			std::lock_guard<std::mutex> guard(m_lock);
			m_failures = 0;
			if (nothing)
				data.clear();
			return nothing ? result::NOTHING : result::FOUND;
		}
		log_line("pictures: %s: %s (HTTP %d)", url.c_str(), !error.empty() ? error.c_str() : (status == 200) ? "damaged" : "refused", status);
		if (attempt == std::size(TRY_AGAIN))
			break;
	}
	data.clear();
	std::lock_guard<std::mutex> guard(m_lock);
	m_offline_until = clock::now() + OFFLINE_TIMES[std::min<std::size_t>(m_failures++, std::size(OFFLINE_TIMES) - 1)];
	return result::OFFLINE;
}


pictures::result pictures::describe(std::string const &rom, bool from_network, description &about)
{
	{
		std::lock_guard<std::mutex> guard(m_lock);
		auto const found = m_descriptions.find(rom);
		if (found != m_descriptions.end())
		{
			about = found->second;
			return result::FOUND;
		}
	}

	std::string const folder = m_home + "/media/mame/info";
	std::string const path = folder + "/" + rom + (m_italian ? "_it.json" : "_en.json");
	std::string data;
	rapidjson::Document document;
	auto const understood =
			[&data, &document] ()
			{
				// the server leaves raw control characters in its texts
				for (char &ch : data)
					if (static_cast<unsigned char>(ch) < 0x20)
						ch = ' ';
				document.Parse(data.data(), data.size());
				return !document.HasParseError() && document.IsObject() && document.HasMember("result") && document["result"].IsArray();
			};
	if (!read_file(path, data, MAX_JSON) || !understood())
	{
		if (!from_network)
			return result::NOTHING;
		std::string const url = std::string(ARCADEDB) + "service_scraper.php?ajax=query_mame&lang=" + (m_italian ? "it" : "en") + "&game_name=" + escape(rom);
		result const answer = download(url, MAX_JSON, data);
		if (answer == result::OFFLINE)
			return answer;
		if (answer == result::NOTHING)
			data = "{\"result\":[]}";
		std::string const kept = data;
		if (!understood())
		{
			log_line("pictures: %s: not a description", url.c_str());
			return result::OFFLINE;
		}
		make_folder(folder);
		if (!write_file(path, kept))
			log_line("pictures: cannot write %s", path.c_str());
	}
	about.known = true;

	{
		rapidjson::Value const &list = document["result"];
		if (!list.Empty() && list[0].IsObject())
		{
			auto const &game = list[0];
			auto const text =
					[&game] (char const *name) -> std::string
					{
						auto const field = game.FindMember(name);
						if (field == game.MemberEnd())
							return std::string();
						if (field->value.IsString())
							return field->value.GetString();
						return field->value.IsInt() ? std::to_string(field->value.GetInt()) : std::string();
					};
			about.genre = text("genre");
			about.players = text("players");
			about.parent = text("cloneof");
			if (about.players == "0")
				about.players.clear();
			for (unsigned i = 0; i <= unsigned(front_shot::COUNT); i++)
			{
				if (!SHOTS[i].field)
					continue;
				// only from the server we asked
				std::string const url = text(SHOTS[i].field);
				if (!url.compare(0, std::strlen(ARCADEDB), ARCADEDB))
					about.addresses[i] = url;
			}
		}
	}

	std::lock_guard<std::mutex> guard(m_lock);
	m_descriptions[rom] = about;
	return result::FOUND;
}


pictures::result pictures::ask_arcadedb(request const &what, std::string &data)
{
	description about;
	if (describe(what.file, true, about) == result::OFFLINE)
		return result::OFFLINE;
	std::string url = about.addresses[unsigned(what.shot)];
	// a variant without a picture of its own came in the same cabinet
	if (url.empty() && !about.parent.empty() && (about.parent != what.file))
	{
		description original;
		if (describe(about.parent, true, original) == result::OFFLINE)
			return result::OFFLINE;
		url = original.addresses[unsigned(what.shot)];
	}
	return url.empty() ? result::NOTHING : download(url, (what.shot == front_shot::COUNT) ? MAX_VIDEO : MAX_PICTURE, data);
}


pictures::result pictures::ask_serial(request const &what, std::string &data)
{
	std::string const serial = (what.shot == front_shot::BOX) ? serial_of(what) : std::string();
	if (serial.empty())
		return result::NOTHING;
	std::string address = source_of(what).serial_address;
	if (std::size_t const at = address.find("{serial}"); at != std::string::npos)
		address.replace(at, 8, serial);
	if (std::size_t const at = address.find("{title_id}"); at != std::string::npos)
		address.replace(at, 10, serial.substr(0, 4) + serial.substr(5));
	return download(address, MAX_PICTURE, data);
}


pictures::result pictures::ask_libretro(request const &what, std::string &data)
{
	std::string const repository = source_of(what).repository;
	char const *const kind = SHOTS[unsigned(what.shot)].libretro;
	if (repository.empty() || !kind)
		return result::NOTHING;
	std::string const folder = std::string(LIBRETRO) + escape(repository) + "/master/" + kind + "/";
	for (std::string name : thumbnail_names(what.file))
	{
		// some files are links: just the name of another
		for (int step = 0; step < 3; step++)
		{
			result const answer = download(folder + escape(name) + ".png", MAX_PICTURE, data);
			if (answer == result::OFFLINE)
				return answer;
			if (answer == result::NOTHING)
				break;
			std::string const target(trim(std::string_view(data).substr(0, 300)));
			if ((data.size() > 300) || !target.ends_with(".png") || (target.find('/') != std::string::npos))
				return result::FOUND;
			name = target.substr(0, target.size() - 4);
		}
		if (m_stop)
			return result::OFFLINE;
	}
	data.clear();
	return result::NOTHING;
}


// on the console
void pictures::search(request const &what)
{
	bool const mame = what.art == "mame", video = what.shot == front_shot::COUNT;
	description about;
	if (mame)
		describe(what.file, false, about);

	bool known_missing = false;
	std::shared_ptr<front_image const> image;
	std::shared_ptr<std::string const> film;
	if (video)
		film = find_video(what, known_missing);
	else
		image = find(what, known_missing);
	bool const there = image || film;
	// its description may still be wanted when the picture is not
	bool const more = m_download && (video ? (mame && !there && !known_missing) : ((mame && !about.known) || (!there && !known_missing)));
	publish(what, there ? front_card::picture::READY : (known_missing || !more) ? front_card::picture::MISSING : front_card::picture::LOADING, image, more ? step::NETWORK : step::NOTHING, film);
}


// from the network
void pictures::fetch(request const &what)
{
	bool const mame = what.art == "mame", video = what.shot == front_shot::COUNT;
	if (!m_download)
	{
		std::lock_guard<std::mutex> guard(m_lock);
		for (picture &p : m_pictures)
			if ((p.what == what) && (p.state != front_card::picture::READY))
				p.state = front_card::picture::MISSING;
		return;
	}
	if (!settled(what))
	{
		again_later(what);
		return;
	}
	{
		std::lock_guard<std::mutex> guard(m_lock);
		m_calm = what.id != m_wanted.id;
		m_abandon = bool(m_stop);
		m_downloading = video ? what.id : std::string();
	}

	// another size of it may have come in the meantime
	bool known_missing = false;
	std::shared_ptr<front_image const> image;
	if (!video)
		image = find(what, known_missing);
	if (image || known_missing)
	{
		description about;
		if (mame)
			describe(what.file, true, about);
		publish(what, image ? front_card::picture::READY : front_card::picture::MISSING, image);
		return;
	}

	std::string data;
	result answer = mame ? ask_arcadedb(what, data) : ask_serial(what, data);
	if (!mame && (answer == result::NOTHING))
		answer = ask_libretro(what, data);
	{
		std::lock_guard<std::mutex> guard(m_lock);
		m_downloading.clear();
	}
	if (answer == result::OFFLINE)
	{
		if (m_abandon)
			again_later(what);
		else
			publish(what, front_card::picture::OFFLINE, nullptr);
		return;
	}
	std::string const path = cache_path(what, video ? ".mp4" : ".png");
	make_folder(path.substr(0, path.rfind('/')));
	if (video)
	{
		bool const there = !data.empty();
		if (!write_file(path, there ? data : std::string(NOT_THERE)))
			log_line("video: cannot write %s", path.c_str());
		publish(what, there ? front_card::picture::READY : front_card::picture::MISSING, nullptr, step::NOTHING, (there && (what.max_width != ONLY_THERE)) ? std::make_shared<std::string const>(std::move(data)) : nullptr);
		return;
	}
	image = prepare(what, data);
	if (!image && !data.empty())
	{
		// not a picture: perhaps the next time
		log_line("pictures: %s: what came is not a picture", path.c_str());
		publish(what, front_card::picture::MISSING, nullptr);
		return;
	}
	if (!write_file(path, image ? data : std::string(NOT_THERE)))
		log_line("pictures: cannot write %s", path.c_str());
	publish(what, image ? front_card::picture::READY : front_card::picture::MISSING, image);
}
