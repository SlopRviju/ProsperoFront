// license:BSD-3-Clause
//============================================================
//
//  main.cpp - the frontend as a PS5 title
//
//============================================================

#include "app.h"
#include "files.h"
#include "log.h"
#include "protocol.h"

#include "ps5display.h"
#include "ps5log.h"
#include "ps5net.h"
#include "ps5pads.h"
#include "ps5sys.h"

#include <sys/types.h>
#include <unistd.h>

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>


namespace {

constexpr unsigned WIDTH = 1920, HEIGHT = 1080;
constexpr char const *HOMES[] = { "/data/prosperofront", "/download0/prosperofront" };

std::FILE *g_file = nullptr;
std::mutex g_lock;


void write_log(char const *text)
{
	std::lock_guard<std::mutex> guard(g_lock);
	sceKernelDebugOutText(0, text);
	if (g_file)
	{
		std::fputs(text, g_file);
		std::fflush(g_file);
	}
}

} // anonymous namespace


void ps5_log(char const *format, ...)
{
	char text[2048];
	va_list values;
	va_start(values, format);
	std::vsnprintf(text, sizeof(text), format, values);
	va_end(values);
	write_log(text);
}


void log_line(char const *format, ...)
{
	char text[2048] = "ProsperoFront: ";
	std::size_t const head = std::strlen(text);
	va_list values;
	va_start(values, format);
	std::vsnprintf(text + head, sizeof(text) - head - 1, format, values);
	va_end(values);
	std::strcat(text, "\n");
	write_log(text);
}


void ps5_prepare_pads()
{
	static bool ready = false;
	if (std::exchange(ready, true))
		return;
	int result = sceUserServiceInitialize(nullptr);
	if (result && (unsigned(result) != SCE_USER_SERVICE_ERROR_ALREADY_INITIALIZED))
		log_line("sceUserServiceInitialize returned 0x%08x", unsigned(result));
	result = scePadInit();
	if (result)
		log_line("scePadInit returned 0x%08x", unsigned(result));
}


