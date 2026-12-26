// license:BSD-3-Clause
//============================================================
//
//  chd.cpp - compressed disc images, read by MAME's own code
//
//============================================================

#include "disc.h"

#include "chd.h"
#include "ioprocs.h"

#include "osdcore.h"
#include "osdfile.h"

#include <cstdio>
#include <cstring>
#include <memory>

extern std::string g_files_root;


namespace {

// a file to read.  MAME's own class for this needs fgetpos(), which a title may
// not get; and its CHDs are never written here
class chd_source : public util::random_read_write
{
public:
	explicit chd_source(std::FILE *file) : m_file(file) { }
	virtual ~chd_source() { std::fclose(m_file); }

	virtual std::error_condition seek(std::int64_t offset, int whence) noexcept override { return std::fseek(m_file, long(offset), whence) ? std::errc::invalid_argument : std::error_condition(); }

	virtual std::error_condition tell(std::uint64_t &result) noexcept override
	{
		long const at = std::ftell(m_file);
		result = std::uint64_t(at);
		return (at < 0) ? std::errc::io_error : std::error_condition();
	}

	virtual std::error_condition length(std::uint64_t &result) noexcept override
	{
		long const at = std::ftell(m_file);
		if ((at < 0) || std::fseek(m_file, 0, SEEK_END))
			return std::errc::io_error;
		std::error_condition const problem = tell(result);
		return std::fseek(m_file, at, SEEK_SET) ? std::errc::io_error : problem;
	}

	virtual std::error_condition read_some(void *buffer, std::size_t length, std::size_t &actual) noexcept override
	{
		actual = std::fread(buffer, 1, length, m_file);
		bool const failed = std::ferror(m_file);
		std::clearerr(m_file);
		return failed ? std::errc::io_error : std::error_condition();
	}

	virtual std::error_condition read_some_at(std::uint64_t offset, void *buffer, std::size_t length, std::size_t &actual) noexcept override
	{
		actual = 0;
		std::error_condition const problem = seek(std::int64_t(offset), SEEK_SET);
		return problem ? problem : read_some(buffer, length, actual);
	}

	virtual std::error_condition finalize() noexcept override { return std::error_condition(); }
	virtual std::error_condition flush() noexcept override { return std::error_condition(); }
	virtual std::error_condition write_some(void const *, std::size_t, std::size_t &actual) noexcept override { actual = 0; return std::errc::read_only_file_system; }
	virtual std::error_condition write_some_at(std::uint64_t, void const *, std::size_t, std::size_t &actual) noexcept override { actual = 0; return std::errc::read_only_file_system; }

private:
	std::FILE *const m_file;
};

// MAME's reader believes the sizes in the header: a damaged file could keep it
// busy for minutes, or ask for more memory than there is
bool sensible(std::FILE *file)
{
	unsigned char header[124];
	if ((std::fread(header, 1, sizeof(header), file) != sizeof(header)) || std::fseek(file, 0, SEEK_END))
		return false;
	auto const number = [&header] (unsigned at, unsigned bytes) { std::uint64_t value = 0; while (bytes--) value = (value << 8) | header[at++]; return value; };
	std::uint64_t const size = std::uint64_t(std::ftell(file));
	std::uint64_t const bytes = number(32, 8), map = number(40, 8), hunk = number(56, 4), unit = number(60, 4);
	return !std::memcmp(header, "MComprHD", 8) && (number(12, 4) == 5) && (map < size)
			&& (hunk >= 2048) && (hunk <= (1U << 20)) && (unit >= 2048) && (unit <= hunk) && !(hunk % unit)
			&& (bytes >= 20 * 2048) && (bytes <= (std::uint64_t(16) << 30));
}

} // anonymous namespace


disc_reader open_chd(std::string const &path)
{
	std::FILE *const file = std::fopen((g_files_root + path).c_str(), "rb");
	if (!file)
		return nullptr;
	if (!sensible(file))
	{
		std::fclose(file);
		return nullptr;
	}
	util::random_read_write::ptr source = std::make_unique<chd_source>(file);
	auto const image = std::make_shared<chd_file>();
	if (image->open(std::move(source)))
		return nullptr;
	return
			[image] (std::uint64_t offset, void *buffer, std::size_t size)
			{
				return (offset + size <= image->logical_bytes()) && !image->read_bytes(offset, buffer, std::uint32_t(size));
			};
}


//============================================================
//  what MAME's library asks of an operating system layer.  We
//  open files ourselves, and work is done where it is asked for
//============================================================

struct osd_work_queue { };
struct osd_work_item { };

osd_work_queue *osd_work_queue_alloc(int) { return new osd_work_queue; }
int osd_work_queue_items(osd_work_queue *) { return 0; }
bool osd_work_queue_wait(osd_work_queue *, osd_ticks_t) { return true; }
void osd_work_queue_free(osd_work_queue *queue) { delete queue; }
bool osd_work_item_wait(osd_work_item *, osd_ticks_t) { return true; }
void osd_work_item_release(osd_work_item *item) { delete item; }

osd_work_item *osd_work_item_queue_multiple(osd_work_queue *, osd_work_callback callback, int32_t count, void *parameter, int32_t step, uint32_t flags)
{
	for (int32_t i = 0; i < count; i++)
		callback(static_cast<char *>(parameter) + std::ptrdiff_t(i) * step, 0);
	return (flags & WORK_ITEM_FLAG_AUTO_RELEASE) ? nullptr : new osd_work_item;
}

int osd_uchar_from_osdchar(char32_t *, char const *, std::size_t) { return -1; }
osd_ticks_t osd_ticks_per_second() noexcept { return 1000000; }

void osd_vprintf_error(util::format_argument_pack<char> const &) { }
void osd_vprintf_warning(util::format_argument_pack<char> const &) { }
void osd_vprintf_info(util::format_argument_pack<char> const &) { }
void osd_vprintf_verbose(util::format_argument_pack<char> const &) { }
void osd_vprintf_debug(util::format_argument_pack<char> const &) { }

std::error_condition osd_file::open(std::string const &, std::uint32_t, ptr &, std::uint64_t &) noexcept { return std::errc::not_supported; }
std::error_condition osd_file::remove(std::string const &) noexcept { return std::errc::not_supported; }


//============================================================
//  libFLAC keeps saying that all is well after the end of the
//  data, and MAME keeps asking for more: a damaged CHD would
//  never be done.  The linker sends its calls here (--wrap)
//============================================================

extern "C" {

int FLAC__stream_decoder_get_state(void const *decoder);
int __real_FLAC__stream_decoder_process_single(void *decoder);

int __wrap_FLAC__stream_decoder_process_single(void *decoder)
{
	constexpr int END_OF_STREAM = 4;    // and what is above are errors
	return __real_FLAC__stream_decoder_process_single(decoder) && (FLAC__stream_decoder_get_state(decoder) < END_OF_STREAM);
}

} // extern "C"
