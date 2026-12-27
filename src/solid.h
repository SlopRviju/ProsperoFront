// license:BSD-3-Clause
//============================================================
//
//  solid.h - flat pictures in space, drawn by the processor
//
//  All there is are rectangles with a texture, which go from
//  the farthest to the nearest: no depth is kept.  A frame can
//  be shared out among threads by rows.
//
//============================================================
#ifndef PROSPEROFRONT_SOLID_H
#define PROSPEROFRONT_SOLID_H

#pragma once

#include "ps5ui.h"

#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>


struct vec3
{
	float x = 0, y = 0, z = 0;

	vec3 operator+(vec3 const &b) const { return { x + b.x, y + b.y, z + b.z }; }
	vec3 operator-(vec3 const &b) const { return { x - b.x, y - b.y, z - b.z }; }
	vec3 operator*(float k) const { return { x * k, y * k, z * k }; }
};

inline float dot(vec3 const &a, vec3 const &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline vec3 cross(vec3 const &a, vec3 const &b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
inline float length(vec3 const &a) { return std::sqrt(dot(a, a)); }
inline vec3 unit(vec3 const &a) { float const l = length(a); return (l > 0) ? (a * (1 / l)) : a; }


// a picture and its smaller copies; what can be seen through already takes
// its colours with it (premultiplied)
class texture
{
public:
	struct level
	{
		int width, height;
		std::vector<std::uint32_t> pixels;
		std::vector<std::pair<int, int> > core;     // by row, where it is solid far and wide
	};

	explicit texture(front_image const &image, bool smaller = true);

	int width() const { return m_levels.front().width; }
	int height() const { return m_levels.front().height; }
	float ratio() const { return float(width()) / float(height()); }
	level const &at(float texels_per_pixel) const;

private:
	std::vector<level> m_levels;
};


// where we look from; never tilted to a side
class camera
{
public:
	camera(vec3 const &eye, vec3 const &target, float field, int width, int height);

	// a pixel's middle, as a direction
	vec3 ray(float x, float y) const { return m_first + m_across * x + m_down * y; }
	bool project(vec3 const &point, float &x, float &y) const;

	vec3 const &eye() const { return m_eye; }
	vec3 const &first() const { return m_first; }
	vec3 const &across() const { return m_across; }
	vec3 const &down() const { return m_down; }
	int width() const { return m_width; }
	int height() const { return m_height; }

private:
	vec3 m_eye, m_forward, m_right, m_up;
	vec3 m_first, m_across, m_down;
	float m_focal;
	int m_width, m_height;
};


// how a rectangle is lit: what its colours are multiplied by, 256 for as they are
struct paint
{
	int red = 256, green = 256, blue = 256;
	int alpha = 256;                    // of all of it
	std::uint32_t flat = 0;             // this colour instead of the texture's, unless 0
	bool fades = false;                 // a reflection: weaker the higher the thing is
	bool behind = false;                // the same picture comes right in front: only its outline is seen
};


// a rectangle ready to be drawn from this camera
class facet
{
public:
	enum : unsigned { LEFT = 1, RIGHT = 2, BOTTOM = 4, TOP = 8 };

	// [origin] is the bottom left corner; [joined] are the sides another face
	// goes on from, which must not let anything through
	facet(camera const &from, texture const &picture, vec3 const &origin, vec3 const &side, vec3 const &up, paint const &how, unsigned joined = 0);

	bool visible() const { return m_bottom > m_top; }
	bool in_front() const { return m_facing; }

	// rows [top] to [bottom] of the frame
	void draw(std::uint32_t *frame, int top, int bottom) const;

private:
	struct line { float a, b, c; };     // how far inside a pixel is

	void span(std::uint32_t *row, int y, int first, int last, bool whole) const;

	texture::level const *m_level = nullptr;
	paint m_paint;
	line m_s, m_t, m_d;
	line m_edges[4];
	int m_width;
	int m_top = 0, m_bottom = 0;
	float m_low = 0, m_high = 0;        // height above the floor at both ends
	bool m_facing = false;
};

#endif // PROSPEROFRONT_SOLID_H
