// license:BSD-3-Clause
//============================================================
//
//  app.cpp - the frontend itself
//
//============================================================

#include "app.h"
#include "files.h"
#include "log.h"
#include "protocol.h"

#include <algorithm>
#include <chrono>
#include <unordered_map>
#include <utility>


namespace {

constexpr std::size_t MAX_RECENT = 60;

// lists that are not a system's
constexpr char const *RECENT = "@recent", *FAVOURITES = "@favourites", *ALL = "@all";

// what the console made of the title when it was installed
constexpr char const *ICONS[] = { "/user/appmeta/" FRONTEND_TITLE "/icon0.png", "/user/app/" FRONTEND_TITLE "/icon0.png", "/user/app/" FRONTEND_TITLE "/sce_sys/icon0.png" };

constexpr char const *ARCADE_TITLE = "PPSA99289";

constexpr unsigned FRAMES_TO_TRUST = 60;

std::string on_off(bool value, bool italian)
{
	return value ? (italian ? "Sì" : "Yes") : "No";
}

} // anonymous namespace


app::app(std::string home, app_files files, bool console_italian, fetcher fetch)
	: m_home(std::move(home))
	, m_files(std::move(files))
	, m_console_italian(console_italian)
	, m_themes(m_home, m_files.themes)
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

	// a theme we did not live through the last time is left out
	std::string const trying = m_home + "/theme.trying";
	bool const harmful = is_file(trying) && !m_settings.theme.empty();
	if (harmful)
	{
		log_line("theme %s: the frontend did not last with it, left out", m_settings.theme.c_str());
		m_settings.theme.clear();
		write_settings();
	}
	remove_file(trying);
	use_theme();
	set_icon();
	build();
	if (harmful)
		m_systems.show_message(say("Theme left out", "Tema messo da parte"), say("ProsperoFront closed while it was starting with this theme, so it is back to its own look.\nThe theme can be chosen again in the options.",
				"ProsperoFront si è chiuso mentre partiva con quel tema, quindi è tornato al suo aspetto.\nIl tema si può scegliere di nuovo nelle opzioni."));
	start_scan();
}


app::~app()
{
	theme_is_fine();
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
		else if (key == "theme")
			m_settings.theme = value;
		else if (key == "icon")
			m_settings.icon = value == "1";
	}
	m_pictures.set_download(m_settings.download);
}


void app::write_settings()
{
	std::string text;
	text.append("download=").append(m_settings.download ? "1" : "0");
	text.append("\ncome_back=").append(m_settings.come_back ? "1" : "0");
	text.append("\nlanguage=").append(m_settings.language);
	text.append("\ntheme=").append(m_settings.theme);
	text.append("\nicon=").append(m_settings.icon ? "1" : "0").append("\n");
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
	auto const dress =
			[this] (system_tile &tile, std::string const &name)
			{
				auto const found = m_theme->systems.find(name);
				if (found == m_theme->systems.end())
					return;
				if (!found->second.label.empty())
					tile.label = found->second.label;
				if (found->second.color)
					tile.color = found->second.color;
				tile.icon = found->second.icon;
			};
	auto const special =
			[&tiles, &dress] (char const *id, char const *name, char const *label, char const *background, std::uint32_t color, unsigned games)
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
				dress(tile, id + 1);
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
		dress(tile, system.id);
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
			{ say("Theme", "Tema"), m_theme->id.empty() ? say("None", "Nessuno") : m_theme->name },
			{ say("Theme's icon on the home screen", "Icona del tema nella schermata Home"), on_off(m_settings.icon, words) },
			{ say("Look for games again", "Cerca di nuovo i giochi"), "" },
			{ say("Information", "Informazioni"), "" },
			{ say("Credits", "Crediti"), "" } });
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
		next_theme(m_systems.direction());
		break;
	case 4:
		m_settings.icon = !m_settings.icon;
		m_icon_waits = true;
		break;
	case 5:
		m_themes.look_again();
		start_scan();
		return;
	case 6:
		show_information();
		return;
	default:
		show_credits();
		return;
	}
	write_settings();
	make_options();
}


//============================================================
//  themes
//============================================================

