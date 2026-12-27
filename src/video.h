// license:BSD-3-Clause
//============================================================
//
//  video.h - plays the pictures of an MP4, over and over, on a
//  thread of its own; without its sound
//
//============================================================
#ifndef PROSPEROFRONT_VIDEO_H
#define PROSPEROFRONT_VIDEO_H

#pragma once

#include "ps5ui.h"

#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>


class video_player
{
public:
	video_player();
	~video_player();

	// a whole file, called [name] in the log; nothing to stop.  Asking for
	// the one that is playing changes nothing.
	void play(std::string const &name, std::shared_ptr<std::string const> data);

	struct view
	{
		std::shared_ptr<front_image const> image;   // none before the first
		float ratio = 0;                    // width and height as they are meant to be seen
		bool failed = false;                // not something we can play
	};
	view now();

private:
	void run();
	bool show(std::string const &name, std::string const &data);
	bool wanted(void const *data);          // still, or another one by now

	std::mutex m_lock;                      // guards all but the thread
	std::condition_variable m_wake;
	std::string m_name;
	std::shared_ptr<std::string const> m_data;
	view m_view;
	bool m_stop = false;
	std::thread m_thread;
};

#endif // PROSPEROFRONT_VIDEO_H
