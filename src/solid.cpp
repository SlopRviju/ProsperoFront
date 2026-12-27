// license:BSD-3-Clause
//============================================================
//
//  solid.cpp - flat pictures in space, drawn by the processor
//
//============================================================

#include "solid.h"

#include <emmintrin.h>

#include <algorithm>
#include <array>


namespace {

constexpr int STEP = 16;                // pixels between two that are worked out in full
constexpr float NEAREST = 0.15f;

// what is left of a reflection by height, 32 steps to the unit
std::array<short, 512> const &fading()
{
	static std::array<short, 512> const table =
			[] ()
			{
				std::array<short, 512> result;
				for (unsigned i = 0; i < result.size(); i++)
					result[i] = short(256 * std::pow(0.62f * std::exp(-float(i) / 32 * 0.42f), 1 / 2.2f));
				return result;
			}();
	return table;
}

} // anonymous namespace


//============================================================
//  texture
//============================================================

texture::texture(front_image const &image, bool smaller)
{
	level first{ std::max(image.width, 1), std::max(image.height, 1), image.pixels, { } };
	first.pixels.resize(std::size_t(first.width) * first.height);
	for (std::uint32_t &pixel : first.pixels)
	{
		unsigned const alpha = pixel >> 24;
		if (alpha != 255)
			pixel = (alpha << 24) | (((pixel >> 16) & 255) * alpha / 255 << 16) | (((pixel >> 8) & 255) * alpha / 255 << 8) | ((pixel & 255) * alpha / 255);
	}
	m_levels.push_back(std::move(first));
	while (smaller && (std::min(m_levels.back().width, m_levels.back().height) > 8))
	{
		level const &from = m_levels.back();
		level half{ from.width / 2, from.height / 2, { }, { } };
		half.pixels.resize(std::size_t(half.width) * half.height);
		for (int y = 0; y < half.height; y++)
			for (int x = 0; x < half.width; x++)
			{
				std::uint32_t const *const a = &from.pixels[std::size_t(y * 2) * from.width + x * 2], *const b = a + from.width;
				std::uint32_t pixel = 0;
				for (int shift = 0; shift < 32; shift += 8)
					pixel |= ((((a[0] >> shift) & 255) + ((a[1] >> shift) & 255) + ((b[0] >> shift) & 255) + ((b[1] >> shift) & 255) + 2) / 4) << shift;
				half.pixels[std::size_t(y) * half.width + x] = pixel;
			}
		m_levels.push_back(std::move(half));
	}

	// what a copy a little to a side cannot show
	for (level &one : m_levels)
	{
		int const across = std::max(28 * one.width / m_levels.front().width, 2), down = std::max(12 * one.width / m_levels.front().width, 1);
		std::vector<std::pair<int, int> > runs(one.height);
		for (int y = 0; y < one.height; y++)
		{
			std::uint32_t const *const row = &one.pixels[std::size_t(y) * one.width];
			for (int x = 0, start = 0; x <= one.width; x++)
				if ((x == one.width) || ((row[x] >> 24) < 255))
				{
					if (x - start > runs[y].second - runs[y].first)
						runs[y] = { start, x };
					start = x + 1;
				}
		}
		one.core.resize(one.height);
		for (int y = 0; y < one.height; y++)
		{
			int first = 0, last = one.width;
			for (int near = y - down; near <= y + down; near++)
			{
				std::pair<int, int> const run = ((near >= 0) && (near < one.height)) ? runs[near] : std::pair(0, 0);
				first = std::max(first, run.first);
				last = std::min(last, run.second);
			}
			one.core[y] = { first + across, last - across };
		}
	}
}


texture::level const &texture::at(float texels_per_pixel) const
{
	std::size_t which = 0;
	for (float size = 1.6f; (texels_per_pixel > size) && (which + 1 < m_levels.size()); size *= 2)
		which++;
	return m_levels[which];
}


//============================================================
//  camera
//============================================================

camera::camera(vec3 const &eye, vec3 const &target, float field, int width, int height)
	: m_eye(eye)
	, m_forward(unit(target - eye))
	, m_right(unit(cross(m_forward, { 0, 1, 0 })))
	, m_up(cross(m_right, m_forward))
	, m_focal(height / 2.0f / std::tan(field / 2))
	, m_width(width)
	, m_height(height)
{
	m_across = m_right * (1 / m_focal);
	m_down = m_up * (-1 / m_focal);
	m_first = m_forward + m_across * (0.5f - width / 2.0f) + m_down * (0.5f - height / 2.0f);
}


bool camera::project(vec3 const &point, float &x, float &y) const
{
	vec3 const away = point - m_eye;
	float const depth = dot(away, m_forward);
	if (depth < NEAREST)
		return false;
	x = m_width / 2.0f + dot(away, m_right) * m_focal / depth;
	y = m_height / 2.0f - dot(away, m_up) * m_focal / depth;
	return true;
}


