// license:BSD-3-Clause
//
// Tries the frontend on a PC: a folder is made to look like the console's
// disks, buttons are pressed, screens are written as .ppm.  README.md has how
// to build it (tools/test_frontend.sh does).
//
//     test <empty folder> <frontend folder> <mame.tsv> <backgrounds> [<screens folder or ""> [looks | rest]]
//
// looks: the themes alone; rest: everything else.  Neither: all of it.

#include "app.h"
#include "disc.h"
#include "files.h"
#include "image.h"
#include "log.h"
#include "stage.h"
#include "video.h"
#include "watch.h"

#include <zlib.h>

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>

bool make_chd(std::string const &path, std::string const &data, bool cd);
std::string make_mp4(int frames);

namespace {

constexpr int WIDTH = 1920, HEIGHT = 1080;
int g_failed = 0;

void check(bool good, std::string const &what)
{
	std::printf("%s  %s\n", good ? "ok  " : "FAIL", what.c_str());
	g_failed += !good;
}

void put(std::string const &path, std::string const &data = "x")
{
	make_folder(path.substr(0, path.rfind('/')));
	if (!write_file(path, data))
		check(false, "write " + path);
}

// a .zip with one stored file, as empty as it can be
std::string zip_with(std::string const &name)
{
	std::string out;
	auto const n = [&out] (unsigned value, int bytes) { for (int i = 0; i < bytes; i++) out.push_back(char(value >> (8 * i))); };
	n(0x04034b50, 4); n(20, 2); n(0, 2); n(0, 2); n(0, 4); n(0, 4); n(0, 4); n(0, 4); n(unsigned(name.size()), 2); n(0, 2);
	out += name;
	unsigned const directory = unsigned(out.size());
	n(0x02014b50, 4); n(20, 2); n(20, 2); n(0, 2); n(0, 2); n(0, 4); n(0, 4); n(0, 4); n(0, 4); n(unsigned(name.size()), 2); n(0, 2); n(0, 2); n(0, 2); n(0, 2); n(0, 4); n(0, 4);
	out += name;
	unsigned const size = unsigned(out.size()) - directory;
	n(0x06054b50, 4); n(0, 2); n(0, 2); n(1, 2); n(1, 2); n(size, 4); n(directory, 4); n(0, 2);
	return out;
}

std::string slurp(std::string const &path)
{
	std::ifstream file(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

// the network: nothing but one cover, one link to it and one description
std::vector<std::string> g_asked;
std::mutex g_lock;
std::string g_picture;
bool g_offline = false;
std::map<std::string, int> *g_hang_up = nullptr;      // when there is one, the first two answers to anything are none

bool fetch(std::string const &url, std::size_t, std::atomic<bool> const &, int &status, std::string &data, std::string &error)
{
	std::lock_guard<std::mutex> guard(g_lock);
	g_asked.push_back(url);
	if (g_offline)
	{
		error = "no network";
		return false;
	}
	if (g_hang_up && ((*g_hang_up)[url]++ < 2))
	{
		error = "the server hung up";
		return false;
	}
	status = 200;
	if (url.ends_with("Named_Boxarts/Sonic%20The%20Hedgehog%20%28USA%2C%20Europe%29.png"))
		data = g_picture;
	else if (url.ends_with("Named_Boxarts/Tom%20_%20Jerry%20%28USA%29.png"))
		data = "Sonic The Hedgehog (USA, Europe).png";
	else if (url.find("query_mame") != std::string::npos)
		data = "{\"result\":[{\"genre\":\"Labirinto\",\"players\":2,\"url_image_ingame\":\"https://adb.arcadeitalia.net/media/x.png\",\"url_image_title\":\"http://elsewhere/x.png\",\"url_video_shortplay\":\"https://adb.arcadeitalia.net/media/x.mp4\"}]}";
	else if (url.find("/media/x.mp4") != std::string::npos)
		data = make_mp4(20);
	else if (url.find("/media/x.png") != std::string::npos)
		data = g_picture;
	else if (url == "https://raw.githubusercontent.com/aldostools/Resources/main/COV/BLES00932.JPG")
		data = g_picture;
	else if (url == "https://raw.githubusercontent.com/xlenore/ps2-covers/main/covers/default/SLUS-20312.jpg")
		data = g_picture;
	else
		status = 404;
	return true;
}

struct player
{
	app front;
	std::string screens;
	std::uint64_t now = 1000;
	app::action last = app::action::NONE;
	std::vector<std::uint32_t> frame = std::vector<std::uint32_t>(std::size_t(WIDTH) * HEIGHT);

	player(std::string const &home, app_files const &files, bool italian, std::string folder)
		: front(home, files, italian, &fetch), screens(std::move(folder)) { }

	void idle(int frames = 1)
	{
		for (int i = 0; i < frames; i++)
			front.update(0, now += 16);
	}
	void press(unsigned key, int times = 1)
	{
		for (int i = 0; i < times; i++)
		{
			front.update(0, now += 16);
			app::action const what = front.update(key, now += 16);
			if (what != app::action::NONE)
				last = what;
			front.update(0, now += 16);
		}
	}
	void wait_scan()
	{
		for (int i = 0; front.scanning() && (i < 3000); i++)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			idle();
		}
		idle(2);
	}
	// long enough for fades, scenes and pictures to be over
	void save(std::string const &name)
	{
		for (int i = 0; i < 30; i++)
		{
			front.update(0, now += 100);
			front.draw(frame.data(), WIDTH, HEIGHT);
			std::this_thread::sleep_for(std::chrono::milliseconds(i < 12 ? 60 : 5));
		}
		if (screens.empty())
			return;
		std::ofstream file(screens + "/" + name + ".ppm", std::ios::binary);
		file << "P6\n" << WIDTH << " " << HEIGHT << "\n255\n";
		std::string row(std::size_t(WIDTH) * 3, 0);
		for (int y = 0; y < HEIGHT; y++)
		{
			for (int x = 0; x < WIDTH; x++)
				for (int c = 0; c < 3; c++)
					row[x * 3 + c] = char(frame[std::size_t(y) * WIDTH + x] >> (8 * c));
			file.write(row.data(), std::streamsize(row.size()));
		}
	}
	bool go(std::string const &id)
	{
		for (int i = 0; i < 60; i++)
		{
			if (front.systems().selected() && (front.systems().selected()->id == id))
				return true;
			press(front_ui::RIGHT);
		}
		return false;
	}
	bool pick(std::string const &title)
	{
		for (int i = 0; i < 60; i++)
		{
			if (front.games().selected() && (front.games().selected()->title == title))
				return true;
			press(front_ui::DOWN);
		}
		return false;
	}
};

struct fake_console : console
{
	std::vector<std::string> done;
	int next = 100;
	virtual int start(std::string const &title, std::vector<std::string> const &arguments) override
	{
		std::string line = title;
		for (std::string const &argument : arguments)
			line += "|" + argument;
		done.push_back(line);
		return next;
	}
	virtual void stop(int running) override { done.push_back("stop " + std::to_string(running)); }
};

void try_names()
{
	auto const is =
			[] (char const *stem, char const *title, char const *region, char const *edition)
			{
				game_name const name = parse_name(stem, true);
				check((name.title == title) && (name.region == region) && (name.edition == edition), std::string(stem) + " -> " + name.title + " | " + name.region + " | " + name.edition);
			};
	is("Sonic The Hedgehog (USA, Europe)", "Sonic The Hedgehog", "USA, Europa", "");
	is("Streets of Rage 2 (Japan) (Beta)", "Streets of Rage 2", "Giappone", "Beta");
	is("Zelda", "Zelda", "", "");
	std::vector<std::string> const names = thumbnail_names("Tom & Jerry (USA)");
	check(names.front() == "Tom _ Jerry (USA)", "thumbnail name of an ampersand: " + names.front());
}

// a disc image with a SYSTEM.CNF, or without when [program] is empty
std::string iso_image(std::string const &program)
{
	std::string disc(64 * 2048, '\0');
	for (std::size_t i = 24 * 2048; i < disc.size(); i++)
		disc[i] = char((i * 2654435761U) >> 13);
	auto const u32 = [&disc] (std::size_t at, unsigned value) { for (int i = 0; i < 4; i++) disc[at + i] = char(value >> (8 * i)); };
	std::size_t const volume = 16 * 2048;
	disc.replace(volume, 6, "\1CD001");
	u32(volume + 158, 18);
	u32(volume + 166, 4096);
	std::string const text = "BOOT2 = cdrom0:\\" + program + ";1\r\nVER = 1.00\r\nVMODE = NTSC\r\n";
	std::size_t at = 18 * 2048;
	auto const entry =
			[&disc, &u32, &at] (std::string const &name, unsigned where, unsigned size)
			{
				unsigned const length = (33 + unsigned(name.size()) + 1) & ~1U;
				disc[at] = char(length);
				u32(at + 2, where);
				u32(at + 10, size);
				disc[at + 32] = char(name.size());
				disc.replace(at + 33, name.size(), name);
				at += length;
			};
	entry(std::string(1, '\0'), 18, 4096);
	entry("\1", 18, 4096);
	entry("IOPRP.IMG;1", 30, 5000);
	at = 19 * 2048;                     // in the folder's second sector
	if (!program.empty())
		entry("SYSTEM.CNF;1", 22, unsigned(text.size()));
	disc.replace(22 * 2048, text.size(), text);
	return disc;
}


// sectors as they are on a CD
std::string raw_image(std::string const &disc, unsigned size, unsigned start)
{
	std::string raw;
	for (std::size_t at = 0; at < disc.size(); at += 2048)
	{
		std::string sector(size, '\0');
		if (start)
			sector.replace(0, 12, std::string("\0\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\0", 12));
		raw += sector.replace(start, 2048, disc, at, 2048);
	}
	return raw;
}


std::string cso_image(std::string const &disc, bool lz4)
{
	std::string head = lz4 ? "ZISO" : "CISO", index, body;
	auto const add = [] (std::string &out, std::uint64_t value, int bytes) { for (int i = 0; i < bytes; i++) out.push_back(char(value >> (8 * i))); };
	add(head, 24, 4);
	add(head, disc.size(), 8);
	add(head, 2048, 4);
	add(head, 1, 4);
	std::size_t const blocks = disc.size() / 2048, start = 24 + (blocks + 1) * 4;
	for (std::size_t i = 0; i < blocks; i++)
	{
		std::string const plain = disc.substr(i * 2048, 2048);
		std::string packed;
		if (lz4)
		{
			// runs of the same byte become a copy from one back, the rest stays
			std::size_t last = 0;
			auto const lengths = [&packed] (std::size_t n) { for (n -= 15; n >= 255; n -= 255) packed.push_back(char(255)); packed.push_back(char(n)); };
			for (std::size_t at = 1; at < 2048; )
			{
				std::size_t run = 0;
				while ((at + run < 2048 - 5) && (plain[at + run] == plain[at - 1]))
					run++;
				if (run < 8)
				{
					at++;
					continue;
				}
				std::size_t const literals = at - last;
				packed.push_back(char((std::min<std::size_t>(literals, 15) << 4) | std::min<std::size_t>(run - 4, 15)));
				if (literals >= 15) lengths(literals);
				packed.append(plain, last, literals).append("\1\0", 2);
				if (run - 4 >= 15) lengths(run - 4);
				at = last = at + run;
				at++;
			}
			std::size_t const literals = 2048 - last;
			packed.push_back(char(std::min<std::size_t>(literals, 15) << 4));
			if (literals >= 15) lengths(literals);
			packed.append(plain, last, literals);
		}
		else
		{
			packed.resize(4096);
			z_stream stream{};
			deflateInit2(&stream, 9, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
			stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(plain.data()));
			stream.avail_in = 2048;
			stream.next_out = reinterpret_cast<Bytef *>(packed.data());
			stream.avail_out = 4096;
			deflate(&stream, Z_FINISH);
			packed.resize(4096 - stream.avail_out);
			deflateEnd(&stream);
		}
		bool const stored = packed.size() >= 2048;
		add(index, (start + body.size()) | (stored ? 0x80000000U : 0U), 4);
		body += stored ? plain : packed;
	}
	add(index, start + body.size(), 4);
	return head + index + body;
}


void try_discs()
{
	std::printf("--- serial numbers\n");
	check((find_serial("SLUS_203.12") == "SLUS-20312") && (find_serial("Gioco [sles-50330]") == "SLES-50330") && find_serial("XSLUS-203123").empty() && find_serial("ABCD-12").empty() && find_serial("").empty(), "in texts");
	std::string const disc = iso_image("SLUS_203.12"), folder = "/data/discs/";
	put(folder + "a.iso", disc);
	put(folder + "b.bin", raw_image(disc, 2352, 24));
	put(folder + "c.bin", raw_image(disc, 2352, 16));
	put(folder + "d.cso", cso_image(disc, false));
	put(folder + "e.zso", cso_image(disc, true));
	check(make_chd(g_files_root + folder + "f.chd", disc, false) && make_chd(g_files_root + folder + "g.chd", raw_image(disc, 2448, 0), true) && make_chd(g_files_root + folder + "h.chd", raw_image(disc, 2448, 24), true), "CHDs are made");
	for (char const *name : { "a.iso", "b.bin", "c.bin", "d.cso", "e.zso", "f.chd", "g.chd", "h.chd" })
	{
		std::string const serial = disc_serial(folder + name);
		check(serial == "SLUS-20312", std::string(name) + ": " + serial);
	}
	check(disc_serial("/data/discs/not there.iso").empty() && disc_serial(folder + "not there [SLUS-20312].iso") == "SLUS-20312", "a number in the file's name is enough");

	// damaged files: no answer or a right one, and nothing worse
	unsigned seed = 1;
	auto const random = [&seed] () { return (seed = seed * 1103515245U + 12345U) >> 8; };
	unsigned wrong = 0;
	for (char const *name : { "a.iso", "d.cso", "e.zso", "f.chd", "g.chd" })
	{
		std::string whole;
		read_file(folder + name, whole);
		auto const start = std::chrono::steady_clock::now();
		double worst = 0;
		for (int i = 0; i < 150; i++)
		{
			std::string broken = whole;
			if (i % 3 == 0)
				broken.resize(random() % broken.size());
			for (int j = 0; (j < 12) && !broken.empty(); j++)
				broken[random() % ((i % 2) ? std::min<std::size_t>(broken.size(), 300) : broken.size())] = char(random());
			std::string const path = folder + "broken." + file_extension(name);
			put(path, broken);
			auto const before = std::chrono::steady_clock::now();
			disc_serial(path);
			worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before).count());
			wrong++;
		}
		std::printf("      damaged %s: %.0f ms, %.0f at worst\n", name, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), worst);
		std::fflush(stdout);
		check(worst < 3000, "none takes long");
	}
	check(wrong == 750, "750 damaged images do no harm");
}


