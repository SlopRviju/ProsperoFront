// license:BSD-3-Clause
//============================================================
//
//  systems.cpp - the first screen
//
//============================================================

#include "systems.h"

#include "ps5draw.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <tuple>
#include <utility>

using namespace front_draw;


namespace {

constexpr int TILE_W = 300, TILE_H = 124, TILE_GAP = 26, TILES_Y = 806;
constexpr int FOOTER_Y = 1012;
constexpr std::uint64_t FADE_TIME = 380;
constexpr std::uint64_t REPEAT_DELAY = 350, REPEAT_RATE = 130;
constexpr unsigned REPEAT_KEYS = front_ui::UP | front_ui::DOWN | front_ui::LEFT | front_ui::RIGHT | front_ui::L1 | front_ui::R1;

} // anonymous namespace


systems_ui::systems_ui(bool italian, scene_source scene)
	: m_italian(italian)
	, m_scene(std::move(scene))
{
}


void systems_ui::set_tiles(std::vector<system_tile> tiles)
{
	std::string const keep = selected() ? selected()->id : std::string();
	m_tiles = std::move(tiles);
	m_selected = 0;
	select(keep);
	m_place = float(m_selected);
}


bool systems_ui::select(std::string const &id)
{
	for (unsigned i = 0; i < m_tiles.size(); i++)
	{
		if (m_tiles[i].id == id)
		{
			m_selected = i;
			m_place = float(i);
			return true;
		}
	}
	return false;
}


void systems_ui::show_message(std::string title, std::string text)
{
	m_message_title = std::move(title);
	m_message = std::move(text);
	m_pages.clear();
	m_mode = mode::MESSAGE;
}


void systems_ui::move(int by)
{
	int const count = int(m_tiles.size());
	if (!count)
		return;
	int const to = (std::abs(by) == 1) ? ((int(m_selected) + by + count) % count) : std::clamp(int(m_selected) + by, 0, count - 1);
	if (to != int(m_selected))
	{
		m_selected = unsigned(to);
		m_changed_at = m_now;
	}
}


systems_ui::action systems_ui::update(unsigned held, std::uint64_t now)
{
	m_now = now;
	float const glide = 1.0f - std::exp(-float(std::min<std::uint64_t>(now - m_moved_at, 100)) / 85.0f);
	m_moved_at = now;
	m_place += (float(m_selected) - m_place) * glide;

	unsigned pressed = held & ~m_held;
	if (pressed)
		m_repeat_at = now + REPEAT_DELAY;
	else if ((held & REPEAT_KEYS) && (held == m_held) && (now >= m_repeat_at))
	{
		pressed = held & REPEAT_KEYS;
		m_repeat_at = now + REPEAT_RATE;
	}
	m_held = held;

	action result = action::NONE;
	switch (m_mode)
	{
	case mode::SYSTEMS:
		if (pressed & (front_ui::LEFT | front_ui::UP))
			move(-1);
		if (pressed & (front_ui::RIGHT | front_ui::DOWN))
			move(1);
		if (pressed & (front_ui::L1 | front_ui::L2))
			move(-5);
		if (pressed & (front_ui::R1 | front_ui::R2))
			move(5);
		if ((pressed & front_ui::CROSS) && selected())
			result = action::OPEN;
		else if ((pressed & front_ui::TRIANGLE) && selected())
			result = action::SEARCH;
		else if (pressed & front_ui::OPTIONS)
		{
			m_mode = mode::OPTIONS;
			m_option = 0;
		}
		else if (pressed & front_ui::CIRCLE)
			m_mode = mode::CONFIRM_EXIT;
		break;

	case mode::OPTIONS:
		if ((pressed & front_ui::UP) && !m_options.empty())
			m_option = (m_option + unsigned(m_options.size()) - 1) % unsigned(m_options.size());
		if ((pressed & front_ui::DOWN) && !m_options.empty())
			m_option = (m_option + 1) % unsigned(m_options.size());
		if (pressed & (front_ui::CIRCLE | front_ui::OPTIONS))
			m_mode = mode::SYSTEMS;
		else if (m_option < m_options.size())
		{
			bool const setting = !m_options[m_option].value.empty();
			if (pressed & (setting ? (front_ui::CROSS | front_ui::LEFT | front_ui::RIGHT) : front_ui::CROSS))
			{
				if (!setting)
					m_mode = mode::SYSTEMS;
				m_direction = (pressed & front_ui::LEFT) ? -1 : 1;
				result = action::OPTION;
			}
		}
		break;

	case mode::CONFIRM_EXIT:
		if (pressed & front_ui::CROSS)
			result = action::EXIT;
		if (pressed & (front_ui::CROSS | front_ui::CIRCLE))
			m_mode = mode::SYSTEMS;
		break;

	case mode::MESSAGE:
		if (!(pressed & (front_ui::CROSS | front_ui::CIRCLE | front_ui::SQUARE | front_ui::TRIANGLE)))
			break;
		if (m_pages.empty() || (pressed & front_ui::CIRCLE))
			m_mode = mode::SYSTEMS;
		else
		{
			std::tie(m_message_title, m_message) = std::move(m_pages.front());
			m_pages.erase(m_pages.begin());
		}
		break;
	}
	return result;
}


