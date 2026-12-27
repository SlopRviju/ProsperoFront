// license:BSD-3-Clause
//============================================================
//
//  library.cpp - emulators, the systems they play and the games
//
//============================================================

#include "library.h"
#include "disc.h"
#include "files.h"

#include "ps5catalog.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>


namespace {

constexpr int MAX_DEPTH = 6;
constexpr std::size_t MAX_GAMES = 200000;

// where OnionHEN, etaHEN and ShadowMount leave installed titles
constexpr char const *INSTALLED[] = {
		"/user/app/", "/user/appmeta/", "/data/homebrew/", "/data/etaHEN/games/", "/data/games/",
		"/mnt/usb0/homebrew/", "/mnt/usb1/homebrew/", "/mnt/usb0/etaHEN/games/", "/mnt/usb1/etaHEN/games/" };


// "/mnt/usb*/x" stands for the same folder of every USB drive and of the
// external ones
std::vector<std::string> expand(std::vector<std::string> const &folders)
{
	std::vector<std::string> result;
	for (std::string const &folder : folders)
	{
		std::string::size_type const star = folder.find("/mnt/usb*");
		if (star != 0)
		{
			result.push_back(folder);
			continue;
		}
		for (int drive = 0; drive <= 8; drive++)
			result.push_back("/mnt/usb" + std::to_string(drive) + folder.substr(9));
		for (int drive = 0; drive <= 1; drive++)
			result.push_back("/mnt/ext" + std::to_string(drive) + folder.substr(9));
	}
	return result;
}


// a folder's names, one a line; those of folders end with a slash
std::string names_of(std::vector<file_entry> const &entries)
{
	std::string names;
	for (file_entry const &entry : entries)
		names.append(entry.name).append(entry.folder ? "/\n" : "\n");
	return names;
}


// what is in a folder, remembered to tell when it changes
std::vector<file_entry> look(library &out, std::string const &folder)
{
	std::vector<file_entry> entries = list_folder(folder);
	out.looked[folder] = names_of(entries);
	return entries;
}


std::string place_of(std::string const &path, bool italian)
{
	if (!path.compare(0, 8, "/mnt/usb"))
		return "USB " + path.substr(8, 1);
	if (!path.compare(0, 8, "/mnt/ext"))
		return std::string(italian ? "Disco esterno " : "External drive ") + path.substr(8, 1);
	return italian ? "Interno" : "Internal";
}


bool yes(std::string_view value)
{
	return (value == "1") || (value == "yes") || (value == "true");
}


//============================================================
//  MAME's list
//============================================================

struct mame_system
{
	std::string_view rom, title, maker, year, source, parent, letters;
	bool is(char letter) const { return letters.find(letter) != std::string_view::npos; }
};

using mame_list = std::vector<mame_system>;

mame_list read_mame(std::string_view text)
{
	mame_list list;
	list.reserve(44000);
	while (!text.empty())
	{
		std::string_view::size_type const end = text.find('\n');
		std::string_view line = text.substr(0, end);
		text = (end == std::string_view::npos) ? std::string_view() : text.substr(end + 1);
		std::string_view fields[7];
		for (std::string_view &field : fields)
		{
			std::string_view::size_type const tab = line.find('\t');
			field = line.substr(0, tab);
			line = (tab == std::string_view::npos) ? std::string_view() : line.substr(tab + 1);
		}
		if (!fields[0].empty())
			list.push_back({ fields[0], fields[1], fields[2], fields[3], fields[4], fields[5], fields[6] });
	}
	return list;
}


class mame_namer
{
public:
	explicit mame_namer(bool italian) : m_italian(italian) { }

