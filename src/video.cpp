// license:BSD-3-Clause
//============================================================
//
//  video.cpp - plays the pictures of an MP4
//
//  With FFmpeg's libraries, of which only the reader of MP4s
//  and the decoder of H.264 are built (tools/build_ffmpeg.sh).
//  Everything of theirs is called from one thread.
//
//============================================================

#include "video.h"
#include "log.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/pixdesc.h>
}

#include <algorithm>
#include <chrono>
#include <cstring>


namespace {

using clock_type = std::chrono::steady_clock;

constexpr int MOST_ACROSS = 640;            // larger ones are shrunk to this or less
constexpr int MOST_PIXELS = 1920 * 1200;
constexpr auto LATE = std::chrono::milliseconds(60);

struct memory
{
	std::string const &data;
	std::int64_t at = 0;
};

int read_memory(void *opaque, std::uint8_t *to, int size)
{
	memory &from = *static_cast<memory *>(opaque);
	std::int64_t const count = std::min<std::int64_t>(size, std::int64_t(from.data.size()) - from.at);
	if (count <= 0)
		return AVERROR_EOF;
	std::memcpy(to, from.data.data() + from.at, std::size_t(count));
	from.at += count;
	return int(count);
}

std::int64_t seek_memory(void *opaque, std::int64_t offset, int whence)
{
	memory &from = *static_cast<memory *>(opaque);
	std::int64_t const size = std::int64_t(from.data.size());
	if (whence & AVSEEK_SIZE)
		return size;
	whence &= ~AVSEEK_FORCE;
	std::int64_t const to = (whence == SEEK_SET) ? offset : (whence == SEEK_CUR) ? (from.at + offset) : (whence == SEEK_END) ? (size + offset) : -1;
	if ((to < 0) || (to > size))
		return AVERROR(EINVAL);
	return from.at = to;
}


// all that is opened for a file, closed again whatever happens
struct reader
{
	explicit reader(std::string const &data) : source{ data } { }
	~reader()
	{
		av_frame_free(&frame);
		av_packet_free(&packet);
		avcodec_free_context(&decoder);
		avformat_close_input(&format);
		if (io)
			av_freep(&io->buffer);
		avio_context_free(&io);
	}
	reader(reader const &) = delete;

