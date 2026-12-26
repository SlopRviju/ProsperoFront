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
std::shared_ptr<front_image const> make_scene(front_image const &picture, theme const &look)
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
		across[x] = 1.0f - look.dim * 0.66f * (1.0f - t * t * (3 - 2 * t));
	}
	for (int y = 0; y < scenes::HEIGHT; y++)
	{
		float const t = std::clamp((float(y) / scenes::HEIGHT - 0.66f) / 0.26f, 0.0f, 1.0f);
		float const down = 1.0f - look.dim * 0.72f * t * t * (3 - 2 * t);
		std::uint32_t *const pixels = &scene->pixels[std::size_t(y) * scenes::WIDTH];
		for (int x = 0; x < scenes::WIDTH; x++)
		{
			unsigned const level = unsigned(256 * across[x] * down);
			std::uint32_t pixel = pixels[x];
			if (look.tint)
			{
				unsigned const light = ((pixel & 0xff) * 77 + ((pixel >> 8) & 0xff) * 150 + ((pixel >> 16) & 0xff) * 29) >> 8;
				pixel = front_draw::mix(0xff000000U, look.tint, light + (light >> 7));
			}
			pixels[x] = front_draw::mix(look.skin.shade, pixel, level);
		}
	}
	return scene;
}

// one colour at the top and one at the bottom
std::shared_ptr<front_image const> make_gradient(std::uint32_t top, std::uint32_t bottom)
{
	auto picture = std::make_shared<front_image>();
	picture->width = scenes::WIDTH;
	picture->height = scenes::HEIGHT;
	picture->pixels.reserve(std::size_t(scenes::WIDTH) * scenes::HEIGHT);
	for (int y = 0; y < scenes::HEIGHT; y++)
		picture->pixels.insert(picture->pixels.end(), scenes::WIDTH, front_draw::mix(top, bottom, unsigned(y * 256 / scenes::HEIGHT)));
	return picture;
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


void scenes::set_theme(std::shared_ptr<theme const> look)
{
	std::lock_guard<std::mutex> guard(m_lock);
	m_theme = std::move(look);
	m_entries.clear();
	m_wanted.clear();
}


std::shared_ptr<front_image const> scenes::load(std::string const &name, theme const &look) const
{
	std::shared_ptr<front_image const> picture;
	std::string data;
	for (char const *extension : { ".png", ".jpg" })
		if (!picture && read_file(m_home + "/backgrounds/" + name + extension, data, 32U << 20))
			picture = decode_image(data);
	for (std::string const &which : { name, std::string("default") })
		for (char const *extension : { ".png", ".jpg" })
			if (!picture && look.read("backgrounds/" + which + extension, data, 32U << 20))
				picture = decode_image(data);
	if (!picture && !look.gradient.empty())
		return make_gradient(look.gradient.front(), look.gradient.back());
	auto const own = m_files.find(name);
	if (!picture && (own != m_files.end()))
		picture = decode_image(own->second);
	if (picture)
		return make_scene(*picture, look);
	// on a dark screen there is one more way to fill it, which a light one has not
	return (look.skin.shade == front_draw::rgb(0)) ? nullptr : make_gradient(look.skin.panel, look.skin.shade);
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
		std::shared_ptr<theme const> const look = m_theme;
		guard.unlock();
		std::shared_ptr<front_image const> image = load(name, *look);
		guard.lock();
		if (look == m_theme)            // or nobody wants it any more
			m_entries[name] = entry{ true, std::move(image) };
	}
}
