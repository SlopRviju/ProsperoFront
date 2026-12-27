// license:BSD-3-Clause
//============================================================
//
//  pictures.h - pictures and descriptions of the games
//
//  Looked for on the console first, then downloaded: from
//  ArcadeDB for MAME's games, from libretro-thumbnails for the
//  others, or by serial number for discs that have one.  What is
//  found, or known not to exist, is kept in
//  <home>/media/<system>/<kind>/<file name>.png, where pictures
//  of one's own can be put too.  So can videos, in .../video/
//  <file name>.mp4: only ArcadeDB has any to download.
//
//  The game selected comes first; what is around it is loaded
//  from the console next, and downloaded last.
//
//============================================================
#ifndef PROSPEROFRONT_PICTURES_H
#define PROSPEROFRONT_PICTURES_H

#pragma once

#include "ps5ui.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>


struct picture_source
{
	std::string repository;             // libretro-thumbnails'; empty when there is none
	std::vector<std::string> covers;    // the emulator's own folders
	std::string serial_address;         // covers by the disc's serial number, instead of {serial}
};

// fetches an address: false when no answer came back
using fetcher = std::function<bool (std::string const &url, std::size_t limit, std::atomic<bool> const &stop, int &status, std::string &data, std::string &error)>;

class pictures : public front_cards
{
public:
	pictures(std::string home, bool italian, fetcher fetch);
	virtual ~pictures();

	void set_sources(std::map<std::string, picture_source> sources);
	void set_download(bool download) { m_download = download; }

	virtual front_card get(front_game const &game, front_shot shot, int max_width, int max_height) override;

	// the same for things around the selected game, in the order they matter;
	// what is not asked for between a call to end_frame() and the next is
	// forgotten.  Without [network] only what is on the console is looked for.
	front_card look(front_game const &game, front_shot shot, int max_width, int max_height, bool network);
	std::shared_ptr<std::string const> video(front_game const &game, front_card::picture &state);
	void expect_video(front_game const &game);      // has it on the console for when it is asked for
	void end_frame();

private:
	using clock = std::chrono::steady_clock;

	struct request
	{
		std::string id, art, file, title;
		std::string path;               // of the game; empty for one of MAME's
		bool vertical = false;
		bool natural = false;           // its screen is not a television's
		front_shot shot = front_shot::COUNT;    // COUNT for its video
		bool network = true;
		int max_width = 0;
		int max_height = 0;
		bool operator==(request const &that) const
		{
			return (id == that.id) && (shot == that.shot) && (max_width == that.max_width) && (max_height == that.max_height);
		}
	};

	// where to look next
	enum class step { CONSOLE, NETWORK, NOTHING };

	struct picture
	{
		request what;
		step next = step::CONSOLE;
		front_card::picture state = front_card::picture::LOADING;
		std::shared_ptr<front_image const> image;
		std::shared_ptr<std::string const> video;
		clock::time_point retry_at = clock::time_point::max();
	};

	struct description
	{
		bool known = false;             // ArcadeDB answered, even if with nothing
		std::string genre;
		std::string players;
		std::string parent;             // the game it is a variant of
		std::string addresses[unsigned(front_shot::COUNT) + 1];     // the video's last
	};

	enum class result { FOUND, NOTHING, OFFLINE };

	static request make_request(front_game const &game, front_shot shot, int max_width, int max_height);
	picture &entry(request const &what);
	bool is_asked(request const &what) const;
	bool choose(request &what, step &where);
	bool is_waiting() const;
	void run();
	void search(request const &what);
	void fetch(request const &what);
	bool settled(request const &what);
	void publish(request const &what, front_card::picture state, std::shared_ptr<front_image const> image, step next = step::NOTHING, std::shared_ptr<std::string const> video = nullptr);
	void again_later(request const &what);
	picture_source source_of(request const &what);
	std::string serial_of(request const &what);
	std::string cache_path(request const &what, char const *extension) const;
	std::shared_ptr<front_image const> find(request const &what, bool &known_missing);
	std::shared_ptr<std::string const> find_video(request const &what, bool &known_missing);
	std::shared_ptr<front_image const> prepare(request const &what, std::string const &data) const;
	result download(std::string const &url, std::size_t limit, std::string &data);
	result describe(std::string const &rom, bool from_network, description &about);
	result ask_arcadedb(request const &what, std::string &data);
	result ask_serial(request const &what, std::string &data);
	result ask_libretro(request const &what, std::string &data);

	std::string const m_home;
	bool const m_italian;
	fetcher const m_fetch;
	std::atomic<bool> m_download{ true };

	std::mutex m_lock;                  // guards everything below but the thread
	std::condition_variable m_wake;
	std::map<std::string, picture_source> m_sources;
	std::list<picture> m_pictures;      // most recently used first
	std::map<std::string, description> m_descriptions;
	std::map<std::string, std::string> m_serials; // by path
	request m_wanted;
	clock::time_point m_wanted_since;
	std::vector<request> m_around;      // what else is asked for, the first first
	std::vector<request> m_gathering;   // the same, of the frame being drawn
	std::string m_downloading;          // the game whose video is on its way
	std::atomic<bool> m_abandon{ false };   // and nobody waits for any more
	clock::time_point m_offline_until;
	unsigned m_failures = 0;            // in a row
	clock::time_point m_asked_arcadedb;
	bool m_calm = false;                // downloading what is not the selected game's

	std::atomic<bool> m_stop{ false };
	std::thread m_thread;
};


// the name libretro-thumbnails gives a game's picture, and others it may have
std::vector<std::string> thumbnail_names(std::string const &file);

#endif // PROSPEROFRONT_PICTURES_H
