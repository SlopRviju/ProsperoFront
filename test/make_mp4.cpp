// license:BSD-3-Clause
//
// Writes a small MP4 for the tests: 64x48, H.264 whose pictures are not
// compressed at all, each of one grey and lighter than the one before.

#include <cstdint>
#include <string>
#include <vector>

namespace {

constexpr int ACROSS = 4, DOWN = 3;         // in blocks of 16

struct bits
{
	std::string data;
	int free = 0;                           // of the last byte

	void put(unsigned value, int count)
	{
		while (count-- > 0)
		{
			if (!free)
			{
				data.push_back(0);
				free = 8;
			}
			data.back() = char(data.back() | (((value >> count) & 1) << --free));
		}
	}
	void golomb(unsigned value)
	{
		int length = 0;
		while ((value + 1) >> (length + 1))
			length++;
		put(0, length);
		put(value + 1, length + 1);
	}
	void end() { put(1, 1); free = 0; }
};

// with the byte that keeps start codes out
std::string unit(char type, bits const &content)
{
	std::string out(1, type);
	int zeros = 0;
	for (char const ch : content.data)
	{
		if ((zeros >= 2) && (static_cast<unsigned char>(ch) <= 3))
		{
			out.push_back(3);
			zeros = 0;
		}
		out.push_back(ch);
		zeros = ch ? 0 : (zeros + 1);
	}
	return out;
}

std::string number(std::uint32_t value, int bytes = 4)
{
	std::string out;
	while (bytes-- > 0)
		out.push_back(char(value >> (8 * bytes)));
	return out;
}

std::string box(char const *name, std::string const &content) { return number(std::uint32_t(content.size() + 8)) + name + content; }

} // anonymous namespace


std::string make_mp4(int frames)
{
	bits sps;
	for (unsigned const byte : { 66U, 0xc0U, 10U })
		sps.put(byte, 8);
	for (unsigned const value : { 0U, 0U, 2U, 1U })
		sps.golomb(value);
	sps.put(0, 1);
	sps.golomb(ACROSS - 1);
	sps.golomb(DOWN - 1);
	sps.put(0b1100, 4);
	sps.end();
	bits pps;
	pps.golomb(0);
	pps.golomb(0);
	pps.put(0, 2);
	for (int i = 0; i < 3; i++)
		pps.golomb(0);
	pps.put(0, 3);
	for (int i = 0; i < 3; i++)
		pps.golomb(0);
	pps.put(0b100, 3);
	pps.end();

	std::string media, sizes;
	for (int frame = 0; frame < frames; frame++)
	{
		bits slice;
		slice.golomb(0);
		slice.golomb(7);
		slice.golomb(0);
		slice.put(0, 4);
		slice.golomb(unsigned(frame) & 1);
		slice.put(0, 2);
		slice.golomb(0);
		slice.golomb(1);
		for (int block = 0; block < ACROSS * DOWN; block++)
		{
			slice.golomb(25);
			slice.free = 0;
			slice.data.append(256, char(40 + frame * 8)).append(128, char(128));
		}
		slice.end();
		std::string const picture = unit(0x65, slice);
		sizes += number(std::uint32_t(picture.size() + 4));
		media += number(std::uint32_t(picture.size())) + picture;
	}

	std::string const first = unit(0x67, sps), second = unit(0x68, pps), matrix = number(0x10000) + number(0) + number(0) + number(0) + number(0x10000) + number(0) + number(0) + number(0) + number(0x40000000);
	std::uint32_t const length = std::uint32_t(frames) * 20;    // milliseconds
	std::string const config = box("avcC", std::string("\x01\x42\xc0\x0a\xff\xe1", 6) + number(std::uint32_t(first.size()), 2) + first + '\x01' + number(std::uint32_t(second.size()), 2) + second);
	std::string const avc1 = box("avc1", std::string(6, 0) + number(1, 2) + std::string(16, 0) + number(ACROSS * 16, 2) + number(DOWN * 16, 2) + number(0x480000) + number(0x480000) + number(0) + number(1, 2) + std::string(32, 0) + number(24, 2) + number(0xffff, 2) + config);
	std::string const start = box("ftyp", std::string("isom") + number(0x200) + "isomavc1");
	auto const movie =
			[&] (std::uint32_t offset)
			{
				std::string const table = box("stsd", number(0) + number(1) + avc1) + box("stts", number(0) + number(1) + number(std::uint32_t(frames)) + number(20)) + box("stsc", number(0) + number(1) + number(1) + number(std::uint32_t(frames)) + number(1))
						+ box("stsz", number(0) + number(0) + number(std::uint32_t(frames)) + sizes) + box("stco", number(0) + number(1) + number(offset));
				std::string const info = box("vmhd", number(1) + std::string(8, 0)) + box("dinf", box("dref", number(0) + number(1) + box("url ", number(1)))) + box("stbl", table);
				std::string const inside = box("mdhd", number(0) + number(0) + number(0) + number(1000) + number(length) + number(0x55c40000)) + box("hdlr", number(0) + number(0) + "vide" + std::string(12, 0) + std::string("video", 6)) + box("minf", info);
				std::string const track = box("tkhd", number(3) + number(0) + number(0) + number(1) + number(0) + number(length) + std::string(8, 0) + number(0) + number(0) + matrix + number(ACROSS * 16 << 16) + number(DOWN * 16 << 16)) + box("mdia", inside);
				return box("moov", box("mvhd", number(0) + number(0) + number(0) + number(1000) + number(length) + number(0x10000) + number(0x1000000) + std::string(8, 0) + matrix + std::string(24, 0) + number(2)) + box("trak", track));
			};
	return start + movie(std::uint32_t(start.size() + movie(0).size() + 8)) + box("mdat", media);
}
