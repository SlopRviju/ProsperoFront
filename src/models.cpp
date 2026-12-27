// license:BSD-3-Clause
//============================================================
//
//  models.cpp - what stands on the 3D theme's floor
//
//============================================================

#include "models.h"
#include "image.h"

#include "ps5draw.h"

#include <algorithm>
#include <array>
#include <cmath>

using front_draw::face;
using front_draw::mix;
using front_draw::rgb;


namespace {

constexpr std::uint32_t PAPER = rgb(0x101119);

// a picture to draw on, in its own pixels
class sheet
{
public:
	sheet(int width, int height, std::uint32_t color)
		: m_image(std::make_shared<front_image>())
	{
		m_image->width = width;
		m_image->height = height;
		m_image->pixels.assign(std::size_t(width) * height, color);
		m_out = std::make_unique<front_draw::canvas>(m_image->pixels.data(), width, height);
		m_unit = 1080.0f / height;
	}

	void panel(float x, float y, float w, float h, float radius, std::uint32_t color, unsigned alpha = 256) { m_out->panel(x * m_unit, y * m_unit, w * m_unit, h * m_unit, radius * m_unit, color, alpha); }
	int width_of(face which, int size, std::string const &words) const { return int(m_out->text_width(which, int(size * m_unit), words) / m_unit); }
	void text(face which, int size, float x, float y, std::string const &words, std::uint32_t color, int most)
	{
		m_out->text(which, int(size * m_unit), x * m_unit, y * m_unit, m_out->fit(which, int(size * m_unit), words, int(most * m_unit)), color);
	}
	// smaller letters for what is too long
	void centered(face which, int size, float x, float y, std::string const &words, std::uint32_t color, int most)
	{
		while ((size > 14) && (width_of(which, size, words) > most))
			size -= 2;
		std::string const fits = m_out->fit(which, int(size * m_unit), words, int(most * m_unit));
		text(which, size, x - width_of(which, size, fits) / 2.0f, y, fits, color, most);
	}
	std::vector<std::string> wrap(face which, int size, std::string const &words, int width, unsigned lines) const { return m_out->wrap(which, int(size * m_unit), words, int(width * m_unit), lines); }
	void picture(front_image const &image, int x, int y, int w, int h)
	{
		std::shared_ptr<front_image const> const fits = resize_image(image, w, h);
		m_out->screen(*fits, x, y, 0);
	}
	front_image const &image() const { return *m_image; }
	front_image &image() { return *m_image; }

private:
	std::shared_ptr<front_image> m_image;
	std::unique_ptr<front_draw::canvas> m_out;
	float m_unit;
};


std::uint32_t color_of(std::string const &words)
{
	std::uint32_t hash = 2166136261U;
	for (char const ch : words)
		hash = (hash ^ static_cast<unsigned char>(ch)) * 16777619U;
	return front_draw::from_hue(float(hash % 360) / 360.0f, 0.62f, 0.95f);
}

bool is_light(std::uint32_t color)
{
	return (color & 255) * 3 + ((color >> 8) & 255) * 6 + ((color >> 16) & 255) > 1400;
}

// the usual colour of a cover's left edge, where the spine goes on
std::uint32_t edge_color(front_image const &image)
{
	unsigned sum[3] = { }, count = 0;
	int const across = std::max(image.width / 40, 1);
	for (int y = 0; y < image.height; y++)
		for (int x = 0; x < across; x++, count++)
			for (int c = 0; c < 3; c++)
				sum[c] += (image.pixels[std::size_t(y) * image.width + x] >> (8 * c)) & 255;
	return 0xff000000U | (sum[2] / count) << 16 | (sum[1] / count) << 8 | (sum[0] / count);
}


//============================================================
//  masks: one byte a pixel, 0 or 1
//============================================================

struct mask
{
	int width, height;
	std::vector<std::uint8_t> bits;

