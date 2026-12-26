// license:BSD-3-Clause
//============================================================
//
//  app.cpp - the frontend itself
//
//============================================================

#include "app.h"
#include "files.h"
#include "log.h"

#include <algorithm>
#include <chrono>
#include <unordered_map>
#include <utility>


namespace {

constexpr std::size_t MAX_RECENT = 60;

// lists that are not a system's
constexpr char const *RECENT = "@recent", *FAVOURITES = "@favourites", *ALL = "@all";

std::string on_off(bool value, bool italian)
{
	return value ? (italian ? "Sì" : "Yes") : "No";
}

} // anonymous namespace


app::app(std::string home, app_files files, bool console_italian, fetcher fetch)
	: m_home(std::move(home))
	, m_files(std::move(files))
	, m_console_italian(console_italian)
	, m_pictures(m_home, console_italian, std::move(fetch))
	, m_scenes(m_home, m_files.backgrounds)
	, m_systems(console_italian, [this] (std::string const &name) { return m_scenes.get(name); })
	, m_games(m_pictures, console_italian)
	, m_library(std::make_unique<library>())
{
	make_folder(m_home);
	make_folder(m_home + "/emulators");
	make_folder(m_home + "/backgrounds");
	read_settings();

	std::string text;
	read_file(m_home + "/favourites.txt", text);
	for (std::string &line : split(text, '\n'))
		m_favourites.insert(std::move(line));
	read_file(m_home + "/recent.txt", text);
	m_recent = split(text, '\n');

	// a list's name in brackets, then what its screen says about itself
	read_file(m_home + "/state.txt", text);
	std::string current;
	for (std::string const &line : split(text, '\n'))
	{
		if ((line.front() == '[') && (line.back() == ']'))
			current = line.substr(1, line.size() - 2);
		else if (current.empty() && !line.compare(0, 7, "system="))
			m_last = line.substr(7);
		else if (!current.empty())
			m_lists[current].append(line).append("\n");
	}
	build();
	start_scan();
}


app::~app()
{
	m_stop = true;
	if (m_scan.valid())
		m_scan.wait();
}


void app::read_settings()
{
	std::string text;
	read_file(m_home + "/settings.txt", text);
	for (std::string const &line : split(text, '\n'))
	{
		std::string::size_type const equals = line.find('=');
		if (equals == std::string::npos)
			continue;
		std::string const key(trim(line.substr(0, equals))), value(trim(line.substr(equals + 1)));
		if (key == "download")
			m_settings.download = value == "1";
		else if (key == "come_back")
			m_settings.come_back = value == "1";
		else if ((key == "language") && ((value == "auto") || (value == "it") || (value == "en")))
			m_settings.language = value;
	}
	m_pictures.set_download(m_settings.download);
}


void app::write_settings()
{
	std::string text;
	text.append("download=").append(m_settings.download ? "1" : "0");
	text.append("\ncome_back=").append(m_settings.come_back ? "1" : "0");
	text.append("\nlanguage=").append(m_settings.language).append("\n");
	if (!write_file(m_home + "/settings.txt", text))
		log_line("cannot write in %s", m_home.c_str());
	m_pictures.set_download(m_settings.download);
}


//============================================================
//  emulators and games
//============================================================

void app::build()
{
	m_systems.set_italian(italian());
	m_games.set_italian(italian());
	make_options();
}


void app::start_scan()
{
	if (m_scan.valid())
		return;
	m_systems.set_searching(true);
	m_scan = std::async(
			std::launch::async,
			[this, words = italian()] ()
			{
				auto const start = std::chrono::steady_clock::now();
				auto result = std::make_unique<library>();
				for (auto const &[name, text] : m_files.emulators)
					read_definition(*result, text, name);
				for (file_entry const &entry : list_folder(m_home + "/emulators"))
				{
					std::string text;
					if (!entry.folder && (file_extension(entry.name) == "ini") && read_file(m_home + "/emulators/" + entry.name, text, 1U << 20))
						read_definition(*result, text, entry.name);
				}
				finish_definitions(*result);
				find_games(*result, m_files.mame, words, m_stop);
				log_line("%u emulators, %u systems, %u games in %d ms", unsigned(result->emulators.size()), unsigned(result->systems.size()), unsigned(result->games.size()),
						int(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count()));
				return result;
			});
}


