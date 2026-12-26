// license:BSD-3-Clause
//============================================================
//
//  scenes.cpp - the picture behind each system
//
//============================================================

#include "scenes.h"
#include "files.h"
#include "image.h"

#include <algorithm>
#include <cmath>


namespace {

// cut to the screen's shape around its middle, then made darker on the left and
// at the bottom, where there is something to read
std::shared_ptr<front_image const> make_scene(front_image const &picture)
{
	int const wide = std::min(picture.width, picture.height * scenes::WIDTH / scenes::HEIGHT);
	int const high = std::min(picture.height, picture.width * scenes::HEIGHT / scenes::WIDTH);
	std::shared_ptr<front_image const> source;
	if ((wide != picture.width) || (high != picture.height))
	{
		auto part = std::make_shared<front_image>();
		part->width = std::max(wide, 1);
		part->height = std::max(high, 1);
		part->pixels.resize(std::size_t(part->width) * part->height);
		int const left = (picture.width - part->width) / 2, top = (picture.height - part->height) / 2;
		for (int y = 0; y < part->height; y++)
			std::copy_n(&picture.pixels[std::size_t(top + y) * picture.width + left], part->width, &part->pixels[std::size_t(y) * part->width]);
		source = part;
	}
	front_image const &from = source ? *source : picture;

	auto scene = std::make_shared<front_image>();
	if ((from.width == scenes::WIDTH) && (from.height == scenes::HEIGHT))
		*scene = from;
	else
		*scene = *resize_image(from, scenes::WIDTH, scenes::HEIGHT);
	std::vector<float> across(scenes::WIDTH);
	for (int x = 0; x < scenes::WIDTH; x++)
	{
		float const t = std::clamp(float(x) / (scenes::WIDTH * 0.62f), 0.0f, 1.0f);
		across[x] = 0.34f + 0.66f * t * t * (3 - 2 * t);
	}
	for (int y = 0; y < scenes::HEIGHT; y++)
	{
		float const t = std::clamp((float(y) / scenes::HEIGHT - 0.66f) / 0.26f, 0.0f, 1.0f);
		float const down = 1.0f - 0.72f * t * t * (3 - 2 * t);
		std::uint32_t *const pixels = &scene->pixels[std::size_t(y) * scenes::WIDTH];
		for (int x = 0; x < scenes::WIDTH; x++)
		{
			unsigned const level = unsigned(256 * across[x] * down);
			std::uint32_t const pixel = pixels[x];
			pixels[x] = 0xff000000U | ((((pixel & 0xff00ff) * level) >> 8) & 0xff00ff) | ((((pixel & 0xff00) * level) >> 8) & 0xff00);
		}
	}
	return scene;
}

} // anonymous namespace


scenes::scenes(std::string home, std::map<std::string, std::string> files)
	: m_home(std::move(home))
	, m_files(std::move(files))
	, m_thread([this] () { run(); })
{
}


scenes::~scenes()
{
	{
		std::lock_guard<std::mutex> guard(m_lock);
		m_stop = true;
	}
	m_wake.notify_all();
	m_thread.join();
}


std::shared_ptr<front_image const> scenes::get(std::string const &name)
{
	std::lock_guard<std::mutex> guard(m_lock);
	auto const [found, added] = m_entries.try_emplace(name);
	if (added)
	{
		m_wanted.push_back(name);
		m_wake.notify_all();
	}
	return found->second.image;
}


bool scenes::ready(std::string const &name)
{
	std::lock_guard<std::mutex> guard(m_lock);
	auto const found = m_entries.find(name);
	return (found != m_entries.end()) && found->second.done;
}


std::shared_ptr<front_image const> scenes::load(std::string const &name) const
{
	std::shared_ptr<front_image const> picture;
	for (char const *extension : { ".png", ".jpg" })
	{
		std::string data;
		if (!picture && read_file(m_home + "/backgrounds/" + name + extension, data, 32U << 20))
			picture = decode_image(data);
	}
	auto const own = m_files.find(name);
	if (!picture && (own != m_files.end()))
		picture = decode_image(own->second);
	return picture ? make_scene(*picture) : nullptr;
}


void scenes::run()
{
	std::unique_lock<std::mutex> guard(m_lock);
	while (!m_stop)
	{
		if (m_wanted.empty())
		{
			m_wake.wait(guard);
			continue;
		}
		std::string const name = m_wanted.front();
		m_wanted.pop_front();
		guard.unlock();
		std::shared_ptr<front_image const> image = load(name);
		guard.lock();
		m_entries[name] = entry{ true, std::move(image) };
	}
}