	front_game make(mame_system const &from)
	{
		front_game game;
		game.rom = from.rom;
		game.title = from.title;
		game.maker = from.maker;
		game.year = from.year;
		game.working = from.is('w');
		game.vertical = from.is('v');
		game.clone = !from.parent.empty();
		game.disk = from.is('d');
		game.saves = from.is('s');
		game.kind = catalog_kind(from.source, from.is('h'));
		auto const [found, added] = m_systems.try_emplace(from.source);
		if (added)
			found->second = catalog_system(from.source, m_italian);
		game.system = found->second;
		game.art = "mame";
		game.file = game.rom;
		return game;
	}

private:
	bool const m_italian;
	std::unordered_map<std::string_view, std::string> m_systems;
};


// a game's folder may hold nothing but its hard disk, next to the archive
bool has_roms(library &out, std::string const &path)
{
	for (file_entry const &entry : look(out, path))
		if (!entry.folder && (file_extension(entry.name) != "chd"))
			return true;
	return false;
}


// all of MAME's systems, with those whose ROMs are there marked by name, the way
// ProsperoArcade does it
void add_mame(library &out, unsigned emulator, mame_list const &list, bool italian, std::unordered_set<std::string> const &system_folders)
{
	std::unordered_map<std::string_view, std::size_t> index;
	index.reserve(list.size() * 2);
	for (std::size_t i = 0; i < list.size(); i++)
		if (!list[i].is('b'))
			index.emplace(list[i].rom, i);

	std::vector<std::string> present(list.size());  // where, for each
	for (std::string const &folder : expand(out.emulators[emulator].folders))
	{
		for (file_entry const &entry : look(out, folder))
		{
			std::string name = entry.name;
			if (!entry.folder)
			{
				std::string const extension = file_extension(name);
				if ((extension != "zip") && (extension != "7z"))
					continue;
				name = file_stem(name);
			}
			auto const found = index.find(name);
			if ((found == index.end()) || !present[found->second].empty())
				continue;
			// "genesis" is a system of MAME's, but also where others keep theirs
			if (entry.folder && (system_folders.count(lower(name)) || !has_roms(out, folder + "/" + name)))
				continue;
			present[found->second] = folder;
		}
	}

	mame_namer names(italian);
	std::string const prefix = out.emulators[emulator].id + ":";
	for (std::size_t i = 0; i < list.size(); i++)
	{
		mame_system const &from = list[i];
		if (from.is('b'))
			continue;
		library_game entry;
		entry.emulator = emulator;
		entry.game = names.make(from);
		entry.game.id = prefix + entry.game.rom;
		entry.game.emulator = out.emulators[emulator].name;
		std::string const *where = &present[i];
		if (where->empty() && from.is('p'))
		{
			// a variant that runs with the original's ROMs
			auto const parent = index.find(from.parent);
			if (parent != index.end())
				where = &present[parent->second];
		}
		if (!from.is('r'))
			entry.game.roms = where->empty() ? front_roms::NOT_NEEDED : front_roms::PRESENT;
		else
			entry.game.roms = where->empty() ? front_roms::MISSING : front_roms::PRESENT;
		if (!where->empty())
			entry.game.place = place_of(*where, italian);
		out.games.push_back(std::move(entry));
	}
}


//============================================================
//  games that are files
//============================================================

class finder
{
public:
	finder(library &out, unsigned emulator, mame_list const &list, bool italian, std::atomic<bool> const &stop)
		: m_out(out)
		, m_emulator(emulator)
		, m_info(out.emulators[emulator])
		, m_italian(italian)
		, m_stop(stop)
		, m_names(italian)
	{
		for (unsigned i = 0; i < out.systems.size(); i++)
			if (out.systems[i].emulator == emulator)
				m_systems.push_back(int(i));
		if (m_info.kind == emulator_info::list::ROMSETS)
			for (mame_system const &system : list)
				m_sets.emplace(system.rom, &system);
	}

	void run()
	{
		for (std::string const &folder : expand(m_info.folders))
		{
			// "/." at the end: its files, but not the folders in it
			if (folder.ends_with("/."))
				walk(folder.substr(0, folder.size() - 2), folder.substr(0, folder.size() - 2), -1, MAX_DEPTH);
			else
				walk(folder, folder, -1, 0);
		}
		for (std::string const &folder : expand(m_info.shared))
			for (file_entry const &entry : look(m_out, folder))
				if (int const system = entry.folder ? named(entry.name) : -1; system >= 0)
					walk(folder, folder + "/" + entry.name, system, 1);
	}

private:
	// a folder that is a game by itself
	int game_in(std::string const &folder) const
	{
		for (int const system : m_systems)
			if (std::string const &file = m_out.systems[system].game_folder; !file.empty() && is_file(folder + "/" + file))
				return system;
		return -1;
	}