void app::next_theme(int direction)
{
	auto const &names = m_themes.names();
	int const count = int(names.size()) + 1;    // with none, which comes first
	int at = 0;
	for (int i = 1; i < count; i++)
		if (names[i - 1].first == m_settings.theme)
			at = i;
	at = (at + direction + count) % count;
	m_settings.theme = at ? names[at - 1].first : std::string();
	use_theme();
	make_tiles();
	m_icon_waits = true;
}


void app::use_theme()
{
	// should it bring us down, the next start is without
	if (!m_settings.theme.empty())
	{
		write_file(m_home + "/theme.trying", m_settings.theme + "\n");
		m_theme_frames = FRAMES_TO_TRUST;
	}
	else
		theme_is_fine();

	m_theme = m_themes.load(m_settings.theme);
	if (m_theme->id != m_settings.theme)
		log_line("theme %s is not there", m_settings.theme.c_str());
	for (std::string const &problem : m_theme->problems)
		log_line("theme %s: %s", m_theme->id.c_str(), problem.c_str());
	front_draw::skin = m_theme->skin;
	if (!front_draw::set_fonts(m_theme->regular, m_theme->bold))
	{
		log_line("theme %s: a font cannot be used", m_theme->id.c_str());
		front_draw::set_fonts(std::string(), std::string());
	}
	m_scenes.set_theme(m_theme);
	m_systems.set_logo(m_theme->logo);
	m_systems.repaint();
	m_games.repaint();
}


void app::theme_is_fine()
{
	m_theme_frames = 0;
	remove_file(m_home + "/theme.trying");
}


// the home screen's picture of this title, and nothing else: true when it changed
bool app::set_icon()
{
	std::string const &wanted = (m_settings.icon && !m_theme->icon.empty()) ? m_theme->icon : m_files.icon;
	bool changed = false;
	for (char const *path : ICONS)
	{
		std::string now;
		if (wanted.empty() || !is_file(path) || (read_file(path, now, 16U << 20) && (now == wanted)))
			continue;
		bool const written = write_file(path, wanted);
		log_line("icon: %s %s", path, written ? "changed" : "cannot be written");
		changed = changed || written;
	}
	return changed;
}


