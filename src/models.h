// license:BSD-3-Clause
//============================================================
//
//  models.h - what stands on the 3D theme's floor: consoles,
//  arcade cabinets, boxes, and the pictures they are made of
//
//============================================================
#ifndef PROSPEROFRONT_MODELS_H
#define PROSPEROFRONT_MODELS_H

#pragma once

#include "solid.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>


struct model
{
	enum class kind { PHOTO, BOX, CABINET };

	kind what = kind::PHOTO;
	std::shared_ptr<texture const> front;   // the photograph, the cover, or the cabinet's marquee
	std::shared_ptr<texture const> spine;   // the box's
	std::shared_ptr<texture const> back;    // the box's, or the cabinet's screen
	std::shared_ptr<texture const> side, side_back; // the cabinet's, when it has pictures of its own there
	std::uint32_t color = 0xffa0a0a0U;
};

// what is written on a box
struct box_words
{
	std::string title;
	std::string system;
	std::vector<std::string> lines;     // on its back
	std::uint32_t color = 0;            // when there is no cover to take it from
};

// a photograph of a cabinet without what is around it; nothing when it cannot
// be told apart, or is not that of a cabinet
std::shared_ptr<front_image const> cut_cabinet(front_image const &photo);

std::shared_ptr<model const> make_photo(front_image const &picture);
std::shared_ptr<model const> make_box(front_image const *cover, front_image const *screen, box_words const &words);

// what is known of a game whose cabinet nobody photographed
struct cabinet_parts
{
	std::shared_ptr<front_image const> marquee, screen, logo, flyer;    // [logo] is its title screen
	std::shared_ptr<texture const> side, side_back;     // the shape of the cabinet's sides
	bool vertical = false;
};

std::shared_ptr<model const> make_cabinet(cabinet_parts const &parts, std::string const &title);


// makes models on a thread of its own
class workshop
{
public:
	using job = std::function<std::shared_ptr<model const> ()>;

	workshop();
	~workshop();

	// what was last made as [name]; [stage] counts how much was known about it,
	// and a job is only taken on when it is more than the last time
	std::shared_ptr<model const> get(std::string const &name, int stage, job const &how);
	int stage_of(std::string const &name);      // -1 when it was never asked for
	bool busy(std::string const &name);         // more of it is being made
	void forget(std::size_t keep);              // all but those asked for last

private:
	struct entry
	{
		std::shared_ptr<model const> made;
		int stage = -1;
		std::uint64_t used = 0;
	};

	void run();

	std::mutex m_lock;
	std::condition_variable m_wake;
	std::map<std::string, entry> m_entries;
	std::deque<std::pair<std::string, job> > m_jobs;    // one for each name at most
	std::string m_making;
	std::uint64_t m_clock = 0;
	bool m_stop = false;
	std::thread m_thread;
};

#endif // PROSPEROFRONT_MODELS_H
