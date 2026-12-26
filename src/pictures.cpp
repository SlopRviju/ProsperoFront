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
constexpr std::size_t KEEP_PICTURES = 24;

constexpr auto SETTLE_TIME = std::chrono::milliseconds(300);
constexpr auto OFFLINE_TIME = std::chrono::seconds(60);

struct shot_names
{
	char const *folder;                 // in <home>/media/<system>
	char const *field;                  // in ArcadeDB's answer
	char const *libretro;               // libretro-thumbnails' folder
	bool screen;                        // a screenshot: goes in a television's proportions
};

constexpr shot_names SHOTS[unsigned(front_shot::COUNT)] = {
		{ "snap",    "url_image_ingame",  "Named_Snaps",    true },
		{ "title",   "url_image_title",   "Named_Titles",   true },
		{ "marquee", "url_image_marquee", nullptr,          false },
		{ "cabinet", "url_image_cabinet", nullptr,          false },
		{ "flyer",   "url_image_flyer",   nullptr,          false },
		{ "box",     nullptr,             "Named_Boxarts",  false } };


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
//  get - called by the screen every frame
//============================================================

front_card pictures::get(front_game const &game, front_shot shot, int max_width, int max_height)
{
	std::string const &key = game.key();
	std::string::size_type const colon = key.find(':');
	request what{ key, game.art, game.file, game.title, (colon == std::string::npos) ? std::string() : key.substr(colon + 1), game.vertical, game.kind == front_kind::HANDHELD, shot, max_width, max_height };
	front_card card;

	std::lock_guard<std::mutex> guard(m_lock);
	auto found = std::find_if(m_pictures.begin(), m_pictures.end(), [&what] (picture const &p) { return p.what == what; });
	bool const again = (found != m_pictures.end()) && (clock::now() >= found->retry_at);
	if (again)
		found->retry_at = clock::time_point::max();
	if (found == m_pictures.end())
	{
		m_pictures.emplace_front();
		m_pictures.front().what = what;
		if (m_pictures.size() > KEEP_PICTURES)
			m_pictures.pop_back();
		found = m_pictures.begin();
	}
	else
		m_pictures.splice(m_pictures.begin(), m_pictures, found);

	// ask when the selection changes, or when it is time to try again
	if (again || !(m_wanted == what))
	{
		m_wanted = std::move(what);
		m_pending = true;
		m_wake.notify_all();
	}

	card.state = found->state;
	card.image = found->image;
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


//============================================================
//  the working thread
//============================================================

void pictures::run()
{
	std::unique_lock<std::mutex> guard(m_lock);
	while (!m_stop)
	{
		if (!m_pending)
		{
			m_wake.wait(guard);
			continue;
		}
		m_pending = false;
		request const what = m_wanted;
		guard.unlock();
		work(what);
		guard.lock();
	}
}


void pictures::publish(request const &what, front_card::picture state, std::shared_ptr<front_image const> image)
{
	std::lock_guard<std::mutex> guard(m_lock);
	for (picture &p : m_pictures)
	{
		if (p.what == what)
		{
			p.state = state;
			p.image = std::move(image);
			p.retry_at = (state == front_card::picture::OFFLINE) ? (clock::now() + OFFLINE_TIME) : clock::time_point::max();
			break;
		}
	}
}


// waits until the selection has stayed on [what] for a moment
bool pictures::settled(request const &what)
{
	std::unique_lock<std::mutex> guard(m_lock);
	clock::time_point const until = clock::now() + SETTLE_TIME;
	while (!m_stop && (m_wanted == what))
		if (m_wake.wait_until(guard, until) == std::cv_status::timeout)
			return !m_stop && (m_wanted == what);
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
	if (SHOTS[unsigned(what.shot)].screen && (ratio < 2.0) && !what.natural)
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
		known_missing = known_missing || !i;    // empty, or nothing we can show
	}
	return nullptr;
}


pictures::result pictures::download(std::string const &url, std::size_t limit, std::string &data)
{
	{
		std::lock_guard<std::mutex> guard(m_lock);
		if (clock::now() < m_offline_until)
			return result::OFFLINE;
	}
	int status = 0;
	std::string error;
	data.clear();
	bool const answered = m_fetch && m_fetch(url, limit, m_stop, status, data, error);
	if (!answered || (status >= 500) || (status == 429))
	{
		if (!m_stop)
		{
			log_line("pictures: %s: %s (HTTP %d)", url.c_str(), error.empty() ? "refused" : error.c_str(), status);
			std::lock_guard<std::mutex> guard(m_lock);
			m_offline_until = clock::now() + OFFLINE_TIME;
		}
		return result::OFFLINE;
	}
	if ((status != 200) || !gunzip(data, limit))
	{
		data.clear();
		return result::NOTHING;
	}
	return result::FOUND;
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
	if (!read_file(path, data, MAX_JSON))
	{
		if (!from_network)
			return result::NOTHING;
		std::string const url = std::string(ARCADEDB) + "service_scraper.php?ajax=query_mame&lang=" + (m_italian ? "it" : "en") + "&game_name=" + escape(rom);
		if (download(url, MAX_JSON, data) == result::OFFLINE)
			return result::OFFLINE;
		make_folder(folder);
		if (!write_file(path, data))
			log_line("pictures: cannot write %s", path.c_str());
	}
	about.known = true;

	// the server leaves raw control characters in its texts
	for (char &ch : data)
		if (static_cast<unsigned char>(ch) < 0x20)
			ch = ' ';
	rapidjson::Document document;
	document.Parse(data.data(), data.size());
	if (!document.HasParseError() && document.IsObject())
	{
		auto const list = document.FindMember("result");
		if ((list != document.MemberEnd()) && list->value.IsArray() && !list->value.Empty() && list->value[0].IsObject())
		{
			auto const &game = list->value[0];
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
			if (about.players == "0")
				about.players.clear();
			for (unsigned i = 0; i < unsigned(front_shot::COUNT); i++)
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
	std::string const &url = about.addresses[unsigned(what.shot)];
	return url.empty() ? result::NOTHING : download(url, MAX_PICTURE, data);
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


void pictures::work(request const &what)
{
	bool const mame = what.art == "mame";
	description about;
	if (mame)
		describe(what.file, false, about);

	bool known_missing = false;
	std::shared_ptr<front_image const> image = find(what, known_missing);
	if (image)
		publish(what, front_card::picture::READY, image);
	else if (known_missing || !m_download)
		publish(what, front_card::picture::MISSING, nullptr);
	if (!m_download || ((!mame || about.known) && (image || known_missing)))
		return;

	// a picture nobody waits for any more is asked for when they come back
	if (!settled(what))
	{
		std::lock_guard<std::mutex> guard(m_lock);
		if (!image && !known_missing)
			m_pictures.remove_if([&what] (picture const &p) { return p.what == what; });
		return;
	}
	if (image || known_missing)
	{
		describe(what.file, true, about);
		return;
	}

	std::string data;
	result answer = mame ? ask_arcadedb(what, data) : ask_serial(what, data);
	if (!mame && (answer == result::NOTHING))
		answer = ask_libretro(what, data);
	if (answer == result::OFFLINE)
	{
		publish(what, front_card::picture::OFFLINE, nullptr);
		return;
	}
	image = prepare(what, data);
	if (!image)
		data.clear();                   // kept empty, so as not to ask again
	std::string const path = cache_path(what, ".png");
	make_folder(path.substr(0, path.rfind('/')));
	if (!write_file(path, data))
		log_line("pictures: cannot write %s", path.c_str());
	publish(what, image ? front_card::picture::READY : front_card::picture::MISSING, image);
}