void app::finish_scan()
{
	m_library = m_scan.get();
	m_systems.set_searching(false);
	for (std::string const &problem : m_library->problems)
		log_line("%s", problem.c_str());
	for (emulator_info const &emulator : m_library->emulators)
		log_line("%s (%s): %s", emulator.name.c_str(), emulator.title.c_str(), emulator.installed ? "installed" : "not found");

	take_back_note();

	std::map<std::string, picture_source> sources;
	for (system_info const &system : m_library->systems)
		sources[system.id] = { system.thumbnails, system.covers, system.serial_covers };
	m_pictures.set_sources(std::move(sources));

	for (library_game &entry : m_library->games)
		entry.game.favourite = m_favourites.count(entry.game.id) != 0;
	std::string const first = m_systems.selected() ? m_systems.selected()->id : m_last;
	make_tiles();
	m_systems.select(first);

	if (!m_open_later.empty())
	{
		std::string const id = std::exchange(m_open_later, std::string());
		if (!games_of(id).empty())
		{
			m_systems.select(id);
			open(id, false);
		}
	}
	else if (!m_open.empty())
		open(m_open, false);
}


system_info const *app::find_system(std::string const &id) const
{
	for (system_info const &system : m_library->systems)
		if (system.id == id)
			return &system;
	return nullptr;
}


// the games of a list, in its order
std::vector<unsigned> app::games_of(std::string const &id) const
{
	std::vector<unsigned> result;
	std::vector<library_game> const &games = m_library->games;
	if (id == RECENT)
	{
		std::unordered_map<std::string_view, unsigned> places;
		for (unsigned i = 0; i < m_recent.size(); i++)
			places.emplace(m_recent[i], i);
		result.assign(m_recent.size(), ~0U);
		for (unsigned i = 0; i < games.size(); i++)
			if (auto const found = places.find(games[i].game.id); found != places.end())
				result[found->second] = i;
		std::erase_if(result, [&games] (unsigned index) { return (index == ~0U) || (games[index].game.roms == front_roms::MISSING); });
		return result;
	}
	system_info const *const system = find_system(id);
	for (unsigned i = 0; i < games.size(); i++)
	{
		front_game const &game = games[i].game;
		if ((id == FAVOURITES) ? (game.favourite && (game.roms != front_roms::MISSING)) : (id == ALL) ? (game.roms == front_roms::PRESENT) : (system && m_library->belongs(games[i], *system)))
			result.push_back(i);
	}
	return result;
}


void app::make_tiles()
{
	std::vector<system_tile> tiles;
	auto const special =
			[&tiles] (char const *id, char const *name, char const *label, char const *background, std::uint32_t color, unsigned games)
			{
				if (!games)
					return;
				system_tile tile;
				tile.id = id;
				tile.name = name;
				tile.label = label;
				tile.details = "ProsperoFront";
				tile.background = background;
				tile.color = color;
				tile.games = games;
				tiles.push_back(std::move(tile));
			};
	std::vector<unsigned> const all = games_of(ALL);
	special(RECENT, say("Played lately", "Giocati di recente"), say("RECENT", "RECENTI"), "recent", 0xffffc46bU, unsigned(games_of(RECENT).size()));
	special(FAVOURITES, say("Favourites", "Preferiti"), say("FAVOURITES", "PREFERITI"), "favourites", 0xff4fd2ffU, unsigned(games_of(FAVOURITES).size()));
	special(ALL, say("Every game", "Tutti i giochi"), say("EVERYTHING", "TUTTI"), "all", 0xffe6a8ffU, unsigned(all.size()));

	for (system_info const &system : m_library->systems)
	{
		emulator_info const &emulator = m_library->emulators[system.emulator];
		system_tile tile;
		for (unsigned const index : all)
			tile.games += m_library->belongs(m_library->games[index], system);
		if (!tile.games)
			continue;
		tile.id = system.id;
		tile.name = system.name;
		tile.label = system.label;
		tile.details = system.maker + (system.year.empty() ? "" : ("  " + system.year));
		tile.emulator = emulator.name;
		tile.background = system.background;
		tile.color = system.color;
		tile.installed = emulator.installed;
		tiles.push_back(std::move(tile));
	}
	m_systems.set_tiles(std::move(tiles));

	// with nothing to show, where games go: for the emulators there are, or for all
	bool const any = std::any_of(m_library->emulators.begin(), m_library->emulators.end(), [] (emulator_info const &emulator) { return emulator.installed; });
	std::vector<std::string> folders;
	for (emulator_info const &emulator : m_library->emulators)
		if ((emulator.installed || !any) && !emulator.folders.empty())
			folders.push_back(emulator.name + ":  " + emulator.folders.front());
	m_systems.set_folders(std::move(folders));
}


