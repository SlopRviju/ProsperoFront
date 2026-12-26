// license:BSD-3-Clause
//============================================================
//
//  scenes.h - the picture behind each system
//
//  Decoded away from the screen and only when wanted: the one
//  shown and its neighbours.  <home>/backgrounds/<name>.png or
//  .jpg comes first, then the theme's, then the title's own.
//
//============================================================
#ifndef PROSPEROFRONT_SCENES_H
#define PROSPEROFRONT_SCENES_H

#pragma once

#include "themes.h"

#include "ps5ui.h"

#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>


class scenes
{
public:
	// [files] are the title's own, by name, as they are on disk
	scenes(std::string home, std::map<std::string, std::string> files);
	~scenes();

	// all of them again
	void set_theme(std::shared_ptr<theme const> look);

	// nothing until it is ready
	std::shared_ptr<front_image const> get(std::string const &name);
	bool ready(std::string const &name);    // or known not to exist

	static constexpr int WIDTH = 1920, HEIGHT = 1080;

private:
	struct entry
	{
		bool done = false;
		std::shared_ptr<front_image const> image;
	};

	void run();
	std::shared_ptr<front_image const> load(std::string const &name, theme const &look) const;

	std::string const m_home;
	std::map<std::string, std::string> const m_files;
	std::mutex m_lock;
	std::condition_variable m_wake;
	std::map<std::string, entry> m_entries;
	std::deque<std::string> m_wanted;
	std::shared_ptr<theme const> m_theme = std::make_shared<theme>();
	bool m_stop = false;
	std::thread m_thread;
};

#endif // PROSPEROFRONT_SCENES_H
