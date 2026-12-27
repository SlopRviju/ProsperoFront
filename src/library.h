// license:BSD-3-Clause
//============================================================
//
//  library.h - emulators, the systems they play and the games
//
//  Emulators are described by text files (emulators/*.ini and
//  <home>/emulators/*.ini), so that one can be added without
//  building anything.  README.md explains what they hold.
//
//============================================================
#ifndef PROSPEROFRONT_LIBRARY_H
#define PROSPEROFRONT_LIBRARY_H

#pragma once

#include "ps5ui.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>


struct emulator_info
{
	enum class list { FILES, MAME, ROMSETS };

	std::string id;
	std::string name;
	std::string title;                  // the title ID it is installed with
	std::vector<std::string> arguments; // {path}, {rom} and {name} are the game's
	std::vector<std::string> notes;     // or a file with the game's path: the first whose folder is there
	std::vector<std::string> lines;     // what to write in that file, when it is not just the path
	std::vector<std::string> data;      // {data} in the paths below and above: the first that is there
	std::string data_pointer;           // a file with "where = <folder>", when the user has moved it
	bool restarts = false;              // it closes and starts again by itself
	list kind = list::FILES;
	std::vector<std::string> folders;   // its own: everything in them is looked at
	std::vector<std::string> shared;    // only their folders named after a system
	std::vector<std::string> ignore;    // ROM sets that are no game
	bool installed = false;
};

struct system_info
{
	unsigned emulator = 0;
	std::string id;
	std::string name;
	std::string name_it;                // the same in Italian, when it is not the same
	std::string label;                  // a short name
	std::string maker;
	std::string year;
	std::string background;
	std::uint32_t color = 0;
	std::vector<std::string> folders;   // names a folder of its games can have
	std::vector<std::string> extensions;
	std::vector<std::pair<std::string, std::vector<std::string> > > match; // which of MAME's
	std::string thumbnails;             // libretro-thumbnails' repository
	std::vector<std::string> covers;    // folders with covers of its emulator
	std::string serial_covers;          // an address with {serial}, for discs that have one
	std::string game_folder;            // a folder with this file in it is a game
	bool ps3 = false;                   // its .iso files are PlayStation 3 discs, and those of the others are not
	bool handheld = false;
	bool optional = false;              // not shown without games
	int order = 100;
};

struct library_game
{
	front_game game;
	unsigned emulator = 0;
	int system = -1;                    // -1 when it is one of MAME's: ask belongs()
	std::string path;
};

struct library
{
	std::vector<emulator_info> emulators;
	std::vector<system_info> systems;
	std::vector<library_game> games;
	std::vector<std::string> problems;  // with the definition files
	std::map<std::string, std::string> looked;  // the folders games were looked for in, there or not, and what was in them

	bool belongs(library_game const &game, system_info const &system) const;

	// where games of a system are looked for, as worth reading
	std::vector<std::string> where(system_info const &system) const;
};


// adds what a definition file says; what is wrong with it goes in [problems]
void read_definition(library &out, std::string_view text, std::string const &name);

// sorts the systems and tells which emulators are on the console
void finish_definitions(library &out, bool italian);

// finds the games; [mame] is the list tools/make_games.py writes
void find_games(library &out, std::string_view mame, bool italian, std::atomic<bool> const &stop);

// what is not in those folders as it was: nothing when it all is.  New files are
// told with their size, so that one still being copied changes from one time to
// the next; [gone] when a folder has nothing left, as with a drive taken away
std::string find_changes(std::map<std::string, std::string> const &looked, bool &gone, std::atomic<bool> const &stop);

// "Sonic (USA) (Rev A) [h1]" taken apart
struct game_name
{
	std::string title;
	std::string region;
	std::string edition;
};
game_name parse_name(std::string_view stem, bool italian);

// the arguments to start a game with
std::vector<std::string> launch_arguments(emulator_info const &emulator, library_game const &game);

// or what to write in its file
std::string launch_note(emulator_info const &emulator, library_game const &game);

#endif // PROSPEROFRONT_LIBRARY_H