//============================================================
//  options
//============================================================

void app::make_options()
{
	bool const words = italian();
	m_systems.set_options({
			{ say("Download covers and pictures", "Scarica copertine e immagini"), on_off(m_settings.download, words) },
			{ say("Come back here after a game", "Torna qui alla fine del gioco"), on_off(m_settings.come_back, words) },
			{ say("Language", "Lingua"), (m_settings.language == "auto") ? say("The console's", "Della console") : words ? "Italiano" : "English" },
			{ say("Look for games again", "Cerca di nuovo i giochi"), "" },
			{ say("Information", "Informazioni"), "" } });
}


void app::change_option(unsigned index)
{
	switch (index)
	{
	case 0:
		m_settings.download = !m_settings.download;
		break;
	case 1:
		m_settings.come_back = !m_settings.come_back;
		break;
	case 2:
		m_settings.language = (m_settings.language == "auto") ? "it" : (m_settings.language == "it") ? "en" : "auto";
		build();
		start_scan();                   // names of regions and hardware change too
		break;
	case 3:
		start_scan();
		return;
	default:
		show_information();
		return;
	}
	write_settings();
	make_options();
}


void app::show_information()
{
	std::string text;
	for (emulator_info const &emulator : m_library->emulators)
	{
		unsigned games = 0;
		for (library_game const &entry : m_library->games)
			games += (entry.game.roms == front_roms::PRESENT) && (&m_library->emulators[entry.emulator] == &emulator);
		text.append(emulator.name).append(" (").append(emulator.title).append("): ");
		text.append(emulator.installed ? say("installed", "installato") : say("not found", "non trovato"));
		text.append(", ").append(std::to_string(games)).append(" ").append((games == 1) ? say("game", "gioco") : say("games", "giochi")).append("\n");
	}
	text.append(say("Starting games: ", "Avvio dei giochi: ")).append(m_service_status.empty() ? "?" : m_service_status);
	text.append("\n").append(say("Folder: ", "Cartella: ")).append(m_home);
	if (!m_library->problems.empty())
		text.append("\n").append(m_library->problems.front());
	m_systems.show_message(say("Information", "Informazioni"), text);
}


//============================================================
//  lists of games
//============================================================