	// drives that don't care about case have the same folder under two names
	bool seen(std::string const &folder, std::vector<file_entry> const &entries)
	{
		std::string names;
		for (file_entry const &entry : entries)
			names.append(entry.name).append("\n");
		auto const [at, first] = m_listed.emplace(lower(folder), names);
		return !first && !names.empty() && (at->second == names);
	}

	// the system a folder is named after, or -1
	int named(std::string const &folder) const
	{
		std::string const name = lower(folder);
		for (int const system : m_systems)
			for (std::string const &known : m_out.systems[system].folders)
				if (lower(known) == name)
					return system;
		return -1;
	}

	bool takes(int system, std::string const &extension) const
	{
		std::vector<std::string> const &known = m_out.systems[system].extensions;
		return std::find(known.begin(), known.end(), extension) != known.end();
	}

	int first_with(std::string const &extension) const
	{
		for (int const system : m_systems)
			if (takes(system, extension))
				return system;
		return -1;
	}

	// an archive says nothing by itself: what is in it does
	int inside(std::string const &path) const
	{
		for (std::string const &name : list_zip(path))
		{
			std::string const extension = file_extension(name);
			if ((extension == "zip") || (extension == "7z"))
				continue;
			if (int const system = first_with(extension); system >= 0)
				return system;
		}
		return -1;
	}

	void walk(std::string const &root, std::string const &folder, int system, int depth)
	{
		if ((depth > MAX_DEPTH) || m_stop || (m_out.games.size() >= MAX_GAMES) || !m_walked.insert(folder).second)
			return;
		// PS5 titles are thousands of files, and none is a game of ours
		if (is_folder(folder + "/sce_sys"))
			return;
		std::vector<file_entry> const entries = look(m_out, folder);
		if (seen(folder, entries))
			return;

		// a disc's tracks and the discs of a set are not games of their own
		std::set<std::string> parts;
		for (file_entry const &entry : entries)
		{
			std::string const extension = file_extension(entry.name);
			if (entry.folder || ((extension != "cue") && (extension != "m3u") && (extension != "gdi")))
				continue;
			std::string text;
			if (read_file(folder + "/" + entry.name, text, 1U << 20))
				for (std::string const &line : split(text, '\n'))
				{
					std::string::size_type const quote = line.find('"');
					if (extension == "m3u")
						parts.insert(lower(file_name(line)));
					else if (quote != std::string::npos)
						parts.insert(lower(file_name(line.substr(quote + 1, line.find('"', quote + 1) - quote - 1))));
					else if ((extension == "cue") && !lower(line).compare(0, 5, "file "))
						parts.insert(lower(file_name(line.substr(5, line.rfind(' ') - 5))));
				}
		}

		for (file_entry const &entry : entries)
		{
			std::string const path = folder + "/" + entry.name;
			if (entry.folder)
			{
				if (int const game = game_in(path); game >= 0)
				{
					add_game(path, entry.name, game);
					continue;
				}
				int const own = named(entry.name);
				walk(root, path, (own >= 0) ? own : system, depth + 1);
			}
			else if (!parts.count(lower(entry.name)))
				add(path, system);
		}
	}

