// license:BSD-3-Clause
//============================================================
//
//  service.cpp - starts emulators for the frontend and brings
//  it back when they end
//
//  A payload: the frontend sends it to the console's ELF loader
//  the first time it needs it, and it stays until the console is
//  turned off.  It listens to this console alone, lets nobody but
//  the frontend's own title out of its sandbox, and changes
//  nothing on the disks.  protocol.h has what it understands.
//
//============================================================

#include "protocol.h"
#include "ps5sys.h"
#include "watch.h"

#include <ps5/kernel.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

extern "C" int sceKernelGetAppInfo(int pid, void *info);


namespace {

void say(char const *format, ...)
{
	char text[512];
	int const head = std::snprintf(text, sizeof(text), "ProsperoFront service: ");
	va_list values;
	va_start(values, format);
	std::vsnprintf(text + head, sizeof(text) - head - 1, format, values);
	va_end(values);
	std::strcat(text, "\n");
	sceKernelDebugOutText(0, text);
}


std::uint64_t milliseconds()
{
	timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return std::uint64_t(now.tv_sec) * 1000 + std::uint64_t(now.tv_nsec) / 1000000;
}


class ps5_console : public console
{
public:
	virtual int start(std::string const &title, std::vector<std::string> const &arguments) override
	{
		SceAppLaunchParam param;
		std::memset(&param, 0, sizeof(param));
		param.size = sizeof(param);
		int const user = sceUserServiceGetForegroundUser(&param.user_id);
		std::vector<char *> argv;
		for (std::string const &argument : arguments)
			argv.push_back(const_cast<char *>(argument.c_str()));
		argv.push_back(nullptr);
		int const result = sceSystemServiceLaunchApp(title.c_str(), argv.data(), &param);
		say("%s with %u arguments: 0x%08x (user 0x%08x)", title.c_str(), unsigned(arguments.size()), unsigned(result), unsigned(user));
		return result;
	}

	virtual void stop(int running) override
	{
		say("closing the frontend: 0x%08x", unsigned(sceSystemServiceKillApp(running, -1, 0, 0)));
	}
};


// whether a process belongs to the frontend's title
bool is_frontend(int pid)
{
	unsigned char info[512];
	std::memset(info, 0, sizeof(info));
	if ((pid <= 0) || sceKernelGetAppInfo(pid, info))
		return false;
	constexpr std::size_t length = sizeof(FRONTEND_TITLE) - 1;
	for (std::size_t i = 0; i + length <= sizeof(info); i++)
		if (!std::memcmp(info + i, FRONTEND_TITLE, length))
			return true;
	return false;
}


// the whole file system in place of the sandbox, and the right to read it
bool set_free(int pid)
{
	std::intptr_t const root = kernel_get_root_vnode();
	if (!root || !kernel_get_proc(pid))
		return false;
	std::uint8_t every[16];
	std::memset(every, 0xff, sizeof(every));
	int problems = 0;
	problems += kernel_set_ucred_uid(pid, 0) != 0;
	problems += kernel_set_ucred_ruid(pid, 0) != 0;
	problems += kernel_set_ucred_svuid(pid, 0) != 0;
	problems += kernel_set_ucred_rgid(pid, 0) != 0;
	problems += kernel_set_ucred_svgid(pid, 0) != 0;
	problems += kernel_set_ucred_caps(pid, every) != 0;
	problems += kernel_set_proc_jaildir(pid, 0) != 0;
	if (problems)
		say("%d rights of the frontend could not be changed", problems);
	return !kernel_set_proc_rootdir(pid, root);
}


bool receive(int link, std::string &text)
{
	std::uint64_t const until = milliseconds() + 2000;
	while ((text.size() < 65536) && (text.find("\n\n") == std::string::npos))
	{
		std::uint64_t const now = milliseconds();
		pollfd entry = { link, POLLIN, 0 };
		if ((now >= until) || (poll(&entry, 1, int(until - now)) <= 0))
			return false;
		char buffer[4096];
		ssize_t const count = recv(link, buffer, sizeof(buffer), 0);
		if (count <= 0)
			return false;
		text.append(buffer, std::size_t(count));
	}
	return true;
}


std::string answer(question const &asked, watch &games, bool &quit)
{
	if (asked.version.empty())
		return "NO not a question";
	if (asked.what == "QUIT")
	{
		if (!games.idle())
			return "NO busy";
		quit = true;
		return "OK";
	}
	if (asked.version != SERVICE_VERSION)
		return "NO version " SERVICE_VERSION;
	if (asked.what == "HELLO")
		return "OK";
	if (asked.what == "LAST")
		return "OK " + games.last();
	if ((asked.what == "FREE") && (asked.words.size() == 1))
	{
		int const pid = std::atoi(asked.words[0].c_str());
		if (!is_frontend(pid))
			return "NO not " FRONTEND_TITLE;
		return set_free(pid) ? "OK" : "NO the kernel refused";
	}
	if ((asked.what == "LAUNCH") && (asked.words.size() == 3) && is_title_id(asked.words[0]))
	{
		games.request(asked.words[0], asked.arguments, asked.words[1] == "1", sceSystemServiceGetAppIdOfRunningBigApp(), milliseconds(), unsigned(std::clamp(std::atoi(asked.words[2].c_str()), 0, 20000)));
		return "OK";
	}
	return "NO not understood";
}

} // anonymous namespace


int main()
{
	// the loader's connection is where output goes, and it closes
	std::signal(SIGPIPE, SIG_IGN);

	int const door = socket(AF_INET, SOCK_STREAM, 0);
	int const on = 1;
	setsockopt(door, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	sockaddr_in here;
	std::memset(&here, 0, sizeof(here));
	here.sin_len = sizeof(here);
	here.sin_family = AF_INET;
	here.sin_port = htons(SERVICE_PORT);
	here.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if ((door < 0) || bind(door, reinterpret_cast<sockaddr *>(&here), sizeof(here)) || listen(door, 4))
	{
		say("port %u is taken: there is one already", unsigned(SERVICE_PORT));
		return 1;
	}
	int const user = sceUserServiceInitialize(nullptr);
	say("version " SERVICE_VERSION ", process %d, users 0x%08x", int(getpid()), unsigned(user));

	ps5_console system;
	watch games(system, FRONTEND_TITLE);
	for (bool quit = false; !quit; )
	{
		// asleep until somebody asks, unless there is something to watch
		pollfd entry = { door, POLLIN, 0 };
		if (poll(&entry, 1, games.idle() ? -1 : 250) > 0)
		{
			int const link = accept(door, nullptr, nullptr);
			if (link >= 0)
			{
				std::string text;
				if (receive(link, text))
				{
					std::string const said = answer(question::read(text), games, quit) + "\n";
					send(link, said.data(), said.size(), 0);
				}
				close(link);
			}
		}
		if (!games.idle())
			games.step(std::max(sceSystemServiceGetAppIdOfRunningBigApp(), 0), milliseconds());
	}
	close(door);
	say("closed");
	return 0;
}