void app::open(std::string const &id, bool search)
{
	system_tile const *const tile = m_systems.selected();
	system_info const *const system = find_system(id);
	bool const from_mame = system && (m_library->emulators[system->emulator].kind != emulator_info::list::FILES);

	front_style style;
	style.inside = true;
	style.in_order = id == RECENT;
	if (from_mame)
	{
		style.filters.back() = front_filter::FAVOURITE;     // instead of save states
		style.shots = { front_shot::INGAME, front_shot::TITLE, front_shot::MARQUEE, front_shot::CABINET, front_shot::FLYER };
		if (m_library->emulators[system->emulator].kind == emulator_info::list::ROMSETS)
			style.filters = { front_filter::FAVOURITE, front_filter::SYSTEM, front_filter::MAKER, front_filter::YEAR, front_filter::CLONE, front_filter::SCREEN, front_filter::PLACE };
	}
	else
	{
		style.shots = { front_shot::BOX, front_shot::INGAME, front_shot::TITLE };
		if (system)
			style.filters = { front_filter::FAVOURITE, front_filter::REGION, front_filter::EDITION, front_filter::PLACE };
		else
			style.filters = { front_filter::FAVOURITE, front_filter::SYSTEM, front_filter::EMULATOR, front_filter::KIND, front_filter::REGION, front_filter::EDITION, front_filter::PLACE };
	}
	if (tile)
	{
		style.logo = tile->label;
		style.color = tile->color;
		m_open_background = tile->background;
	}
	if (system && !from_mame)
	{
		std::string kinds;
		for (std::string const &extension : system->extensions)
			kinds.append(kinds.empty() ? "." : " .").append(extension);
		style.where_to = std::string(say("Copy the games (", "Copia i giochi (")) + kinds + say(") into one of these folders:", ") in una di queste cartelle:");
	}
	style.scene = m_scenes.get(m_open_background);

	std::vector<front_game> games;
	for (unsigned const index : games_of(id))
	{
		library_game const &entry = m_library->games[index];
		front_game game = entry.game;
		if (!from_mame)
		{
			// lists of everything say whose each game is, a system's own where it is from
			if (!system && (entry.system >= 0))
				game.tag = m_library->systems[entry.system].label;
			else if (game.rom.empty())
				game.tag = upper_tag(game);
		}
		games.push_back(std::move(game));
	}

	m_open = id;
	m_games.set_style(std::move(style));
	std::string const &remembered = m_lists[id];
	m_games.set_filters(remembered);
	m_games.set_games(std::move(games), system ? m_library->where(*system) : std::vector<std::string>());
	for (std::string const &line : split(remembered, '\n'))
		if (!line.compare(0, 9, "selected="))
			m_games.select_game(line.substr(9));
	m_games.resume();
	if (search)
		m_games.open_search();
}


std::string app::upper_tag(front_game const &game)
{
	static constexpr std::pair<char const *, char const *> SHORT[] = {
			{ "USA", "USA" }, { "Europ", "EUR" }, { "Japan", "JPN" }, { "Giappone", "JPN" }, { "World", "WLD" }, { "Mondo", "WLD" }, { "Bra", "BRA" }, { "Korea", "KOR" }, { "Corea", "KOR" } };
	for (auto const &[name, code] : SHORT)
		if (!game.region.compare(0, std::char_traits<char>::length(name), name))
			return std::string(code) + ((game.region.find(',') != std::string::npos) ? "+" : "");
	std::string tag = game.region.substr(0, 3);
	for (char &ch : tag)
		if ((ch >= 'a') && (ch <= 'z'))
			ch = char(ch - 32);
	return tag.empty() ? std::string("-") : tag;
}


void app::close()
{
	remember();
	std::string const id = std::exchange(m_open, std::string());
	make_tiles();                       // favourites may have come or gone
	m_systems.select(id);
	m_systems.resume();
	write_state();
}


void app::remember()
{
	if (m_open.empty())
		return;
	std::string text = m_games.filters();
	if (m_games.selected())
		text.append("selected=").append(m_games.selected()->key()).append("\n");
	m_lists[m_open] = std::move(text);
}


// on disk at once, because the console may close the title at any moment
void app::write_state()
{
	std::string text = "system=" + (!m_open.empty() ? m_open : m_systems.selected() ? m_systems.selected()->id : m_last) + "\n";
	for (auto const &[id, lines] : m_lists)
		if (!lines.empty())
			text.append("[").append(id).append("]\n").append(lines);
	if (text == m_written)
		return;
	if (!write_file(m_home + "/state.txt", text))
		log_line("cannot write in %s", m_home.c_str());
	m_written = std::move(text);
}


void app::toggle_favourite()
{
	front_game const *const game = m_games.selected();
	if (!game)
		return;
	std::string const id = game->key();
	bool const favourite = !game->favourite;
	if (favourite)
		m_favourites.insert(id);
	else
		m_favourites.erase(id);
	for (library_game &entry : m_library->games)
		if (entry.game.id == id)
			entry.game.favourite = favourite;
	m_games.set_favourite(id, favourite);
	std::string text;
	for (std::string const &line : m_favourites)
		text.append(line).append("\n");
	if (!write_file(m_home + "/favourites.txt", text))
		log_line("cannot write in %s", m_home.c_str());
}