//============================================================
//  what is behind
//============================================================

std::uint32_t systems_ui::accent() const
{
	if (m_stage)
		return skin.accent ? skin.accent : (selected() && selected()->color) ? selected()->color : rgb(0x8fb6ff);
	std::uint64_t const age = m_now - m_faded_at;
	return (age >= FADE_TIME) ? m_color : mix(m_color_from, m_color, unsigned(age * 256 / FADE_TIME));
}


// everything again: the skin has changed
void systems_ui::repaint()
{
	m_shown.clear();
	m_current.reset();
}


void systems_ui::draw_scene(std::uint32_t *frame, int width, int height)
{
	std::size_t const size = std::size_t(width) * height;
	bool const fresh = m_shown.size() != size;
	system_tile const *const tile = selected();

	// until a scene is ready the one before stays
	std::shared_ptr<front_image const> const scene = tile ? m_scene(tile->background) : m_scene("all");
	std::string const name = tile ? tile->background : std::string("all");
	if (scene && ((scene != m_current) || (name != m_current_name) || fresh))
	{
		if (fresh)
			m_from.clear();
		else
			m_from = m_shown;
		m_current = scene;
		m_current_name = name;
		m_faded_at = m_now;
		m_painted = false;
	}
	std::uint32_t const color = skin.accent ? skin.accent : (tile && tile->color) ? tile->color : rgb(0x8fb6ff);
	if (color != m_color)
	{
		m_color_from = fresh ? color : accent();
		m_color = color;
		if (m_painted)
			m_faded_at = m_now;
	}

	if (fresh)
		m_shown.assign(size, mix(rgb(0x0a0a12), skin.shade, (skin.shade == rgb(0)) ? 0 : 256));
	if (m_current && !m_painted)
	{
		std::uint64_t const age = m_now - m_faded_at;
		bool const fading = (age < FADE_TIME) && (m_from.size() == size);
		unsigned const alpha = unsigned(std::min<std::uint64_t>(age * 256 / FADE_TIME, 256));
		bool const same = (m_current->width == width) && (m_current->height == height);
		for (int y = 0; y < height; y++)
		{
			std::uint32_t const *const from = &m_current->pixels[std::size_t(y * m_current->height / height) * m_current->width];
			std::uint32_t *const to = &m_shown[std::size_t(y) * width];
			std::uint32_t const *const old = fading ? &m_from[std::size_t(y) * width] : nullptr;
			if (!fading && same)
				std::copy_n(from, width, to);
			else if (same)
				for (int x = 0; x < width; x++)
					to[x] = mix(old[x], from[x], alpha);
			else
				for (int x = 0; x < width; x++)
				{
					std::uint32_t const pixel = from[x * m_current->width / width];
					to[x] = fading ? mix(old[x], pixel, alpha) : pixel;
				}
		}
		m_painted = !fading;
	}
	std::copy(m_shown.begin(), m_shown.end(), frame);
}


//============================================================
//  drawing
//============================================================

// no system has games: say so, and where to put them
void systems_ui::draw_nothing(canvas &out) const
{
	float y = 318;
	out.text(face::BOLD, 84, 96, y, m_searching ? say("Looking for games...", "Cerco i giochi...") : say("No games found", "Nessun gioco trovato"), skin.text);
	if (m_searching)
		return;
	y += 92;
	out.text(face::REGULAR, 34, 98, y, say("Copy them here, then OPTIONS, Look for games again:", "Copiali qui, poi OPTIONS, Cerca di nuovo i giochi:"), skin.soft);
	y += 14;
	for (std::size_t i = 0; (i < m_folders.size()) && (i < 9); i++)
	{
		y += 46;
		out.text(face::REGULAR, 30, 98, y, out.fit(face::REGULAR, 30, m_folders[i], 1500), skin.text, 225);
	}
}


