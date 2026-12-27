// license:BSD-3-Clause
//============================================================
//
//  systems.h - the first screen: one system at a time, with
//  its console behind it
//
//============================================================
#ifndef PROSPEROFRONT_SYSTEMS_H
#define PROSPEROFRONT_SYSTEMS_H

#pragma once

#include "ps5ui.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>


struct system_tile
{
	std::string id;
	std::string name;
	std::string label;
	std::string details;                // "Sega  1988"
	std::string emulator;
	std::string background;
	std::uint32_t color = 0;
	unsigned games = 0;                 // that can be played
	bool installed = true;
	std::shared_ptr<front_image const> icon{};  // in place of the label
};

struct system_option
{
	std::string label;
	std::string value;                  // empty for something to do rather than set
};


class systems_ui
{
public:
	enum class action { NONE, OPEN, SEARCH, OPTION, EXIT };
	using scene_source = std::function<std::shared_ptr<front_image const> (std::string const &name)>;

	systems_ui(bool italian, scene_source scene);

	void set_tiles(std::vector<system_tile> tiles);
	void set_options(std::vector<system_option> options) { m_options = std::move(options); }
	void set_folders(std::vector<std::string> folders) { m_folders = std::move(folders); }
	void set_searching(bool searching) { m_searching = searching; }
	void set_italian(bool italian) { m_italian = italian; }
	void set_logo(std::string logo) { m_logo = std::move(logo); }
	void repaint();
	// draws all that is behind the words, every frame: the photographs and
	// the row of tiles give way to it
	void set_stage(std::function<void (std::uint32_t *frame, int width, int height)> stage) { m_stage = std::move(stage); }
	bool select(std::string const &id);
	void show_message(std::string title, std::string text);
	void add_page(std::string title, std::string text) { m_pages.emplace_back(std::move(title), std::move(text)); }   // after the message

	action update(unsigned held, std::uint64_t now);
	void draw(std::uint32_t *frame, int width, int height);
	void resume() { m_held = ~0U; }

	unsigned place() const { return m_selected; }
	system_tile const *selected() const { return m_tiles.empty() ? nullptr : &m_tiles[m_selected]; }
	unsigned option() const { return m_option; }
	int direction() const { return m_direction; }    // -1 for the value before
	bool browsing() const { return m_mode == mode::SYSTEMS; }

private:
	enum class mode { SYSTEMS, OPTIONS, CONFIRM_EXIT, MESSAGE };

	void move(int by);
	std::uint32_t accent() const;
	void draw_scene(std::uint32_t *frame, int width, int height);
	void draw_nothing(front_draw::canvas &out) const;
	void draw_name(front_draw::canvas &out) const;
	void draw_tiles(front_draw::canvas &out) const;
	void draw_footer(front_draw::canvas &out) const;
	void draw_options(front_draw::canvas &out) const;
	void draw_staged(front_draw::canvas &out) const;
	char const *say(char const *english, char const *italian) const { return m_italian ? italian : english; }

	bool m_italian;
	scene_source const m_scene;
	std::function<void (std::uint32_t *frame, int width, int height)> m_stage;
	std::vector<system_tile> m_tiles;
	std::vector<system_option> m_options;
	std::vector<std::string> m_folders;         // where games go, told when there are none
	unsigned m_selected = 0;
	unsigned m_option = 0;
	int m_direction = 1;
	std::string m_logo = "PROSPEROFRONT";
	bool m_searching = false;
	mode m_mode = mode::SYSTEMS;
	std::string m_message_title;
	std::string m_message;
	std::vector<std::pair<std::string, std::string> > m_pages;

	std::uint64_t m_now = 0;
	std::uint64_t m_moved_at = 0;
	std::uint64_t m_changed_at = 0;
	std::uint64_t m_repeat_at = 0;
	unsigned m_held = ~0U;
	float m_place = 0;                  // m_selected, on its way there

	// what is behind, fading from one system's to the next
	std::vector<std::uint32_t> m_from;
	std::vector<std::uint32_t> m_shown;
	std::shared_ptr<front_image const> m_current;
	std::string m_current_name;
	std::uint32_t m_color = 0xffffffffU;
	std::uint32_t m_color_from = 0xffffffffU;
	std::uint64_t m_faded_at = 0;
	bool m_painted = false;             // m_shown is the current scene, whole
};

#endif // PROSPEROFRONT_SYSTEMS_H
