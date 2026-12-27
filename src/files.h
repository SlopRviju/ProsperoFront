// license:BSD-3-Clause
//============================================================
//
//  files.h - files and folders, on the console and on a PC
//
//============================================================
#ifndef PROSPEROFRONT_FILES_H
#define PROSPEROFRONT_FILES_H

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>


struct file_entry
{
	std::string name;
	bool folder = false;
};

// every path is looked for under this one: "" on the console, a folder made to
// look like it in the tests
extern std::string g_files_root;

bool is_folder(std::string const &path);
bool is_file(std::string const &path);
std::uint64_t file_size(std::string const &path);        // 0 when it is not there
std::vector<file_entry> list_folder(std::string const &path);
bool make_folder(std::string const &path);      // with those above it

bool read_file(std::string const &path, std::string &data, std::size_t limit = std::size_t(1) << 30);

// written aside and renamed, so that a file with the right name is whole
bool write_file(std::string const &path, std::string_view data);
bool remove_file(std::string const &path);

// the names of the files inside a .zip, from its directory alone
std::vector<std::string> list_zip(std::string const &path);


// words

std::string lower(std::string_view text);
std::string_view trim(std::string_view text);
std::vector<std::string> split(std::string_view text, char separator);  // trimmed, without empty ones
std::string file_name(std::string_view path);   // "a/b.c" -> "b.c"
std::string file_stem(std::string_view path);   // "a/b.c" -> "b"
std::string file_extension(std::string_view path); // "a/b.C" -> "c"

#endif // PROSPEROFRONT_FILES_H