void systems_ui::draw_name(canvas &out) const
{
	system_tile const *const tile = selected();
	if (!tile)
	{
		draw_nothing(out);
		return;
	}
	std::uint32_t const color = accent();
	// slides in when the system changes
	float const age = std::min(float(m_now - m_changed_at) / 260.0f, 1.0f);
	float const away = (1 - age) * (1 - age);
	float const x = 96 + 50 * away;
	unsigned const alpha = unsigned(256 * (1 - away));

	std::vector<std::string> const lines = out.wrap(face::BOLD, 104, tile->name, 940, 2);
	float y = 318 - (lines.size() - 1) * 52.0f;
	out.dots(x + 4, y - 86, 4, upper(tile->details), color, alpha);
	for (std::string const &line : lines)
	{
		out.text(face::BOLD, 104, x + 3, y + 4, line, skin.shade, alpha / 2);
		out.text(face::BOLD, 104, x, y, line, skin.text, alpha);
		y += 106;
	}
	y += 2;
	if (m_searching)
	{
		out.text(face::REGULAR, 40, x + 2, y, say("Looking for games...", "Cerco i giochi..."), skin.soft, alpha);
		return;
	}
	if (tile->games)
	{
		std::string const count = with_dots(tile->games, say(",", "."));
		float const end = out.text(face::BOLD, 46, x + 2, y, count, color, alpha);
		out.text(face::REGULAR, 40, end + 14, y, (tile->games == 1) ? say("game", "gioco") : say("games", "giochi"), skin.soft, alpha);
	}
	else
		out.text(face::REGULAR, 40, x + 2, y, say("No games yet", "Nessun gioco"), skin.soft, alpha);

	y += 74;
	float chip_x = x;
	auto const chip =
			[&out, &chip_x, y, alpha] (std::string const &text, std::uint32_t fill, unsigned strength, std::uint32_t ink)
			{
				float const w = out.text_width(face::REGULAR, 28, text) + 40;
				out.panel(chip_x, y - 25, w, 50, 25, fill, strength * alpha / 256);
				out.text(face::REGULAR, 28, chip_x + 20, y, text, ink, alpha);
				chip_x += w + 12;
			};
	if (!tile->emulator.empty())
		chip(tile->emulator, skin.text, 40, skin.text);
	if (!tile->installed)
		chip(say("Emulator not found on the console", "Emulatore non trovato sulla console"), skin.star, 256, skin.ink);
}


void systems_ui::draw_tiles(canvas &out) const
{
	float const middle = out.width() * 540.0f / out.height();
	std::uint32_t const color = accent();
	for (int pass = 0; pass < 2; pass++)
	{
		for (unsigned i = 0; i < m_tiles.size(); i++)
		{
			system_tile const &tile = m_tiles[i];
			// the selected one last, over its neighbours
			if ((i == m_selected) != (pass == 1))
				continue;
			float const away = float(i) - m_place;
			float const near = std::max(1.0f - std::abs(away), 0.0f);
			float const grow = 1.0f + 0.14f * near;
			float const w = TILE_W * grow, h = TILE_H * grow;
			float const x = middle + away * (TILE_W + TILE_GAP) + ((away > 0) ? 1 : -1) * std::min(std::abs(away), 1.0f) * TILE_W * 0.07f - w / 2;
			float const y = TILES_Y + (TILE_H - h) / 2;
			if ((x + w < 0) || (x > 2 * middle))
				continue;
			bool const lit = i == m_selected;
			std::uint32_t const line = skin.accent ? skin.accent : tile.color ? tile.color : skin.text;
			if (lit)
			{
				out.glow(x, y, w, h, 24, 40, color, 110);
				out.panel(x, y, w, h, 24, color, 256);
			}
			else
			{
				out.panel(x, y, w, h, 24, skin.panel, 215);
				out.outline(x, y, w, h, 24, 2, line, 100);
				out.panel(x + 24, y + h - 12, w - 48, 4, 2, line, 150);
			}
			if (tile.icon)
				out.picture(*tile.icon, out.px(x + w / 2) - tile.icon->width / 2, out.px(y + h / 2 - 16) - tile.icon->height / 2);
			else
			{
				std::string const label = upper(tile.label);
				int cell = 5;
				while ((cell > 2) && (out.dots_width(cell, label) > w - 40))
					cell--;
				std::string const words = out.fit_dots(cell, label, int(w - 24));
				out.dots(x + (w - out.dots_width(cell, words)) / 2, y + h / 2 - 14, cell, words, lit ? skin.ink : skin.text, (lit || tile.games) ? 256 : 120);
			}
			std::string const count = tile.games ? with_dots(tile.games, say(",", ".")) : std::string("-");
			out.centered(face::BOLD, 26, x + w / 2, y + h / 2 + 28, count, lit ? skin.ink : skin.soft, lit ? 200 : 170);
		}
	}
}


