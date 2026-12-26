// license:BSD-3-Clause
//============================================================
//
//  disc.cpp - which game a disc image is
//
//============================================================

#include "disc.h"
#include "files.h"

#include <zlib.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <vector>


namespace {

std::uint32_t get_u32(unsigned char const *data)
{
	return data[0] | (std::uint32_t(data[1]) << 8) | (std::uint32_t(data[2]) << 16) | (std::uint32_t(data[3]) << 24);
}


using file_pointer = std::shared_ptr<std::FILE>;

bool read_at(std::FILE *file, std::uint64_t offset, void *buffer, std::size_t size)
{
	return !std::fseek(file, long(offset), SEEK_SET) && (std::fread(buffer, 1, size, file) == size);
}


// one block of LZ4
bool unpack_lz4(std::vector<unsigned char> const &from, std::vector<unsigned char> &to)
{
	std::size_t in = 0, out = 0;
	auto const longer =
			[&from, &in] (std::size_t &length)
			{
				for (unsigned char more = 255; more == 255; length += more)
				{
					if (in >= from.size())
						return false;
					more = from[in++];
				}
				return true;
			};
	while ((in < from.size()) && (out < to.size()))
	{
		unsigned const token = from[in++];
		std::size_t length = token >> 4;
		if ((length == 15) && !longer(length))
			return false;
		if ((length > from.size() - in) || (length > to.size() - out))
			return false;
		std::copy_n(&from[0] + in, length, &to[0] + out);
		in += length;
		out += length;
		if (out == to.size())
			break;
		if (from.size() - in < 2)
			return false;
		std::size_t const back = from[in] | (std::size_t(from[in + 1]) << 8);
		in += 2;
		length = token & 15;
		if ((length == 15) && !longer(length))
			return false;
		length += 4;
		if (!back || (back > out))
			return false;
		for ( ; length && (out < to.size()); length--, out++)
			to[out] = to[out - back];
	}
	return out == to.size();
}


bool unpack_deflate(std::vector<unsigned char> &from, std::vector<unsigned char> &to)
{
	z_stream stream;
	std::memset(&stream, 0, sizeof(stream));
	if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
		return false;
	stream.next_in = from.data();
	stream.avail_in = uInt(from.size());
	stream.next_out = to.data();
	stream.avail_out = uInt(to.size());
	inflate(&stream, Z_FINISH);
	inflateEnd(&stream);
	return !stream.avail_out;
}


// .cso and .zso: blocks packed one by one, after a list of where each starts
disc_reader open_cso(file_pointer const &file, unsigned char const (&header)[24])
{
	bool const lz4 = header[0] == 'Z';
	std::uint32_t const block = get_u32(header + 16);
	unsigned const version = header[20], shift = header[21];
	if ((block < 2048) || (block > (1U << 20)) || (block & (block - 1)) || (version > 2) || (shift > 16))
		return nullptr;
	return
			[file, lz4, block, version, shift] (std::uint64_t offset, void *buffer, std::size_t size)
			{
				auto *out = static_cast<unsigned char *>(buffer);
				std::vector<unsigned char> packed, plain(block);
				while (size)
				{
					unsigned char entry[8];
					if (!read_at(file.get(), 24 + offset / block * 4, entry, sizeof(entry)))
						return false;
					std::uint32_t const from = get_u32(entry), to = get_u32(entry + 4);
					std::uint64_t const start = std::uint64_t(from & 0x7fffffff) << shift, end = std::uint64_t(to & 0x7fffffff) << shift;
					if ((end <= start) || (end - start > block * 2 + (1U << shift)))
						return false;
					bool const marked = from >> 31;
					packed.resize(std::size_t(end - start));
					if ((version < 2) ? marked : (packed.size() >= block))
					{
						if (!read_at(file.get(), start, plain.data(), block))
							return false;
					}
					else if (!read_at(file.get(), start, packed.data(), packed.size()) || !((lz4 || marked) ? unpack_lz4(packed, plain) : unpack_deflate(packed, plain)))
						return false;
					std::size_t const skip = std::size_t(offset % block), count = std::min<std::size_t>(size, block - skip);
					std::copy_n(plain.data() + skip, count, out);
					out += count;
					offset += count;
					size -= count;
				}
				return true;
			};
}


disc_reader open_image(std::string const &path)
{
	if (file_extension(path) == "chd")
		return open_chd(path);
	std::FILE *const opened = std::fopen((g_files_root + path).c_str(), "rb");
	if (!opened)
		return nullptr;
	file_pointer const file(opened, &std::fclose);
	unsigned char header[24];
	if (!read_at(opened, 0, header, sizeof(header)))
		return nullptr;
	if (!std::memcmp(header, "CISO", 4) || !std::memcmp(header, "ZISO", 4))
		return open_cso(file, header);
	return [file] (std::uint64_t offset, void *buffer, std::size_t size) { return read_at(file.get(), offset, buffer, size); };
}


// SYSTEM.CNF says which program the console starts
std::string read_system_cnf(disc_reader const &read)
{
	// how long a sector is, and where in it the data starts
	static constexpr struct { unsigned size, start; } LAYOUTS[] = { { 2048, 0 }, { 2352, 24 }, { 2352, 16 }, { 2448, 0 }, { 2448, 24 }, { 2448, 16 }, { 2336, 8 } };
	unsigned char sector[2048];
	for (auto const &layout : LAYOUTS)
	{
		auto const get = [&read, &layout, &sector] (std::uint32_t number) { return read(std::uint64_t(number) * layout.size + layout.start, sector, sizeof(sector)); };
		if (!get(16) || std::memcmp(sector, "\1CD001", 6))
			continue;
		std::uint32_t const root = get_u32(sector + 158), sectors = std::min<std::uint32_t>((get_u32(sector + 166) + 2047) / 2048, 64);
		for (std::uint32_t i = 0; i < sectors; i++)
		{
			if (!get(root + i))
				return std::string();
			for (unsigned at = 0; (at + 34 <= sizeof(sector)) && sector[at]; at += sector[at])
			{
				unsigned const length = sector[at + 32];
				if ((at + 33 + length > sizeof(sector)) || lower(std::string_view(reinterpret_cast<char *>(sector + at + 33), length)).compare(0, 10, "system.cnf"))
					continue;
				std::uint32_t const file = get_u32(sector + at + 2), size = std::min<std::uint32_t>(get_u32(sector + at + 10), sizeof(sector));
				return get(file) ? std::string(reinterpret_cast<char *>(sector), size) : std::string();
			}
		}
		return std::string();
	}
	return std::string();
}

} // anonymous namespace