void try_watch()
{
	auto const wait = [] (watch &w, int running, std::uint64_t &now, int time) { for (int i = 0; i < time; i += 250) w.step(running, now += 250); };
	std::uint64_t now = 5000;
	{
		fake_console system;
		watch w(system, "PPSA99290");
		w.request("PPSA99921", { "/data/genplus/roms/MegaDrive/A b.md" }, true, 7, now);
		wait(w, 7, now, 1000);
		check(system.done.empty(), "service: waits for the frontend to close");
		wait(w, 0, now, 1250);
		check((system.done.size() == 1) && (system.done[0] == "PPSA99921|/data/genplus/roms/MegaDrive/A b.md"), "service: starts the emulator with the game's path");
		wait(w, 0, now, 3000);
		wait(w, 100, now, 60000);
		check(system.done.size() == 1, "service: does nothing while playing");
		wait(w, 0, now, 1500);
		check((system.done.size() == 2) && (system.done[1] == "PPSA99290") && w.idle() && (w.last() == "back") && (w.last() == "none"), "service: brings the frontend back, says so once");
	}
	{
		fake_console system;
		watch w(system, "PPSA99290");
		w.request("PPSA99921", { }, true, 7, now);
		wait(w, 0, now, 1250);
		wait(w, 100, now, 5000);
		wait(w, 55, now, 5000);
		wait(w, 0, now, 5000);
		check((system.done.size() == 1) && w.idle(), "service: leaves the user alone after they opened something else");
	}
	{
		fake_console system;
		watch w(system, "PPSA99290");
		w.request("PPSA99921", { }, false, 7, now);
		wait(w, 0, now, 1250);
		wait(w, 100, now, 5000);
		wait(w, 0, now, 5000);
		check((system.done.size() == 1) && w.idle(), "service: does not come back when told not to");
	}
	{
		fake_console system;
		system.next = int(0x80940031);
		watch w(system, "PPSA99290");
		w.request("PPSA99921", { }, true, 7, now);
		wait(w, 0, now, 1250);
		check((system.done.size() == 2) && (system.done[1] == "PPSA99290") && (w.last() == "failed 0x80940031"), "service: a refused start brings back the frontend with the code");
	}
	{
		fake_console system;
		watch w(system, "PPSA99290");
		w.request("PPSA99921", { }, true, 7, now);
		wait(w, 7, now, 5000);
		check((system.done.size() == 1) && (system.done[0] == "stop 7"), "service: closes a frontend that does not close, once");
		wait(w, 0, now, 1250);
		check((system.done.size() == 2) && (system.done[1] == "PPSA99921"), "service: then starts the emulator");
		wait(w, 0, now, 26000);
		check((system.done.size() == 3) && (w.last() == "failed 0xffffffff"), "service: an emulator that never shows up counts as failed");
	}
	{
		fake_console system;
		watch w(system, "PPSA99290");
		w.request("PPSA99203", { }, true, 7, now, 4000);
		wait(w, 0, now, 1250);
		wait(w, 100, now, 5000);
		wait(w, 0, now, 3000);
		wait(w, 100, now, 5000);
		check(system.done.size() == 1, "service: an emulator that starts itself again is not interrupted");
		wait(w, 0, now, 4500);
		check((system.done.size() == 2) && (system.done[1] == "PPSA99290"), "service: and the frontend is back when it ends");
	}
	question const asked = question::read("PROSPEROFRONT 1\nLAUNCH PPSA99921 1\nARG /data/a b.md\nARG -x\n\n");
	check((asked.version == "1") && (asked.what == "LAUNCH") && (asked.words == std::vector<std::string>{ "PPSA99921", "1" }) && (asked.arguments == std::vector<std::string>{ "/data/a b.md", "-x" }), "service: understands a start");
	check(question::read("GET / HTTP/1.1\n\n").version.empty() && question::read("").version.empty(), "service: ignores what is not for it");
	check(is_title_id("PPSA99921") && !is_title_id("PPSA9992") && !is_title_id("../../../"), "service: title IDs");
}

} // anonymous namespace