void systems_ui::draw_footer(canvas &out) const
{
	float x = 96;
	auto const hint =
			[&out, &x] (front_ui::key which, char const *text)
			{
				x = draw_button(out, x, FOOTER_Y, which);
				x = out.text(face::REGULAR, 27, x, FOOTER_Y, text, skin.text, 225) + 34;
			};
	auto const key =
			[&out, &x] (char const *name, char const *text)
			{
				x = draw_key_name(out, x, FOOTER_Y, name);
				x = out.text(face::REGULAR, 27, x, FOOTER_Y, text, skin.text, 225) + 34;
			};
	if (m_mode == mode::OPTIONS)
	{
		hint(front_ui::CROSS, say("Change", "Cambia"));
		hint(front_ui::CIRCLE, say("Close", "Chiudi"));
		return;
	}
	if (selected())
	{
		hint(front_ui::CROSS, say("Open", "Apri"));
		hint(front_ui::TRIANGLE, say("Search every game", "Cerca fra tutti i giochi"));
	}
	hint(front_ui::CIRCLE, say("Quit", "Esci"));
	key("OPTIONS", say("Options", "Opzioni"));
}


void systems_ui::draw_options(canvas &out) const
{
	int const w = 1080, row_h = 70, h = 150 + int(m_options.size()) * row_h;
	float const x = (out.width() * 1080.0f / out.height() - w) / 2, y = (1080 - h) / 2.0f - 20;
	std::uint32_t const color = accent();
	out.panel(0, 0, out.width() * 1080.0f / out.height() + 1, FOOTER_Y - 40, 0, skin.shade, 120);
	out.glow(x, y, w, h, 34, 60, 0xff000000U, 200);
	out.panel(x, y, w, h, 34, skin.panel, 256);
	out.outline(x, y, w, h, 34, 2, skin.text, 40);
	out.dots(x + 44, y + 58, 4, upper(say("Options", "Opzioni")), color);
	for (unsigned i = 0; i < m_options.size(); i++)
	{
		bool const lit = i == m_option;
		float const top = y + 112 + i * row_h, middle = top + row_h / 2.0f;
		if (lit)
			out.panel(x + 24, top + 3, w - 48, row_h - 6, 18, color, 256);
		std::string const value = out.fit(face::BOLD, 32, m_options[i].value, 420);
		int const right = out.text_width(face::BOLD, 32, value);
		out.text(face::BOLD, 32, x + w - 52 - right, middle, value, lit ? skin.ink : color);
		out.text(lit ? face::BOLD : face::REGULAR, 32, x + 48, middle, out.fit(lit ? face::BOLD : face::REGULAR, 32, m_options[i].label, w - 130 - right), lit ? skin.ink : skin.text);
	}
}