	// what went wrong, or nothing
	char const *open()
	{
		constexpr int BUFFER = 1 << 16;
		auto *const buffer = static_cast<unsigned char *>(av_malloc(BUFFER));
		if (!buffer)
			return "no memory";
		io = avio_alloc_context(buffer, BUFFER, 0, &source, &read_memory, nullptr, &seek_memory);
		if (!io)
		{
			av_free(buffer);
			return "no memory";
		}
		format = avformat_alloc_context();
		packet = av_packet_alloc();
		frame = av_frame_alloc();
		if (!format || !packet || !frame)
			return "no memory";
		format->pb = io;
		if (avformat_open_input(&format, nullptr, nullptr, nullptr) < 0)
			return "not an MP4";
		AVCodec const *codec = nullptr;
		for (unsigned i = 0; (i < format->nb_streams) && (stream < 0); i++)
			if (format->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
				stream = int(i);
		for (unsigned i = 0; i < format->nb_streams; i++)
			if (int(i) != stream)
				format->streams[i]->discard = AVDISCARD_ALL;
		if (stream < 0)
			return "no pictures in it";
		codec = avcodec_find_decoder(format->streams[stream]->codecpar->codec_id);
		if (!codec)
			return "not H.264";
		decoder = avcodec_alloc_context3(codec);
		if (!decoder || (avcodec_parameters_to_context(decoder, format->streams[stream]->codecpar) < 0))
			return "no memory";
		decoder->max_pixels = MOST_PIXELS;
		return (avcodec_open2(decoder, codec, nullptr) < 0) ? "cannot be decoded" : nullptr;
	}

	memory source;
	AVIOContext *io = nullptr;
	AVFormatContext *format = nullptr;
	AVCodecContext *decoder = nullptr;
	AVPacket *packet = nullptr;
	AVFrame *frame = nullptr;
	int stream = -1;
};


// a sample of a plane, brought to 8 bits
inline int sample(AVFrame const &frame, AVComponentDescriptor const &part, int x, int y)
{
	std::uint8_t const *const row = frame.data[part.plane] + std::ptrdiff_t(y) * frame.linesize[part.plane];
	if (part.depth <= 8)
		return row[x * part.step + part.offset];
	return (reinterpret_cast<std::uint16_t const *>(row)[x] >> part.shift) >> (part.depth - 8);
}


bool convert(AVFrame const &frame, front_image &to)
{
	AVPixFmtDescriptor const *const form = av_pix_fmt_desc_get(AVPixelFormat(frame.format));
	if (!form || (form->flags & (AV_PIX_FMT_FLAG_HWACCEL | AV_PIX_FMT_FLAG_BE | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_BITSTREAM)) || (form->nb_components < 1))
		return false;
	bool const gray = form->nb_components < 3, rgb = form->flags & AV_PIX_FMT_FLAG_RGB;
	int const shrink = (frame.width + MOST_ACROSS - 1) / MOST_ACROSS;
	to.width = frame.width / shrink;
	to.height = frame.height / shrink;
	if ((to.width < 1) || (to.height < 1))
		return false;
	to.pixels.resize(std::size_t(to.width) * to.height);

	bool const wide = (frame.color_range == AVCOL_RANGE_JPEG) || (frame.format == AV_PIX_FMT_YUVJ420P) || (frame.format == AV_PIX_FMT_YUVJ422P) || (frame.format == AV_PIX_FMT_YUVJ444P);
	bool const hd = (frame.colorspace == AVCOL_SPC_BT709) || ((frame.colorspace == AVCOL_SPC_UNSPECIFIED) && (frame.height >= 720));
	// in 1/65536
	int const light = wide ? 65536 : 76309, base = wide ? 0 : 16;
	double const chroma = wide ? 1.0 : (255.0 / 224.0);
	int const red_v = int((hd ? 1.5748 : 1.402) * chroma * 65536), blue_u = int((hd ? 1.8556 : 1.772) * chroma * 65536);
	int const green_u = int((hd ? 0.1873 : 0.344136) * chroma * 65536), green_v = int((hd ? 0.4681 : 0.714136) * chroma * 65536);
	int const across = gray ? 0 : form->log2_chroma_w, down = gray ? 0 : form->log2_chroma_h;
	auto const byte = [] (int value) { return std::uint32_t(std::clamp(value >> 16, 0, 255)); };

	std::vector<int> luma(to.width);
	for (int y = 0; y < to.height; y++)
	{
		std::uint32_t *const out = &to.pixels[std::size_t(y) * to.width];
		if (rgb)
		{
			for (int x = 0; x < to.width; x++)
				out[x] = 0xff000000U | std::uint32_t(sample(frame, form->comp[2], x * shrink, y * shrink)) << 16 | std::uint32_t(sample(frame, form->comp[1], x * shrink, y * shrink)) << 8
						| std::uint32_t(sample(frame, form->comp[0], x * shrink, y * shrink));
			continue;
		}
		std::fill(luma.begin(), luma.end(), 0);
		for (int line = 0; line < shrink; line++)
			for (int x = 0; x < to.width; x++)
				for (int dot = 0; dot < shrink; dot++)
					luma[x] += sample(frame, form->comp[0], x * shrink + dot, y * shrink + line);
		int const row = std::min((y * shrink + shrink / 2) >> down, ((frame.height + (1 << down) - 1) >> down) - 1);
		for (int x = 0; x < to.width; x++)
		{
			int const value = (luma[x] / (shrink * shrink) - base) * light + 32768;
			int const column = (x * shrink + shrink / 2) >> across;
			int const u = gray ? 0 : (sample(frame, form->comp[1], column, row) - 128), v = gray ? 0 : (sample(frame, form->comp[2], column, row) - 128);
			out[x] = 0xff000000U | byte(value + blue_u * u) << 16 | byte(value - green_u * u - green_v * v) << 8 | byte(value + red_v * v);
		}
	}
	return true;
}

} // anonymous namespace


video_player::video_player()
	: m_thread([this] () { run(); })
{
}


video_player::~video_player()
{
	{
		std::lock_guard<std::mutex> const guard(m_lock);
		m_stop = true;
	}
	m_wake.notify_all();
	m_thread.join();
}


void video_player::play(std::string const &name, std::shared_ptr<std::string const> data)
{
	std::lock_guard<std::mutex> const guard(m_lock);
	if (data == m_data)
		return;
	m_name = name;
	m_data = std::move(data);
	m_view = view();
	m_wake.notify_all();
}


video_player::view video_player::now()
{
	std::lock_guard<std::mutex> const guard(m_lock);
	return m_view;
}


bool video_player::wanted(void const *data)
{
	std::lock_guard<std::mutex> const guard(m_lock);
	return !m_stop && (m_data.get() == data);
}


void video_player::run()
{
	av_log_set_level(AV_LOG_QUIET);
	std::unique_lock<std::mutex> guard(m_lock);
	while (!m_stop)
	{
		if (!m_data || m_view.failed)
		{
			m_wake.wait(guard);
			continue;
		}
		std::shared_ptr<std::string const> const data = m_data;
		std::string const name = m_name;
		guard.unlock();
		bool const good = show(name, *data);
		guard.lock();
		if (!good && (m_data == data))
			m_view.failed = true;
	}
}


// until another is wanted; false when it cannot be shown
bool video_player::show(std::string const &name, std::string const &data)
{
	reader file(data);
	if (char const *const problem = file.open())
	{
		log_line("video: %s: %s", name.c_str(), problem);
		return false;
	}
	AVStream const &stream = *file.format->streams[file.stream];
	double const tick = av_q2d(stream.time_base);
	std::vector<std::shared_ptr<front_image> > images;
	clock_type::time_point start = clock_type::now();
	double first = -1;                      // the time written on the first picture
	unsigned shown = 0;
	bool told = false, ending = false;

	while (wanted(&data))
	{
		int const answer = avcodec_receive_frame(file.decoder, file.frame);
		if (answer == AVERROR(EAGAIN))
		{
			if (ending)
				return shown > 0;
			if (av_read_frame(file.format, file.packet) < 0)
			{
				avcodec_send_packet(file.decoder, nullptr);
				ending = true;
				continue;
			}
			if (file.packet->stream_index == file.stream)
				avcodec_send_packet(file.decoder, file.packet);     // a damaged one is skipped
			av_packet_unref(file.packet);
			continue;
		}
		if (answer < 0)
		{
			// the end: from the beginning again
			if (!shown || (av_seek_frame(file.format, file.stream, 0, AVSEEK_FLAG_BACKWARD) < 0))
			{
				log_line("video: %s: %s", name.c_str(), shown ? "cannot be started again" : "nothing to show");
				return false;
			}
			avcodec_flush_buffers(file.decoder);
			first = -1;
			shown = 0;
			ending = false;
			continue;
		}

		std::int64_t const stamp = file.frame->best_effort_timestamp;
		double const time = (stamp == AV_NOPTS_VALUE) ? (shown / 30.0) : (stamp * tick);
		if (first < 0)
		{
			first = time;
			start = clock_type::now();
		}
		auto const due = start + std::chrono::duration_cast<clock_type::duration>(std::chrono::duration<double>(std::clamp(time - first, 0.0, 86400.0)));
		auto const now = clock_type::now();
		if (now > due + std::chrono::seconds(1))
			start += now - due;             // the console was away: on from here
		else if ((now > due + LATE) && shown && (shown % 8))
		{
			shown++;                        // no time to show all of them
			av_frame_unref(file.frame);
			continue;
		}

		std::shared_ptr<front_image> image;
		for (auto const &one : images)
			if (one.use_count() == 1)
				image = one;
		if (!image)
			images.push_back(image = std::make_shared<front_image>());
		bool const good = convert(*file.frame, *image);
		AVRational const shape = file.frame->sample_aspect_ratio;
		float const ratio = float(file.frame->width) / float(file.frame->height) * ((shape.num > 0) && (shape.den > 0) ? float(av_q2d(shape)) : 1.0f);
		if (!told)
			log_line("video: %s: %dx%d, %s", name.c_str(), file.frame->width, file.frame->height, av_get_pix_fmt_name(AVPixelFormat(file.frame->format)));
		told = true;
		av_frame_unref(file.frame);
		if (!good)
			return false;

		std::unique_lock<std::mutex> guard(m_lock);
		if (m_wake.wait_until(guard, due, [this, &data] () { return m_stop || (m_data.get() != &data); }))
			return true;
		m_view.image = image;
		m_view.ratio = ratio;
		shown++;
	}
	return true;
}