//============================================================
//  face
//============================================================

facet::facet(camera const &from, texture const &picture, vec3 const &origin, vec3 const &side, vec3 const &up, paint const &how, unsigned joined)
	: m_paint(how)
	, m_width(from.width())
	, m_low(std::abs(origin.y))
	, m_high(std::abs(origin.y + up.y))
{
	vec3 const normal = cross(side, up), away = from.eye() - origin;
	float const toward = dot(normal, away);
	m_facing = toward > 0;

	// left bottom, right bottom, right top, left top
	std::array<float, 4> px, py;
	vec3 const corners[4] = { origin, origin + side, origin + side + up, origin + up };
	for (int i = 0; i < 4; i++)
		if (!from.project(corners[i], px[i], py[i]))
			return;
	float area = 0;
	for (int i = 0; i < 4; i++)
		area += px[i] * py[(i + 1) % 4] - px[(i + 1) % 4] * py[i];
	if (std::abs(area) < 1)
		return;
	auto const [left, right] = std::minmax_element(px.begin(), px.end());
	auto const [top, bottom] = std::minmax_element(py.begin(), py.end());
	if ((*right < 0) || (*left > from.width()))
		return;
	m_top = int(std::clamp(std::floor(*top) - 2, 0.0f, float(from.height())));
	m_bottom = int(std::clamp(std::ceil(*bottom) + 2, 0.0f, float(from.height())));

	static constexpr unsigned SIDES[4] = { BOTTOM, RIGHT, TOP, LEFT };
	for (int i = 0; i < 4; i++)
	{
		int const j = (i + 1) % 4;
		float const dx = px[j] - px[i], dy = py[j] - py[i], far = std::max(std::sqrt(dx * dx + dy * dy), 1e-3f) * ((area > 0) ? 1 : -1);
		m_edges[i] = { -dy / far, dx / far, 0 };
		m_edges[i].c = -(m_edges[i].a * px[i] + m_edges[i].b * py[i]) + (m_edges[i].a + m_edges[i].b) * 0.5f + ((joined & SIDES[i]) ? 1.0f : 0.0f);
	}

	// where a pixel's ray meets the plane, as parts of both sides: s / d and t / d
	vec3 const across = cross(away, up), along = cross(side, away);
	auto const over_frame = [&from] (vec3 const &v) { return line{ dot(v, from.across()), dot(v, from.down()), dot(v, from.first()) }; };
	m_s = over_frame(across);
	m_t = over_frame(along);
	m_d = over_frame(normal);

	m_level = &picture.at(std::sqrt(float(picture.width()) * picture.height() / (std::abs(area) / 2)));
}


void facet::draw(std::uint32_t *frame, int top, int bottom) const
{
	if (!m_level)
		return;
	for (int y = std::max(top, m_top); y < std::min(bottom, m_bottom); y++)
	{
		// from where a pixel is touched, and from where it is covered
		float outer_left = 0, outer_right = float(m_width), inner_left = 0, inner_right = float(m_width);
		for (line const &edge : m_edges)
		{
			float const rest = edge.b * y + edge.c;
			if (std::abs(edge.a) < 1e-5f)
			{
				if (rest < -0.5f)
					outer_right = -1;
				if (rest < 0.5f)
					inner_right = -1;
			}
			else if (edge.a > 0)
			{
				outer_left = std::max(outer_left, (-0.5f - rest) / edge.a);
				inner_left = std::max(inner_left, (0.5f - rest) / edge.a);
			}
			else
			{
				outer_right = std::min(outer_right, (-0.5f - rest) / edge.a);
				inner_right = std::min(inner_right, (0.5f - rest) / edge.a);
			}
		}
		int const first = int(std::ceil(outer_left)), last = std::min(int(std::floor(outer_right)) + 1, m_width);
		if (first >= last)
			continue;
		int const solid = int(std::ceil(inner_left)), end = std::min(int(std::floor(inner_right)) + 1, m_width);
		std::uint32_t *const row = frame + std::size_t(y) * m_width;
		if (solid >= end)
		{
			span(row, y, first, last, false);
			continue;
		}
		span(row, y, first, solid, false);
		span(row, y, solid, end, true);
		span(row, y, end, last, false);
	}
}