// the words over the stage: whose turn it is, in the middle
void systems_ui::draw_staged(canvas &out) const
{
	float const wide = out.width() * 1080.0f / out.height(), middle = wide / 2;
	if (skin.logo_picture)
		out.picture(*skin.logo_picture, out.px(96), out.px(74) - skin.logo_picture->height / 2);
	else
		out.text(face::BOLD, 36, 96, 74, out.fit(face::BOLD, 36, m_logo, 700), skin.text);

	system_tile const *const tile = selected();
	if (!tile)
		draw_nothing(out);
	else
	{
		std::string const place = std::to_string(m_selected + 1) + say(" of ", " di ") + std::to_string(m_tiles.size());
		out.text(face::REGULAR, 28, wide - 96 - out.text_width(face::REGULAR, 28, place), 74, place, skin.text, 200);

		float const age = std::min(float(m_now - m_changed_at) / 260.0f, 1.0f), away = (1 - age) * (1 - age);
		unsigned const alpha = unsigned(256 * (1 - away));
		int size = 86;
		while ((size > 54) && (out.text_width(face::BOLD, size, tile->name) > 1500))
			size -= 8;
		std::string const name = out.fit(face::BOLD, size, tile->name, 1700);
		out.centered(face::BOLD, size, middle + 2, 885, name, skin.shade, alpha / 2);
		out.centered(face::BOLD, size, middle, 881, name, skin.text, alpha);
		std::string line;
		for (std::size_t at = 0; at < tile->details.size(); )
		{
			// "Sega  1988"
			std::size_t const end = std::min(tile->details.find("  ", at), tile->details.size());
			if (end > at)
				line.append(tile->details, at, end - at).append(", ");
			at = end + 2;
		}
		line += m_searching ? std::string(say("looking for games...", "cerco i giochi...")) : (with_dots(tile->games, say(",", ".")) + ((tile->games == 1) ? say(" game", " gioco") : say(" games", " giochi")));
		out.centered(face::REGULAR, 30, middle, 948, line, skin.text, 210 * alpha / 256);
		if (!tile->installed)
		{
			std::string const words = tile->emulator + say(": not found on the console", ": non trovato sulla console");
			float const w = out.text_width(face::BOLD, 26, words) + 40;
			out.panel(middle - w / 2, 792, w, 46, 23, skin.star, alpha);
			out.centered(face::BOLD, 26, middle, 815, words, skin.ink, alpha);
		}
	}

	// the keys, in the middle too
	struct entry { front_ui::key which; char const *name, *words; };
	std::vector<entry> keys;
	if (m_mode == mode::OPTIONS)
		keys = { { front_ui::CROSS, nullptr, say("Change", "Cambia") }, { front_ui::CIRCLE, nullptr, say("Close", "Chiudi") } };
	else
	{
		if (tile)
			keys = { { front_ui::LEFT, nullptr, say("System", "Sistema") }, { front_ui::CROSS, nullptr, say("Open", "Apri") }, { front_ui::TRIANGLE, nullptr, say("Search every game", "Cerca fra tutti i giochi") } };
		keys.push_back({ front_ui::CIRCLE, nullptr, say("Quit", "Esci") });
		keys.push_back({ front_ui::OPTIONS, "OPTIONS", say("Options", "Opzioni") });
	}
	auto const go =
			[&keys] (canvas &on, float x)
			{
				for (entry const &key : keys)
				{
					x = key.name ? draw_key_name(on, x, 1030, key.name) : (key.which == front_ui::LEFT) ? draw_arrows(on, x, 1030, true, true) : draw_button(on, x, 1030, key.which);
					x = on.text(face::REGULAR, 27, x, 1030, key.words, skin.text, 225) + 34;
				}
				return x - 34;
			};
	canvas nowhere = out;
	nowhere.band(0, 0);
	go(out, middle - go(nowhere, 0) / 2);
}


void systems_ui::draw(std::uint32_t *frame, int width, int height)
{
	bool const staged = bool(m_stage);
	if (staged)
		m_stage(frame, width, height);
	else
		draw_scene(frame, width, height);
	canvas out(frame, width, height);
	if (staged)
		draw_staged(out);
	else if (skin.logo_picture)
		out.picture(*skin.logo_picture, out.px(96), out.px(74) - skin.logo_picture->height / 2);
	else
		draw_logo(out, 96, 74, m_logo, 700);
	if (!staged)
	{
		draw_name(out);
		draw_tiles(out);
		draw_footer(out);
	}

	// the neighbours, so that they are there when wanted
	if (!staged && !m_tiles.empty())
		for (unsigned const step : { 1U, unsigned(m_tiles.size()) - 1 })
			m_scene(m_tiles[(m_selected + step) % m_tiles.size()].background);

	if (m_mode == mode::OPTIONS)
		draw_options(out);
	else if (m_mode == mode::CONFIRM_EXIT)
		draw_box(out, say("Quit?", "Uscire?"), say("Close ProsperoFront and go back to the console?", "Chiudere ProsperoFront e tornare alla console?"),
				say("Cross: quit     Circle: stay", "Croce: esci     Cerchio: resta"), false, accent());
	else if (m_mode == mode::MESSAGE)
		draw_box(out, m_message_title, m_message, say("Press a button to go on", "Premi un tasto per continuare"), false, accent());
}