	mask(int w, int h) : width(w), height(h), bits(std::size_t(w) * h) { }
	std::uint8_t &at(int x, int y) { return bits[std::size_t(y) * width + x]; }
	std::uint8_t at(int x, int y) const { return bits[std::size_t(y) * width + x]; }
};

// 1 where at least [least] of the square around are
mask count_around(mask const &from, int reach, int least)
{
	mask result(from.width, from.height);
	std::vector<int> column(from.width);
	for (int y = -reach; y < from.height; y++)
	{
		for (int x = 0; x < from.width; x++)
			column[x] += ((y + reach < from.height) ? from.at(x, y + reach) : 0) - ((y - reach - 1 >= 0) ? from.at(x, y - reach - 1) : 0);
		if (y < 0)
			continue;
		int sum = 0;
		for (int x = -reach; x < from.width; x++)
		{
			sum += ((x + reach < from.width) ? column[x + reach] : 0) - ((x - reach - 1 >= 0) ? column[x - reach - 1] : 0);
			if (x >= 0)
				result.at(x, y) = sum >= least;
		}
	}
	return result;
}

// what cannot be reached from outside
mask fill_holes(mask const &from)
{
	mask outside(from.width, from.height);
	std::vector<std::pair<int, int> > next;
	auto const add =
			[&] (int x, int y)
			{
				if ((x >= 0) && (y >= 0) && (x < from.width) && (y < from.height) && !from.at(x, y) && !outside.at(x, y))
				{
					outside.at(x, y) = 1;
					next.emplace_back(x, y);
				}
			};
	add(0, 0);
	while (!next.empty())
	{
		auto const [x, y] = next.back();
		next.pop_back();
		add(x - 1, y);
		add(x + 1, y);
		add(x, y - 1);
		add(x, y + 1);
	}
	for (std::uint8_t &bit : outside.bits)
		bit = !bit;
	return outside;
}


// one side of an outline without the dents that are at most twice [reach] rows
// high; [inward] is 1 when larger numbers are further in, and -1 for the other side
std::vector<int> without_dents(std::vector<int> const &side, int reach, int inward)
{
	// above and below it there is nothing, as if it went in for ever
	constexpr int NOTHING = 1 << 20;
	int const count = int(side.size()), all = count + 4 * reach;
	std::vector<int> from(all, NOTHING), least(all, NOTHING), result(count);
	for (int i = 0; i < count; i++)
		from[i + 2 * reach] = side[i] * inward;
	for (int i = 0; i < all; i++)
		least[i] = *std::min_element(from.begin() + std::max(i - reach, 0), from.begin() + std::min(i + reach + 1, all));
	for (int i = 0; i < count; i++)
		result[i] = *std::max_element(least.begin() + i + reach, least.begin() + i + 3 * reach + 1) * inward;
	return result;
}

// how many rows a cabinet lacks at the bottom, by its outline.  Seen from a
// corner a whole one ends in a point, and seen from the front it is almost
// three times as tall as it is wide.
int missing_below(std::vector<int> const &lefts, std::vector<int> const &rights, int wide)
{
	int const high = int(lefts.size()), above = high - 1 - std::max(high * 3 / 100, 4);
	int const body = rights[above] - lefts[above] + 1, end = rights[high - 3] - lefts[high - 3] + 1;
	if ((wide > high * 0.8f) || (end < body * 0.85f))
		return 0;
	int const whole = int(body * 2.7f);
	return (whole > high * 1.06f) ? std::min(whole - high, high * 32 / 100) : 0;
}


// with a border that can be seen through, which makes its edges smooth
std::shared_ptr<front_image const> with_border(front_image const &image)
{
	constexpr int EDGE = 2;
	auto result = std::make_shared<front_image>();
	result->width = image.width + 2 * EDGE;
	result->height = image.height + 2 * EDGE;
	result->pixels.assign(std::size_t(result->width) * result->height, 0);
	for (int y = 0; y < image.height; y++)
		std::copy_n(&image.pixels[std::size_t(y) * image.width], image.width, &result->pixels[std::size_t(y + EDGE) * result->width + EDGE]);
	return result;
}

} // anonymous namespace


//============================================================
//  photographs
//============================================================

