// license:BSD-3-Clause
//============================================================
//
//  image.h - PNG and JPEG pictures, made the size they are
//  shown at
//
//============================================================
#ifndef PROSPEROFRONT_IMAGE_H
#define PROSPEROFRONT_IMAGE_H

#pragma once

#include "ps5ui.h"

#include <memory>
#include <string>


// nothing when it is not a picture, or is too large to be one we want
std::shared_ptr<front_image const> decode_image(std::string const &data);

// averages what each pixel covers: smooth when shrinking, crisp when enlarging
std::shared_ptr<front_image const> resize_image(front_image const &source, int width, int height);

// no larger than asked, in its own shape; what can be seen through still can
std::shared_ptr<front_image const> fit_image(front_image const &source, int max_width, int max_height);

std::string encode_png(front_image const &image);

#endif // PROSPEROFRONT_IMAGE_H
