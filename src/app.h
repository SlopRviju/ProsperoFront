// license:BSD-3-Clause
//============================================================
//
//  app.h - the frontend itself: systems, their games, what is
//  remembered from one time to the next
//
//  Knows nothing about the console: main.cpp gives it the pads,
//  shows its frames and starts what it asks for.
//
//============================================================
#ifndef PROSPEROFRONT_APP_H
#define PROSPEROFRONT_APP_H

#pragma once

#include "library.h"
#include "pictures.h"
#include "scenes.h"
#include "stage.h"
#include "systems.h"
#include "themes.h"

#include "ps5settings.h"
#include "ps5ui.h"

#include <atomic>
#include <cstdint>
#include <future>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>


// what comes with the title, read before anything else
struct app_files
{
	std::map<std::string, std::string> emulators;   // definition files by name
	std::map<std::string, std::string> backgrounds; // pictures by name
	std::string mame;                               // tools/make_games.py's list
	std::map<std::string, std::string> themes;      // their files, as "<theme>/<file>"
	std::map<std::string, std::string> consoles;    // photographs without what is around them, by name
	std::string icon;                               // the title's own, for the home screen
};

struct launch_request
{
	std::string title;                  // the emulator's title ID
	std::string emulator;               // and name
	std::string game;
	std::vector<std::string> arguments;
	bool come_back = true;
	bool restarts = false;              // it may be gone for a moment, and be back
};


class app
{
public:
	enum class action { NONE, LAUNCH, EXIT };

	app(std::string home, app_files files, bool console_italian, fetcher fetch);
	~app();

	// after a game: back to the list it was started from
	void come_back();
	void take_back_note();
	void report_failure(std::string const &emulator, std::string const &why);

	// a line for the information screen
	void set_service_status(std::string status) { m_service_status = std::move(status); }

	action update(unsigned held, std::uint64_t now);
	void draw(std::uint32_t *frame, int width, int height);
	launch_request const &launch() const { return m_launch; }

	// for the tests
	bool scanning() const { return m_scan.valid(); }
	void watch_every(unsigned milliseconds) { m_watch_every = milliseconds; }
	systems_ui const &systems() const { return m_systems; }
	front_ui const &games() const { return m_games; }
	bool in_games() const { return !m_open.empty(); }
	ps5_pool &pool() { return m_stage ? m_stage->pool() : *m_pool; }
	stage *scene() const { return m_stage.get(); }  // with a theme that has one
	library const &found() const { return *m_library; }

private:
	struct settings
	{
		bool download = true;
		bool come_back = true;
		std::string language = "auto";
		std::string theme = "3d";       // none when empty
		bool icon = true;               // the theme's on the home screen too
		bool videos = true;             // of the selected game, with a stage
	};

	bool italian() const { return (m_settings.language == "auto") ? m_console_italian : (m_settings.language == "it"); }
	char const *say(char const *english, char const *italian_words) const { return italian() ? italian_words : english; }
	void read_settings();
	void write_settings();
	void build();                       // everything whose words depend on the language
	void start_scan();
	void finish_scan();
	std::unique_ptr<library> read_library(bool words, std::atomic<bool> const &stop) const;
	void take_library(std::unique_ptr<library> found);
	void start_watch();                 // for games copied while we are open
	void stop_watch();
	void take_news();
	void make_tiles();
	void make_options();
	void set_stage();
	void change_option(unsigned index);
	void next_theme(int direction);
	void use_theme();
	void theme_is_fine();
	bool set_icon();
	void show_credits();
	void show_information();
	void open(std::string const &id, bool search);
	std::vector<front_game> list_of(std::string const &id) const;
	void prepare_list();                // of the selected system, before it is opened
	void drop_list();
	void close();
	void toggle_favourite();
	void prepare_launch();
	void read_video();                  // ProsperoArcade's settings
	void write_video();
	void remember();                    // the open list's filters and game
	void write_state();
	std::vector<unsigned> games_of(std::string const &id) const;
	static std::string upper_tag(front_game const &game);
	system_info const *find_system(std::string const &id) const;

	std::string const m_home;
	app_files const m_files;
	bool const m_console_italian;
	settings m_settings;
	std::string m_service_status;

	theme_list m_themes;
	std::shared_ptr<theme const> m_theme;
	unsigned m_theme_frames = 0;        // to draw before it is known to do no harm
	bool m_icon_waits = false;          // to be put in its place when the options close

	pictures m_pictures;
	scenes m_scenes;
	std::unique_ptr<stage> m_stage;
	std::vector<int> m_option_ids;      // what each row of the options is
	std::uint64_t m_now = 0;
	std::uint64_t m_leaving_at = 0;     // the flight to a game has begun
	systems_ui m_systems;
	front_ui m_games;

	std::unique_ptr<library> m_library;
	std::atomic<bool> m_stop{ false };
	std::future<std::unique_ptr<library> > m_scan;
	std::atomic<unsigned> m_watch_every{ 3000 };        // milliseconds
	std::atomic<bool> m_watch_stop{ false };
	std::future<std::unique_ptr<library> > m_watch;     // ready when there is something new
	std::uint64_t m_pressed_at = 0;
	std::future<front_ui::game_list> m_ahead;   // a list being put in order; looks at the library
	std::string m_ahead_id, m_near;     // which, and the system it is waiting on
	std::uint64_t m_near_since = 0;
	bool m_tiles_old = true;            // games were played, or are favourites now
	std::string m_open_later;           // a list to open once the games are known
	std::vector<std::string> m_problems;

	std::string m_open;                 // the list shown; empty on the first screen
	std::string m_open_background;
	std::set<std::string> m_favourites;
	std::vector<std::string> m_recent;  // latest first
	std::map<std::string, std::string> m_lists; // what is remembered of each
	std::string m_last;                 // the system selected
	std::string m_written;
	std::string m_video_file;           // ProsperoArcade's mame.ini, when the open list has its games
	ps5_video_settings m_video;         // as they are there
	launch_request m_launch;
	bool m_launching = false;
	std::unique_ptr<ps5_pool> m_pool;   // to draw with, when there is no stage
};

#endif // PROSPEROFRONT_APP_H
