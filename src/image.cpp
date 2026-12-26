// license:BSD-3-Clause
//============================================================
//
//  image.cpp - PNG and JPEG pictures
//
//============================================================

#include "image.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 8192
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#endif
#include "bimg/3rdparty/stb/stb_image.h"
#ifdef __clang__
#pragma clang diagnostic pop
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>


namespace {

constexpr long long MAX_PIXELS = 40'000'000;

// how much each source pixel counts in each destination pixel, along one side
struct span
{
	int first;
	std::vector<float> weights;
};

std::vector<span> make_spans(int source, int target)
{
	std::vector<span> spans(target);
	double const step = double(source) / target;
	for (int i = 0; i < target; i++)
	{
		double const begin = i * step, end = begin + step;
		int const first = std::min(int(begin), source - 1);
		int const last = std::clamp(int(std::ceil(end)), first + 1, source);
		spans[i].first = first;
		for (int s = first; s < last; s++)
			spans[i].weights.push_back(float((std::min(end, s + 1.0) - std::max(begin, double(s))) / step));
	}
	return spans;
}

} // anonymous namespace


std::shared_ptr<front_image const> decode_image(std::string const &data)
{
	auto const *const bytes = reinterpret_cast<stbi_uc const *>(data.data());
	int width = 0, height = 0, channels = 0;
	if (data.empty() || (data.size() > (64U << 20)) || !stbi_info_from_memory(bytes, int(data.size()), &width, &height, &channels))
		return nullptr;
	if ((width < 1) || (height < 1) || ((long long)width * height > MAX_PIXELS))
		return nullptr;
	stbi_uc *const pixels = stbi_load_from_memory(bytes, int(data.size()), &width, &height, &channels, 4);
	if (!pixels)
		return nullptr;
	auto image = std::make_shared<front_image>();
	image->width = width;
	image->height = height;
	image->pixels.resize(std::size_t(width) * height);
	std::memcpy(image->pixels.data(), pixels, image->pixels.size() * 4);
	stbi_image_free(pixels);
	return image;
}


std::shared_ptr<front_image const> resize_image(front_image const &source, int width, int height)
{
	std::vector<span> const columns = make_spans(source.width, width);
	std::vector<span> const rows = make_spans(source.height, height);

	auto result = std::make_shared<front_image>();
	result->width = width;
	result->height = height;
	result->pixels.resize(std::size_t(width) * height);

	std::vector<float> total(std::size_t(width) * 3), line(std::size_t(width) * 3);
	int cached = -1;
	for (int y = 0; y < height; y++)
	{
		std::fill(total.begin(), total.end(), 0.0f);
		for (std::size_t r = 0; r < rows[y].weights.size(); r++)
		{
			int const source_y = rows[y].first + int(r);
			if (source_y != cached)
			{
				std::uint32_t const *const pixels = &source.pixels[std::size_t(source_y) * source.width];
				for (int x = 0; x < width; x++)
				{
					float red = 0, green = 0, blue = 0;
					for (std::size_t c = 0; c < columns[x].weights.size(); c++)
					{
						std::uint32_t const pixel = pixels[columns[x].first + int(c)];
						float const weight = columns[x].weights[c] * float(pixel >> 24) / 255.0f;
						red += weight * float(pixel & 0xff);
						green += weight * float((pixel >> 8) & 0xff);
						blue += weight * float((pixel >> 16) & 0xff);
					}
					line[x * 3] = red;
					line[x * 3 + 1] = green;
					line[x * 3 + 2] = blue;
				}
				cached = source_y;
			}
			for (std::size_t i = 0; i < total.size(); i++)
				total[i] += line[i] * rows[y].weights[r];
		}
		for (int x = 0; x < width; x++)
		{
			auto const level = [] (float value) { return std::uint32_t(std::clamp(value + 0.5f, 0.0f, 255.0f)); };
			result->pixels[std::size_t(y) * width + x] = 0xff000000U | (level(total[x * 3 + 2]) << 16) | (level(total[x * 3 + 1]) << 8) | level(total[x * 3]);
		}
	}
	return result;
}