void facet::span(std::uint32_t *row, int y, int first, int last, bool whole) const
{
	int const w = m_level->width, h = m_level->height;
	std::uint32_t const *const pixels = m_level->pixels.data();
	float const s_row = m_s.b * y + m_s.c, t_row = m_t.b * y + m_t.c, d_row = m_d.b * y + m_d.c;
	int const most_u = std::max(w * 256 - 257, 0), most_v = std::max(h * 256 - 257, 0);
	auto const place =
			[&] (int x, float &u, float &v)
			{
				float const near = 1.0f / (m_d.a * x + d_row);
				u = std::clamp((m_s.a * x + s_row) * near, -0.5f, 1.5f);
				v = std::clamp((m_t.a * x + t_row) * near, -0.5f, 1.5f);
			};
	__m128i const zero = _mm_setzero_si128(), full = _mm_set1_epi16(256);
	__m128i const flat = _mm_unpacklo_epi8(_mm_cvtsi32_si128(int(m_paint.flat | 0xff000000U)), zero);

	float u0, v0;
	if (first < last)
		place(first, u0, v0);
	for (int x = first; x < last; )
	{
		int const end = std::min(x + STEP, last);
		float u1, v1;
		place(end, u1, v1);

		if (m_paint.behind)
		{
			auto const inside =
					[this, w, h] (float u, float v)
					{
						auto const &core = m_level->core[std::size_t(std::clamp(int((1 - v) * h), 0, h - 1))];
						return (u * w > core.first) && (u * w < core.second);
					};
			if (inside(u0, v0) && inside(u1, v1))
			{
				x = end;
				u0 = u1;
				v0 = v1;
				continue;
			}
		}

		int alpha = m_paint.alpha;
		int light[3] = { m_paint.red, m_paint.green, m_paint.blue };
		if (m_paint.fades)
		{
			float const height = m_low + (m_high - m_low) * std::clamp((v0 + v1) / 2, 0.0f, 1.0f);
			int const left = fading()[std::min(int(height * 32), 511)];
			for (int &channel : light)
				channel = channel * left >> 8;
		}
		__m128i const lit = _mm_setr_epi16(short(light[0]), short(light[1]), short(light[2]), 256, 0, 0, 0, 0);
		__m128i const all = _mm_set1_epi16(short(alpha));

		// in 1/65536 of the texture's pixels from here to there
		float const parts = 65536.0f / float(end - x);
		std::int64_t u = std::int64_t((u0 * w - 0.5f) * 65536), v = std::int64_t(((1 - v0) * h - 0.5f) * 65536);
		std::int64_t const du = std::int64_t((u1 - u0) * w * parts), dv = std::int64_t((v0 - v1) * h * parts);
		for (; x < end; x++, u += du, v += dv)
		{
			int const fu = int(std::clamp<std::int64_t>(u >> 8, 0, most_u)), fv = int(std::clamp<std::int64_t>(v >> 8, 0, most_v));
			std::uint32_t const *const at = pixels + std::size_t(fv >> 8) * w + (fu >> 8);
			__m128i const right = _mm_set1_epi16(short(fu & 255)), lower = _mm_set1_epi16(short(fv & 255));
			__m128i const upper_two = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<__m128i const *>(at)), zero);
			__m128i const lower_two = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<__m128i const *>(at + w)), zero);
			__m128i const two = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(upper_two, _mm_sub_epi16(full, lower)), _mm_mullo_epi16(lower_two, lower)), 8);
			__m128i pixel = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(two, _mm_sub_epi16(full, right)), _mm_mullo_epi16(_mm_srli_si128(two, 8), right)), 8);

			int cover = _mm_extract_epi16(pixel, 3);
			if (!cover)
				continue;
			if (m_paint.flat)
				pixel = _mm_srli_epi16(_mm_mullo_epi16(flat, _mm_set1_epi16(short(cover + (cover >> 7)))), 8);
			// brighter than white stays white
			pixel = _mm_min_epi16(_mm_srli_epi16(_mm_mullo_epi16(pixel, lit), 8), _mm_set1_epi16(255));
			int part = 256;
			if (!whole)
			{
				float inside = 1;
				for (line const &edge : m_edges)
					inside = std::min(inside, edge.a * x + edge.b * y + edge.c + 0.5f);
				part = int(std::max(inside, 0.0f) * 256);
				pixel = _mm_srli_epi16(_mm_mullo_epi16(pixel, _mm_set1_epi16(short(part))), 8);
			}
			if (alpha < 256)
				pixel = _mm_srli_epi16(_mm_mullo_epi16(pixel, all), 8);
			cover = _mm_extract_epi16(pixel, 3);
			if (cover < 254)
			{
				__m128i const under = _mm_unpacklo_epi8(_mm_cvtsi32_si128(int(row[x])), zero);
				pixel = _mm_add_epi16(pixel, _mm_srli_epi16(_mm_mullo_epi16(under, _mm_set1_epi16(short(256 - cover - (cover >> 7)))), 8));
			}
			row[x] = std::uint32_t(_mm_cvtsi128_si32(_mm_packus_epi16(pixel, zero))) | 0xff000000U;
		}
		u0 = u1;
		v0 = v1;
	}
}
