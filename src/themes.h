// license:BSD-3-Clause
//============================================================
//
//  themes.h - the looks the frontend can take
//
//  A theme is a folder with a theme.ini, and any of these:
//
//      icon0.png               the title's icon on the home screen
//      logo.png                in place of the name at the top
//      regular.ttf  bold.ttf   letters (.otf too)
//      backgrounds/<system>.jpg or .png, and default.jpg or .png
//      icons/<system>.png      in place of a system's label
//      buttons/cross.png  circle.png  square.png  triangle.png
//
//  Some come with the title, the others are in <home>/themes.  Whatever is
//  missing or wrong stays as it is without a theme.
//
//============================================================
#ifndef PROSPEROFRONT_THEMES_H
#define PROSPEROFRONT_THEMES_H

#pragma once

#include "ps5draw.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>


struct theme
{
	struct system
	{
		std::string label;
		std::uint32_t color = 0;
		std::string place;                  // on the 3D wall; see places.h
		std::shared_ptr<front_image const> icon;
	};

	std::string id;                         // its folder; empty for no theme at all
	std::string name;
	std::string author;
	std::string logo = "PROSPEROFRONT";
	bool stage = false;                     // in three dimensions, see stage.h
	front_draw::look skin;
	std::map<std::string, system> systems;
	std::vector<std::uint32_t> gradient;    // top and bottom, in place of the photographs
	std::uint32_t tint = 0;                 // photographs in the shades of one colour
	float dim = 1;                          // how much they are dimmed behind text
	std::string regular, bold;              // fonts
	std::string icon;                       // a PNG, 512x512
	std::vector<std::string> problems;

	// where its files are: a folder, or what came with the title
	std::string folder;
	std::map<std::string, std::string> const *files = nullptr;

	bool read(std::string const &name, std::string &data, std::size_t limit) const;
};


class theme_list
{
public:
	// [files] are the title's own, as "<id>/<file>", and must outlive this
	theme_list(std::string home, std::map<std::string, std::string> const &files);

	void look_again();
	std::vector<std::pair<std::string, std::string> > const &names() const { return m_names; }    // id and name, sorted by name

	// the one with no theme when there is none with this id
	std::shared_ptr<theme const> load(std::string const &id) const;

private:
	std::string const m_folder;
	std::map<std::string, std::string> const &m_files;
	std::vector<std::pair<std::string, std::string> > m_names;
};

// "#rrggbb"; 0 when it is not
std::uint32_t read_color(std::string_view text);

#endif // PROSPEROFRONT_THEMES_H
