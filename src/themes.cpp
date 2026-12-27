// license:BSD-3-Clause
//============================================================
//
//  themes.cpp - the looks the frontend can take
//
//============================================================

#include "themes.h"
#include "files.h"
#include "image.h"
#include "places.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>


namespace {

constexpr std::size_t PICTURE_LIMIT = 16U << 20, FONT_LIMIT = 24U << 20;
constexpr int ICON = 512;                   // what the home screen wants

std::vector<std::uint32_t> read_colors(std::string_view text)
{
	std::vector<std::uint32_t> colors;
	for (std::string const &part : split(text, ';'))
		if (std::uint32_t const color = read_color(part))
			colors.push_back(color);
		else
			return { };
	return colors;
}


std::shared_ptr<front_image const> read_picture(theme &t, std::string const &name, int width, int height)
{
	std::string data;
	if (!t.read(name, data, PICTURE_LIMIT))
		return nullptr;
	std::shared_ptr<front_image const> const image = decode_image(data);
	if (!image)
	{
		t.problems.push_back(name + " is not a picture that can be used");
		return nullptr;
	}
	return fit_image(*image, width, height);
}


// one line of theme.ini; false when it makes no sense
bool read_line(theme &t, std::string const &section, std::string const &key, std::string const &value)
{
	front_draw::look &skin = t.skin;
	auto const percent =
			[&value] (float &to, int most)
			{
				char *end = nullptr;
				long const number = std::strtol(value.c_str(), &end, 10);
				if (value.empty() || *end || (number < 0) || (number > most))
					return false;
				to = float(number) / 100.0f;
				return true;
			};
	if (section == "theme")
	{
		if (key == "name")
			t.name = value;
		else if (key == "author")
			t.author = value;
		else if (key == "logo")
			t.logo = value;
		else if (key == "corners")
			return percent(skin.corners, 200);
		else if (key == "scan_lines")
			skin.scan_lines = (value == "1") || (value == "yes");
		else if (key == "stage")
			t.stage = (value == "1") || (value == "yes");
		else
			return false;
		return true;
	}
	if (section == "colors")
	{
		static constexpr std::pair<char const *, std::uint32_t front_draw::look::*> KEYS[] = {
				{ "text", &front_draw::look::text }, { "soft", &front_draw::look::soft }, { "ink", &front_draw::look::ink }, { "panel", &front_draw::look::panel },
				{ "shade", &front_draw::look::shade }, { "star", &front_draw::look::star }, { "alarm", &front_draw::look::alarm }, { "accent", &front_draw::look::accent } };
		std::vector<std::uint32_t> const colors = read_colors(value);
		if (colors.empty())
			return false;
		if (key == "logo")
		{
			for (std::size_t i = 0; i < std::size(skin.logo); i++)
				skin.logo[i] = colors[i * std::min(colors.size(), std::size(skin.logo)) / std::size(skin.logo)];
			return true;
		}
		if ((key == "buttons") && (colors.size() == std::size(skin.buttons)))
		{
			std::copy(colors.begin(), colors.end(), skin.buttons);
			return true;
		}
		for (auto const &[name, member] : KEYS)
			if ((key == name) && (colors.size() == 1))
			{
				skin.*member = colors.front();
				return true;
			}
		return false;
	}
	if (section == "backgrounds")
	{
		if (key == "dim")
			return percent(t.dim, 100);
		std::vector<std::uint32_t> const colors = read_colors(value);
		if ((key == "colors") && ((colors.size() == 1) || (colors.size() == 2)))
			t.gradient = { colors.front(), colors.back() };
		else if ((key == "tint") && (colors.size() == 1))
			t.tint = colors.front();
		else
			return false;
		return true;
	}
	if (!section.compare(0, 7, "system "))
	{
		theme::system &system = t.systems[std::string(trim(section.substr(7)))];
		if (key == "label")
			system.label = value;
		else if ((key == "place") && is_place(value))
			system.place = value;
		else if ((key != "color") || !(system.color = read_color(value)))
			return false;
		return true;
	}
	return false;
}


void read_ini(theme &t, std::string const &text)
{
	std::string section;
	unsigned number = 0;
	for (std::string_view rest = text; !rest.empty(); )
	{
		std::size_t const end = rest.find('\n');
		std::string_view line = rest.substr(0, end);
		rest = (end == std::string_view::npos) ? std::string_view() : rest.substr(end + 1);
		if (!number++ && !line.compare(0, 3, "\xef\xbb\xbf"))
			line.remove_prefix(3);
		line = trim(line);
		if (line.empty() || (line.front() == ';') || (line.front() == '#'))
			continue;
		if ((line.front() == '[') && (line.back() == ']'))
		{
			section = lower(trim(line.substr(1, line.size() - 2)));
			continue;
		}
		std::size_t const equals = line.find('=');
		if ((equals == std::string_view::npos) || !read_line(t, section, lower(trim(line.substr(0, equals))), std::string(trim(line.substr(equals + 1)))))
			t.problems.push_back("theme.ini, line " + std::to_string(number) + ": not understood");
	}
}

} // anonymous namespace