std::shared_ptr<front_image const> cut_cabinet(front_image const &photo)
{
	constexpr int EDGE = 24;
	int const w = photo.width, h = photo.height;
	if ((w < 40) || (h < 80) || (w > h * 1.25f))
		return nullptr;

	// some come cut out already
	std::size_t clear = 0;
	for (std::uint32_t const pixel : photo.pixels)
		clear += (pixel >> 24) < 40;
	mask shape(w + 2 * EDGE, h + 2 * EDGE);
	if (clear > photo.pixels.size() / 20)
	{
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++)
				shape.at(x + EDGE, y + EDGE) = (photo.pixels[std::size_t(y) * w + x] >> 24) > 127;
	}
	else
	{
		// one colour all around, or there is nothing to go by
		auto const pixel = [&photo, w] (int x, int y) { return photo.pixels[std::size_t(y) * w + x]; };
		auto const apart =
				[] (std::uint32_t a, std::uint32_t b)
				{
					int most = 0;
					for (int shift = 0; shift < 24; shift += 8)
						most = std::max(most, std::abs(int((a >> shift) & 255) - int((b >> shift) & 255)));
					return most;
				};
		std::uint32_t back = pixel(3, 3);
		if (apart(back, 0) <= 10)
			back = 0xff000000U;
		// it may reach the photograph's lower corners, not all of them
		if (apart(pixel(w - 4, 3), back) > 22)
			return nullptr;
		if ((apart(pixel(3, h - 4), back) > 22) && (apart(pixel(w - 4, h - 4), back) > 22))
			return nullptr;
		int const enough = apart(back, 0) ? 8 : 13;
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++)
				shape.at(x + EDGE, y + EDGE) = apart(pixel(x, y), back) > enough;
	}

	// without specks, with the gaps in its outline closed and all that is inside
	shape = count_around(shape, 2, 13);
	shape = count_around(shape, 8, 1);
	shape = count_around(shape, 8, 17 * 17);
	shape = fill_holes(shape);

	// a cabinet's outline goes on from row to row: what sticks out does not count
	std::vector<std::pair<int, int> > rows(shape.height, { 0, -1 });
	for (int y = 0; y < shape.height; y++)
	{
		int first = 0, last = shape.width - 1;
		while ((first <= last) && !shape.at(first, y))
			first++;
		while ((last >= first) && !shape.at(last, y))
			last--;
		rows[y] = { first, last };
	}
	std::vector<int> lefts, rights;
	int top = -1;
	for (int y = 0; y < shape.height; y++)
	{
		if (rows[y].first > rows[y].second)
		{
			if ((top >= 0) && (y + 9 < shape.height) && (rows[y + 9].first > rows[y + 9].second))
				break;                  // what is below is something else
			if (top < 0)
				continue;
		}
		if (top < 0)
			top = y;
		std::vector<int> a, b;
		for (int near = std::max(y - 9, 0); near < std::min(y + 10, shape.height); near++)
			if (rows[near].first <= rows[near].second)
			{
				a.push_back(rows[near].first);
				b.push_back(rows[near].second);
			}
		std::sort(a.begin(), a.end());
		std::sort(b.begin(), b.end());
		lefts.push_back(a[a.size() / 3]);
		rights.push_back(b[b.size() * 2 / 3]);
	}
	int const high = int(lefts.size());
	if (high < h * 0.55)
		return nullptr;

	// dark parts are easily taken for what is around: short dents are not its shape
	int const dent = std::max(high * 3 / 100, 4);
	lefts = without_dents(lefts, dent, 1);
	rights = without_dents(rights, dent, -1);
	int left = *std::min_element(lefts.begin(), lefts.end()), right = *std::max_element(rights.begin(), rights.end());
	int const wide = right - left + 1;
	double jumps = 0, area = 0;
	for (int y = 0; y < high; y++)
	{
		if (lefts[y] > rights[y])
			return nullptr;
		area += rights[y] - lefts[y] + 1;
		if ((y > high / 25) && (y < high - high / 25))
			jumps += std::max(std::abs(lefts[y] - lefts[y - 1]) - 3, 0) + std::max(std::abs(rights[y] - rights[y - 1]) - 3, 0);
	}
	if ((wide < high * 0.22) || (wide > high * 1.25) || (area < double(wide) * high * 0.55) || (area > double(wide) * high * 0.985) || (jumps > high * 0.55))
		return nullptr;

	auto const source = [&photo, w, h] (int x, int y) { return photo.pixels[std::size_t(std::clamp(y - EDGE, 0, h - 1)) * w + std::clamp(x - EDGE, 0, w - 1)]; };

	// many photographs stop above its feet: the rest goes on as it was going
	int const more = missing_below(lefts, rights, wide);
	front_image base;
	if (more)
	{
		int const from = high - 1 - high * 3 / 100, before = from - high * 12 / 100;
		float const lean_left = std::clamp(float(lefts[from] - lefts[before]) / (from - before), -0.10f, 0.10f), lean_right = std::clamp(float(rights[from] - rights[before]) / (from - before), -0.10f, 0.10f);
		int const last_left = lefts[from], last_right = rights[from];
		// its usual colours from left to right, by how far down they were last seen
		base.width = last_right - last_left + 1;
		base.height = more;
		base.pixels.resize(std::size_t(base.width) * more);
		constexpr int SAMPLES = 25;
		int const depth = high * 10 / 100;
		for (int x = 0; x < base.width; x++)
		{
			std::array<int, SAMPLES> seen[3];
			for (int i = 0; i < SAMPLES; i++)
			{
				int const y = from - depth * i / SAMPLES;
				std::uint32_t const pixel = source(lefts[y] + (rights[y] - lefts[y]) * x / std::max(base.width - 1, 1), y + top);
				for (int c = 0; c < 3; c++)
					seen[c][i] = (pixel >> (8 * c)) & 255;
			}
			int usual[3];
			for (int c = 0; c < 3; c++)
			{
				std::nth_element(seen[c].begin(), seen[c].begin() + SAMPLES / 2, seen[c].end());
				usual[c] = seen[c][SAMPLES / 2];
			}
			std::uint32_t const last = source(last_left + x, from + top);
			for (int y = 0; y < more; y++)
			{
				float const down = float(y) / more, join = std::clamp(1 - y / (high * 0.025f), 0.0f, 1.0f);
				// darker toward the floor, and a plinth set back
				float const light = (1 - 0.45f * down) * ((down > 0.86f) ? 0.30f : 1.0f);
				int const grain = int(((x * 7919U + y * 104729U) ^ (x * 31U + y * 17U) >> 3) % 5) - 2;
				std::uint32_t pixel = 0;
				for (int c = 0; c < 3; c++)
					pixel |= std::uint32_t(std::clamp(int(std::lerp(float(usual[c]), float((last >> (8 * c)) & 255), join) * light) + grain, 0, 255)) << (8 * c);
				base.pixels[std::size_t(y) * base.width + x] = pixel;
			}
		}
		lefts.resize(from + 1);
		rights.resize(from + 1);
		for (int y = 1; y <= more; y++)
		{
			int const back = (y > more * 86 / 100) ? base.width / 50 : 0;
			lefts.push_back(std::clamp(int(std::lround(last_left + lean_left * y)) + back, left, right));
			rights.push_back(std::clamp(int(std::lround(last_right + lean_right * y)) - back, lefts.back(), right));
		}
	}

	auto result = std::make_shared<front_image>();
	result->width = wide;
	result->height = int(lefts.size());
	result->pixels.resize(std::size_t(result->width) * result->height);
	int const photographed = result->height - base.height;
	for (int y = 0; y < result->height; y++)
		for (int x = 0; x < result->width; x++)
		{
			// the outline, a little further in and soft
			int const sx = x + left;
			int cover = 0;
			for (int dy = -1; dy <= 1; dy++)
				if (int const near = y + dy * 2; (near >= 0) && (near < result->height))
					for (int dx = -1; dx <= 1; dx++)
						cover += (sx + dx * 2 >= lefts[near]) && (sx + dx * 2 <= rights[near]);
			unsigned const alpha = unsigned(std::clamp((cover - 5) * 64, 0, 255));
			std::uint32_t color;
			if (y < photographed)
				color = source(sx, y + top);
			else
			{
				int const across = std::max(rights[y] - lefts[y], 1);
				color = base.pixels[std::size_t(y - photographed) * base.width + std::clamp((sx - lefts[y]) * (base.width - 1) / across, 0, base.width - 1)];
			}
			result->pixels[std::size_t(y) * result->width + x] = (color & 0xffffff) | alpha << 24;
		}
	return result;
}