//============================================================
//  starting games
//============================================================

void app::prepare_launch()
{
	std::string const id = m_games.selected()->key();
	auto const found = std::find_if(m_library->games.begin(), m_library->games.end(), [&id] (library_game const &entry) { return entry.game.id == id; });
	if (found == m_library->games.end())
		return;
	emulator_info const &emulator = m_library->emulators[found->emulator];
	m_launch = { emulator.title, emulator.name, found->game.title, launch_arguments(emulator, *found), m_settings.come_back, emulator.restarts };

	// some emulators read the game's path in a file instead
	for (std::string const &note : emulator.notes)
	{
		if (!is_folder(note.substr(0, note.rfind('/'))))
			continue;
		bool const written = write_file(note, found->path + "\n");
		log_line("%s in %s%s", found->path.c_str(), note.c_str(), written ? "" : ": cannot be written");
		break;
	}
	m_launching = true;

	std::erase(m_recent, id);
	m_recent.insert(m_recent.begin(), id);
	if (m_recent.size() > MAX_RECENT)
		m_recent.resize(MAX_RECENT);
	std::string text;
	for (std::string const &line : m_recent)
		text.append(line).append("\n");
	write_file(m_home + "/recent.txt", text);
	remember();
	write_state();
}


// an emulator that did not start must not start our game another time
void app::take_back_note()
{
	if (m_recent.empty())
		return;
	std::string const &last = m_recent.front();
	for (emulator_info const &emulator : m_library->emulators)
	{
		if (last.compare(0, emulator.id.size() + 1, emulator.id + ":"))
			continue;
		for (std::string const &note : emulator.notes)
		{
			std::string text;
			if (read_file(note, text, 4096) && (text == last.substr(emulator.id.size() + 1) + "\n"))
				remove_file(note);
		}
	}
}


void app::come_back()
{
	m_open_later = m_last;
	if (!scanning())
	{
		// already known: nothing to wait for
		std::string const id = std::exchange(m_open_later, std::string());
		if (m_systems.select(id))
			open(id, false);
	}
}


void app::report_failure(std::string const &emulator, std::string const &why)
{
	m_launching = false;
	take_back_note();
	std::string const title = emulator + say(" does not start", " non si avvia");
	if (m_open.empty())
		m_systems.show_message(title, why);
	else
		m_games.show_message(title, why);
	m_games.resume();
	m_systems.resume();
}


//============================================================
//  every frame
//============================================================

app::action app::update(unsigned held, std::uint64_t now)
{
	if (m_scan.valid() && (m_scan.wait_for(std::chrono::seconds(0)) == std::future_status::ready))
		finish_scan();

	if (!m_open.empty())
	{
		switch (m_games.update(held, now))
		{
		case front_ui::action::LAUNCH:
			prepare_launch();
			return m_launching ? action::LAUNCH : action::NONE;
		case front_ui::action::BACK:
			close();
			break;
		case front_ui::action::FAVOURITE:
			toggle_favourite();
			break;
		default:
			break;
		}
		return action::NONE;
	}

	switch (m_systems.update(held, now))
	{
	case systems_ui::action::OPEN:
		if (!scanning())
		{
			open(m_systems.selected()->id, false);
			write_state();
		}
		break;
	case systems_ui::action::SEARCH:
		if (!scanning() && !games_of(ALL).empty())
		{
			m_systems.select(ALL);
			open(ALL, true);
		}
		break;
	case systems_ui::action::OPTION:
		change_option(m_systems.option());
		break;
	case systems_ui::action::EXIT:
		write_state();
		return action::EXIT;
	default:
		break;
	}
	return action::NONE;
}


void app::draw(std::uint32_t *frame, int width, int height)
{
	if (m_open.empty())
	{
		m_systems.draw(frame, width, height);
		return;
	}
	m_games.set_scene(m_scenes.get(m_open_background));
	m_games.draw(frame, width, height, m_launching);
}