std::uint32_t read_color(std::string_view text)
{
	text = trim(text);
	if ((text.size() != 7) || (text.front() != '#') || (text.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string_view::npos))
		return 0;
	return front_draw::rgb(unsigned(std::strtoul(std::string(text.substr(1)).c_str(), nullptr, 16)));
}


bool theme::read(std::string const &name, std::string &data, std::size_t limit) const
{
	data.clear();
	if (files)
	{
		auto const found = files->find(id + "/" + name);
		if (found == files->end())
			return false;
		data = found->second;
		return true;
	}
	return !folder.empty() && is_file(folder + "/" + name) && read_file(folder + "/" + name, data, limit);
}


theme_list::theme_list(std::string home, std::map<std::string, std::string> const &files)
	: m_folder(std::move(home) + "/themes")
	, m_files(files)
{
	make_folder(m_folder);
	look_again();
}


void theme_list::look_again()
{
	std::map<std::string, std::string> found;
	auto const add =
			[&found] (std::string const &id, std::string const &text)
			{
				theme t;
				read_ini(t, text);
				found[id] = t.name.empty() ? id : t.name;
			};
	constexpr std::string_view INI = "/theme.ini";
	for (auto const &[name, text] : m_files)
		if (std::string_view(name).ends_with(INI))
			add(name.substr(0, name.size() - INI.size()), text);
	for (file_entry const &entry : list_folder(m_folder))
	{
		std::string text;
		if (entry.folder && read_file(m_folder + "/" + entry.name + std::string(INI), text, 1U << 20))
			add(entry.name, text);
	}
	m_names.assign(found.begin(), found.end());
	std::sort(m_names.begin(), m_names.end(), [] (auto const &a, auto const &b) { return std::pair(lower(a.second), a.first) < std::pair(lower(b.second), b.first); });
}


std::shared_ptr<theme const> theme_list::load(std::string const &id) const
{
	auto result = std::make_shared<theme>();
	theme &t = *result;
	if (id.empty() || std::none_of(m_names.begin(), m_names.end(), [&id] (auto const &entry) { return entry.first == id; }))
		return result;
	t.id = id;

	// the user's own takes the place of the title's
	std::string text;
	if (is_file(m_folder + "/" + id + "/theme.ini"))
		t.folder = m_folder + "/" + id;
	else
		t.files = &m_files;
	t.read("theme.ini", text, 1U << 20);
	read_ini(t, text);
	if (t.name.empty())
		t.name = id;

	t.skin.logo_picture = read_picture(t, "logo.png", 700, 84);
	static constexpr char const *BUTTONS[] = { "cross", "circle", "square", "triangle" };
	for (std::size_t i = 0; i < std::size(BUTTONS); i++)
		t.skin.button_pictures[i] = read_picture(t, std::string("buttons/") + BUTTONS[i] + ".png", 42, 42);

	std::vector<std::string> icons;
	if (t.files)
	{
		std::string const start = id + "/icons/";
		for (auto at = t.files->lower_bound(start); (at != t.files->end()) && !at->first.compare(0, start.size(), start); ++at)
			icons.push_back(at->first.substr(start.size()));
	}
	else
		for (file_entry const &entry : list_folder(t.folder + "/icons"))
			if (!entry.folder)
				icons.push_back(entry.name);
	for (std::string const &name : icons)
		if (file_extension(name) == "png")
			t.systems[lower(file_stem(name))].icon = read_picture(t, "icons/" + name, 230, 60);

	for (char const *extension : { ".ttf", ".otf" })
	{
		if (t.regular.empty())
			t.read(std::string("regular") + extension, t.regular, FONT_LIMIT);
		if (t.bold.empty())
			t.read(std::string("bold") + extension, t.bold, FONT_LIMIT);
	}

	std::string icon;
	if (t.read("icon0.png", icon, PICTURE_LIMIT))
	{
		std::shared_ptr<front_image const> const image = decode_image(icon);
		if (!image || (image->width != image->height))
			t.problems.push_back("icon0.png must be a square picture");
		else if ((image->width == ICON) && !icon.compare(0, 4, "\x89PNG"))
			t.icon = std::move(icon);
		else
			t.icon = encode_png(*resize_image(*image, ICON, ICON));
	}
	return result;
}