	void add(std::string const &path, int system)
	{
		std::string const extension = file_extension(path), stem = file_stem(path);
		bool const archive = (extension == "zip") || (extension == "7z");
		if (m_info.kind == emulator_info::list::ROMSETS)
		{
			auto const known = m_sets.find(stem);
			bool const skip = std::find(m_info.ignore.begin(), m_info.ignore.end(), stem) != m_info.ignore.end();
			if (!archive || skip || m_systems.empty() || ((known != m_sets.end()) && known->second->is('b')))
				return;
			library_game entry;
			entry.system = m_systems.front();
			if (known != m_sets.end())
				entry.game = m_names.make(*known->second);
			else
			{
				entry.game.rom = entry.game.file = stem;
				entry.game.title = stem;
				entry.game.art = "mame";
			}
			entry.game.working = true;      // MAME's opinion is not this emulator's
			finish(std::move(entry), path);
			return;
		}

		if (!archive || (system < 0))
		{
			if ((system < 0) || !takes(system, extension))
				system = !archive ? first_with(extension) : (m_systems.size() == 1) ? m_systems.front() : (extension == "zip") ? inside(path) : -1;
			if (system < 0)
				return;
		}
		system_info const &info = m_out.systems[system];
		if (archive && !takes(system, extension))
			return;
		// two emulators may share a folder, and all discs are .iso
		if ((extension == "iso") && (is_ps3_disc(path) != info.ps3))
			return;
		add_game(path, stem, system);
	}

	void add_game(std::string const &path, std::string const &stem, int system)
	{
		system_info const &info = m_out.systems[system];
		library_game entry;
		entry.system = system;
		game_name name = parse_name(stem, m_italian);
		front_game &game = entry.game;
		game.title = std::move(name.title);
		game.region = std::move(name.region);
		game.edition = std::move(name.edition);
		game.maker = info.maker;
		game.system = info.name;
		game.kind = info.handheld ? front_kind::HANDHELD : front_kind::HOME;
		game.art = info.id;
		game.file = stem;
		finish(std::move(entry), path);
	}

	void finish(library_game &&entry, std::string const &path)
	{
		entry.emulator = m_emulator;
		entry.path = path;
		entry.game.id = m_info.id + ":" + path;
		entry.game.emulator = m_info.name;
		entry.game.place = place_of(path, m_italian);
		m_out.games.push_back(std::move(entry));
	}

	library &m_out;
	unsigned const m_emulator;
	emulator_info const m_info;
	bool const m_italian;
	std::atomic<bool> const &m_stop;
	mame_namer m_names;
	std::vector<int> m_systems;
	std::unordered_map<std::string_view, mame_system const *> m_sets;
	std::set<std::string> m_walked;
	std::map<std::string, std::string> m_listed;
};


struct region_name
{
	std::string_view mark;
	char const *english;
	char const *italian;
};

constexpr region_name REGIONS[] = {
		{ "usa", "USA", "USA" }, { "u", "USA", "USA" }, { "us", "USA", "USA" },
		{ "europe", "Europe", "Europa" }, { "e", "Europe", "Europa" }, { "eu", "Europe", "Europa" },
		{ "japan", "Japan", "Giappone" }, { "j", "Japan", "Giappone" }, { "jp", "Japan", "Giappone" },
		{ "world", "World", "Mondo" }, { "w", "World", "Mondo" },
		{ "asia", "Asia", "Asia" }, { "australia", "Australia", "Australia" }, { "brazil", "Brazil", "Brasile" }, { "b", "Brazil", "Brasile" },
		{ "canada", "Canada", "Canada" }, { "china", "China", "Cina" }, { "france", "France", "Francia" }, { "f", "France", "Francia" },
		{ "germany", "Germany", "Germania" }, { "g", "Germany", "Germania" }, { "hong kong", "Hong Kong", "Hong Kong" },
		{ "italy", "Italy", "Italia" }, { "i", "Italy", "Italia" }, { "korea", "Korea", "Corea" }, { "k", "Korea", "Corea" },
		{ "netherlands", "Netherlands", "Paesi Bassi" }, { "spain", "Spain", "Spagna" }, { "s", "Spain", "Spagna" },
		{ "sweden", "Sweden", "Svezia" }, { "taiwan", "Taiwan", "Taiwan" }, { "uk", "UK", "Regno Unito" } };

std::string find_region(std::string const &tag, bool italian)
{
	std::string result;
	auto const add =
			[&result, italian] (std::string_view mark)
			{
				for (region_name const &region : REGIONS)
				{
					if (region.mark != mark)
						continue;
					result.append(result.empty() ? "" : ", ").append(italian ? region.italian : region.english);
					return true;
				}
				return false;
			};
	if ((tag.size() > 1) && (tag.size() <= 3) && (tag.find_first_not_of("uej") == std::string::npos))
	{
		for (char const ch : tag)       // GoodTools' "(JUE)"
			add(std::string_view(&ch, 1));
		return result;
	}
	for (std::string const &part : split(tag, ','))
		if (!add(part))
			return std::string();
	return result;
}

} // anonymous namespace


