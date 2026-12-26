// license:BSD-3-Clause
//
// Makes a CHD of a disc image in memory, for the tests.

#include "chd.h"
#include "chdcodec.h"
#include "ioprocs.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

class maker : public chd_file_compressor
{
public:
	explicit maker(std::string const &data) : m_data(data) { }

private:
	virtual uint32_t read_data(void *dest, uint64_t offset, uint32_t length) override
	{
		uint32_t const count = (offset < m_data.size()) ? uint32_t(std::min<uint64_t>(length, m_data.size() - offset)) : 0;
		std::memcpy(dest, m_data.data() + offset, count);
		std::memset(static_cast<char *>(dest) + count, 0, length - count);
		return length;
	}

	std::string const &m_data;
};

} // anonymous namespace


// a CD's sectors are 2448 bytes; a DVD's 2048
bool make_chd(std::string const &path, std::string const &data, bool cd)
{
	std::FILE *const file = std::fopen(path.c_str(), "w+b");
	if (!file)
		return false;
	maker image(data);
	chd_codec_type const dvd_codecs[4] = { CHD_CODEC_LZMA, CHD_CODEC_ZLIB, CHD_CODEC_HUFFMAN, CHD_CODEC_FLAC };
	chd_codec_type const cd_codecs[4] = { CHD_CODEC_CD_LZMA, CHD_CODEC_CD_ZLIB, CHD_CODEC_CD_FLAC, CHD_CODEC_NONE };
	if (image.create(util::stdio_read_write(file), data.size(), cd ? 2448 * 8 : 4096, cd ? 2448 : 2048, cd ? cd_codecs : dvd_codecs))
		return false;
	image.compress_begin();
	double progress = 0, ratio = 0;
	std::error_condition result;
	do
		result = image.compress_continue(progress, ratio);
	while ((result == chd_file::error::WALKING_PARENT) || (result == chd_file::error::COMPRESSING));
	image.close();
	return !result;
}
