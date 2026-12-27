// license:BSD-3-Clause
//============================================================
//
//  files.cpp - files and folders, on the console and on a PC
//
//============================================================

#include "files.h"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#if defined(__PROSPERO__)
#include "ps5sys.h"
#endif


std::string g_files_root;


namespace {

// a title is given some POSIX names as null pointers; these are not among them
bool get_status(std::string const &path, struct stat &status)
{
#if defined(__PROSPERO__)
	return !sceKernelStat((g_files_root + path).c_str(), &status);
#else
	return !::stat((g_files_root + path).c_str(), &status);
#endif
}

bool rename_file(std::string const &from, std::string const &to)
{
#if defined(__PROSPERO__)
	return !sceKernelRename((g_files_root + from).c_str(), (g_files_root + to).c_str());
#else
	return !::rename((g_files_root + from).c_str(), (g_files_root + to).c_str());
#endif
}

unsigned number(std::string const &data, std::size_t at, unsigned bytes)
{
	unsigned value = 0;
	for (unsigned i = bytes; i--; )
		value = (value << 8) | static_cast<unsigned char>(data[at + i]);
	return value;
}

} // anonymous namespace


bool is_folder(std::string const &path)
{
	struct stat status;
	return get_status(path, status) && S_ISDIR(status.st_mode);
}


bool is_file(std::string const &path)
{
	struct stat status;
	return get_status(path, status) && S_ISREG(status.st_mode);
}


std::uint64_t file_size(std::string const &path)
{
	struct stat status;
	return get_status(path, status) ? std::uint64_t(status.st_size) : 0;
}


std::vector<file_entry> list_folder(std::string const &path)
{
	std::vector<file_entry> entries;
	DIR *const folder = ::opendir((g_files_root + path).c_str());
	if (!folder)
		return entries;
	while (struct dirent const *const entry = ::readdir(folder))
	{
		std::string name(entry->d_name);
		if (name.empty() || (name[0] == '.'))
			continue;
		// some file systems do not say what an entry is
		bool folder_entry = entry->d_type == DT_DIR;
		if ((entry->d_type != DT_DIR) && (entry->d_type != DT_REG))
			folder_entry = is_folder(path + "/" + name);
		entries.push_back({ std::move(name), folder_entry });
	}
	::closedir(folder);
	std::sort(entries.begin(), entries.end(), [] (file_entry const &a, file_entry const &b) { return a.name < b.name; });
	return entries;
}


bool make_folder(std::string const &path)
{
	for (std::string::size_type at = path.find('/', 1); ; at = path.find('/', at + 1))
	{
		std::string const part = path.substr(0, at);
#if defined(__PROSPERO__)
		sceKernelMkdir((g_files_root + part).c_str(), 0777);
#else
		::mkdir((g_files_root + part).c_str(), 0777);
#endif
		if (at == std::string::npos)
			return is_folder(path);
	}
}


bool read_file(std::string const &path, std::string &data, std::size_t limit)
{
	data.clear();
	std::FILE *const file = std::fopen((g_files_root + path).c_str(), "rb");
	if (!file)
		return false;
	std::string buffer(65536, '\0');
	while (std::size_t const count = std::fread(buffer.data(), 1, buffer.size(), file))
	{
		data.append(buffer, 0, count);
		if (data.size() > limit)
			break;
	}
	bool const good = !std::ferror(file) && (data.size() <= limit);
	std::fclose(file);
	return good;
}


bool write_file(std::string const &path, std::string_view data)
{
	std::string const partial = path + ".part";
	std::FILE *const file = std::fopen((g_files_root + partial).c_str(), "wb");
	if (!file)
		return false;
	bool const good = std::fwrite(data.data(), 1, data.size(), file) == data.size();
	if (std::fclose(file) || !good || !rename_file(partial, path))
	{
		remove_file(partial);
		return false;
	}
	return true;
}


bool remove_file(std::string const &path)
{
#if defined(__PROSPERO__)
	return !sceKernelUnlink((g_files_root + path).c_str());
#else
	return !::unlink((g_files_root + path).c_str());
#endif
}


std::vector<std::string> list_zip(std::string const &path)
{
	std::vector<std::string> names;
	std::FILE *const file = std::fopen((g_files_root + path).c_str(), "rb");
	if (!file)
		return names;
	std::string tail;
	long size = 0;
	if (!std::fseek(file, 0, SEEK_END) && ((size = std::ftell(file)) > 22))
	{
		tail.resize(std::size_t(std::min<long>(size, 66000)));
		if (std::fseek(file, size - long(tail.size()), SEEK_SET) || (std::fread(tail.data(), 1, tail.size(), file) != tail.size()))
			tail.clear();
	}
	std::string::size_type const end = tail.rfind(std::string("PK\5\6", 4));
	if ((end != std::string::npos) && (end + 22 <= tail.size()))
	{
		unsigned const length = number(tail, end + 12, 4), begin = number(tail, end + 16, 4);
		std::string directory;
		if ((length <= (16U << 20)) && (std::uint64_t(begin) + length <= std::uint64_t(size)) && !std::fseek(file, long(begin), SEEK_SET))
		{
			directory.resize(length);
			if (std::fread(directory.data(), 1, length, file) != length)
				directory.clear();
		}
		for (std::size_t at = 0; (at + 46 <= directory.size()) && !directory.compare(at, 4, std::string("PK\1\2", 4)); )
		{
			std::size_t const name = number(directory, at + 28, 2), extra = number(directory, at + 30, 2), comment = number(directory, at + 32, 2);
			if (at + 46 + name > directory.size())
				break;
			if (name && (directory[at + 46 + name - 1] != '/'))
				names.push_back(directory.substr(at + 46, name));
			at += 46 + name + extra + comment;
		}
	}
	std::fclose(file);
	return names;
}


std::string lower(std::string_view text)
{
	std::string result(text);
	for (char &ch : result)
		if (static_cast<unsigned char>(ch) < 0x80)
			ch = char(std::tolower(static_cast<unsigned char>(ch)));
	return result;
}


std::string_view trim(std::string_view text)
{
	constexpr char const *BLANK = " \t\r\n";
	std::string_view::size_type const first = text.find_first_not_of(BLANK);
	if (first == std::string_view::npos)
		return std::string_view();
	return text.substr(first, text.find_last_not_of(BLANK) - first + 1);
}


std::vector<std::string> split(std::string_view text, char separator)
{
	std::vector<std::string> parts;
	while (!text.empty())
	{
		std::string_view::size_type const end = text.find(separator);
		std::string_view const part = trim(text.substr(0, end));
		if (!part.empty())
			parts.emplace_back(part);
		text = (end == std::string_view::npos) ? std::string_view() : text.substr(end + 1);
	}
	return parts;
}


std::string file_name(std::string_view path)
{
	std::string_view::size_type const slash = path.rfind('/');
	return std::string((slash == std::string_view::npos) ? path : path.substr(slash + 1));
}


std::string file_stem(std::string_view path)
{
	std::string const name = file_name(path);
	return name.substr(0, name.rfind('.'));
}


std::string file_extension(std::string_view path)
{
	std::string const name = file_name(path);
	std::string::size_type const dot = name.rfind('.');
	return (dot == std::string::npos) ? std::string() : lower(std::string_view(name).substr(dot + 1));
}