std::shared_ptr<model const> make_photo(front_image const &picture)
{
	auto result = std::make_shared<model>();
	result->what = model::kind::PHOTO;
	result->front = std::make_shared<texture>(*with_border(picture));
	return result;
}


//============================================================
//  boxes
//============================================================

std::shared_ptr<model const> make_box(front_image const *cover, front_image const *screen, box_words const &words)
{
	constexpr int HIGH = 768;
	auto result = std::make_shared<model>();
	result->what = model::kind::BOX;
	std::uint32_t const plain = words.color ? words.color : color_of(words.title);
	result->color = cover ? edge_color(*cover) : mix(rgb(0), plain, 190);

	float const ratio = cover ? std::clamp(float(cover->width) / cover->height, 0.55f, 1.6f) : 0.71f;
	int const wide = int(HIGH * ratio);
	if (cover)
		result->front = std::make_shared<texture>(*cover);
	else
	{
		sheet out(wide, HIGH, mix(PAPER, plain, 60));
		out.panel(0, 0, wide, 96, 0, plain);
		out.centered(face::BOLD, 44, wide / 2.0f, 50, words.system, is_light(plain) ? rgb(0x15161c) : rgb(0xffffff), wide - 60);
		std::vector<std::string> const lines = out.wrap(face::BOLD, 58, words.title, wide - 90, 5);
		float y = HIGH / 2.0f + 30 - (lines.size() - 1) * 34.0f;
		for (std::string const &line : lines)
		{
			out.centered(face::BOLD, 58, wide / 2.0f, y, line, rgb(0xffffff), wide - 80);
			y += 68;
		}
		out.panel(wide / 2.0f - 60, HIGH - 96, 120, 8, 4, plain);
		result->front = std::make_shared<texture>(out.image());
	}

	// written lying down, then stood on its end
	{
		sheet flat(HIGH, 96, result->color);
		flat.centered(face::BOLD, 46, HIGH / 2.0f, 49, words.title, is_light(result->color) ? rgb(0x15161c) : rgb(0xffffff), HIGH - 90);
		front_image spine;
		spine.width = 96;
		spine.height = HIGH;
		spine.pixels.resize(std::size_t(96) * HIGH);
		for (int y = 0; y < HIGH; y++)
			for (int x = 0; x < 96; x++)
				spine.pixels[std::size_t(y) * 96 + x] = flat.image().pixels[std::size_t(95 - x) * HIGH + y];
		result->spine = std::make_shared<texture>(spine);
	}

	sheet out(wide, HIGH, PAPER);
	out.panel(0, 0, wide, 12, 0, plain);
	int const margin = 40, inner = wide - 2 * margin;
	float y = margin + 12;
	if (screen && screen->width && screen->height)
	{
		int w = inner, h = inner * screen->height / screen->width;
		if (h > HIGH / 2)
		{
			w = w * (HIGH / 2) / h;
			h = HIGH / 2;
		}
		out.picture(*screen, (wide - w) / 2, int(y), w, h);
		y += h + 54;
	}
	else
		y += 60;
	for (std::string const &line : out.wrap(face::BOLD, 44, words.title, inner, 3))
	{
		out.text(face::BOLD, 44, margin, y, line, rgb(0xffffff), inner);
		y += 52;
	}
	y += 8;
	for (std::string const &line : words.lines)
	{
		if (y > HIGH - 40)
			break;
		out.text(face::REGULAR, 30, margin, y, line, rgb(0xc4c6d2), inner);
		y += 42;
	}
	result->back = std::make_shared<texture>(out.image());
	return result;
}


