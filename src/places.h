// license:BSD-3-Clause
//============================================================
//
//  places.h - the four places shown on the 3D theme's wall:
//  pixel art, drawn anew ten times a second
//
//============================================================
#ifndef PROSPEROFRONT_PLACES_H
#define PROSPEROFRONT_PLACES_H

#pragma once

#include <cstdint>
#include <string>
#include <vector>


constexpr int PLACE_W = 256, PLACE_H = 96;

// "city", "hills", "sea" or "space"
bool is_place(std::string const &name);

// where a system is at home, by the name of its background
char const *place_of(std::string const &background);

// PLACE_W x PLACE_H pixels, 0xAABBGGRR, at [time] seconds
void draw_place(std::vector<std::uint32_t> &pixels, std::string const &name, double time);

#endif // PROSPEROFRONT_PLACES_H