void app::show_credits()
{
	std::string const title = say("Credits", "Crediti");
	m_systems.show_message(title + "  1/3",
			"ProsperoFront: github.com/SlopRviju/ProsperoFront\n"
			"MAME: MAMEdev and contributors  (GPL-2.0+, BSD-3-Clause)\n"
			"ps5-payload-sdk: John Törnblom and contributors  (GPL-3.0+)\n"
			"PS5_Vulkan tooling: Mihawk-99, BlackBearReloaded  (GPL-3.0+)\n"
			"OnionHEN: aydencharles;  etaHEN: LightningMods and contributors\n"
			"Mbed TLS: the Mbed TLS contributors  (Apache-2.0)\n"
			"stb: Sean Barrett  (MIT);  RapidJSON: Tencent, Milo Yip  (MIT)\n"
			"zlib: J. Gailly, M. Adler;  Zstandard: Meta;  FLAC: Xiph.Org\n"
			"LZMA SDK: Igor Pavlov;  utf8proc: its contributors  (MIT)\n"
			"LLVM libc++  (Apache-2.0);  Roboto: Google  (Apache-2.0)");
	m_systems.add_page(title + "  2/3",
			"Genesis Plus GX, Snes9x, FCEUmm, Beetle PCE, Stella and FBNeo for the PS5: MisterTemaki\n"
			"PS5SX2: Swordpdf;  PS5SX3: Phillow, Bushigan and sword (Swordpdf)\n"
			"The original projects: MAME, Genesis Plus GX, Snes9x, FCEUmm, Mednafen, Stella, FinalBurn Neo, PCSX2, RPCS3, and all who worked on them");
	m_systems.add_page(title + "  3/3",
			"Pictures of games: ArcadeDB (Motoschifo), libretro-thumbnails, ps2-covers (xlenore), webMAN MOD resources (aldostools)\n"
			"Photographs of consoles, from Wikimedia Commons: Evan-Amos, Beeblebrox, Arcade Perfect, Joho345, John Turner  (public domain, CC BY 2.0, CC BY-SA 3.0)\n"
			"The licences are in this title's folder: THIRD_PARTY.md, CREDITS.txt, licenses");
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
	if (!m_theme->problems.empty())
		text.append("\n").append(say("Theme: ", "Tema: ")).append(m_theme->problems.front());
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

	// arcade games came in cabinets, console games in boxes
	std::vector<front_shot> const set_shots{ front_shot::INGAME, front_shot::TITLE, front_shot::MARQUEE, front_shot::CABINET, front_shot::FLYER };

	front_style style;
	style.inside = true;
	style.in_order = id == RECENT;
	if (from_mame)
	{
		style.filters.back() = front_filter::FAVOURITE;     // instead of save states
		style.shots = set_shots;
		if (m_library->emulators[system->emulator].kind == emulator_info::list::ROMSETS)
			style.filters = { front_filter::FAVOURITE, front_filter::SYSTEM, front_filter::MAKER, front_filter::YEAR, front_filter::CLONE, front_filter::SCREEN, front_filter::PLACE };
	}
	else
	{
		style.shots = { front_shot::BOX, front_shot::INGAME, front_shot::TITLE };
		style.set_shots = set_shots;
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
	bool arcade = false;
	for (unsigned const index : games_of(id))
	{
		library_game const &entry = m_library->games[index];
		emulator_info const &emulator = m_library->emulators[entry.emulator];
		arcade = arcade || (emulator.installed && (emulator.title == ARCADE_TITLE));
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
	m_video_file.clear();
	m_games.set_settings({});
	if (arcade)
		read_video();
	m_games.resume();
	if (search)
		m_games.open_search();
}


// ProsperoArcade has them in its mame.ini, and changes them there itself
void app::read_video()
{
	std::string home = "/data/mame";
	for (char const *candidate : PS5_HOMES)
		if (is_folder(candidate))
		{
			home = candidate;
			break;
		}
	std::string const path = home + "/mame.ini";
	std::string text;
	if (is_file(path) && !read_file(path, text, 1U << 20))
	{
		log_line("cannot read %s", path.c_str());
		return;                         // nor change it, then
	}
	m_video_file = path;
	m_video = ps5_video_settings::from_ini(text);
	m_games.set_settings(m_video.panel(italian()), "ProsperoArcade");
}


void app::write_video()
{
	ps5_video_settings const wanted = ps5_video_settings::from_panel(m_games.settings());
	if (wanted == m_video)
		return;
	m_video = wanted;
	std::string text;
	bool const there = is_file(m_video_file);
	if ((there && !read_file(m_video_file, text, 1U << 20))
			|| (!there && !make_folder(m_video_file.substr(0, m_video_file.rfind('/'))))
			|| !write_file(m_video_file, wanted.change_ini(text)))
	{
		log_line("cannot write %s", m_video_file.c_str());
		m_games.show_message(say("Not saved", "Non salvato"), say("This file cannot be written:\n", "Questo file non si può scrivere:\n") + m_video_file);
	}
	else
		log_line("%s: %s, %s", m_video_file.c_str(), wanted.resolution_name(), wanted.filter_name());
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
		std::string const text = launch_note(emulator, *found);
		bool const written = write_file(note, text);
		write_file(m_home + "/note.txt", note + "\n" + text);
		log_line("%s in %s%s", found->path.c_str(), note.c_str(), written ? "" : ": cannot be written");
		break;
	}
	m_launching = true;
	theme_is_fine();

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
	std::string const kept = m_home + "/note.txt";
	std::string ours, text;
	if (!read_file(kept, ours, 1U << 16))
		return;
	std::size_t const end = ours.find('\n');
	if ((end != std::string::npos) && read_file(ours.substr(0, end), text, 1U << 16) && (text == ours.substr(end + 1)))
		remove_file(ours.substr(0, end));
	remove_file(kept);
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
	if (m_icon_waits && m_systems.browsing())
	{
		m_icon_waits = false;
		if (set_icon())
			m_systems.show_message(say("Icon changed", "Icona cambiata"), say("The home screen may go on showing the old one until the console is restarted.", "La schermata Home può mostrare quella vecchia finché non riavvii la console."));
	}

	if (!m_open.empty())
	{
		front_ui::action const asked = m_games.update(held, now);
		if (!m_video_file.empty() && m_games.browsing())
			write_video();              // the panel is closed
		switch (asked)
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
	if (m_theme_frames && !--m_theme_frames)
		theme_is_fine();
	if (m_open.empty())
	{
		m_systems.draw(frame, width, height);
		return;
	}
	m_games.set_scene(m_scenes.get(m_open_background));
	m_games.draw(frame, width, height, m_launching);
}