//============================================================
//  cabinets of our own, for games without a photograph
//============================================================

namespace {

front_image part_of(front_image const &from, int x, int y, int w, int h)
{
	front_image result;
	result.width = std::clamp(w, 1, from.width);
	result.height = std::clamp(h, 1, from.height);
	x = std::clamp(x, 0, from.width - result.width);
	y = std::clamp(y, 0, from.height - result.height);
	result.pixels.reserve(std::size_t(result.width) * result.height);
	for (int row = y; row < y + result.height; row++)
		result.pixels.insert(result.pixels.end(), &from.pixels[std::size_t(row) * from.width + x], &from.pixels[std::size_t(row) * from.width + x] + result.width);
	return result;
}

// games with two monitors were photographed with both side by side
std::shared_ptr<front_image const> one_screen(std::shared_ptr<front_image const> const &screen)
{
	if (!screen || (screen->width <= screen->height * 3))
		return screen;
	return std::make_shared<front_image>(part_of(*screen, 0, 0, screen->width / 2, screen->height));
}

// the strip of a title screen where the game's name is: the smallest, as wide
// for its height as a marquee, that has nearly all there is of light and colour
std::shared_ptr<front_image const> name_of(front_image const &screen, bool vertical)
{
	constexpr float MARQUEE = 3.55f;
	int const w = screen.width, h = screen.height;
	if ((w < 32) || (h < 32))
		return nullptr;
	// sums over what is above and to the left
	std::vector<double> sum(std::size_t(w + 1) * (h + 1));
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
		{
			std::uint32_t const pixel = screen.pixels[std::size_t(y) * w + x];
			int const red = pixel & 255, green = (pixel >> 8) & 255, blue = (pixel >> 16) & 255, most = std::max({ red, green, blue }), least = std::min({ red, green, blue });
			sum[std::size_t(y + 1) * (w + 1) + x + 1] = sum[std::size_t(y) * (w + 1) + x + 1] + sum[std::size_t(y + 1) * (w + 1) + x] - sum[std::size_t(y) * (w + 1) + x] + most * 0.4 + (most - least);
		}
	auto const inside = [&sum, w] (int x, int y, int wide, int high) { auto const at = [&sum, w] (int x, int y) { return sum[std::size_t(y) * (w + 1) + x]; }; return at(x + wide, y + high) - at(x, y + high) - at(x + wide, y) + at(x, y); };
	double const all = inside(0, 0, w, h);
	if (all / w / h < 4)
		return nullptr;                 // it was taken in the dark
	double most = 0;
	int best[4] = { };
	for (float const part : { 1.0f, 0.88f, 0.76f, 0.64f })
	{
		int const wide = int(w * part), high = std::min(int(h * part * (vertical ? 0.75f : (4 / 3.0f)) / MARQUEE), h);
		double found = 0;
		int where[2] = { };
		for (int y = 0; y <= h - high; y += 2)
			for (int x = 0; x <= w - wide; x += 2)
				if (double const here = inside(x, y, wide, high) * (1.08 - 0.16 * (y + high / 2) / h); here > found)     // names are rarely low
				{
					found = here;
					where[0] = x;
					where[1] = y;
				}
		if (found < most * 0.9)
			break;
		most = std::max(most, found);
		best[0] = where[0];
		best[1] = where[1];
		best[2] = wide;
		best[3] = high;
	}
	return std::make_shared<front_image>(part_of(screen, best[0], best[1], best[2], best[3]));
}

// a picture on a side of the cabinet, within its bright edge
std::shared_ptr<texture const> dress_side(texture const &shape, front_image const &art)
{
	texture::level const &plain = shape.at(0);
	front_image result;
	result.width = plain.width;
	result.height = plain.height;
	result.pixels = plain.pixels;
	// a leaflet that opens has its front on the right
	int const from = (art.width > art.height * 11 / 10) ? (art.width / 2) : 0;
	float const wide = 1.54f / 3.12f, scale = std::min((art.width - from) / wide, float(art.height)), left = from + (art.width - from - scale * wide) / 2, top = (art.height - scale) / 2;
	std::shared_ptr<front_image const> const fitted = resize_image(part_of(art, int(left), int(top), int(scale * wide), int(scale)), result.width, result.height);
	for (std::size_t i = 0; i < result.pixels.size(); i++)
	{
		std::uint32_t const under = plain.pixels[i], cover = under >> 24;
		if ((cover == 255) && ((under & 255) >= 250))
			result.pixels[i] = 0xffd8d4d0U;
		else
			result.pixels[i] = (cover == 255) ? (fitted->pixels[i] | 0xff000000U) : ((fitted->pixels[i] & 0xffffff) | cover << 24);
	}
	return std::make_shared<texture>(result);
}

} // anonymous namespace