game_name parse_name(std::string_view stem, bool italian)
{
	game_name name;
	std::string kept;
	// "Title-[BLES00932]" and "BLES00932-[Title]", as PlayStation 3 tools write them
	auto const is_number = [] (std::string_view text) { return (text.size() == 9) && !find_serial(std::string(text.substr(0, 4)).append("-").append(text.substr(4))).empty(); };
	if (stem.size() > 12)
	{
		std::string_view const last = stem.substr(stem.size() - 10, 9), before = trim(stem.substr(0, stem.size() - 11));
		if (is_number(last) && ((stem.back() == ']') || (stem.back() == ')')) && !before.empty())
			stem = (before.back() == '-') ? trim(before.substr(0, before.size() - 1)) : before;
		else if (is_number(stem.substr(0, 9)) && !stem.compare(9, 2, "-[") && (stem.back() == ']'))
			stem = stem.substr(11, stem.size() - 12);
	}
	// "SLUS_203.12.Title", as some PlayStation 2 loaders want them
	std::size_t start = 0, length = 0;
	if (!find_serial(stem, &start, &length).empty() && !start && (length + 1 < stem.size()))
		if (std::size_t const title = stem.find_first_not_of(" ._-", length); title != std::string_view::npos)
			stem.remove_prefix(title);
	for (std::size_t at = 0; at < stem.size(); )
	{
		char const ch = stem[at];
		std::size_t const end = ((ch == '(') || (ch == '[')) ? stem.find((ch == '(') ? ')' : ']', at) : std::string_view::npos;
		if ((end == std::string_view::npos) || !at)
		{
			// underscores are how some lists write spaces
			name.title.push_back((ch == '_') ? ' ' : ch);
			at++;
			continue;
		}
		std::string_view const text = stem.substr(at + 1, end - at - 1);
		std::string const tag = lower(text);
		at = end + 1;

		auto const starts = [&tag] (char const *word) { return !tag.compare(0, std::char_traits<char>::length(word), word); };
		std::string edition;
		if (ch == '[')
		{
			if (starts("t+") || starts("t-") || starts("tr"))
				edition = italian ? "Traduzione" : "Translation";
			else if (starts("h") && (tag.size() <= 3 || starts("hack")))
				edition = "Hack";
			else if (starts("b") && (tag.size() <= 2))
				edition = italian ? "Copia difettosa" : "Bad dump";
			else if (starts("p") && (tag.size() <= 2))
				edition = italian ? "Pirata" : "Pirate";
		}
		else if (starts("beta"))
			edition = "Beta";
		else if (starts("proto") || starts("possible proto"))
			edition = italian ? "Prototipo" : "Prototype";
		else if (starts("demo") || starts("sample") || starts("kiosk"))
			edition = "Demo";
		else if (starts("hack"))
			edition = "Hack";
		else if (starts("pirate"))
			edition = italian ? "Pirata" : "Pirate";
		else if (starts("unl"))
			edition = italian ? "Senza licenza" : "Unlicensed";
		else if (starts("homebrew") || starts("aftermarket") || (tag == "pd"))
			edition = "Homebrew";
		else if (starts("rev") || starts("disc") || starts("disk") || starts("side") || starts("tape") || (starts("v") && (tag.size() > 1) && std::isdigit(static_cast<unsigned char>(tag[1]))))
			kept.append(" (").append(text).append(")");     // what tells two games apart
		else if (name.region.empty())
			name.region = find_region(tag, italian);
		if (name.edition.empty())
			name.edition = edition;
	}
	std::string tidy;
	for (char const ch : trim(name.title))
		if ((ch != ' ') || tidy.empty() || (tidy.back() != ' '))
			tidy.push_back(ch);
	name.title = tidy.empty() ? std::string(stem) : (tidy + kept);
	return name;
}