std::string find_serial(std::string_view text, std::size_t *at, std::size_t *length)
{
	auto const letter = [&text] (std::size_t i) { return (i < text.size()) && ((text[i] | 0x20) >= 'a') && ((text[i] | 0x20) <= 'z'); };
	auto const digit = [&text] (std::size_t i) { return (i < text.size()) && (text[i] >= '0') && (text[i] <= '9'); };
	for (std::size_t i = 0; i + 10 <= text.size(); i++)
	{
		if ((i && (letter(i - 1) || digit(i - 1))) || !letter(i) || !letter(i + 1) || !letter(i + 2) || !letter(i + 3))
			continue;
		if (((text[i + 4] != '_') && (text[i + 4] != '-')) || !digit(i + 5) || !digit(i + 6) || !digit(i + 7))
			continue;
		std::size_t const last = i + 8 + (text[i + 8] == '.');
		if (!digit(last) || !digit(last + 1) || digit(last + 2))
			continue;
		std::string serial;
		for (std::size_t j = i; j < i + 4; j++)
			serial.push_back(char(text[j] & ~0x20));
		if (at)
			*at = i;
		if (length)
			*length = last + 2 - i;
		return serial.append("-").append(text.substr(i + 5, 3)).append(text.substr(last, 2));
	}
	return std::string();
}


std::string disc_serial(std::string const &path)
{
	std::string const named = find_serial(file_stem(path));
	if (!named.empty())
		return named;
	try
	{
		disc_reader const read = open_image(path);
		return read ? find_serial(read_system_cnf(read)) : std::string();
	}
	catch (std::exception const &)
	{
		return std::string();           // a damaged image that asks for the impossible
	}
}