namespace {

//============================================================
//  the service
//============================================================

// what it answers after "OK "; false when it is not there or refuses
bool ask_service(std::string const &what, std::string &words)
{
	std::string answer, error;
	words.clear();
	if (!ps5_local_request(SERVICE_PORT, "PROSPEROFRONT " SERVICE_VERSION "\n" + what + "\n\n", &answer, error))
	{
		words = error;
		return false;
	}
	bool const good = !answer.compare(0, 2, "OK");
	words = std::string(trim(answer.substr(std::min<std::size_t>(good ? 2 : 0, answer.size()))));
	return good;
}


// there already, or sent to the ELF loader: OnionHEN's own first, then the one
// the jailbreak left
bool start_service(std::string const &program)
{
	std::string words;
	if (ask_service("HELLO", words))
		return true;
	if (!words.compare(0, 10, "NO version"))
	{
		log_line("service: another version is running, asking it to leave");
		ask_service("QUIT", words);
		sceKernelUsleep(300000);
	}
	if (program.empty())
	{
		log_line("service: not in this title");
		return false;
	}
	for (unsigned short const port : { 9020, 9021 })
	{
		std::string error;
		if (!ps5_local_request(port, program, nullptr, error))
		{
			log_line("service: no ELF loader on port %u (%s)", unsigned(port), error.c_str());
			continue;
		}
		for (int tries = 0; tries < 30; tries++)
		{
			sceKernelUsleep(100000);
			if (ask_service("HELLO", words))
			{
				log_line("service: started through port %u", unsigned(port));
				return true;
			}
		}
		log_line("service: sent to port %u, but it does not answer (%s)", unsigned(port), words.c_str());
	}
	return false;
}


// the way of OnionHEN and etaHEN: a file they watch for, when the title is in
// their list
bool ask_jailbreak()
{
	constexpr char const *PATH = "/download0/etahen_jailbreak";
	if (!write_file(PATH, "{\"PID\":\"" + std::to_string(int(getpid())) + "\"}"))
		return false;
	for (int tries = 0; tries < 30; tries++)
	{
		sceKernelUsleep(100000);
		if (!is_file(PATH))
			return true;
	}
	sceKernelUnlink(PATH);
	return false;
}


// starts a title in our place, without anybody to bring us back
int launch_alone(launch_request const &request)
{
	auto const start = reinterpret_cast<decltype(&sceSystemServiceLaunchApp)>(ps5_find_loaded_symbol("sceSystemServiceLaunchApp"));
	if (!start)
		return -1;
	SceAppLaunchParam param;
	std::memset(&param, 0, sizeof(param));
	param.size = sizeof(param);
	int users[SCE_USER_SERVICE_MAX_LOGIN_USERS] = { SCE_USER_SERVICE_USER_ID_INVALID };
	if (!sceUserServiceGetLoginUserIdList(users))
		param.user_id = users[0];
	std::vector<char *> arguments;
	for (std::string const &argument : request.arguments)
		arguments.push_back(const_cast<char *>(argument.c_str()));
	arguments.push_back(nullptr);
	return start(request.title.c_str(), arguments.data(), &param);
}


// true when the title is about to start and we must go
bool launch(launch_request const &request, bool service, bool italian, std::string &why)
{
	std::string words;
	if (service)
	{
		std::string question = "LAUNCH " + request.title + (request.come_back ? " 1" : " 0") + (request.restarts ? " 4000" : " 700");
		for (std::string const &argument : request.arguments)
			question.append("\nARG ").append(argument);
		if (ask_service(question, words))
		{
			log_line("starting %s for %s", request.title.c_str(), request.game.c_str());
			return true;
		}
		log_line("service: %s", words.c_str());
	}
	int const result = launch_alone(request);
	log_line("starting %s without the service: 0x%08x", request.title.c_str(), unsigned(result));
	if (result >= 0)
		return true;
	char code[16];
	std::snprintf(code, sizeof(code), "0x%08x", unsigned(result));
	why = italian
			? (std::string("La console ha risposto ") + code + ". Controlla che " + request.emulator + " (" + request.title + ") sia installato e che OnionHEN sia attivo.")
			: (std::string("The console answered ") + code + ". Check that " + request.emulator + " (" + request.title + ") is installed and that OnionHEN is running.");
	return false;
}


//============================================================
//  start
//============================================================

// what is in a folder and in those inside it, by path
void read_tree(std::string const &folder, std::string const &name, std::map<std::string, std::string> &files)
{
	for (file_entry const &entry : list_folder(folder))
	{
		std::string const path = folder + "/" + entry.name, inside = name.empty() ? entry.name : (name + "/" + entry.name);
		if (entry.folder)
			read_tree(path, inside, files);
		else
			read_file(path, files[inside]);
	}
}


// all that comes with the title, while /app0 can still be seen
app_files read_files(std::string &service)
{
	app_files files;
	for (file_entry const &entry : list_folder("/app0/emulators"))
		if (!entry.folder && (file_extension(entry.name) == "ini"))
			read_file("/app0/emulators/" + entry.name, files.emulators[entry.name]);
	for (file_entry const &entry : list_folder("/app0/backgrounds"))
		if (!entry.folder && ((file_extension(entry.name) == "jpg") || (file_extension(entry.name) == "png")))
			read_file("/app0/backgrounds/" + entry.name, files.backgrounds[file_stem(entry.name)]);
	read_file("/app0/mame.tsv", files.mame);
	read_file("/app0/service.elf", service);
	read_tree("/app0/themes", "", files.themes);
	read_file("/app0/icon0.png", files.icon);
	log_line("%u definitions, %u backgrounds, %u files of themes, %u bytes of MAME's list, %u of service", unsigned(files.emulators.size()), unsigned(files.backgrounds.size()), unsigned(files.themes.size()), unsigned(files.mame.size()), unsigned(service.size()));
	return files;
}


void run()
{
	log_line("version 1.1, process %d", int(getpid()));
	std::string program;
	app_files files = read_files(program);

	bool const service = start_service(program);
	std::string words;
	bool free = service && ask_service("FREE " + std::to_string(int(getpid())), words);
	if (service && !free)
		log_line("service: %s", words.c_str());
	free = free || ask_jailbreak();
	log_line("%s the sandbox", free ? "outside" : "still inside");

	std::string home;
	for (char const *candidate : HOMES)
		if (home.empty() && make_folder(candidate))
			home = candidate;
	if (home.empty())
		home = HOMES[0];
	g_file = std::fopen((home + "/log.txt").c_str(), "w");

	int language = 1;
	sceSystemServiceParamGetInt(SCE_SYSTEM_SERVICE_PARAM_ID_LANG, &language);
	bool const italian = language == 5;
	log_line("home %s, language %d, service %s, %s the sandbox", home.c_str(), language, service ? "there" : "missing", free ? "outside" : "inside");

	ps5_display *const display = ps5_display::open(WIDTH, HEIGHT);
	if (!display)
		return;
	{
		app front(home, std::move(files), italian, &ps5_https_get);
		if (service)
			front.set_service_status(italian ? "servizio attivo" : "service running");
		else
			front.set_service_status(italian ? "senza servizio, non si torna qui dopo il gioco" : "without the service, there is no coming back after a game");

		std::string last;
		if (service && ask_service("LAST", last) && (last != "none"))
		{
			front.come_back();
			if (!last.compare(0, 7, "failed "))
				front.report_failure(italian ? "L'emulatore" : "The emulator", (italian ? "La console ha risposto " : "The console answered ") + last.substr(7) + (italian ? ". È installato?" : ". Is it installed?"));
		}

		front_pads const pads;
		auto const frame = std::make_unique<std::uint32_t[]>(std::size_t(WIDTH) * HEIGHT);
		for (bool going = true; going; )
		{
			auto const start = std::chrono::steady_clock::now();
			app::action const action = front.update(pads.held(), std::uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(start.time_since_epoch()).count()));
			front.draw(frame.get(), int(WIDTH), int(HEIGHT));
			display->present(frame.get());
			if (action == app::action::EXIT)
				going = false;
			else if (action == app::action::LAUNCH)
			{
				std::string why;
				if (launch(front.launch(), service, italian, why))
					going = false;
				else
					front.report_failure(front.launch().emulator, why);
			}
			// presenting waits for the display; if it ever does not, don't spin
			if (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(4))
				sceKernelUsleep(8000);
		}
	}
	ps5_display::close();
}

} // anonymous namespace


int main(int, char *[])
{
	run();
	log_line("closed");
	if (g_file)
		std::fclose(g_file);
	g_file = nullptr;
	// a title hands control back to the shell instead of returning
	sceSystemServiceLoadExec("exit", nullptr);
	return 0;
}