void log_line(char const *format, ...)
{
	std::lock_guard<std::mutex> guard(g_lock);
	va_list values;
	va_start(values, format);
	std::printf("      log: ");
	std::vprintf(format, values);
	std::printf("\n");
	va_end(values);
}

namespace {

// a PARAM.SFO with two values
std::string sfo(std::string const &id)
{
	auto const u32 = [] (unsigned value) { return std::string{ char(value), char(value >> 8), char(value >> 16), char(value >> 24) }; };
	auto const entry = [&u32] (unsigned name, unsigned size, unsigned at) { return std::string{ char(name), 0, 4, 2 } + u32(size) + u32(size) + u32(at); };
	std::string const names("TITLE\0TITLE_ID\0\0", 16);
	return std::string("\0PSF\1\1\0\0", 8) + u32(52) + u32(68) + u32(2) + entry(0, 5, 0) + entry(6, 10, 8) + names + std::string("Nome\0\0\0\0", 8) + id + '\0';
}


void try_ps3(std::string const &home, app_files const &files, std::string const &screens)
{
	std::printf("--- PlayStation 3\n");
	std::string const root = "/data/homebrew/PPSA99303/rpcs3";
	std::string disc(40000, '\0');
	disc.replace(2048, 12, "PlayStation3");
	disc.replace(2064, 10, "BLES-00932");
	put(root + "/games/Un disco (Europe).iso", disc);
	put(root + "/games/God of War-[BCES00510]/PS3_GAME/PARAM.SFO", sfo("BCES00510"));
	put(root + "/games/God of War-[BCES00510]/PS3_GAME/USRDIR/movie.iso", disc);
	put(root + "/games/dentro/Troppo in fondo.iso", disc);
	put("/data/PS3ISO/Terzo.iso", disc);
	put("/mnt/usb4/GAMES/Quarto.iso", disc);
	put("/mnt/usb4/games/Quarto.iso", disc);            // the same folder, where case does not matter
	put("/mnt/usb4/GAMES/Del due.iso", iso_image("SLUS_203.12"));
	put("/mnt/usb4/games/Del due.iso", iso_image("SLUS_203.12"));
	check(is_ps3_disc("/data/PS3ISO/Terzo.iso") && !is_ps3_disc("/mnt/usb4/games/Del due.iso"), "PlayStation 2 and 3 discs are told apart");
	check((disc_serial("/data/PS3ISO/Terzo.iso") == "BLES-00932") && (disc_serial(root + "/games/God of War-[BCES00510]") == "BCES-00510"), "serial numbers of a disc and of a folder");
	{
		player p(home, files, true, screens);
		p.wait_scan();
		check(p.go("ps3") && (p.front.systems().selected()->games == 4), "PlayStation 3: four games: " + std::to_string(p.front.systems().selected() ? p.front.systems().selected()->games : 0));
		unsigned second = 0, wrong = 0;
		for (library_game const &entry : p.front.found().games)
		{
			second += (entry.path.find("/mnt/usb4/") == 0) && (p.front.found().emulators[entry.emulator].id == "ps5sx2");
			wrong += (entry.path.find("Quarto") != std::string::npos) && (p.front.found().emulators[entry.emulator].id != "ps5sx3");
		}
		check((second == 1) && !wrong, "a folder two emulators share");
		p.save("30_ps3");
		p.press(front_ui::CROSS);
		check(p.pick("God of War"), "a game that is a folder, without its number");
		check(p.pick("Un disco"), "a disc image");
		p.save("31_ps3_list");
		std::string kept, note;
		check(read_file(home + "/media/ps3/box/Un disco (Europe).png", kept) && (kept == g_picture), "has its cover");
		p.press(front_ui::CROSS);
		check(!is_file(root + "/logs/disc-launch.txt"), "nothing is written before PS5SX3 has made its folders");
		make_folder(root + "/logs");
		p.front.report_failure("PS5SX3", "x");
		p.press(front_ui::CIRCLE);
		p.last = app::action::NONE;
		p.pick("Un disco");
		p.press(front_ui::CROSS);
		check((p.last == app::action::LAUNCH) && (p.front.launch().title == "PPSA99303") && p.front.launch().arguments.empty(), "PS5SX3 starts");
		check(read_file(root + "/logs/disc-launch.txt", note) && (note == "Un disco (Europe).iso\nBLES00932\nUn disco\n" + root + "/games/\n"), "and reads which game, as its helper would write it");
		p.front.report_failure("PS5SX3", "x");
		check(!is_file(root + "/logs/disc-launch.txt"), "a refused start leaves no note behind");
	}

	// the user has moved PS5SX3's data to a drive
	put("/mnt/usb5/mio/rpcs3/games/Sul disco.iso", disc);
	make_folder("/mnt/usb5/mio/rpcs3/logs");
	put("/data/homebrew/PPSA99303/rpcs3-location.txt", "# PS5SX3\nid=abc\nwhere=/mnt/usb5/mio/rpcs3/\n");
	{
		player p(home, files, true, screens);
		p.wait_scan();
		p.go("ps3");
		p.press(front_ui::CROSS);
		check(p.pick("Sul disco") && !p.pick("Un disco"), "the folder PS5SX3's data was moved to");
		p.pick("Sul disco");
		p.press(front_ui::CROSS);
		check(is_file("/mnt/usb5/mio/rpcs3/logs/disc-launch.txt"), "and its note goes there");
	}
	remove_file("/mnt/usb4/GAMES/Del due.iso");
	remove_file("/mnt/usb4/games/Del due.iso");
}


void try_themes(std::string const &home, app_files const &files, std::string const &screens)
{
	std::printf("--- themes\n");
	std::string const icon = "/user/appmeta/PPSA99290/icon0.png", other = "/user/app/PPSA99290/icon0.png", mine = home + "/themes/mine/", settings = home + "/settings.txt";
	put(icon, files.icon);
	auto const now = [] (std::string const &path) { std::string data; read_file(path, data); return data; };
	auto const choose = [&home, &settings] (std::string const &id) { put(settings, "download=1\nicon=1\ntheme=" + id + "\n"); remove_file(home + "/theme.trying"); };

	// every one that comes with the title is right
	theme_list const list(home, files.themes);
	check(list.names().size() == 5, "five themes come with the title");
	for (auto const &[id, name] : list.names())
	{
		std::shared_ptr<theme const> const t = list.load(id);
		check(t->problems.empty() && (t->icon.empty() == (id == "3d")) && (t->skin.accent || t->stage), "theme " + id + ": " + name + (t->problems.empty() ? "" : ", " + t->problems.front()));
	}

	// picked in the options, one after the other, then none again
	choose("");
	{
		player p(home, files, true, screens);
		p.wait_scan();
		p.go("megadrive");
		p.press(front_ui::OPTIONS);
		p.press(front_ui::DOWN, 3);
		for (auto const &[id, name] : list.names())
		{
			p.press(front_ui::RIGHT);
			check((front_draw::skin.accent == list.load(id)->skin.accent) && (now(settings).find("theme=" + id + "\n") != std::string::npos), "options: " + id);
			if (id == "neon")
				p.save("40_options_theme");
		}
		check(now(icon) == files.icon, "the icon waits for the options to close");
		p.press(front_ui::RIGHT);
		check(!front_draw::skin.accent && (now(settings).find("theme=\n") != std::string::npos), "options: none again");
		p.press(front_ui::LEFT);
		std::string const last = list.names().back().first;
		check(front_draw::skin.accent == list.load(last)->skin.accent, "options: left goes back");
		p.press(front_ui::CIRCLE);
		p.idle(2);
		check((now(icon) == files.themes.at(last + "/icon0.png")) && !is_file(other), "the icon is the theme's, and only where there was one");
		p.save("41_icon_changed");
		p.press(front_ui::CROSS);
		p.press(front_ui::OPTIONS);
		p.press(front_ui::DOWN, 4);
		p.press(front_ui::CROSS);
		p.press(front_ui::CIRCLE);
		p.idle(2);
		check(now(icon) == files.icon, "without the theme's icon, the title's own is back");
	}
	for (auto const &[id, name] : list.names())
	{
		choose(id);
		player p(home, files, true, screens);
		p.wait_scan();
		p.go("megadrive");
		p.save("42_" + id);
		check(is_file(home + "/theme.trying"), id + ": on trial at first");
		p.press(front_ui::CROSS);
		p.save("43_" + id + "_list");
		check(!is_file(home + "/theme.trying"), id + ": trusted after a while");
	}

	// the user's own, with everything in it
	std::string const start = "\xef\xbb\xbf[Theme]\r\nname = Il mio\r\nlogo = LA MIA SALA\r\n";
	put(mine + "theme.ini", start + "corners = 150\r\n[colors]\naccent = #20c0a0\n[system megadrive]\nlabel = GENESIS\ncolor = #ff0000\n[backgrounds]\ncolors = #203050; #000000\n");
	put(mine + "logo.png", files.icon);
	put(mine + "icon0.png", encode_png(*decode_image(files.icon)));
	put(mine + "icons/snes.png", files.icon);
	put(mine + "buttons/cross.png", files.icon);
	choose("mine");
	{
		player p(home, files, true, screens);
		p.wait_scan();
		check(p.go("megadrive") && (p.front.systems().selected()->label == "GENESIS"), "the user's theme: label");
		check((front_draw::skin.accent == front_draw::rgb(0x20c0a0)) && front_draw::skin.logo_picture && front_draw::skin.button_pictures[0] && !front_draw::skin.button_pictures[1], "the user's theme: colours and pictures");
		std::shared_ptr<front_image const> const written = decode_image(now(icon));
		check(written && (written->width == 512) && (written->pixels == decode_image(files.icon)->pixels) && (now(icon) != files.icon), "the user's theme: icon, the same after our own encoder");
		p.save("44_mine");
	}

	// wrong in every way: told, and nothing breaks
	put(mine + "theme.ini", start + "corners = many\nnonsense\n[colors]\ntext = red\naccent = #12345\n[what]\na = b\n");
	put(mine + "logo.png", "not a picture");
	put(mine + "icon0.png", files.icon.substr(0, 200));
	put(mine + "regular.ttf", "not a font");
	choose("mine");
	{
		player p(home, files, true, screens);
		p.wait_scan();
		std::shared_ptr<theme const> const t = theme_list(home, files.themes).load("mine");
		for (std::string const &problem : t->problems)
			std::printf("      %s\n", problem.c_str());
		check(t->problems.size() == 7, "a wrong theme: seven problems");
		check(!front_draw::skin.logo_picture && (front_draw::skin.text == front_draw::rgb(0xffffff)), "a wrong theme: the usual look");
		check(now(icon) == files.icon, "a wrong theme: the usual icon");
		p.save("45_wrong");
	}

	// one that brought the frontend down is left out once
	choose("neon");
	put(home + "/theme.trying", "neon");
	{
		player p(home, files, true, screens);
		check(!front_draw::skin.accent && !is_file(home + "/theme.trying") && (now(settings).find("theme=\n") != std::string::npos), "a theme it did not survive is left out");
		p.wait_scan();
		p.save("46_left_out");
	}
	choose("removed");
	{
		player p(home, files, true, screens);
		p.wait_scan();
		check(!front_draw::skin.accent && p.front.systems().selected(), "a theme that is gone: the usual look");
	}
	remove_file(settings);
}

// two emulators and some games
void put_games()
{
	for (char const *title : { "PPSA99289", "PPSA99921" })
		put(std::string("/user/app/") + title + "/eboot.bin");
	std::string const md = "/data/genplus/roms/MegaDrive/";
	for (char const *name : { "Sonic The Hedgehog (USA, Europe).md", "Tom & Jerry (USA).md", "Streets of Rage 2 (Japan) (Beta).gen", "Golden Axe (World) (Rev A).md", "Ecco the Dolphin (Europe).md",
			"Comix Zone (USA).md", "Gunstar Heroes (Europe).md", "Phantasy Star IV (USA).md", "Shinobi III - Return of the Ninja Master (USA).md", "Vectorman (USA, Europe).md", "leggimi.txt", "._Hidden.md" })
		put(md + name);
	put("/data/genplus/roms/SegaCD/Sonic CD (Europe)/Sonic CD (Europe).cue", "FILE \"Sonic CD (Europe) (Track 1).bin\" BINARY\n");
	put("/data/genplus/roms/SegaCD/Sonic CD (Europe)/Sonic CD (Europe) (Track 1).bin");
	put("/data/genplus/roms/GameGear/Columns (World).zip", zip_with("Columns (World).gg"));
	put("/data/genplus/roms/Loose (USA).zip", zip_with("Loose (USA).sms"));
	put("/mnt/usb1/genplus/roms/MasterSystem/Alex Kidd in Miracle World (USA, Europe).sms");
	put("/data/roms/pacman.zip", zip_with("pacman.6e"));
	put("/data/mame/roms/kinst.zip", zip_with("x"));
	put("/data/mame/roms/mslug.zip", zip_with("x"));
	put("/data/mame/roms/neogeo.zip", zip_with("x"));
	put("/data/mame/roms/sf2.zip", zip_with("x"));
	put("/data/mame/roms/unknownset.zip", zip_with("x"));
}


void try_videos()
{
	std::printf("--- videos\n");
	auto const wait =
			[] (video_player &player, auto const &until)
			{
				for (int i = 0; i < 400; i++)
				{
					if (until(player.now()))
						return true;
					std::this_thread::sleep_for(std::chrono::milliseconds(5));
				}
				return false;
			};
	auto const good = std::make_shared<std::string const>(make_mp4(12));
	{
		video_player player;
		player.play("ours", good);
		check(wait(player, [] (video_player::view const &v) { return bool(v.image); }), "a video is shown");
		video_player::view const first = player.now();
		check(first.image && (first.image->width == 64) && (first.image->height == 48) && (first.ratio > 1.3f) && (first.ratio < 1.4f), "in its own size");
		// every picture is of one grey, lighter than the one before
		std::uint32_t const level = first.image ? (first.image->pixels[0] & 255) : 0;
		check(wait(player, [level] (video_player::view const &v) { return v.image && ((v.image->pixels[0] & 255) > level + 20); }), "it moves");
		check(wait(player, [level] (video_player::view const &v) { return v.image && ((v.image->pixels[0] & 255) <= level + 5); }), "and starts again at the end");
		player.play("nothing", nullptr);
		check(!player.now().image, "until it is stopped");
		player.play("not one", std::make_shared<std::string const>("not a video"));
		check(wait(player, [] (video_player::view const &v) { return v.failed; }), "what is not a video is refused");
		player.play("ours again", good);
		check(wait(player, [] (video_player::view const &v) { return bool(v.image); }), "and the next one is shown");
	}
	{
		// cut short or damaged: whatever is shown, nothing breaks
		video_player player;
		unsigned seed = 1;
		for (int i = 0; i < 120; i++)
		{
			std::string data = *good;
			if (i % 3 == 0)
				data.resize(data.size() * unsigned(i + 1) / 121);
			else
				for (int k = 0; k < 6; k++)
				{
					seed = seed * 1103515245U + 12345U;
					data[(seed >> 8) % ((i % 3 == 1) ? 900 : data.size())] = char(seed >> 20);
				}
			player.play("damaged", std::make_shared<std::string const>(std::move(data)));
			std::this_thread::sleep_for(std::chrono::milliseconds(8));
			player.now();
		}
		player.play("ours", good);
		check(wait(player, [] (video_player::view const &v) { return bool(v.image); }), "120 damaged videos do no harm");
	}
}


// a photograph of a cabinet: dark, with a waist, on black; [whole] ends in a
// corner, the others where the photograph does
front_image cabinet_photo(bool whole)
{
	front_image photo;
	photo.width = 300;
	photo.height = whole ? 560 : 480;
	photo.pixels.assign(std::size_t(photo.width) * photo.height, 0xff000000U);
	for (int y = 20; y < photo.height - (whole ? 10 : 0); y++)
	{
		int const in = ((y > 100) && (y < 220)) ? 14 : 0, up = whole ? std::max(y - 460, 0) : 0;
		for (int x = 50 + in + up; x < 250 - in - up; x++)
			// a part as black as what is around it
			photo.pixels[std::size_t(y) * photo.width + x] = ((x > 238) && (y > 300) && (y < 312)) ? 0xff000000U : (y < 90) ? 0xff30c0f0U : 0xff484040U;
	}
	return photo;
}


void try_cabinets()
{
	std::printf("--- cabinets\n");
	auto const wide_at =
			[] (front_image const &image, int y)
			{
				int count = 0;
				for (int x = 0; x < image.width; x++)
					count += (image.pixels[std::size_t(y) * image.width + x] >> 24) > 200;
				return count;
			};
	auto const whole = cut_cabinet(cabinet_photo(true)), part = cut_cabinet(cabinet_photo(false));
	check(whole && part, "cut out of their photographs");
	if (!whole || !part)
		return;
	check(std::abs(whole->height - 530) < 12, "a whole one stays as it is");
	check(wide_at(*whole, whole->height - 4) < 60, "with its corner at the bottom");
	check((part->height > 500) && (part->height < 460 * 1.33), "one without its feet gets them: " + std::to_string(part->height));
	check(wide_at(*part, part->height - 6) > 170, "as wide as it was");
	check(wide_at(*part, 286) > 185, "a dent in the dark is filled");
	check(wide_at(*part, 140) < 180, "its waist is not");

	// one that nobody photographed gets what there is of its game: two monitors
	// side by side, with a red name in each
	auto const title = std::make_shared<front_image>();
	title->width = 1280;
	title->height = 248;
	title->pixels.assign(std::size_t(title->width) * title->height, 0xff000000U);
	for (int y = 60; y < 120; y++)
		for (int x = 0; x < title->width; x++)
			if ((x % 640 > 160) && (x % 640 < 480))
				title->pixels[std::size_t(y) * title->width + x] = 0xff2020ffU;
	auto const leaflet = std::make_shared<front_image>();
	leaflet->width = 300;
	leaflet->height = 420;
	leaflet->pixels.assign(300 * 420, 0xff20d040U);
	front_image square;
	square.width = square.height = 64;
	square.pixels.assign(64 * 64, 0xff404040U);
	cabinet_parts parts;
	parts.screen = parts.logo = title;
	parts.flyer = leaflet;
	parts.side = parts.side_back = std::make_shared<texture>(square);
	auto const ours = make_cabinet(parts, "A game");
	check(ours && ours->front && (ours->front->width() < 640) && (std::abs(ours->front->ratio() - 3.55f * (640 / 248.0f) / (4 / 3.0f)) < 0.4f), "the name of the game is cut out of its title screen");
	texture::level const &name = ours->front->at(0);
	check((name.pixels[std::size_t(name.height / 2) * name.width + name.width / 2] & 255) > 200, "and is in the middle of the marquee");
	check(ours->back->width() == 640, "one of its two monitors is on the cabinet");
	check(ours->side && (((ours->side->at(0).pixels[32 * 64 + 32] >> 8) & 255) > 180), "its leaflet is on the sides");
	check(make_cabinet({ }, "Nothing") && !make_cabinet({ }, "Nothing")->side, "one of which nothing is known stands all the same");

	// a better one that is on its way is not put aside
	workshop shop;
	std::atomic<bool> go{ false };
	auto const picture = cabinet_photo(true);
	shop.get("x", 0, [] () { return make_cabinet({ }, "x"); });
	shop.get("x", 1, [&go, &picture] () { while (!go) std::this_thread::yield(); return make_photo(picture); });
	check(shop.busy("x") && !shop.busy("y"), "it is known that more is being made");
	go = true;
	for (int i = 0; (i < 400) && shop.busy("x"); i++)
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	std::shared_ptr<model const> const made = shop.get("x", 0, nullptr);
	check(!shop.busy("x") && made && (made->what == model::kind::PHOTO), "and then it is there");
}


// a server that hangs up now and then, and what was put down as missing
void try_network(std::string const &home)
{
	std::printf("--- a bad connection\n");
	std::map<std::string, int> tries;
	{
		std::lock_guard<std::mutex> guard(g_lock);
		g_hang_up = &tries;
	}
	{
		std::string const media = home + "/media/mame/";
		front_game game;
		game.rom = game.file = "shaky";
		game.art = "mame";
		put(media + "snap/shaky.png", "");
		put(media + "info/shaky_en.json", "<html>busy</html>");
		pictures source(home, false, &fetch);
		auto const until =
				[&source, &game] (front_shot shot, auto const &done)
				{
					for (int i = 0; i < 1600; i++)
					{
						front_card const card = source.get(game, shot, 64, 64);
						source.end_frame();
						if (done(card))
							return true;
						std::this_thread::sleep_for(std::chrono::milliseconds(5));
					}
					return false;
				};
		check(until(front_shot::INGAME, [] (front_card const &c) { return bool(c.image); }), "a picture arrives at the third attempt");
		std::string kept;
		check(read_file(media + "snap/shaky.png", kept) && (kept.size() > 100), "in place of the empty file of before");
		check(until(front_shot::CABINET, [] (front_card const &c) { return c.state == front_card::picture::MISSING; }), "what the server does not have is missing");
		check(read_file(media + "cabinet/shaky.png", kept) && (kept == "-"), "and is not asked for again");

		// a neighbour's video, ahead of time
		front_game beside = game;
		beside.rom = beside.file = "beside";
		for (int i = 0; (i < 1600) && !is_file(media + "video/beside.mp4"); i++)
		{
			source.expect_video(beside);
			source.end_frame();
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
		check(read_file(media + "video/beside.mp4", kept) && (kept == make_mp4(20)), "the next game's video is there before it is needed");
	}
	std::lock_guard<std::mutex> guard(g_lock);
	g_hang_up = nullptr;
}


void try_stage(std::string const &home, app_files const &files, std::string const &screens)
{
	std::printf("--- the 3D theme\n");
	std::string const settings = home + "/settings.txt", md = home + "/media/megadrive/", mame = home + "/media/mame/";
	put(settings, "download=1\nicon=0\ntheme=3d\n");
	std::string const mine = make_mp4(16);
	put(md + "video/Sonic The Hedgehog (USA, Europe).mp4", mine);
	{
		player p(home, files, false, screens);
		if (p.front.scene())
			p.front.scene()->hold(true);
		p.wait_scan();
		p.go("megadrive");
		p.save("49_3d_english");
	}
	{
		player p(home, files, true, screens);
		check(p.front.scene(), "there is a stage");
		if (!p.front.scene())
			return;
		p.front.scene()->hold(true);
		p.save("50_3d_searching");
		p.wait_scan();
		p.go("megadrive");
		p.save("51_3d_system");
		p.go("arcade");
		p.save("52_3d_arcade");
		p.go("@all");
		p.save("53_3d_all");
		check(p.go("@recent"), "played lately, in 3D");
		p.save("54_3d_recent");

		p.go("megadrive");
		p.press(front_ui::CROSS);
		check(p.front.in_games() && p.pick("Sonic The Hedgehog"), "a list in 3D");
		{
			// put in order beforehand or while it opens, it is the same
			auto const all = [&p] () { std::string names; for (unsigned i = 0; i < p.front.games().listed(); i++) names += p.front.games().listed(i).key() + "\n"; return names; };
			std::string const slowly = all();
			p.press(front_ui::CIRCLE);
			for (int i = 0; i < 60; i++)
				p.front.update(0, p.now += 16);
			p.press(front_ui::CROSS);
			check(!slowly.empty() && (all() == slowly) && p.front.games().selected() && (p.front.games().selected()->title.find("Sonic The Hedgehog") == 0), "opened again, the same list at the same game");
			p.press(front_ui::CIRCLE);
			p.press(front_ui::RIGHT);
			p.press(front_ui::LEFT);
			p.press(front_ui::CROSS);
			check(all() == slowly, "and in a hurry too");
		}
		p.save("55_3d_list");
		check(p.front.scene()->playing(), "the user's own video is on the wall");
		p.press(front_ui::SQUARE);
		check(p.front.games().turned(), "SQUARE turns the box");
		p.save("56_3d_back");
		p.press(front_ui::DOWN);
		check(!p.front.games().turned(), "the next one faces us");
		p.save("57_3d_next");
		check(!p.front.scene()->playing(), "and has no video");
		p.press(front_ui::LEFT);
		p.save("58_3d_filters");
		p.press(front_ui::CIRCLE);
		p.press(front_ui::TRIANGLE);
		p.save("59_3d_search");
		p.press(front_ui::CIRCLE);

		p.pick("Sonic The Hedgehog");
		p.last = app::action::NONE;
		p.press(front_ui::CROSS);
		check(p.last == app::action::NONE, "a game does not start at once");
		p.save("60_3d_start");
		for (int i = 0; (i < 200) && (p.last == app::action::NONE); i++)
			p.last = p.front.update(0, p.now += 16);
		check((p.last == app::action::NONE) || (p.last == app::action::LAUNCH), "the flight ends");
		check(!p.front.launch().title.empty() && (p.front.launch().title == "PPSA99921"), "with the game starting");
	}
	{
		// ArcadeDB's, downloaded once and kept
		remove_file(mame + "info/sf2_it.json");
		player p(home, files, true, screens);
		p.wait_scan();
		p.front.scene()->hold(true);
		p.go("cps");
		p.press(front_ui::CROSS);
		std::string kept;
		for (int i = 0; (i < 12) && !p.front.scene()->playing(); i++)
			p.save("61_3d_arcade_video");
		check(p.front.scene()->playing(), "an arcade game's video is downloaded and played");
		check(read_file(mame + "video/sf2.mp4", kept) && (kept == make_mp4(20)), "and kept");
		p.press(front_ui::SQUARE);
		check(!p.front.games().turned(), "a cabinet is not a box");
		p.press(front_ui::CIRCLE);

		// without videos, and back to a theme without a stage
		p.press(front_ui::OPTIONS);
		p.press(front_ui::DOWN, 5);
		p.save("62_3d_options");
		p.press(front_ui::CROSS);
		std::string text;
		check(read_file(settings, text) && (text.find("videos=0") != std::string::npos), "videos can be turned off");
		p.press(front_ui::UP, 2);
		p.press(front_ui::RIGHT);
		check(!p.front.scene(), "the next theme has no stage");
		p.save("63_after_3d");
		p.press(front_ui::LEFT);
		check(p.front.scene(), "and the one before has");
		p.press(front_ui::CIRCLE);
		p.press(front_ui::CROSS);
		p.save("64_3d_no_video");
		check(!p.front.scene()->playing(), "no video when they are off");
	}
	remove_file(settings);
}

} // anonymous namespace

int main(int argc, char *argv[])
{
	if (argc < 5)
		return 2;
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	std::string const root = argv[1], source = argv[2], screens = (argc > 5) ? argv[5] : "";
	std::string const backgrounds = argv[4];

	app_files files;
	for (file_entry const &entry : list_folder(source + "/emulators"))
		read_file(source + "/emulators/" + entry.name, files.emulators[entry.name]);
	for (file_entry const &entry : list_folder(backgrounds))
		if ((file_extension(entry.name) == "jpg") || (file_extension(entry.name) == "png"))
			read_file(backgrounds + "/" + entry.name, files.backgrounds[file_stem(entry.name)]);
	for (file_entry const &entry : list_folder(source + "/consoles"))
		read_file(source + "/consoles/" + entry.name, files.consoles[file_stem(entry.name)]);
	files.mame = slurp(argv[3]);
	files.icon = slurp(source + "/sce_sys/icon0.png");
	for (file_entry const &folder : list_folder(source + "/themes"))
		for (file_entry const &entry : list_folder(source + "/themes/" + folder.name))
			read_file(source + "/themes/" + folder.name + "/" + entry.name, files.themes[folder.name + "/" + entry.name]);
	g_picture = slurp(source + "/sce_sys/icon0.png");
	check((files.emulators.size() == 9) && !files.mame.empty() && !g_picture.empty(), "the title's files are there");

	for (bool const italian : { false, true })
	{
		library names;
		for (auto const &[name, text] : files.emulators)
			read_definition(names, text, name);
		finish_definitions(names, italian);
		auto const is = [&names] (std::string const &id, std::string const &name) { return std::any_of(names.systems.begin(), names.systems.end(), [&] (system_info const &s) { return (s.id == id) && (s.name == name); }); };
		check(is("lcd", italian ? "Portatili LCD" : "LCD handhelds") && is("mamehome", italian ? "Console e computer" : "Consoles and computers") && is("megadrive", "Mega Drive / Genesis"),
				italian ? "the names of the systems in Italian" : "the names of the systems in English");
	}

	std::string const part = (argc > 6) ? argv[6] : "";
	if (part != "looks")
	{
		try_names();
		try_watch();
	}
	if (part != "rest")
	{
		try_videos();
		try_cabinets();
	}

	g_files_root = root;
	std::string const home = "/data/prosperofront";
	if (part == "looks")
	{
		put_games();
		{
			player p(home, files, true, "");
			check(p.front.scene(), "the first time, it is in 3D");
			p.wait_scan();
			p.go("arcade");
			p.press(front_ui::CROSS);
			p.press(front_ui::CROSS);
			p.press(0, 60);                 // the picture flies away first
			p.press(front_ui::CIRCLE);
			p.go("megadrive");
			p.press(front_ui::CROSS);
			p.pick("Sonic The Hedgehog");
			p.last = app::action::NONE;
			p.press(front_ui::CROSS);
			for (int i = 0; (i < 200) && (p.last != app::action::LAUNCH); i++)
				p.last = p.front.update(0, p.now += 16);
			check(p.last == app::action::LAUNCH, "something was played");
		}
		try_themes(home, files, screens);
		try_stage(home, files, screens);
		try_network(home);
		std::printf("%d failed\n", g_failed);
		return g_failed != 0;
	}

	put(home + "/settings.txt", "theme=\n");  // these are about the flat screens
	std::printf("--- nothing on the console\n");
	{
		player p(home, files, true, screens);
		p.wait_scan();
		for (std::string const &problem : p.front.found().problems)
			check(false, "definitions: " + problem);
		check(std::none_of(p.front.found().games.begin(), p.front.found().games.end(), [] (library_game const &entry) { return entry.game.roms == front_roms::PRESENT; }), "no games that can be played");
		check(!p.go("@all") && !p.go("@recent"), "no lists without games");
		check(!p.front.systems().selected(), "no systems at all");
		p.save("01_no_games");
		p.press(front_ui::CROSS);
		p.press(front_ui::TRIANGLE);
		p.press(front_ui::RIGHT);
		check(!p.front.in_games(), "nothing to open");
		p.press(front_ui::OPTIONS);
		p.press(front_ui::DOWN, 5);
		p.press(front_ui::CROSS);
		check(p.front.scanning(), "OPTIONS looks for games again");
		p.wait_scan();
	}

	std::printf("--- two emulators and some games\n");
	std::string const md = "/data/genplus/roms/MegaDrive/";
	put_games();
	{
		auto const start = std::chrono::steady_clock::now();
		player p(home, files, true, screens);
		p.wait_scan();
		std::printf("      ready in %.0f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
		for (library_game const &entry : p.front.found().games)
			if (entry.game.roms == front_roms::PRESENT)
				std::printf("      %s: %s [%s] [%s] %s\n", entry.game.key().c_str(), entry.game.title.c_str(), entry.game.region.c_str(), entry.game.edition.c_str(), entry.path.c_str());
		check(p.go("megadrive") && (p.front.systems().selected()->games == 10) && p.front.systems().selected()->installed, "Mega Drive: 10 games, installed");
		p.save("03_megadrive");
		check(p.go("segacd") && (p.front.systems().selected()->games == 1), "Sega CD: the .cue, not its tracks");
		p.save("04_segacd");
		check(p.go("mastersystem") && (p.front.systems().selected()->games == 2), "Master System: one on USB, one zip outside the folders");
		p.save("05_mastersystem");
		check(p.go("gamegear") && (p.front.systems().selected()->games == 1), "Game Gear: a zip");
		p.save("06_gamegear");
		check(p.go("neogeo") && (p.front.systems().selected()->games == 1), "Neo Geo: mslug, not its BIOS");
		p.save("07_neogeo");
		check(p.go("cps") && (p.front.systems().selected()->games == 1), "CPS: sf2");
		p.save("08_cps");
		check(p.go("arcade") && (p.front.systems().selected()->games == 4), "Arcade: four games");
		p.save("09_arcade");
		for (char const *empty : { "snes", "sg1000", "naomi", "lcd", "mamehome", "fbneo" })
			check(!p.go(empty), std::string("no games, not shown: ") + empty);
		check(p.go("@all") && (p.front.systems().selected()->games == 18), "everything: " + std::to_string(p.front.systems().selected() ? p.front.systems().selected()->games : 0));

		p.go("megadrive");
		p.press(front_ui::CROSS);
		check(p.front.in_games() && (p.front.games().listed() == 10), "the list has 10 games");
		check(p.pick("Sonic The Hedgehog"), "Sonic is there");
		p.save("10_list");
		{
			std::lock_guard<std::mutex> guard(g_lock);
			check(std::any_of(g_asked.begin(), g_asked.end(), [] (std::string const &url) { return url == "https://raw.githubusercontent.com/libretro-thumbnails/Sega_-_Mega_Drive_-_Genesis/master/Named_Boxarts/Sonic%20The%20Hedgehog%20%28USA%2C%20Europe%29.png"; }), "its cover was asked for");
		}
		check(is_file(home + "/media/megadrive/box/Sonic The Hedgehog (USA, Europe).png"), "and kept");
		p.press(front_ui::OPTIONS);
		check(p.front.games().selected()->favourite, "a favourite");
		p.pick("Tom & Jerry");
		p.save("11_link");
		std::string kept;
		check(read_file(home + "/media/megadrive/box/Tom & Jerry (USA).png", kept) && (kept == g_picture), "a cover that is a link is followed");
		p.press(front_ui::LEFT);
		p.press(front_ui::DOWN);
		p.save("12_filters");
		p.press(front_ui::CROSS);
		p.save("12_regions");
		p.press(front_ui::DOWN);
		p.press(front_ui::CROSS);
		check((p.front.games().listed() > 0) && (p.front.games().listed() < 10), "the region filter leaves " + std::to_string(p.front.games().listed()) + ": " + p.front.games().filters());
		p.press(front_ui::SQUARE);
		p.press(front_ui::CIRCLE);
		check(p.front.games().listed() == 10, "SQUARE takes the filters away");
		p.pick("Sonic The Hedgehog");
		p.press(front_ui::CROSS);
		check(p.last == app::action::LAUNCH, "Sonic starts");
		launch_request const &request = p.front.launch();
		check((request.title == "PPSA99921") && (request.arguments == std::vector<std::string>{ md + "Sonic The Hedgehog (USA, Europe).md" }) && request.come_back, "with Genesis Plus GX and the whole path");
		p.save("13_launching");
	}

	std::printf("--- games copied while it is open\n");
	std::string state;
	read_file(home + "/state.txt", state);
	{
		player p(home, files, true, screens);
		p.front.watch_every(40);
		p.wait_scan();
		auto const wait =
				[&p] (auto const &until, int most = 200)
				{
					for (int i = 0; (i < most) && !until(); i++)
					{
						std::this_thread::sleep_for(std::chrono::milliseconds(10));
						p.idle();
					}
					return until();
				};
		auto const games = [&p] (char const *id) { system_tile const *const tile = p.go(id) ? p.front.systems().selected() : nullptr; return tile ? tile->games : 0; };
		auto const there = [&p] (std::string const &key) { return std::any_of(p.front.found().games.begin(), p.front.found().games.end(), [&key] (library_game const &entry) { return (entry.game.roms == front_roms::PRESENT) && ((entry.game.rom == key) || (entry.path == key)); }); };
		check((games("arcade") == 4) && !there("vr"), "four arcade games");
		p.press(front_ui::CROSS);
		p.pick("Pac-Man (Midway)");
		library const *const old = &p.front.found();
		check(!wait([&] { return &p.front.found() != old; }, 40), "nothing new, nothing read again");
		put("/mnt/usb0/roms/vr.zip", zip_with("x"));
		check(wait([&] { return there("vr"); }), "Virtua Racing, on a drive that had no games, is found");
		check(p.front.in_games() && p.front.games().selected() && (p.front.games().selected()->rom == "pacman"), "the list stays open, on the same game");
		check(p.pick("Virtua Racing"), "and has it");
		p.save("16_new_game");

		// neither while a name is being written, nor with a key held
		p.press(front_ui::TRIANGLE);
		put("/data/roms/galaga.zip", zip_with("x"));
		check(!wait([&] { return there("galaga"); }, 60), "nothing changes while searching");
		p.press(front_ui::CIRCLE);
		check(!there("galaga") && p.pick("Virtua Racing"), "nor while a game is being chosen");
		check(wait([&] { return there("galaga"); }), "it does afterwards");
		check(p.front.games().selected() && (p.front.games().selected()->rom == "vr"), "still on the same game");

		// a file that goes on growing
		std::string const slow = "/data/genplus/roms/Slow (USA).zip", whole = zip_with("Slow (USA).sms");
		std::string const real = g_files_root + slow;
		for (int i = 0; i < 12; i++)
		{
			std::ofstream(real, std::ios::binary | std::ios::app) << std::string(1, whole[i]);
			std::this_thread::sleep_for(std::chrono::milliseconds(25));
			p.idle(40);
		}
		check(!there(slow), "not while it is being copied");
		std::ofstream(real, std::ios::binary | std::ios::app) << whole.substr(12);
		check(wait([&] { return there(slow); }), "but when it is whole");

		// a folder with a game's name, filled later
		make_folder("/data/roms/kinst2");
		wait([] { return false; }, 40);
		put("/data/roms/kinst2/a.u98");
		check(wait([&] { return there("kinst2"); }), "a folder filled after it was made");

		// what goes away, with the list of it open
		p.press(front_ui::CIRCLE);
		check(p.go("neogeo"), "Neo Geo is there");
		p.press(front_ui::CROSS);
		check(p.front.in_games(), "open");
		remove_file("/data/mame/roms/mslug.zip");
		check(wait([&] { return !there("mslug"); }) && !p.front.in_games() && !p.go("neogeo"), "its last game goes: back to the systems, without it");
		p.save("16_systems");

		// looking for them by hand meanwhile
		put("/data/roms/dkong.zip", zip_with("x"));
		p.press(front_ui::OPTIONS);
		p.press(front_ui::DOWN, 5);
		p.press(front_ui::CROSS);
		p.wait_scan();
		check(there("dkong"), "by hand it is at once");
		put("/data/mame/roms/mslug.zip", zip_with("x"));
		check(wait([&] { return there("mslug"); }), "and goes on by itself");
		for (char const *path : { "/mnt/usb0/roms/vr.zip", "/data/roms/galaga.zip", "/data/genplus/roms/Slow (USA).zip", "/data/roms/kinst2/a.u98", "/data/roms/dkong.zip" })
			remove_file(path);
		check(wait([&] { return !there("vr") && !there("galaga") && !there("kinst2"); }, 400), "all as before");
	}
	put(home + "/state.txt", state);

	std::printf("--- back from the game\n");
	{
		player p(home, files, true, screens);
		p.front.come_back();
		p.wait_scan();
		check(p.front.in_games() && p.front.games().selected() && (p.front.games().selected()->title == "Sonic The Hedgehog"), "the list opens again on Sonic");
		check(p.front.games().selected() && p.front.games().selected()->favourite, "still a favourite");
		p.press(front_ui::CIRCLE);
		check(p.go("@recent") && (p.front.systems().selected()->games == 1), "played lately: one");
		p.save("14_recent");
		check(p.go("@favourites") && (p.front.systems().selected()->games == 1), "favourites: one");
		p.save("15_favourites");

		p.go("arcade");
		p.press(front_ui::CROSS);
		check(p.front.games().listed() >= 4, "arcade list: " + std::to_string(p.front.games().listed()));
		std::printf("      filters:\n%s", p.front.games().filters().c_str());
		check(p.pick("Pac-Man (Midway)"), "Pac-Man is there");
		p.save("16_arcade_list");

		// ProsperoArcade's video settings, which are in its own file
		std::string const ini = "/data/mame/mame.ini";
		std::string settings;
		p.press(front_ui::RIGHT);
		check(!p.front.games().browsing() && (p.front.games().settings().size() == 4) && (p.front.games().settings()[0].value == 1), "right opens the video settings, 4K without a mame.ini");
		p.press(front_ui::CIRCLE);
		check(p.front.games().browsing() && !is_file(ini), "just looking writes nothing");
		p.press(front_ui::RIGHT);
		p.press(front_ui::LEFT);
		p.press(front_ui::DOWN);
		p.press(front_ui::RIGHT);
		p.save("16_video");
		p.press(front_ui::DOWN);
		p.press(front_ui::RIGHT);
		p.press(front_ui::RIGHT);
		p.press(front_ui::DOWN);
		p.press(front_ui::RIGHT);
		p.save("16_video_bezel");
		p.press(front_ui::CIRCLE);
		check(read_file(ini, settings) && (settings == "ps5_resolution            1080p\nps5_filter                smooth\nps5_tube                  curved\nps5_bezel                 1\n"), "what is chosen goes in mame.ini");
		p.press(front_ui::CIRCLE);
		put(ini, "# mine\nskip_gameinfo 1\nps5_resolution 4k\nps5_filter rounded\n");     // changed in a game
		p.go("arcade");
		p.press(front_ui::CROSS);
		check((p.front.games().settings()[0].value == 1) && (p.front.games().settings()[1].value == 2), "what a game changed is seen");
		p.press(front_ui::RIGHT);
		p.press(front_ui::LEFT);
		p.press(front_ui::CIRCLE);
		check(read_file(ini, settings) && (settings == "# mine\nskip_gameinfo 1\nps5_resolution            1080p\nps5_filter                rounded\nps5_tube                  off\nps5_bezel                 0\n"), "the rest of mame.ini stays as it is");
		p.press(front_ui::CIRCLE);
		p.go("megadrive");
		p.press(front_ui::CROSS);
		p.press(front_ui::RIGHT);
		check(p.front.games().browsing() && p.front.games().settings().empty(), "another emulator's games have no such panel");
		p.press(front_ui::CIRCLE);
		p.go("@all");
		p.press(front_ui::CROSS);
		auto const pictures_of =
				[&p] (std::string const &title)
				{
					std::vector<front_shot> seen;
					for (bool found = p.pick(title); found && (seen.empty() || (p.front.games().shot() != seen.front())); p.press(front_ui::SQUARE))
						seen.push_back(p.front.games().shot());
					return seen;
				};
		std::vector<front_shot> const machine{ front_shot::INGAME, front_shot::TITLE, front_shot::MARQUEE, front_shot::CABINET, front_shot::FLYER };
		std::vector<front_shot> const cartridge{ front_shot::BOX, front_shot::INGAME, front_shot::TITLE };
		check(pictures_of("Pac-Man (Midway)") == machine, "among all games, an arcade game has a cabinet and no box");
		p.press(front_ui::SQUARE, 3);
		p.save("16_all_cabinet");
		check(pictures_of("Sonic The Hedgehog") == cartridge, "and a console game its box");
		p.save("16_all_box");
		p.press(front_ui::RIGHT);
		p.save("16_video_all");
		check(!p.front.games().browsing(), "the list of everything has it");
		p.press(front_ui::CIRCLE, 2);
		make_folder("/mnt/usb0/mame");
		p.go("arcade");
		p.press(front_ui::CROSS);
		check(p.front.games().settings()[0].value == 1, "ProsperoArcade's home on a USB drive comes first");
		p.press(front_ui::RIGHT);
		p.press(front_ui::LEFT);
		p.press(front_ui::CIRCLE);
		check(is_file("/mnt/usb0/mame/mame.ini"), "and is where it is written");
		check(p.pick("Pac-Man (Midway)"), "Pac-Man again");
		p.last = app::action::NONE;
		p.press(front_ui::CROSS);
		check((p.last == app::action::LAUNCH) && (p.front.launch().title == "PPSA99289") && (p.front.launch().arguments == std::vector<std::string>{ "pacman" }), "ProsperoArcade gets the set's name");
		p.front.report_failure("ProsperoArcade", "La console ha risposto 0x80940031.");
		p.save("17_failure");
		p.press(front_ui::CIRCLE, 2);
		check(!p.front.in_games(), "back after a failure");

		p.press(front_ui::TRIANGLE);
		check(p.front.in_games(), "search in everything");
		p.save("18_search");
		p.press(front_ui::CIRCLE, 2);
		p.press(front_ui::OPTIONS);
		p.save("19_options");
		p.press(front_ui::DOWN, 6);
		p.press(front_ui::CROSS);
		p.save("20_information");
		p.press(front_ui::CIRCLE);
		p.press(front_ui::OPTIONS);
		p.press(front_ui::DOWN, 7);
		p.press(front_ui::CROSS);
		p.save("20_credits_1");
		p.press(front_ui::CROSS);
		p.save("20_credits_2");
		p.press(front_ui::CROSS);
		p.save("20_credits_3");
		p.press(front_ui::CROSS);
		check(p.front.systems().browsing(), "the credits have three pages");
		p.press(front_ui::OPTIONS);
		p.press(front_ui::DOWN, 2);
		p.press(front_ui::CROSS, 2);     // Italian, English
		p.press(front_ui::CIRCLE);
		p.wait_scan();
		p.go("megadrive");
		p.save("21_english");
		p.press(front_ui::OPTIONS);
		p.press(front_ui::DOWN, 2);
		p.press(front_ui::CROSS);        // the console's again
		p.press(front_ui::CIRCLE);
		p.wait_scan();
		p.press(front_ui::CIRCLE);
		p.save("22_quit");
		p.last = app::action::NONE;
		p.press(front_ui::CROSS);
		check(p.last == app::action::EXIT, "quits");
	}

	if (part != "rest")
	{
		try_themes(home, files, screens);
		try_stage(home, files, screens);
	}
	try_ps3(home, files, screens);
	try_discs();
	std::printf("--- PlayStation 2\n");
	{
		std::string const games = "/data/PCSX2/games/";
		std::string const logs = "/data/PCSX2/logs/disc-launch.txt", top = "/data/PCSX2/disc-launch.txt";
		put("/user/app/PPSA99203/eboot.bin");
		put(games + "Un nome qualsiasi.iso", iso_image("SLUS_203.12"));
		put(games + "SLES_503.30.Grand Prix.iso", iso_image("SLES_503.30"));
		put(games + "Senza numero (Europe).iso", iso_image(""));
		put("/mnt/usb2/games/Sulla chiavetta (Japan).cso", cso_image(iso_image("SLPM_657.19"), false));
		put("/mnt/usb2/games/PPSA01234/sce_sys/param.json");
		put("/mnt/usb2/games/PPSA01234/data.iso");
		put("/mnt/usb2/games/altro/no.iso");
		put("/mnt/usb3/In cima.iso", iso_image("SCES_503.60"));
		put("/data/roms/PS2/Condiviso.iso", iso_image("SCUS_973.99"));
		put("/data/PCSX2/cache/covers/SLES-50330.jpg", g_picture);
		player p(home, files, true, screens);
		p.wait_scan();
		check(p.go("ps2") && (p.front.systems().selected()->games == 6) && p.front.systems().selected()->installed, "PlayStation 2: six games, none from a PS5 title: " + std::to_string(p.front.systems().selected() ? p.front.systems().selected()->games : 0));
		p.save("25_ps2");
		p.press(front_ui::CROSS);
		check(p.pick("Un nome qualsiasi"), "a disc with any name");
		p.save("26_ps2_list");
		std::string kept;
		check(read_file(home + "/media/ps2/box/Un nome qualsiasi.png", kept) && (kept == g_picture), "has its cover, by its serial number");
		check(p.pick("Grand Prix"), "a name with the number in front is shown without");
		p.save("27_ps2_cached");
		{
			std::lock_guard<std::mutex> guard(g_lock);
			check(std::none_of(g_asked.begin(), g_asked.end(), [] (std::string const &url) { return url.find("SLES-50330") != std::string::npos; }), "a cover PS5SX2 has already is not downloaded");
		}
		check(p.pick("Senza numero"), "a disc without a number");
		p.save("28_ps2_missing");
		{
			std::lock_guard<std::mutex> guard(g_lock);
			check(std::any_of(g_asked.begin(), g_asked.end(), [] (std::string const &url) { return url.ends_with("Sony_-_PlayStation_2/master/Named_Boxarts/Senza%20numero%20%28Europe%29.png"); }), "is looked for by name");
		}

		p.pick("Un nome qualsiasi");
		p.last = app::action::NONE;
		p.press(front_ui::CROSS);
		std::string note;
		check((p.last == app::action::LAUNCH) && (p.front.launch().title == "PPSA99203") && p.front.launch().arguments.empty() && p.front.launch().restarts, "PS5SX2 starts");
		check(read_file(top, note) && (note == games + "Un nome qualsiasi.iso\n") && !is_file(logs), "and reads which game in its folder");
		p.front.report_failure("PS5SX2", "x");
		check(!is_file(top), "a refused start leaves no note behind");
		p.press(front_ui::CIRCLE);

		make_folder("/data/PCSX2/logs");
		p.pick("Grand Prix");
		p.press(front_ui::CROSS);
		check(read_file(logs, note) && (note == games + "SLES_503.30.Grand Prix.iso\n") && !is_file(top), "or in its logs folder, when there is one");
	}
	{
		player p(home, files, true, screens);
		p.front.come_back();
		p.wait_scan();
		check(!is_file("/data/PCSX2/logs/disc-launch.txt"), "a note nobody read is gone when we are back");
		check(p.front.in_games() && p.front.games().selected() && (p.front.games().selected()->title == "Grand Prix"), "back on the same game");
	}

	std::printf("--- an emulator of one's own, and no network\n");
	{
		g_offline = true;
		put(home + "/emulators/mine.ini", "[emulator]\nid = mine\nname = Il mio emulatore\ntitle_id = PPSA12345\nargument = -rom\nargument = {path}\nfolders = /data/mine\n\n[system]\nid = n64\nname = Nintendo 64\nlabel = N64\nmaker = Nintendo\nyear = 1996\ncolor = #40c060\nextensions = z64 n64\nfolders = N64\n");
		put(home + "/emulators/broken.ini", "hello\n[system]\nid = lonely\n");
		put("/data/mine/Un gioco (Europe).z64");
		put(home + "/backgrounds/n64.jpg", "not a picture");
		player p(home, files, true, screens);
		p.wait_scan();
		check(!p.front.found().problems.empty(), "a broken definition is told, and nothing else breaks");
		check(p.go("n64") && (p.front.systems().selected()->games == 1), "a system added with a file");
		p.save("23_added");
		p.press(front_ui::CROSS);
		p.last = app::action::NONE;
		p.save("24_added_list");
		p.press(front_ui::CROSS);
		check((p.last == app::action::LAUNCH) && (p.front.launch().title == "PPSA12345") && (p.front.launch().arguments == std::vector<std::string>{ "-rom", "/data/mine/Un gioco (Europe).z64" }), "its arguments, in order");

		// how long a frame takes
		p.front.report_failure("x", "y");
		p.press(front_ui::CIRCLE, 2);
		double worst = 0, total = 0;
		for (int i = 0; i < 60; i++)
		{
			auto const start = std::chrono::steady_clock::now();
			p.front.update((i % 20) == 5 ? unsigned(front_ui::RIGHT) : 0U, p.now += 16);
			p.front.draw(p.frame.data(), WIDTH, HEIGHT);
			double const took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			worst = std::max(worst, took);
			total += took;
		}
		std::printf("      systems screen: %.1f ms a frame, %.1f at worst\n", total / 60, worst);
	}
	std::printf("%d failed\n", g_failed);
	return g_failed != 0;
}
