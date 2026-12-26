// license:BSD-3-Clause
//============================================================
//
//  disc.h - which game a disc image is
//
//  PlayStation discs name their program after their serial
//  number.  Pictures are found with it whatever the file is
//  called.
//
//============================================================
#ifndef PROSPEROFRONT_DISC_H
#define PROSPEROFRONT_DISC_H

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>


// bytes of an image as if it were not compressed; false when they are not there
using disc_reader = std::function<bool (std::uint64_t offset, void *buffer, std::size_t size)>;

// "SLUS-20312" for a disc image (.iso, .bin, .cso, .zso, .chd) or a folder with
// a PlayStation 3 disc's files, from its name when it is there, or else from
// the disc; empty when neither tells
std::string disc_serial(std::string const &path);

// the first serial number in a text, however it is written: "SLUS_203.12"
std::string find_serial(std::string_view text, std::size_t *at = nullptr, std::size_t *length = nullptr);

// an image of a PlayStation 3 disc, encrypted or not
bool is_ps3_disc(std::string const &path);

// chd.cpp: empty when it is no CHD, or needs another one
disc_reader open_chd(std::string const &path);

#endif // PROSPEROFRONT_DISC_H