void read_definition(library &out, std::string_view text, std::string const &name)
{
	enum class section { NONE, EMULATOR, SYSTEM } current = section::NONE;
	emulator_info emulator;
	std::vector<system_info> systems;
	unsigned line_number = 0;
	auto const complain =
			[&out, &name, &line_number] (std::string const &problem)
			{
				out.problems.push_back(name + ":" + std::to_string(line_number) + ": " + problem);
			};

	while (!text.empty())
	{
		std::string_view::size_type const end = text.find('\n');
		std::string_view line = trim(text.substr(0, end));
		text = (end == std::string_view::npos) ? std::string_view() : text.substr(end + 1);
		line_number++;
		if ((line_number == 1) && line.starts_with("\xef\xbb\xbf"))
			line.remove_prefix(3);
		if (line.empty() || (line[0] == ';') || (line[0] == '#'))
			continue;
		if (line == "[emulator]")
		{
			current = section::EMULATOR;
			continue;
		}
		if (line == "[system]")
		{
			current = section::SYSTEM;
			systems.emplace_back();
			continue;
		}
		std::string_view::size_type const equals = line.find('=');
		if ((equals == std::string_view::npos) || (current == section::NONE))
		{
			complain("not understood");
			continue;
		}
		std::string const key(trim(line.substr(0, equals))), value(trim(line.substr(equals + 1)));
		if (current == section::EMULATOR)
		{
			if (key == "id") emulator.id = value;
			else if (key == "name") emulator.name = value;
			else if (key == "title_id") emulator.title = value;
			else if (key == "argument") emulator.arguments.push_back(value);
			else if (key == "launch_file") emulator.notes = split(value, ';');
			else if (key == "launch_line") emulator.lines.push_back(value);
			else if (key == "data") emulator.data = split(value, ';');
			else if (key == "data_pointer") emulator.data_pointer = value;
			else if (key == "restarts") emulator.restarts = yes(value);
			else if (key == "folders") emulator.folders = split(value, ';');
			else if (key == "shared") emulator.shared = split(value, ';');
			else if (key == "ignore") emulator.ignore = split(value, ' ');
			else if ((key == "list") && (value == "files")) emulator.kind = emulator_info::list::FILES;
			else if ((key == "list") && (value == "mame")) emulator.kind = emulator_info::list::MAME;
			else if ((key == "list") && (value == "romsets")) emulator.kind = emulator_info::list::ROMSETS;
			else complain("unknown: " + key);
			continue;
		}
		system_info &system = systems.back();
		if (key == "id") system.id = value;
		else if (key == "name") system.name = value;
		else if (key == "name_it") system.name_it = value;
		else if (key == "label") system.label = value;
		else if (key == "maker") system.maker = value;
		else if (key == "year") system.year = value;
		else if (key == "background") system.background = value;
		else if (key == "folders") system.folders = split(value, ';');
		else if (key == "extensions") system.extensions = split(lower(value), ' ');
		else if (key == "thumbnails") system.thumbnails = value;
		else if (key == "covers") system.covers = split(value, ';');
		else if (key == "serial_covers")
		{
			if (value.starts_with("https://") && ((value.find("{serial}") != std::string::npos) || (value.find("{title_id}") != std::string::npos)))
				system.serial_covers = value;
			else
				complain("serial_covers needs an https:// address with {serial} or {title_id}");
		}
		else if (key == "game_folder") system.game_folder = value;
		else if ((key == "disc") && (value == "ps3")) system.ps3 = true;
		else if (key == "handheld") system.handheld = yes(value);
		else if (key == "optional") system.optional = yes(value);
		else if (key == "order") system.order = std::atoi(value.c_str());
		else if (key == "color")
		{
			unsigned long const hex = std::strtoul(value.c_str() + (value[0] == '#'), nullptr, 16);
			system.color = 0xff000000U | std::uint32_t((hex & 0xff) << 16) | std::uint32_t(hex & 0xff00) | std::uint32_t((hex >> 16) & 0xff);
		}
		else if ((key == "type") || (key == "hardware"))
			system.match.emplace_back(key, split(value, '|'));
		else
			complain("unknown: " + key);
	}

	line_number = 0;
	bool const good_title = (emulator.title.size() == 9) && std::all_of(emulator.title.begin(), emulator.title.end(), [] (char ch) { return ((ch >= 'A') && (ch <= 'Z')) || ((ch >= '0') && (ch <= '9')); });
	if (emulator.id.empty() || (emulator.id.find(':') != std::string::npos) || !good_title)
	{
		complain("an emulator needs an id and a title_id like PPSA12345");
		return;
	}
	if (emulator.name.empty())
		emulator.name = emulator.title;
	if (emulator.arguments.empty() && emulator.notes.empty())
		emulator.arguments.push_back((emulator.kind == emulator_info::list::MAME) ? "{rom}" : "{path}");

	// the same id again: the user's own file takes the place of ours
	unsigned index = 0;
	while ((index < out.emulators.size()) && (out.emulators[index].id != emulator.id))
		index++;
	std::erase_if(out.systems, [index] (system_info const &system) { return system.emulator == index; });
	if (index < out.emulators.size())
		out.emulators[index] = std::move(emulator);
	else
		out.emulators.push_back(std::move(emulator));
	for (system_info &system : systems)
	{
		system.emulator = index;
		if (system.id.empty() || std::any_of(out.systems.begin(), out.systems.end(), [&system] (system_info const &other) { return other.id == system.id; }))
		{
			complain("a system needs an id of its own: \"" + system.id + "\"");
			continue;
		}
		if (system.name.empty())
			system.name = system.id;
		if (system.label.empty())
			system.label = system.name;
		if (system.background.empty())
			system.background = system.id;
		out.systems.push_back(std::move(system));
	}
}