std::shared_ptr<model const> make_cabinet(cabinet_parts const &parts, std::string const &title)
{
	auto result = std::make_shared<model>();
	result->what = model::kind::CABINET;
	result->color = color_of(title);
	std::shared_ptr<front_image const> const logo = one_screen(parts.logo), name = parts.marquee ? parts.marquee : logo ? name_of(*logo, parts.vertical) : nullptr;
	if (name)
		result->front = std::make_shared<texture>(*name);
	else
	{
		sheet out(512, 144, mix(rgb(0), result->color, 150));
		out.panel(8, 8, 496, 128, 10, mix(rgb(0), result->color, 80));
		out.centered(face::BOLD, 62, 256, 73, title, rgb(0xfff6e0), 450);
		result->front = std::make_shared<texture>(out.image());
	}
	if (parts.screen)
		result->back = std::make_shared<texture>(*one_screen(parts.screen));
	else
	{
		sheet out(320, 240, rgb(0x0a0d14));
		out.centered(face::BOLD, 34, 160, 122, "INSERT COIN", rgb(0xffd21f), 280);
		result->back = std::make_shared<texture>(out.image());
	}
	if (parts.flyer && parts.side && parts.side_back)
	{
		result->side = dress_side(*parts.side, *parts.flyer);
		result->side_back = dress_side(*parts.side_back, *parts.flyer);
	}
	return result;
}


