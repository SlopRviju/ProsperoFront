// license:BSD-3-Clause
//============================================================
//
//  places.cpp - the four places shown on the 3D theme's wall
//
//============================================================

#include "places.h"

#include "ps5draw.h"

#include <algorithm>
#include <cmath>
#include <utility>

using front_draw::rgb;


namespace {

struct palette
{
	char const *name;
	unsigned sky[5];                    // from the top down
	unsigned sun, distant, middle, near;
	unsigned lights[3];
};

constexpr palette PALETTES[] = {
		{ "city", { 0x0b0b2b, 0x2a1458, 0x7a1f73, 0xe0436f, 0xff9a5a }, 0xffe08a, 0x4a1a62, 0x241046, 0x0c0722, { 0xffd66b, 0xff6fae, 0x6fe8ff } },
		{ "hills", { 0x0a1f4d, 0x14509a, 0x2f94d6, 0x8fdcf0, 0xfff0b8 }, 0xfff7d6, 0x3b6fb0, 0x1f7a5c, 0x0d3f3a, { 0xffffff, 0xffffff, 0xffffff } },
		{ "sea", { 0x10123f, 0x3a2175, 0xa8387f, 0xff7a5c, 0xffd37a }, 0xfff0b0, 0x6b2c78, 0x1d5f8f, 0x0f3866, { 0xffe9b0, 0xff9a6a, 0xffe9b0 } },
		{ "space", { 0x03040f, 0x070a26, 0x101a4c, 0x2a2f86, 0x6a4fc0 }, 0xffb277, 0x2b2a6e, 0x161a4a, 0x080a22, { 0xffffff, 0x9fd0ff, 0xffc7ee } } };

constexpr std::pair<char const *, char const *> AT_HOME[] = {
		{ "arcade", "city" }, { "cps", "city" }, { "naomi", "city" }, { "neogeo", "city" }, { "ps3", "city" }, { "recent", "city" },
		{ "megadrive", "hills" }, { "segacd", "hills" }, { "snes", "hills" }, { "lynx", "hills" }, { "home", "hills" }, { "favourites", "hills" },
		{ "mastersystem", "sea" }, { "gamegear", "sea" }, { "sg1000", "sea" }, { "pcengine", "sea" }, { "pcecd", "sea" }, { "supergrafx", "sea" },
		{ "nes", "space" }, { "fds", "space" }, { "atari2600", "space" }, { "atari5200", "space" }, { "atari7800", "space" }, { "lcd", "space" }, { "ps2", "space" }, { "all", "space" } };

// thresholds between one colour and the next, as 16-colour machines did it
constexpr float dither(int x, int y)
{
	constexpr int ORDER[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
	return (float(ORDER[(y & 3) * 4 + (x & 3)]) + 0.5f) / 16.0f;
}

// always the same for the same numbers, from 0 to 1
float chance(double index, double seed)
{
	double const value = std::sin(index * 127.1 + seed * 311.7) * 43758.5453;
	return float(value - std::floor(value));
}

float smooth(double x, double seed)
{
	double const whole = std::floor(x);
	float const part = float(x - whole);
	return std::lerp(chance(whole, seed), chance(whole + 1, seed), part * part * (3 - 2 * part));
}


class drawing
{
public:
	drawing(std::vector<std::uint32_t> &pixels, palette const &colors, double time) : m_pixels(pixels), p(colors), t(time) { }

	void city();
	void hills();
	void sea();
	void space();

private:
	void rect(double x, double y, int w, int h, unsigned color)
	{
		int const x0 = int(std::floor(x + 0.5)), y0 = int(std::floor(y + 0.5));
		for (int row = std::max(y0, 0); row < std::min(y0 + h, PLACE_H); row++)
			for (int column = std::max(x0, 0); column < std::min(x0 + w, PLACE_W); column++)
				m_pixels[std::size_t(row) * PLACE_W + column] = rgb(color);
	}

	void sky(int horizon)
	{
		float const top = float(PLACE_H - horizon);
		for (int y = 0; y < PLACE_H; y++)
			for (int x = 0; x < PLACE_W; x++)
				m_pixels[std::size_t(y) * PLACE_W + x] = rgb(p.sky[std::min(4, int(std::min(y / top, 1.0f) * 4 + dither(x, y) * 0.999f))]);
	}

	void stars(int count, int height)
	{
		for (int i = 0; i < count; i++)
			if (chance(i, 3) + std::sin(t * 1.3 + i) * 0.2 > 0.25)
				rect(chance(i, 1) * PLACE_W, chance(i, 2) * height, 1, 1, p.lights[i % 3]);
	}

	// low on the horizon, cut in bands that sink
	void setting_sun(int cx, int cy, int radius)
	{
		for (int y = -radius; y <= radius; y++)
		{
			if ((y > 2) && ((y + int(t * 2)) % 6 < 1 + y / 9.0))
				continue;
			int const w = int(std::sqrt(double(radius * radius - y * y)));
			for (int x = -w; x <= w; x++)
				rect(cx + x, cy + y, 1, 1, (float(y) / radius + dither(x + 99, y + 99) * 0.6f > 0.45f) ? 0xff8f6b : p.sun);
		}
	}

	void clouds(unsigned light, unsigned shade)
	{
		static constexpr int SHAPE[4][3] = { { 5, 0, 9 }, { 2, 1, 16 }, { 0, 2, 23 }, { 1, 3, 20 } };
		for (int i = 0; i < 8; i++)
		{
			double const x = std::fmod(chance(i, 8) * 330 + t * (1.2 + i % 3 * 0.8), 330) - 35, y = 27 + chance(i, 9) * 20;
			for (auto const &[across, down, w] : SHAPE)
				rect(x + across, y + down, w, 1, (down == 3) ? shade : light);
		}
	}

	void land(double low, double high, double wide, double speed, int seed, unsigned color, unsigned edge)
	{
		for (int x = 0; x < PLACE_W; x++)
		{
			double const at = (x + t * speed) / wide;
			int const h = int(low + smooth(at, seed) * high + smooth(at * 3, seed + 1) * high * 0.35);
			rect(x, PLACE_H - h, 1, h, color);
			rect(x, PLACE_H - h, 1, 1, edge);
		}
	}

	std::vector<std::uint32_t> &m_pixels;
	palette const &p;
	double const t;
};


void drawing::city()
{
	sky(20);
	stars(46, 34);
	setting_sun(176, 62, 22);
	struct row { int wide; double low, high, speed; unsigned color; int seed; bool lit; };
	for (row const &r : { row{ 9, 20, 34, 0.8, p.distant, 21, false }, row{ 13, 14, 34, 1.8, p.middle, 31, true }, row{ 19, 7, 20, 3.4, p.near, 41, true } })
	{
		int const gone = int(t * r.speed);
		for (int k = gone / r.wide - 1; k <= (gone + PLACE_W) / r.wide + 1; k++)
		{
			int const x = k * r.wide - gone, h = int(r.low + chance(k, r.seed) * r.high), w = r.wide - 1 - int(chance(k, r.seed + 1) * 3);
			rect(x, PLACE_H - h, w, h, r.color);
			if (chance(k, r.seed + 2) > 0.7f)
				rect(x + w / 2, PLACE_H - h - 5, 1, 5, r.color);
			for (int down = 3; r.lit && (down < h - 2); down += 4)
				for (int across = 2; across < w - 2; across += 3)
					if (chance(k * 91 + down * 7 + across, r.seed + 3) > 0.62f)
						rect(x + across, PLACE_H - h + down, 1, 2, p.lights[std::min(int(chance(k + down, r.seed + 4) * 3), 2)]);
		}
	}
}


void drawing::hills()
{
	sky(20);
	for (int y = -9; y <= 9; y++)
	{
		int const w = int(std::sqrt(double(81 - y * y)));
		rect(62 - w, 42 + y, 2 * w + 1, 1, p.sun);
	}
	clouds(0xffffff, 0xb9e6f5);
	land(26, 26, 46, 1, 3, p.distant, 0x7fb4dd);
	land(17, 20, 30, 2.4, 7, p.middle, 0x58c48a);
	double const gone = t * 5;
	for (int k = int(gone / 22) - 1; k < (gone + PLACE_W) / 22 + 1; k++)
	{
		static constexpr int LEAVES[4][3] = { { 1, 0, 3 }, { 0, 1, 5 }, { -1, 2, 7 }, { 0, 3, 5 } };
		double const x = k * 22 + chance(k, 5) * 14 - gone, h = 8 + chance(k, 6) * 7;
		rect(x + 2, PLACE_H - 9 - h / 2, 1, int(h), 0x3a2a2a);
		for (auto const &[across, down, w] : LEAVES)
			rect(x + across, PLACE_H - 14 - h / 2 + down, w, 1, down ? 0x1fa06a : 0x7be08a);
	}
	land(8, 5, 17, 5, 11, p.near, 0x2f8f6a);
}


void drawing::sea()
{
	constexpr int SHORE = PLACE_H - 34;
	sky(34);
	stars(46, 34);
	setting_sun(176, 57, 22);
	clouds(0xff9d7d, 0xb8487c);
	rect(0, SHORE, PLACE_W, 34, p.near);
	for (int y = 0; y < 34; y++)
	{
		for (int i = 0; i < 13 - y * 0.12; i++)
			rect(std::fmod(chance(i, y + 50) * PLACE_W + std::sin(t * 0.9 + y) * 3 + t * (y * 0.12), PLACE_W), SHORE + y, int(3 + y * 0.8), 1, (chance(i, y + 90) > 0.5f) ? p.middle : 0x17497c);
		int const glitter = int(6 + y * 0.55 + std::sin(t * 3 + y * 1.7) * 3);
		if (!(y % 2))
			rect(176 - glitter, SHORE + y, glitter * 2, 1, (y < 14) ? 0xffd37a : 0xff8f6b);
	}
	for (int x = 0; x < PLACE_W; x++)
	{
		int const h = std::max(0, int(smooth(x / 24.0, 13) * 15 - 6));
		rect(x, SHORE - h, 1, h, p.distant);
	}
	double const boat = 70 + std::sin(t * 0.12) * 20, water = PLACE_H - 26 + std::round(std::sin(t * 1.4));
	rect(boat, water, 18, 2, 0xffffff);
	rect(boat + 2, water + 2, 14, 1, 0xc8433f);
	rect(boat + 8, water - 13, 1, 13, 0xffffff);
	for (int k = 0; k < 11; k++)
		rect(boat + 10, water - 12 + k, int(k * 0.8) + 1, 1, 0xfff3d0);
}


void drawing::space()
{
	constexpr int CX = 186, CY = 44, RADIUS = 15;
	sky(20);
	stars(120, 70);
	for (int y = -RADIUS; y <= RADIUS; y++)
	{
		int const w = int(std::sqrt(double(RADIUS * RADIUS - y * y)));
		for (int x = -w; x <= w; x++)
		{
			double const shade = (x + y * 0.6) / RADIUS + dither(x + 99, y + 99) * 0.5;
			rect(CX + x, CY + y, 1, 1, (shade > 0.55) ? 0x6b2f86 : (shade > 0.05) ? 0xd3617f : p.sun);
		}
	}
	for (double a = 0; a < 6.28; a += 0.02)
	{
		double const x = std::cos(a) * 25, y = std::sin(a) * 5 - x * 0.22;
		if ((std::sin(a) > 0) || (std::abs(x) > RADIUS))
			rect(CX + x, CY + y, 1, 1, (std::fmod(a, 0.2) < 0.1) ? 0xffe0b0 : 0xc98fd0);
	}
	land(14, 20, 34, 0.6, 3, p.middle, 0x3b46a0);
	land(6, 10, 15, 1.6, 9, p.near, 0x262c74);
	double const ship = std::fmod(t * 9, 340) - 40;
	rect(ship, 20, 9, 2, 0xe8ecff);
	rect(ship + 2, 18, 4, 2, 0x9fb6ff);
	rect(ship - 5, 20, 5, 1, 0xff9a5a);
}

} // anonymous namespace


bool is_place(std::string const &name)
{
	return std::any_of(std::begin(PALETTES), std::end(PALETTES), [&name] (palette const &p) { return name == p.name; });
}


char const *place_of(std::string const &background)
{
	for (auto const &[name, place] : AT_HOME)
		if (background == name)
			return place;
	return "space";
}


void draw_place(std::vector<std::uint32_t> &pixels, std::string const &name, double time)
{
	pixels.assign(std::size_t(PLACE_W) * PLACE_H, 0xff000000U);
	int which = 0;
	for (int i = 0; i < int(std::size(PALETTES)); i++)
		if (name == PALETTES[i].name)
			which = i;
	drawing art(pixels, PALETTES[which], time);
	switch (which)
	{
	case 0: art.city(); break;
	case 1: art.hills(); break;
	case 2: art.sea(); break;
	default: art.space(); break;
	}
}