// where the emulator's own folder is, in the paths that start from it
static void place_data(emulator_info &emulator)
{
	if (emulator.data.empty())
		return;
	std::string place = emulator.data.front(), text;
	for (auto at = emulator.data.rbegin(); at != emulator.data.rend(); ++at)
		if (is_folder(*at))
			place = *at;
	if (!emulator.data_pointer.empty() && read_file(emulator.data_pointer, text, 1U << 16))
		for (std::string const &line : split(text, '\n'))
			if (std::size_t const equals = line.find('='); (equals != std::string::npos) && (trim(std::string_view(line).substr(0, equals)) == "where"))
			{
				std::string where(trim(std::string_view(line).substr(equals + 1)));
				while ((where.size() > 1) && (where.back() == '/'))
					where.pop_back();
				if (is_folder(where))
					place = where;
			}
	for (std::vector<std::string> *const paths : { &emulator.notes, &emulator.folders, &emulator.shared })
		for (std::string &path : *paths)
			if (path.starts_with("{data}"))
				path.replace(0, 6, place);
}


void finish_definitions(library &out, bool italian)
{
	for (system_info &system : out.systems)
		if (italian && !system.name_it.empty())
			system.name = system.name_it;
	std::stable_sort(out.systems.begin(), out.systems.end(), [] (system_info const &a, system_info const &b) { return a.order < b.order; });
	for (emulator_info &emulator : out.emulators)
		place_data(emulator);
	for (emulator_info &emulator : out.emulators)
		emulator.installed = std::any_of(std::begin(INSTALLED), std::end(INSTALLED), [&emulator] (char const *folder) { return is_folder(folder + emulator.title); });
}