//============================================================
//  the workshop
//============================================================

workshop::workshop()
	: m_thread([this] () { run(); })
{
}


workshop::~workshop()
{
	{
		std::lock_guard<std::mutex> const guard(m_lock);
		m_stop = true;
	}
	m_wake.notify_all();
	m_thread.join();
}


std::shared_ptr<model const> workshop::get(std::string const &name, int stage, job const &how)
{
	std::lock_guard<std::mutex> const guard(m_lock);
	entry &e = m_entries[name];
	e.used = ++m_clock;
	if (stage > e.stage)
	{
		e.stage = stage;
		std::erase_if(m_jobs, [&name] (auto const &waiting) { return waiting.first == name; });
		m_jobs.emplace_back(name, how);
		m_wake.notify_all();
	}
	return e.made;
}


int workshop::stage_of(std::string const &name)
{
	std::lock_guard<std::mutex> const guard(m_lock);
	auto const found = m_entries.find(name);
	return (found == m_entries.end()) ? -1 : found->second.stage;
}


bool workshop::busy(std::string const &name)
{
	std::lock_guard<std::mutex> const guard(m_lock);
	return (m_making == name) || std::any_of(m_jobs.begin(), m_jobs.end(), [&name] (auto const &waiting) { return waiting.first == name; });
}


void workshop::forget(std::size_t keep)
{
	std::lock_guard<std::mutex> const guard(m_lock);
	while (m_entries.size() > keep)
	{
		auto const oldest = std::min_element(m_entries.begin(), m_entries.end(), [] (auto const &a, auto const &b) { return a.second.used < b.second.used; });
		std::erase_if(m_jobs, [&oldest] (auto const &waiting) { return waiting.first == oldest->first; });
		m_entries.erase(oldest);
	}
}


void workshop::run()
{
	std::unique_lock<std::mutex> guard(m_lock);
	while (!m_stop)
	{
		if (m_jobs.empty())
		{
			m_wake.wait(guard);
			continue;
		}
		auto const [name, how] = std::move(m_jobs.front());
		m_jobs.pop_front();
		m_making = name;
		guard.unlock();
		std::shared_ptr<model const> made = how();
		guard.lock();
		m_making.clear();
		if (auto const found = m_entries.find(name); made && (found != m_entries.end()))
			found->second.made = std::move(made);
	}
}