void find_games(library &out, std::string_view mame, bool italian, std::atomic<bool> const &stop)
{
	out.games.clear();
	out.looked.clear();
	mame_list const list = read_mame(mame);
	std::unordered_set<std::string> system_folders;
	for (system_info const &system : out.systems)
		for (std::string const &folder : system.folders)
			system_folders.insert(lower(folder));
	for (unsigned i = 0; (i < out.emulators.size()) && !stop; i++)
	{
		if (out.emulators[i].kind == emulator_info::list::MAME)
			add_mame(out, i, list, italian, system_folders);
		else
			finder(out, i, list, italian, stop).run();
	}
}


std::string find_changes(std::map<std::string, std::string> const &looked, bool &gone, std::atomic<bool> const &stop)
{
	std::string changes;
	gone = false;
	for (auto const &[folder, before] : looked)
	{
		if (stop)
			break;
		std::vector<file_entry> const entries = list_folder(folder);
		std::string const names = names_of(entries);
		if (names == before)
			continue;
		gone = gone || names.empty();
		changes.append(folder).append(":\n").append(names);
		std::set<std::string_view> known;
		for (std::string_view rest = before; !rest.empty(); rest.remove_prefix(rest.find('\n') + 1))
			known.insert(rest.substr(0, rest.find('\n')));
		for (file_entry const &entry : entries)
			if (!entry.folder && !known.count(entry.name))
				changes.append(std::to_string(file_size(folder + "/" + entry.name))).append("\n");
	}
	return changes;
}


bool library::belongs(library_game const &game, system_info const &system) const
{
	if (game.emulator != system.emulator)
		return false;
	if (game.system >= 0)
		return &systems[game.system] == &system;
	static constexpr char const *KINDS[] = { "arcade", "home", "handheld", "slot", "pinball" };
	for (auto const &[what, values] : system.match)
	{
		std::string const &value = (what == "type") ? KINDS[unsigned(game.game.kind)] : game.game.system;
		if (std::find(values.begin(), values.end(), value) == values.end())
			return false;
	}
	return true;
}


std::vector<std::string> library::where(system_info const &system) const
{
	emulator_info const &emulator = emulators[system.emulator];
	std::vector<std::string> result;
	std::string const own = system.folders.empty() ? std::string() : ("/" + system.folders.front());
	for (std::vector<std::string> const *folders : { &emulator.folders, &emulator.shared })
		for (std::string const &folder : *folders)
			result.push_back(folder + own);
	return result;
}


static std::vector<std::string> fill_in(std::vector<std::string> arguments, library_game const &game)
{
	std::string title_id;
	// reading the disc takes a moment: only for those who ask
	if (std::any_of(arguments.begin(), arguments.end(), [] (std::string const &argument) { return argument.find("{title_id}") != std::string::npos; }))
		title_id = disc_serial(game.path);
	std::erase(title_id, '-');
	std::string const file = file_name(game.path), folder = game.path.substr(0, game.path.size() - file.size());
	std::pair<std::string_view, std::string const &> const values[] = {
			{ "{path}", game.path }, { "{rom}", game.game.rom }, { "{name}", game.game.file },
			{ "{file}", file }, { "{folder}", folder }, { "{title}", game.game.title }, { "{title_id}", title_id } };
	for (std::string &argument : arguments)
	{
		// once from left to right: a game's name may have braces in it
		std::string result;
		for (std::size_t at = 0; at < argument.size(); )
		{
			bool found = false;
			for (auto const &[mark, value] : values)
			{
				if (argument.compare(at, mark.size(), mark))
					continue;
				result += value;
				at += mark.size();
				found = true;
				break;
			}
			if (!found)
				result.push_back(argument[at++]);
		}
		argument = std::move(result);
	}
	return arguments;
}


std::vector<std::string> launch_arguments(emulator_info const &emulator, library_game const &game)
{
	return fill_in(emulator.arguments, game);
}


std::string launch_note(emulator_info const &emulator, library_game const &game)
{
	std::string text;
	for (std::string const &line : fill_in(emulator.lines.empty() ? std::vector<std::string>{ "{path}" } : emulator.lines, game))
		text.append(line).append("\n");
	return text;
}
