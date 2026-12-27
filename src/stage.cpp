// license:BSD-3-Clause
//============================================================
//
//  stage.cpp - the 3D theme
//
//  Lengths are in units of about half a metre: a cabinet is
//  3.3 of them.  The floor is at 0, the wall around it.
//
//============================================================

#include "stage.h"
#include "files.h"
#include "image.h"
#include "log.h"
#include "places.h"

#include "ps5draw.h"

#include <emmintrin.h>

#include <algorithm>
#include <chrono>
#include <cmath>

using front_draw::rgb;


namespace {

constexpr float PI = 3.14159265f;
constexpr float FIELD = 0.70f;              // how much is seen from top to bottom

constexpr float WALL_RADIUS = 15, WALL_ANGLE = 1.28f, WALL_HEIGHT = 11.6f, WALL_BACK = 1.5f;
constexpr int GRID_X = 16, GRID_Y = 8;      // pixels between two that are worked out in full
constexpr int DOT = 32;                     // steps from one dot of the wall to the next

constexpr float GAMES_EYE_Y = 1.95f, GAMES_EYE_Z = 8.2f, GAMES_TARGET_Y = 1.62f;
constexpr float ACTOR_X = 2.15f;            // where the selected game stands
constexpr float BOX_DEPTH = 0.13f;
constexpr float CABINET_W = 0.78f, CABINET_H = 3.12f;

constexpr std::uint64_t MEDIA_DELAY = 180;  // milliseconds on a game before its pictures are on the wall
constexpr std::uint64_t AHEAD_DELAY = 1500; // and before the videos of those beside it are fetched
constexpr std::uint64_t PATIENCE = 900;     // for a photograph, before something stands in for it
constexpr std::uint64_t MEDIA_WAIT = 1500;  // for a game's picture, before the wall comes back
constexpr float DIM = 0.12f;                // the last game's picture meanwhile
constexpr float FRAME = 1 / 60.0f;          // seconds, on nearly every television
constexpr int BAND = 24;                    // rows a thread does at a time

constexpr float QUALITY[] = { 1.0f, 0.8f, 2.0f / 3, 0.5f };
constexpr float SLOW = 12.5f;               // milliseconds: less detail when it takes longer than this, as the words come after it

float ease(float t) { return t * t * (3 - 2 * t); }
float between(float value, float low, float high) { return ease(std::clamp((value - low) / (high - low), 0.0f, 1.0f)); }

// amounts of light, as numbers the display understands
float seen(float light) { return std::pow(std::max(light, 0.0f), 1 / 2.2f); }
float level(int byte) { return std::pow(byte / 255.0f, 2.2f); }

std::array<float, 256> const &levels()
{
	static std::array<float, 256> const table =
			[] ()
			{
				std::array<float, 256> result;
				for (int i = 0; i < 256; i++)
					result[i] = level(i);
				return result;
			}();
	return table;
}

// light from 0 to 2, 1024 steps to the unit, as a byte; what is very bright is held back
unsigned shown_light(float light)
{
	static std::array<std::uint8_t, 2049> const table =
			[] ()
			{
				std::array<std::uint8_t, 2049> result;
				for (unsigned i = 0; i < result.size(); i++)
				{
					float const l = i / 1024.0f;
					result[i] = std::uint8_t(std::min(255.0f, 255 * seen(l / (1 + l * 0.22f)) + 0.5f));
				}
				return result;
			}();
	return table[std::min(unsigned(light * 1024), 2048U)];
}


// how much a point of the wall is on a dot rather than between two (0 to 256),
// for dots of a few sizes in pixels
struct dots
{
	static constexpr int SIZES[] = { 3, 4, 5, 6, 8, 10, 12, 16, 24, 48 };
	short part[std::size(SIZES)][DOT][DOT];

	dots()
	{
		for (std::size_t i = 0; i < std::size(SIZES); i++)
		{
			float const pixel = 0.99f / SIZES[i];
			for (int y = 0; y < DOT; y++)
				for (int x = 0; x < DOT; x++)
				{
					float const qx = std::abs((x + 0.5f) / DOT - 0.5f), qy = std::abs((y + 0.5f) / DOT - 0.5f);
					float const m = 1 - between(std::max(qx, qy) * 0.55f + std::sqrt(qx * qx + qy * qy) * 0.45f, 0.40f - pixel * 0.5f, 0.40f + pixel);
					part[i][y][x] = short(256 * std::lerp(m, 0.62f, between(pixel, 0.30f, 0.60f)));
				}
		}
	}

	auto const &of(float pixels) const
	{
		std::size_t i = 0;
		while ((i + 1 < std::size(SIZES)) && (pixels > (SIZES[i] + SIZES[i + 1]) / 2.0f))
			i++;
		return part[i];
	}
};

dots const &the_dots()
{
	static dots const table;
	return table;
}


// a round light's strength, by the square of the distance from its middle
float pool_of_light(float squared)
{
	static std::array<float, 257> const table =
			[] ()
			{
				std::array<float, 257> result;
				for (unsigned i = 0; i < result.size(); i++)
				{
					float const r = std::sqrt(i / 256.0f);
					result[i] = (r < 0.4f) ? (1 - r / 0.4f * 0.58f) : (0.42f * (1 - (r - 0.4f) / 0.6f));
				}
				return result;
			}();
	return (squared >= 1) ? 0 : table[unsigned(squared * 256)];
}


std::shared_ptr<texture const> flat_texture()
{
	front_image white;
	white.width = white.height = 2;
	white.pixels.assign(4, 0xffffffffU);
	return std::make_shared<texture>(white, false);
}


// a cabinet from its side: forward, and up
constexpr float SIDE[][2] = { { -.72f, 0 }, { .5f, 0 }, { .5f, 1.18f }, { .82f, 1.36f }, { .82f, 1.46f }, { .4f, 1.62f }, { .12f, 2.52f }, { .52f, 2.68f }, { .52f, 3.12f }, { -.72f, 3.12f } };
constexpr float SIDE_FROM = -.72f, SIDE_DEEP = 1.54f;

std::shared_ptr<texture const> side_texture(bool turned)
{
	constexpr int W = 256, H = 520;
	front_image image;
	image.width = W;
	image.height = H;
	image.pixels.assign(std::size_t(W) * H, 0);
	auto const inside =
			[] (float z, float y)
			{
				bool in = false;
				for (std::size_t i = 0, j = std::size(SIDE) - 1; i < std::size(SIDE); j = i++)
					if (((SIDE[i][1] > y) != (SIDE[j][1] > y)) && (z < (SIDE[j][0] - SIDE[i][0]) * (y - SIDE[i][1]) / (SIDE[j][1] - SIDE[i][1]) + SIDE[i][0]))
						in = !in;
				return in;
			};
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
		{
			int cover = 0, deep = 0;
			for (int part = 0; part < 9; part++)
			{
				float const z = SIDE_FROM + (x + (part % 3) / 3.0f) / W * SIDE_DEEP, up = (H - y - (part / 3) / 3.0f) / H * CABINET_H;
				cover += inside(z, up);
				deep += inside(z - 0.035f, up) && inside(z + 0.035f, up) && inside(z, up + 0.035f) && inside(z, up - 0.035f);
			}
			// a bright edge, then stripes that climb toward the back
			float const up = float(H - y) / H, stripe = up * 1.5f + float(x) / W * 0.6f;
			int const tone = (deep < 5) ? 255 : ((stripe > 0.72f) && (stripe < 0.86f)) ? 235 : ((stripe > 0.92f) && (stripe < 0.99f)) ? 150 : int(34 + 46 * up);
			image.pixels[std::size_t(y) * W + (turned ? (W - 1 - x) : x)] = (rgb(unsigned(tone * 0x010101)) & 0xffffff) | unsigned(cover * 255 / 9) << 24;
		}
	return std::make_shared<texture>(image);
}


// boxes of colour, for what is the same on every cabinet of ours
struct patch { int x, y, w, h; unsigned color; };

std::shared_ptr<texture const> patch_texture(int width, int height, unsigned color, std::initializer_list<patch> patches)
{
	front_image image;
	image.width = width;
	image.height = height;
	image.pixels.assign(std::size_t(width) * height, rgb(color));
	for (patch const &p : patches)
		for (int y = std::max(p.y, 0); y < std::min(p.y + p.h, height); y++)
			for (int x = std::max(p.x, 0); x < std::min(p.x + p.w, width); x++)
				image.pixels[std::size_t(y) * width + x] = rgb(p.color);
	return std::make_shared<texture>(image);
}


// how far [a] is from [b] on a ring of [count]
float around(float a, float b, int count)
{
	float d = std::fmod(a - b, float(count));
	if (d > count / 2.0f)
		d -= count;
	if (d < -count / 2.0f)
		d += count;
	return d;
}

struct spot { float x, z, turn; };

spot on_ring(float d)
{
	float const a = d * 0.53f, radius = 9.4f;
	return { radius * std::sin(a), radius * (std::cos(a) - 1) - std::min(std::abs(d), 1.0f) * 0.9f, -a * 0.55f };
}

// where on the wall one looks from [eye]: across and up
struct wall_point { float u, v; };

wall_point on_wall(vec3 const &eye, vec3 const &ray)
{
	float const ox = eye.x * 0.7f, oz = eye.z - WALL_BACK, c = ox * ox + oz * oz - WALL_RADIUS * WALL_RADIUS;
	float const a = ray.x * ray.x + ray.z * ray.z, b = ox * ray.x + oz * ray.z;
	float const t = (-b + std::sqrt(std::max(b * b - a * c, 0.0f))) / a;
	return { (std::atan2(ox + t * ray.x, -(oz + t * ray.z)) / WALL_ANGLE + 1) / 2, (eye.y + t * ray.y) / WALL_HEIGHT };
}

// all of it that is seen among the games, with some to spare for the sway
struct wall_view
{
	float left = 1, right = 0, bottom = 1, top = 0;
	float low = 0, high = 0, wide = 0;  // seen in the middle of the screen, from its bottom to its top and across
};

wall_view const &seen_wall()
{
	static wall_view const result =
			[] ()
			{
				wall_view view;
				camera const from({ 0, GAMES_EYE_Y, GAMES_EYE_Z }, { 0, GAMES_TARGET_Y, 0 }, FIELD, 160, 90);
				for (int y = 0; y <= 90; y += 5)
					for (int x = 0; x <= 160; x += 5)
					{
						wall_point const at = on_wall(from.eye(), from.ray(float(x), float(y)));
						view.left = std::min(view.left, at.u);
						view.right = std::max(view.right, at.u);
						view.bottom = std::min(view.bottom, at.v);
						view.top = std::max(view.top, at.v);
					}
				view.low = on_wall(from.eye(), from.ray(80, 90)).v;
				view.high = on_wall(from.eye(), from.ray(80, 0)).v;
				view.wide = on_wall(from.eye(), from.ray(160, 45)).u - on_wall(from.eye(), from.ray(0, 45)).u;
				view.left -= 0.015f;
				view.right += 0.015f;
				view.bottom -= 0.02f;
				view.top += 0.02f;
				return view;
			}();
	return result;
}


spot in_row(float d, bool cabinet)
{
	float const k = std::abs(d), sign = (d < 0) ? -1.0f : 1.0f, first = std::min(k, 1.0f), step = cabinet ? 2.15f : 1.72f;
	return { ACTOR_X + sign * (first * (step + 0.3f) + (k - first) * step * 0.9f), -(first * 1.9f + (k - first) * 1.5f), -sign * first * (cabinet ? 0.30f : 0.62f) };
}

} // anonymous namespace


stage::stage(std::string home, std::map<std::string, std::string> const &consoles, pictures &source)
	: m_pictures(source)
	, m_home(std::move(home))
	, m_consoles(consoles)
	, m_plain(flat_texture())
	, m_side(side_texture(false))
	, m_side_back(side_texture(true))
	, m_door(patch_texture(256, 194, 0x15161c, { { 0, 0, 256, 6, 0x08090c }, { 0, 6, 256, 2, 0x2b2e39 }, { 76, 58, 104, 136, 0x2c2f3a }, { 79, 61, 98, 133, 0x1c1e26 }, { 88, 70, 36, 46, 0x101116 }, { 132, 70, 36, 46, 0x101116 }, { 103, 76, 6, 13, 0xf0603f }, { 147, 76, 6, 13, 0xf0603f }, { 98, 100, 16, 9, 0x3a3e4b },
			{ 142, 100, 16, 9, 0x3a3e4b }, { 88, 126, 80, 3, 0x2c2f3a }, { 124, 146, 9, 9, 0x737888 }, { 0, 180, 256, 14, 0x0b0c10 } }))
	, m_controls(patch_texture(256, 74, 0x1b1d26, { { 0, 0, 256, 5, 0x343845 }, { 40, 24, 10, 26, 0xc9ccd6 }, { 35, 14, 20, 18, 0xe4483b }, { 92, 20, 15, 15, 0xffd21f }, { 116, 16, 15, 15, 0x58c6ff }, { 140, 16, 15, 15, 0xff5f8f },
			{ 88, 44, 15, 15, 0xffd21f }, { 112, 40, 15, 15, 0x58c6ff }, { 136, 40, 15, 15, 0xff5f8f }, { 196, 12, 12, 12, 0xf2f3f8 }, { 220, 12, 12, 12, 0xf2f3f8 } }))
	, m_pool(6)
{
}


void stage::set_systems(std::vector<stage_system> systems)
{
	m_systems = std::move(systems);
	m_system = std::clamp(m_system, 0, std::max(int(m_systems.size()) - 1, 0));
	m_ring.put(float(m_system));
}


//============================================================
//  what is asked of it
//============================================================

void stage::show_system(int index)
{
	m_in_games = false;
	m_system = std::clamp(index, 0, std::max(int(m_systems.size()) - 1, 0));
	if (!m_systems.empty())
	{
		std::uint32_t const color = m_systems[m_system].color;
		m_lamp_to = { level(color & 255), level((color >> 8) & 255), level((color >> 16) & 255) };
	}
}


void stage::show_games(front_ui const &list, int system)
{
	bool const fresh = !m_in_games;
	m_in_games = true;
	m_system = std::clamp(system, 0, std::max(int(m_systems.size()) - 1, 0));
	std::uint32_t const color = list.accent();
	m_lamp_to = { level(color & 255), level((color >> 8) & 255), level((color >> 16) & 255) };
	m_turned = list.turned();

	int const count = int(list.listed());
	std::string const key = count ? list.selected()->key() : std::string();
	if (!fresh && (key == m_game) && (list.place() == m_selected) && !m_games.empty())
		return;
	// another list, or the same narrowed: nothing to move from
	bool const elsewhere = fresh || !count || m_games.empty() || (std::abs(list.place() - m_selected) >= count)
			|| std::none_of(m_games.begin(), m_games.end(), [&list, count] (shown_game const &g) { return (g.index < count) && (list.listed(g.index).key() == g.game.key()); });
	if (key != m_game)
		m_game_since = m_now;
	m_game = key;
	m_selected = count ? list.place() : 0;
	if (elsewhere)
		m_row.put(float(m_selected));
	// from far away only the last steps are walked
	m_row.at = std::clamp(m_row.at, m_selected - 3.0f, m_selected + 3.0f);
	m_games.clear();
	for (int i = std::max(m_selected - 4, 0); i < std::min(m_selected + 5, count); i++)
		m_games.push_back({ i, list.listed(i) });
}


void stage::launch(bool going)
{
	if (!going || !m_going)
		m_launch = 0;
	m_going = going;
}


//============================================================
//  models
//============================================================

std::shared_ptr<model const> stage::console_model(std::string const &background)
{
	return m_workshop.get("@" + background, 0,
			[this, background] () -> std::shared_ptr<model const>
			{
				std::string data;
				std::shared_ptr<front_image const> image;
				if (read_file(m_home + "/consoles/" + background + ".png", data, 32U << 20))
					image = decode_image(data);
				auto const own = m_consoles.find(background);
				if (!image && (own != m_consoles.end()))
					image = decode_image(own->second);
				return image ? make_photo(*fit_image(*image, 1100, 760)) : nullptr;
			});
}


std::shared_ptr<model const> stage::game_model(front_game const &game, bool selected, bool network, bool &more)
{
	more = true;                        // until nothing better is on its way
	using state = front_card::picture;
	std::string const name = game.key() + (m_italian ? "/it" : "/en");
	int const known = m_workshop.stage_of(name);
	std::string const title = game.title;

	if (!game.rom.empty())
	{
		// 0: ours with nothing in it; 10: the photograph; or ours, by how many
		// pictures of the game it is made with: 1 to 5, and 11 to 15 when there
		// was a photograph that will not do
		cabinet_parts parts;
		if (known < 0)
			return m_workshop.get(name, 0, [title] () { return make_cabinet({ }, title); });
		std::shared_ptr<model const> const made = m_workshop.get(name, 0, nullptr);
		front_card const photo = m_pictures.look(game, front_shot::CABINET, 640, 900, network);
		// one thing after the other: what comes next depends on it
		if (m_workshop.busy(name))
			return made;
		if (photo.image && (known < 10))
			return m_workshop.get(name, 10,
					[image = photo.image, title] () -> std::shared_ptr<model const>
					{
						std::shared_ptr<front_image const> const cut = cut_cabinet(*image);
						return cut ? make_photo(*cut) : nullptr;    // the one there is stays
					});
		if (photo.state == state::LOADING)
			return made;
		if (made && (made->what == model::kind::PHOTO))
		{
			more = false;
			return made;
		}
		bool waiting = false;
		int count = 0;
		auto const part =
				[this, &game, network, &waiting, &count] (front_shot shot, int width, int height)
				{
					front_card const card = m_pictures.look(game, shot, width, height, network);
					waiting = waiting || (card.state == state::LOADING);
					count += card.image ? 1 : 0;
					return card.image;
				};
		parts.marquee = part(front_shot::MARQUEE, 512, 256);
		parts.screen = part(front_shot::INGAME, 640, 480);
		parts.flyer = part(front_shot::FLYER, 512, 720);
		if (!parts.marquee)
			parts.logo = part(front_shot::TITLE, 1280, 480);
		more = waiting;
		if (waiting && !parts.screen)
			return made;
		parts.side = m_side;
		parts.side_back = m_side_back;
		parts.vertical = game.vertical;
		return m_workshop.get(name, ((known >= 10) ? 11 : 1) + count, [parts, title] () { return make_cabinet(parts, title); });
	}

	// 0: a plain box; 1: its cover; 2: its back too
	if (known >= 2)
	{
		more = false;                   // it had its cover already
		return m_workshop.get(name, 0, nullptr);
	}
	box_words words;
	words.title = title;
	words.system = game.system;
	words.color = m_systems.empty() ? 0 : m_systems[m_system].color;
	for (auto const &[label, value] : { std::pair(m_italian ? "Sistema: " : "System: ", &game.system), std::pair(m_italian ? "Regione: " : "Region: ", &game.region), std::pair(m_italian ? "Edizione: " : "Edition: ", &game.edition),
			std::pair(m_italian ? "Anno: " : "Year: ", &game.year), std::pair(m_italian ? "Editore: " : "Publisher: ", &game.maker), std::pair(m_italian ? "Emulatore: " : "Emulator: ", &game.emulator) })
		if (!value->empty())
			words.lines.push_back(label + *value);
	std::shared_ptr<model const> made = m_workshop.get(name, 0, [words] () { return make_box(nullptr, nullptr, words); });
	front_card const cover = m_pictures.look(game, front_shot::BOX, 560, 768, network);
	if (cover.image && (known < 1))
		made = m_workshop.get(name, 1, [image = cover.image, words] () { return make_box(image.get(), nullptr, words); });
	more = (cover.state == state::LOADING) || m_workshop.busy(name);
	if (selected && !more)
	{
		front_card const screen = m_pictures.look(game, front_shot::INGAME, 640, 480, network);
		if (screen.image)
			made = m_workshop.get(name, 2, [image = cover.image, screen = screen.image, words] () { return make_box(image.get(), screen.get(), words); });
	}
	return made;
}


// what stands there for a game: nothing for a moment while its photograph is
// looked for, and from one thing to a better one by degrees
stage::presence const &stage::appear(front_game const &game, bool selected, bool network)
{
	presence &there = m_present[game.key()];
	if (there.seen == m_now)
		return there;                   // twice on the same screen
	if (!there.seen || (m_now - there.seen > 2000))
	{
		there = presence();
		there.since = m_now;
	}
	float const passed = there.seen ? std::min(float(m_now - there.seen) / 1000, 0.05f) : 0;
	there.seen = m_now;

	bool more;
	std::shared_ptr<model const> made = game_model(game, selected, network, more);
	if (made && !there.now && more && (m_now - there.since < PATIENCE))
		made.reset();
	if (made && (made != there.now) && ((there.show >= 1) || !there.now))
	{
		there.before = there.now;
		there.now = made;
		there.show = 0;
	}
	if (there.now)
		there.show = std::min(there.show + passed * 5, 1.0f);
	if (there.show >= 1)
		there.before.reset();
	return there;
}


//============================================================
//  what is on the wall
//============================================================

void stage::choose_media()
{
	auto const own = std::find_if(m_games.begin(), m_games.end(), [this] (shown_game const &g) { return g.game.key() == m_game; });
	bool const wanted = m_in_games && !m_game.empty() && (own != m_games.end()) && (m_now - m_game_since >= MEDIA_DELAY);

	std::shared_ptr<front_image const> image;
	float ratio = 0;
	bool playing = false;
	if (wanted)
	{
		front_game const &game = own->game;
		front_card::picture state = front_card::picture::MISSING;
		front_card const screen = m_pictures.look(game, front_shot::INGAME, 640, 480, true);
		std::shared_ptr<std::string const> const video = m_videos ? m_pictures.video(game, state) : nullptr;
		m_player.play(game.file, video);
		video_player::view const view = m_player.now();
		if (video && view.image)
		{
			image = view.image;
			// what an arcade monitor showed fills it, whatever its pixels were
			ratio = !game.rom.empty() ? (game.vertical ? 0.75f : (4 / 3.0f)) : view.ratio;
			if (!game.rom.empty() && (view.ratio > 3))
				ratio = 8 / 3.0f;       // two of them, side by side
			playing = true;
			if (m_now - m_game_since >= AHEAD_DELAY)
				for (shown_game const &g : m_games)
					if (std::abs(g.index - m_selected) == 1)
						m_pictures.expect_video(g.game);
		}
		else if (screen.image)
		{
			image = screen.image;
			ratio = float(image->width) / image->height;
			if (!game.rom.empty() && (ratio > 3))
				ratio = 8 / 3.0f;
		}
	}
	else
		m_player.play(std::string(), nullptr);

	// the one before goes dark first
	bool const same = m_media && (m_media_of == m_game) && image;
	if (same || (image && (!m_media || (m_media_lit <= DIM))))
	{
		if (!m_media)
			m_media_lit = DIM;
		m_media = image;
		m_media_ratio = ratio;
		m_media_of = m_game;
		m_playing = playing;
	}
	else if (m_media && (m_media_show <= 0))
	{
		m_media.reset();
		m_playing = false;
	}
	else if (m_media && (m_media_of != m_game))
		m_playing = false;
}


//============================================================
//  movement
//============================================================

// like something on a spring that never goes past [target], in about [time]
// seconds; the same however long the frames are
void stage::glide::follow(float target, float time, float dt)
{
	float const pull = 5.8f / time, left = at - target, push = (speed + pull * left) * dt, rest = std::exp(-pull * dt);
	speed = (speed - pull * push) * rest;
	at = target + (left + push) * rest;
}


void stage::move(float dt)
{
	float const near = 1 - std::exp(-dt * 7.5f);
	int const count = std::max(int(m_systems.size()), 1);
	m_ring.follow(m_ring.at + around(float(m_system), m_ring.at, count), 0.42f, dt);
	m_ring.at = std::fmod(m_ring.at + count, float(count));
	m_row.follow(float(m_selected), 0.38f, dt);
	m_turn.follow(m_turned ? 1.0f : 0.0f, 0.55f, dt);
	float const mix = m_in_games ? 1 : 0;
	m_mix = (m_mix < mix) ? std::min(m_mix + dt * 1.9f, mix) : std::max(m_mix - dt * 1.9f, mix);
	m_lamp = m_lamp + (m_lamp_to - m_lamp) * near;
	if (m_going)
		m_launch = std::min(m_launch + dt * 0.85f, 1.0f);

	std::string const place = m_systems.empty() ? std::string("space") : m_systems[m_system].place;
	if (m_place.empty())
		m_place = place;
	if (place != m_place)
	{
		m_dip = std::max(m_dip - dt * 5, 0.0f);
		if (m_dip <= 0)
		{
			m_place = place;
			m_art_at = -1;
		}
	}
	else
		m_dip = std::min(m_dip + dt * 3, 1.0f);

	bool const mine = m_media_of == m_game, show = m_media && m_in_games && (mine || (m_now - m_game_since < MEDIA_WAIT));
	m_media_lit = mine ? std::min(m_media_lit + dt * 4, 1.0f) : std::max(m_media_lit - dt * 6, DIM);
	m_media_show = std::clamp(m_media_show + (show ? dt * 4 : -dt * 7), 0.0f, 1.0f);
}


//============================================================
//  what stands on the floor
//============================================================

paint stage::light(vec3 const &normal, vec3 const &at, float dim, float wrap, float emit, float fade) const
{
	vec3 const toward = unit(vec3{ m_focus - 3, 6, 7 } - at);
	float const lamp = std::lerp(std::max(dot(normal, toward), 0.0f), 1.0f, wrap) * 1.25f;
	float const left = std::max(dot(normal, unit({ -0.8f, 0.2f, -0.1f })), 0.0f) * 0.8f, right = std::max(dot(normal, unit({ 0.8f, 0.3f, 0 })), 0.0f) * 0.35f;
	float const far = 1 - std::clamp((length(at - m_camera->eye()) - 8) * 0.09f, 0.0f, 0.72f);
	auto const channel =
			[=] (float own, float sky, float lamp_color)
			{
				float const l = dim * far * (0.10f + own * (0.10f + left) + sky * right + lamp * lamp_color + emit);
				return std::min(int(256 * seen(l / (1 + l * 0.22f))), 256);
			};
	paint how;
	how.red = channel(m_lamp.x, 0.55f, 1);
	how.green = channel(m_lamp.y, 0.7f, 0.98f);
	how.blue = channel(m_lamp.z, 1, 0.95f);
	how.alpha = int(256 * std::clamp(fade, 0.0f, 1.0f));
	return how;
}


// in the thing's own directions; the mirror below the floor gets it too
void stage::add(matrix const &place, texture const &picture, vec3 const &origin, vec3 const &side, vec3 const &up, paint how, unsigned joined, bool both_sides, bool mirror)
{
	auto const turned = [&place] (vec3 const &v) { return place.x * v.x + place.y * v.y + place.z * v.z; };
	vec3 const corner = place.at + turned(origin), across = turned(side), along = turned(up);
	facet const real(*m_camera, picture, corner, across, along, how, joined);
	if (real.visible() && (both_sides || real.in_front()))
		m_faces.push_back(real);
	how.fades = true;
	auto const below = [] (vec3 const &v) { return vec3{ v.x, -v.y, v.z }; };
	if (!mirror)
		return;
	// on a picture it is only a hint
	how.alpha = how.alpha * int(256 - 150 * m_media_show * m_media_lit) >> 8;
	facet const mirrored(*m_camera, picture, below(corner), below(across), below(along), how, joined);
	// a mirror turns what is in front around
	if (mirrored.visible() && (both_sides || !mirrored.in_front()))
		m_mirrored.push_back(mirrored);
}


void stage::add_photo(model const &m, float height, vec3 const &at, float turn, float dim, float fade, int layers)
{
	float const width = height * m.front->ratio(), c = std::cos(turn), s = std::sin(turn);
	vec3 const across{ c, 0, -s }, forward{ s, 0, c };
	matrix const place{ across, { 0, 1, 0 }, forward, at };
	paint const front = light(forward, at, dim, 0.92f, 0, fade);
	// darker copies behind it make it thick
	paint behind = light(forward, at, 1, 0.92f, 0, fade);
	behind.flat = 0xff393030U;
	behind.behind = fade >= 1;
	for (int i = layers; i >= 0; i--)
		add(place, *m.front, { -width / 2, 0, i * -0.02f }, { width, 0, 0 }, { 0, height, 0 }, i ? behind : front, 0, true, !i);
}


void stage::add_box(model const &m, vec3 const &at, float turn, float size, float dim, float fade)
{
	float const ratio = std::clamp(m.front->ratio(), 0.55f, 1.6f);
	float const h = ((ratio < 1) ? 2.2f : (2.1f / ratio)) * size, w = h * ratio / 2, d = BOX_DEPTH * size;
	float const c = std::cos(turn), s = std::sin(turn);
	matrix const place{ { c, 0, -s }, { 0, 1, 0 }, { s, 0, c }, at };
	vec3 const eye = m_camera->eye() - at, own{ dot(eye, place.x), 0, dot(eye, place.z) };
	bool const front = own.z > d, back = own.z < -d, left = own.x < -w, right = own.x > w;
	unsigned const joined = (front ? facet::RIGHT : 0) | (back ? facet::LEFT : 0);
	paint edge = light(place.x, at, dim, 0.3f, 0, fade);
	edge.flat = 0xff3c3432U;
	vec3 const up{ 0, h, 0 };
	// the thin sides first: the large ones close the seam
	add(place, *m_plain, { -w, h, d }, { 2 * w, 0, 0 }, { 0, 0, -2 * d }, edge, facet::BOTTOM | facet::TOP, false);
	add(place, *m_plain, { -w, 0, -d }, { 2 * w, 0, 0 }, { 0, 0, 2 * d }, edge, facet::BOTTOM | facet::TOP, false);
	if (left)
		add(place, *m.spine, { -w, 0, -d }, { 0, 0, 2 * d }, up, light(place.x * -1, at, dim, 0.5f, 0, fade), joined, false);
	if (right)
		add(place, *m_plain, { w, 0, d }, { 0, 0, -2 * d }, up, edge, (front ? facet::LEFT : 0) | (back ? facet::RIGHT : 0), false);
	add(place, *m.front, { -w, 0, d }, { 2 * w, 0, 0 }, up, light(place.z, at, dim, 0.55f, 0, fade), 0, false);
	add(place, *m.back, { w, 0, -d }, { -2 * w, 0, 0 }, up, light(place.z * -1, at, dim, 0.6f, 0, fade), 0, false);
}


void stage::add_cabinet(model const &m, vec3 const &at, float turn, float size, float dim, float fade, bool lit)
{
	float const c = std::cos(turn), s = std::sin(turn), w = CABINET_W;
	matrix const place{ { c * size, 0, -s * size }, { 0, size, 0 }, { s * size, 0, c * size }, at };
	vec3 const across{ c, 0, -s }, forward{ s, 0, c };
	auto const tinted =
			[&m] (paint how)
			{
				how.red = how.red * int((m.color & 255) + 1) >> 8;
				how.green = how.green * int(((m.color >> 8) & 255) + 1) >> 8;
				how.blue = how.blue * int(((m.color >> 16) & 255) + 1) >> 8;
				return how;
			};
	// what is seen of the other side's inside
	paint inside = light(forward, at, dim * 0.4f, 0.5f, 0, fade);
	inside.flat = 0xff302a28U;
	vec3 const up{ 0, CABINET_H, 0 };
	for (float const x : { -w, w })
		add(place, *m_side, { x, 0, SIDE_FROM }, { 0, 0, SIDE_DEEP }, up, inside, 0, true);

	auto const strip =
			[&] (int from, texture const &picture, paint const &how, float inset, float out)
			{
				vec3 const a{ -w, SIDE[from][1], SIDE[from][0] }, b{ -w, SIDE[from + 1][1], SIDE[from + 1][0] }, along = b - a, normal = unit(cross({ 1, 0, 0 }, along));
				add(place, picture, a + along * inset + vec3{ inset * 0.8f, 0, 0 } + normal * out, { 2 * w - inset * 1.6f, 0, 0 }, along * (1 - 2 * inset), how, (inset > 0) ? 0 : (facet::BOTTOM | facet::TOP), false);
			};
	auto const plain = [&] (std::uint32_t color, float emit) { paint how = light(forward, at, dim, 0.4f, emit, fade); how.flat = color; return how; };
	strip(5, *m_plain, plain(0xff1c1816U, 0), 0, 0);
	strip(5, *m.back, light(forward, at, 1, 0.2f, lit ? 1.1f : 0.25f, fade), 0.085f, 0.012f);
	strip(6, *m_plain, plain(0xff2a2422U, lit ? 0.4f : 0), 0, 0);
	strip(7, *m.front, light(forward, at, 1, 0.2f, lit ? 1.1f : 0.3f, fade), 0, 0);
	strip(4, *m_controls, light({ 0, 1, 0 }, at, dim, 0.5f, 0, fade), 0, 0);
	strip(3, *m_plain, tinted(plain(0xffffffffU, 0)), 0, 0);
	strip(2, *m_plain, plain(0xff201c1aU, 0), 0, 0);
	strip(1, *m_door, light(forward, at, dim, 0.35f, 0, fade), 0, 0);
	paint const left = light(across * -1, at, dim, 0.62f, 0, fade), right = light(across, at, dim, 0.62f, 0, fade);
	add(place, m.side ? *m.side : *m_side, { -w, 0, SIDE_FROM }, { 0, 0, SIDE_DEEP }, up, m.side ? left : tinted(left), 0, false);
	add(place, m.side_back ? *m.side_back : *m_side_back, { w, 0, SIDE_FROM + SIDE_DEEP }, { 0, 0, -SIDE_DEEP }, up, m.side_back ? right : tinted(right), 0, false);
}


// all that is there this frame, from the farthest
void stage::build(int width, int height)
{
	float const mix = ease(m_mix), fly = ease(m_launch);
	float const sway = float(std::sin(m_time * 0.31)) * 0.22f, rise = float(std::sin(m_time * 0.23)) * 0.05f;
	bool cabinet = false;
	for (shown_game const &g : m_games)
		if (g.game.key() == m_game)
			cabinet = !g.game.rom.empty();
	vec3 eye{ sway, GAMES_EYE_Y + rise, std::lerp(8.6f, GAMES_EYE_Z, mix) }, target{ 0, std::lerp(1.42f, GAMES_TARGET_Y, mix), 0 };
	if (fly > 0)
	{
		eye = eye + ((cabinet ? vec3{ ACTOR_X, 2.3f, 1.9f } : vec3{ ACTOR_X, 1.6f, 1.6f }) - eye) * fly;
		target = target + ((cabinet ? vec3{ ACTOR_X, 2.15f, 0 } : vec3{ ACTOR_X, 1.55f, 0 }) - target) * fly;
	}
	m_camera = std::make_unique<camera>(eye, target, FIELD, width, height);
	m_focus = ACTOR_X * mix;
	m_faces.clear();
	m_mirrored.clear();
	m_shadows.clear();
	m_used.clear();

	auto const stand_one =
			[this] (std::shared_ptr<model const> const &m, vec3 const &at, float turn, float size, float dim, float fade, int layers, bool lit, float most)
			{
				if (!m)
					return;
				m_used.push_back(m);        // until the frame is drawn
				if (m->what == model::kind::BOX)
					add_box(*m, at, turn, size, dim, fade);
				else if (m->what == model::kind::CABINET)
					add_cabinet(*m, at + vec3{ -0.45f * std::sin(turn), 0, -0.45f * std::cos(turn) }, turn, size * 0.97f, dim, fade, lit);
				else
					add_photo(*m, std::min(((m->front->ratio() > 0.85f) ? 2.7f : 3.35f) * size, most / m->front->ratio()), at, turn, dim, fade, layers);
			};

	auto const stand =
			[&stand_one] (presence const &there, vec3 const &at, float turn, float size, float dim, float fade, int layers, bool lit, float most)
			{
				if (there.before)
					stand_one(there.before, at, turn, size, dim, fade, layers, lit, most);
				stand_one(there.now, at, turn, size, dim, fade * ease(there.show), layers, lit, most);
			};

	if (mix < 0.999f)
	{
		int const count = int(m_systems.size());
		std::vector<std::pair<float, int> > order;
		for (int i = 0; i < count; i++)
			if (float const d = around(float(i), m_ring.at, count); std::abs(d) < 2.6f)
				order.emplace_back(d, i);
		std::sort(order.begin(), order.end(), [] (auto const &a, auto const &b) { return std::abs(a.first) > std::abs(b.first); });
		for (auto const &[d, i] : order)
		{
			stage_system const &system = m_systems[i];
			spot const where = on_ring(d);
			float const on = std::clamp(1 - std::abs(d), 0.0f, 1.0f), dim = std::lerp(0.42f, 1.0f, on), fade = std::clamp(2.5f - std::abs(d), 0.0f, 1.0f) * (1 - std::clamp(mix * 1.4f - 0.4f, 0.0f, 1.0f));
			float const z = where.z - mix * 12, turn = where.turn + float(std::sin(m_time * 0.5)) * 0.09f * on, c = std::cos(where.turn), s = std::sin(where.turn);
			int const layers = (on > 0.3f) ? 5 : 3;
			std::shared_ptr<model const> const console = console_model(system.background);
			if (console)
			{
				m_used.push_back(console);
				float const ratio = console->front->ratio(), wide = (ratio > 1.4f) ? 3.9f : (ratio > 1) ? 3.0f : 1.9f;
				add_photo(*console, std::min(wide / ratio, 2.9f), { where.x, on * (0.10f + float(std::sin(m_time * 1.1)) * 0.03f), z }, turn, dim, fade, layers);
				m_shadows.push_back({ where.x, z, 4.6f, 1.3f, 0.85f * fade });
				continue;
			}
			// three of its games, or of the systems, one in front
			struct part { std::shared_ptr<model const> made; presence const *there; };
			std::vector<part> parts;
			for (front_game const &game : system.games)
				if (parts.size() < 3)
					{
					presence const &there = appear(game, false, std::abs(d) < 0.6f);
					parts.push_back({ there.now, &there });
				}
			if (parts.empty())
				for (stage_system const &other : m_systems)
					if ((parts.size() < 3) && (m_consoles.count(other.background) || is_file(m_home + "/consoles/" + other.background + ".png")))
						parts.push_back({ console_model(other.background), nullptr });
			static constexpr float PLACES[3][3] = { { 0, 0.15f, 0 }, { -1.35f, -0.55f, 0.16f }, { 1.35f, -0.55f, -0.16f } };
			for (std::size_t k = parts.size(); k-- > 0; )
			{
				auto const &[dx, dz, bend] = PLACES[k];
				bool const boxes = parts[k].made && (parts[k].made->what == model::kind::BOX);
				float const spread = boxes ? 1.15f : parts[k].there ? 1.0f : 1.5f;
				vec3 const at{ where.x + dx * spread * c, boxes ? (0.12f + on * float(std::sin(m_time * 1.1 + int(k))) * 0.03f) : 0, z + dz - dx * spread * s };
				if (parts[k].there)
					stand(*parts[k].there, at, turn + bend * (boxes ? 1.6f : 1), k ? 0.87f : 0.9f, dim, fade, layers, on > 0.5f, 2.6f);
				else if (parts[k].made)
				{
					m_used.push_back(parts[k].made);
					add_photo(*parts[k].made, std::min(2.7f / parts[k].made->front->ratio(), 2.2f), at, turn + bend, dim, fade, layers);
				}
			}
			m_shadows.push_back({ where.x, z, 6, 1.5f, 0.85f * fade });
		}
	}

	if (mix > 0.001f)
	{
		std::vector<std::pair<float, shown_game const *> > order;
		for (shown_game const &g : m_games)
			if (float const d = g.index - m_row.at; std::abs(d) < 4.5f)
				order.emplace_back(d, &g);
		// asked for from the nearest, drawn from the farthest
		std::sort(order.begin(), order.end(), [] (auto const &a, auto const &b) { return std::abs(a.first) < std::abs(b.first); });
		std::vector<presence const *> made;
		for (auto const &[d, g] : order)
			made.push_back(&appear(g->game, g->index == m_selected, m_in_games && (std::abs(g->index - m_selected) <= 2)));
		for (std::size_t k = order.size(); k-- > 0; )
		{
			auto const &[d, g] = order[k];
			bool const arcade = !g->game.rom.empty();
			spot const where = in_row(d, arcade);
			float const on = std::clamp(1 - std::abs(d), 0.0f, 1.0f), dim = std::lerp(0.5f, 1.0f, on), fade = std::clamp(4.5f - std::abs(d), 0.0f, 1.0f) * std::min(mix * 3, 1.0f), x = where.x + (1 - mix) * 10;
			if (arcade)
				stand(*made[k], { x, 0, where.z }, where.turn + on * float(std::sin(m_time * 0.5)) * 0.10f, 1, dim, fade, (on > 0.3f) ? 7 : 4, on > 0.5f, 3.4f);
			else
				stand(*made[k], { x, on * (0.42f + float(std::sin(m_time * 1.1)) * 0.035f), where.z }, where.turn + on * (0.50f + float(std::sin(m_time * 0.6)) * 0.16f) + on * m_turn.at * PI, 1, dim, fade, 0, false, 3);
			m_shadows.push_back({ x, where.z, arcade ? 2.8f : 2.2f, 1.1f, 0.85f * fade });
		}
	}
}


//============================================================
//  the wall
//============================================================

// where on the wall each pixel looks: across and up, both 0 to 1, and less than
// 0 up for what is seen in the floor
void stage::map_wall(int first, int last)
{
	int const across = m_camera->width() / GRID_X + 2;
	vec3 const &eye = m_camera->eye();
	for (int j = first; j < last; j++)
		for (int i = 0; i < across; i++)
		{
			wall_point const point = on_wall(eye, m_camera->ray(float(i * GRID_X), float(j * GRID_Y)));
			std::size_t const at = std::size_t(j) * across + i;
			m_wall_u[at] = point.u;
			m_wall_v[at] = point.v;

			// how bright it is here: darker at its ends, and in the middle where
			// the things are
			float const u = m_wall_u[at], up = std::abs(m_wall_v[at]);
			m_wall_light[at] = 256 * seen(between(u, 0, 0.12f) * between(1 - u, 0, 0.12f) * std::lerp(0.62f, 1.0f, between(std::abs(u - 0.5f) * 2 + up * 0.5f, 0, 0.55f)) * m_dip);
		}
}


void stage::place_media()
{
	wall_view const &view = seen_wall();
	m_media_box[0] = view.left;
	m_media_box[1] = view.right;
	m_media_box[2] = view.bottom;
	m_media_box[3] = view.top;
	if ((m_wide_of != m_media) || (m_wide_ratio != m_media_ratio))
		spread_media();
}


// the picture is seen whole, a little wider than it was; the rest of the wall
// gets what is at its edges, mirrored, out of focus and darker
void stage::spread_media()
{
	constexpr float ACROSS = 2 * WALL_ANGLE * WALL_RADIUS, WIDER = 1.1f, SEAM = 0.05f, INSIDE = 0.92f;    // or the bend takes its corners
	constexpr int W = 24, H = 18;
	wall_view const &view = seen_wall();
	m_wide_of = m_media;
	m_wide_ratio = m_media_ratio;
	front_image const &from = *m_media;
	float const ratio = std::clamp(m_media_ratio, 0.4f, 3.0f) * WIDER, all_w = (view.right - view.left) * ACROSS, all_h = (view.top - view.bottom) * WALL_HEIGHT;
	float const high = std::min((view.high - view.low) * WALL_HEIGHT * INSIDE, view.wide * ACROSS / ratio), wide = high * ratio;
	int const w = std::max(int(from.width * std::max(all_w / wide, 1.0f)), from.width), h = std::max(int(from.height * std::max(all_h / high, 1.0f)), from.height);
	int const left = (w - from.width) / 2, top = std::clamp(int(h * (view.top - (view.high + view.low) / 2) / (view.top - view.bottom)) - from.height / 2, 0, h - from.height);
	m_wide.width = w;
	m_wide.height = h;
	m_wide.pixels.resize(std::size_t(w) * h);

	// what is left of it out of focus
	std::array<std::array<float, 3>, W * H> soft{ }, other;
	for (int j = 0; j < H; j++)
		for (int i = 0; i < W; i++)
		{
			auto &sum = soft[j * W + i];
			for (int part = 0; part < 36; part++)
			{
				std::uint32_t const pixel = from.pixels[std::size_t((j * 6 + part / 6) * from.height / (H * 6)) * from.width + (i * 6 + part % 6) * from.width / (W * 6)];
				for (int c = 0; c < 3; c++)
					sum[c] += ((pixel >> (8 * c)) & 255) / 36.0f;
			}
		}
	for (int turn = 0; turn < 2; turn++)
	{
		for (int j = 0; j < H; j++)
			for (int i = 0; i < W; i++)
				for (int c = 0; c < 3; c++)
				{
					float sum = 0;
					for (int part = 0; part < 9; part++)
						sum += soft[std::clamp(j + part / 3 - 1, 0, H - 1) * W + std::clamp(i + part % 3 - 1, 0, W - 1)][c];
					other[j * W + i][c] = sum / 9;
				}
		soft = other;
	}

	// for a column or a row: where that is looked at, and how much of it is seen
	struct place { int at; float part, blur, light; };
	auto const places =
			[] (int count, int first, int inside, int cells)
			{
				std::vector<place> result(count);
				for (int i = 0; i < count; i++)
				{
					float const p = (i + 0.5f - first) / inside, out = std::max(-p, p - 1), q = std::clamp((p < 0) ? -p : (p > 1) ? (2 - p) : p, 0.0f, 1.0f);
					float const at = std::clamp(q * cells - 0.5f, 0.0f, cells - 1.001f);
					// where it comes to its end there is nothing to join
					bool const whole = count - inside < 4;
					result[i] = { int(at), at - int(at), whole ? 0.0f : ease(std::clamp(1 + out / SEAM, 0.0f, 1.0f)), whole ? 1.0f : std::lerp(0.8f, 0.36f, between(out, 0, 0.45f)) };
				}
				return result;
			};
	std::vector<place> const columns = places(w, left, from.width, W), rows = places(h, top, from.height, H);
	m_pool.run(unsigned(h + 15) / 16,
			[&] (unsigned part, unsigned)
			{
				for (int y = int(part) * 16; y < std::min(int(part + 1) * 16, h); y++)
				{
					place const &row = rows[y];
					std::uint32_t *const to = &m_wide.pixels[std::size_t(y) * w];
					std::uint32_t const *const own = &from.pixels[std::size_t(std::clamp(y - top, 0, from.height - 1)) * from.width];
					for (int x = 0; x < w; x++)
					{
						place const &column = columns[x];
						float const blur = std::max(row.blur, column.blur);
						if (blur <= 0)
						{
							to[x] = own[x - left];
							continue;
						}
						auto const *const near = &soft[row.at * W + column.at];
						std::uint32_t const pixel = own[std::clamp(x - left, 0, from.width - 1)];
						std::uint32_t result = 0xff000000U;
						for (int c = 0; c < 3; c++)
						{
							float const far = std::lerp(std::lerp(near[0][c], near[1][c], column.part), std::lerp(near[W][c], near[W + 1][c], column.part), row.part) * std::min(row.light, column.light);
							result |= std::uint32_t(std::lerp(float((pixel >> (8 * c)) & 255), far, blur)) << (8 * c);
						}
						to[x] = result;
					}
				}
			});
}


// the dots of some rows, and what shines between them
void stage::light_wall(int top, int bottom)
{
	constexpr float POWER = 0.66f;
	auto const &table = levels();
	float const dim = 1 - 0.62f * m_media_show, glow = m_media_light.empty() ? 0 : 0.55f * m_media_show * m_media_lit;
	for (int y = top; y < bottom; y++)
	{
		float const sy = std::clamp((y + 0.5f) / 8 - 0.5f, 0.0f, PLACE_H / 8 - 1.001f);
		int const row = int(sy);
		for (int x = 0; x < PLACE_W; x++)
		{
			std::size_t const at = std::size_t(y) * PLACE_W + x;
			std::uint32_t const pixel = m_art[at];
			float const sx = std::clamp((x + 0.5f) / 8 - 0.5f, 0.0f, PLACE_W / 8 - 1.001f);
			int const column = int(sx);
			float const *const soft = &m_soft[(std::size_t(row) * (PLACE_W / 8) + column) * 3];
			float shine = 0;
			std::uint32_t color = 0;
			if (glow > 0)
			{
				// the picture's own light on the wall around it
				float const u = (x + 0.5f) / PLACE_W, v = 1 - (y + 0.5f) / PLACE_H;
				float const du = std::max({ m_media_box[0] - u, u - m_media_box[1], 0.0f }) * 3.3f, dv = std::max({ m_media_box[2] - v, v - m_media_box[3], 0.0f });
				shine = glow * std::exp(-std::sqrt(du * du + dv * dv) * 5.5f);
				int const across = std::clamp(int((u - m_media_box[0]) / (m_media_box[1] - m_media_box[0]) * 8), 0, 7), up = std::clamp(int((m_media_box[3] - v) / (m_media_box[3] - m_media_box[2]) * 6), 0, 5);
				color = m_media_light[std::size_t(up) * 8 + across];
			}
			std::uint32_t lit = 0xff000000U, gap = 0xff000000U;
			for (int c = 0; c < 3; c++)
			{
				int const shift = 8 * c;
				float const *const under = soft + PLACE_W / 8 * 3;
				float const blur = std::lerp(std::lerp(soft[c], soft[c + 3], sx - column), std::lerp(under[c], under[c + 3], sx - column), sy - row) * 0.12f;
				float const own = table[(pixel >> shift) & 255] * 1.1f, extra = shine * table[(color >> shift) & 255];
				lit |= shown_light(((own + blur) * dim + extra) * POWER) << shift;
				gap |= shown_light(((own * 0.34f + blur) * dim + extra * 0.4f) * POWER) << shift;
			}
			m_lit[at] = lit;
			m_gap[at] = gap;
		}
	}
}


void stage::paint_wall(std::uint32_t *row, int y) const
{
	int const width = m_camera->width(), across = width / GRID_X + 2, j = y / GRID_Y;
	float const part = float(y % GRID_Y) / GRID_Y;
	float const *const u0 = &m_wall_u[std::size_t(j) * across], *const u1 = u0 + across, *const v0 = &m_wall_v[std::size_t(j) * across], *const v1 = v0 + across;
	__m128i const zero = _mm_setzero_si128();
	front_image const *const media = (m_media && (m_media_show > 0)) ? &m_wide : nullptr;
	float const box_w = m_media_box[1] - m_media_box[0], box_h = m_media_box[3] - m_media_box[2];
	int const strength = int(256 * m_media_show);

	float const *const l0 = &m_wall_light[std::size_t(j) * across], *const l1 = l0 + across;
	// a reflection is weaker, more so from higher up
	static std::array<float, 65> const mirror =
			[] ()
			{
				std::array<float, 65> result;
				for (int i = 0; i < 65; i++)
					result[i] = seen(0.42f * std::exp(-i / 64.0f * WALL_HEIGHT * 0.10f));
				return result;
			}();
	auto const bright = [l0, l1, part] (int i, float v) { return (std::abs(v) > 1) ? 0.0f : std::lerp(l0[i], l1[i], part) * ((v < 0) ? mirror[unsigned(-v * 64)] : 1.0f); };

	float ua = std::lerp(u0[0], u1[0], part), va = std::lerp(v0[0], v1[0], part), la = bright(0, va);
	for (int i = 0, x = 0; x < width; i++)
	{
		float const ub = std::lerp(u0[i + 1], u1[i + 1], part), vb = std::lerp(v0[i + 1], v1[i + 1], part), lb = bright(i + 1, vb);
		int const end = std::min(x + GRID_X, width);
		int u = int(ua * PLACE_W * DOT * 16), v = int(va * PLACE_H * DOT * 16), l = int(la * 16);
		int const du = int((ub - ua) * PLACE_W * DOT), dv = int((vb - va) * PLACE_H * DOT), dl = int(lb - la);
		float const size = GRID_X / std::max((ub - ua) * PLACE_W, 0.01f);
		auto const &mask = the_dots().of(size);
		bool const pictured = media && (ub > m_media_box[0]) && (ua < m_media_box[1]) && (std::max(va, vb) > m_media_box[2]) && (std::min(va, vb) < m_media_box[3]);
		auto const &fine = the_dots().of(size / 3);
		// the same steps in the picture, in 1/65536 of its pixels
		std::int64_t px = 0, py = 0, dpx = 0, dpy = 0, most_x = 0, most_y = 0, edge_x = 1, edge_y = 1;
		if (pictured)
		{
			float const mu = media->width * 65536.0f / box_w, mv = media->height * 65536.0f / box_h;
			px = std::int64_t((ua - m_media_box[0]) * mu);
			dpx = std::int64_t((ub - ua) * mu / GRID_X);
			py = std::int64_t((m_media_box[3] - va) * mv);
			dpy = std::int64_t((va - vb) * mv / GRID_X);
			most_x = std::int64_t(media->width) << 16;
			most_y = std::int64_t(media->height) << 16;
			edge_x = std::max<std::int64_t>(std::int64_t(mu / PLACE_W) >> 8, 1);    // one dot of the wall
			edge_y = std::max<std::int64_t>(std::int64_t(mv / PLACE_H) >> 8, 1);
		}
		// the picture has a light of its own: less toward the ends, as the wall turns
		auto const glass = [this] (float at) { float const side = std::abs(at - 0.5f) * 2; return 256 * m_media_lit * (1 - 0.34f * std::min(side * side * 1.6f, 1.0f)); };
		int own = pictured ? int(glass(ua) * 16) : 0;
		int const down = pictured ? (int((glass(ub) - glass(ua)))) : 0;
		// nothing of the dots behind it is seen
		std::int64_t const margin_x = edge_x << 8, margin_y = edge_y << 8, last_px = px + dpx * (end - x), last_py = py + dpy * (end - x);
		bool const covered = pictured && (strength == 256) && (std::min(px, last_px) > margin_x) && (std::max(px, last_px) < most_x - margin_x) && (std::min(py, last_py) > margin_y) && (std::max(py, last_py) < most_y - margin_y);
		if (covered)
		{
			__m128i const full = _mm_set1_epi16(256);
			for (; x < end; x++, u += du, v += dv, own += down, px += dpx, py += dpy)
			{
				int const fx = std::clamp(int(px >> 8) - 128, 0, (media->width - 1) * 256 - 1), fy = std::clamp(int(py >> 8) - 128, 0, (media->height - 1) * 256 - 1);
				std::uint32_t const *const from = &media->pixels[std::size_t(fy >> 8) * media->width + (fx >> 8)];
				__m128i const above = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<__m128i const *>(from)), zero), below = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<__m128i const *>(from + media->width)), zero);
				__m128i const right = _mm_set1_epi16(short(fx & 255)), lower = _mm_set1_epi16(short(fy & 255));
				__m128i const two = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(above, _mm_sub_epi16(full, lower)), _mm_mullo_epi16(below, lower)), 8);
				__m128i const picture = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(two, _mm_sub_epi16(full, right)), _mm_mullo_epi16(_mm_srli_si128(two, 8), right)), 8);
				int const dot = 196 + (fine[unsigned((v >> 4) * 3) % DOT][unsigned((u >> 4) * 3) % DOT] * 60 >> 8);
				__m128i const pixel = _mm_srli_epi16(_mm_mullo_epi16(picture, _mm_set1_epi16(short(dot * (own >> 4) >> 8))), 8);
				row[x] = std::uint32_t(_mm_cvtsi128_si32(_mm_packus_epi16(pixel, zero))) | 0xff000000U;
			}
		}
		for (int k = 0; x < end; x++, k++, u += du, v += dv, l += dl, own += down, px += dpx, py += dpy)
		{
			int const du16 = std::clamp(u >> 4, 0, PLACE_W * DOT - 1), dv16 = std::min(std::abs(v) >> 4, PLACE_H * DOT - 1);
			std::size_t const at = std::size_t(PLACE_H - 1 - dv16 / DOT) * PLACE_W + du16 / DOT;
			int const on = mask[dv16 % DOT][du16 % DOT];
			__m128i const lit = _mm_unpacklo_epi8(_mm_cvtsi32_si128(int(m_lit[at])), zero), gap = _mm_unpacklo_epi8(_mm_cvtsi32_si128(int(m_gap[at])), zero);
			__m128i pixel = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(lit, _mm_set1_epi16(short(on))), _mm_mullo_epi16(gap, _mm_set1_epi16(short(256 - on)))), 8);
			pixel = _mm_srli_epi16(_mm_mullo_epi16(pixel, _mm_set1_epi16(short(l >> 4))), 8);
			if (pictured)
			{
				if ((px > 0) && (px < most_x) && (py > 0) && (py < most_y))
				{
					int const fx = std::clamp(int(px >> 8) - 128, 0, (media->width - 1) * 256 - 1), fy = std::clamp(int(py >> 8) - 128, 0, (media->height - 1) * 256 - 1);
					std::uint32_t const *const from = &media->pixels[std::size_t(fy >> 8) * media->width + (fx >> 8)];
					__m128i const above = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<__m128i const *>(from)), zero), below = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<__m128i const *>(from + media->width)), zero);
					__m128i const full = _mm_set1_epi16(256), right = _mm_set1_epi16(short(fx & 255)), lower = _mm_set1_epi16(short(fy & 255));
					__m128i const two = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(above, _mm_sub_epi16(full, lower)), _mm_mullo_epi16(below, lower)), 8);
					__m128i picture = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(two, _mm_sub_epi16(full, right)), _mm_mullo_epi16(_mm_srli_si128(two, 8), right)), 8);
					// finer dots, so that there is something to recognise
					int const dot = 196 + (fine[unsigned((v >> 4) * 3) % DOT][unsigned((u >> 4) * 3) % DOT] * 60 >> 8);
					picture = _mm_srli_epi16(_mm_mullo_epi16(picture, _mm_set1_epi16(short(dot * (own >> 4) >> 8))), 8);
					// soft at the edges
					std::int64_t const near_x = std::min(px, most_x - px), near_y = std::min(py, most_y - py);
					int cover = strength;
					if ((near_x < edge_x << 8) || (near_y < edge_y << 8))
						cover = int(cover * std::min<std::int64_t>({ near_x / edge_x, near_y / edge_y, 256 }) >> 8);
					pixel = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(picture, _mm_set1_epi16(short(cover))), _mm_mullo_epi16(pixel, _mm_set1_epi16(short(256 - cover)))), 8);
				}
			}
			row[x] = std::uint32_t(_mm_cvtsi128_si32(_mm_packus_epi16(pixel, zero))) | 0xff000000U;
		}
		ua = ub;
		va = vb;
		la = lb;
	}
}


// what the floor does to its reflections: it is dark, and has a light and
// shadows of its own
void stage::paint_floor(std::uint32_t *row, int y) const
{
	int const width = m_camera->width(), across = width / GRID_X + 2, j = y / GRID_Y;
	float const part = float(y % GRID_Y) / GRID_Y;
	float const *const v0 = &m_wall_v[std::size_t(j) * across], *const v1 = v0 + across;
	vec3 const first = m_camera->ray(0, float(y)), step = m_camera->across(), &eye = m_camera->eye();
	if (first.y >= -1e-4f)
		return;
	float const t = -eye.y / first.y, x0 = eye.x + first.x * t, z0 = eye.z + first.z * t, dx = step.x * t, dz = step.z * t;

	std::vector<shadow const *> near;
	for (shadow const &s : m_shadows)
		if ((std::min(z0, z0 + dz * width) < s.z + s.d / 2) && (std::max(z0, z0 + dz * width) > s.z - s.d / 2))
			near.push_back(&s);
	std::uint32_t const lamp = 0xff000000U | shown_light(m_lamp.z * 0.55f) << 16 | shown_light(m_lamp.y * 0.55f) << 8 | shown_light(m_lamp.x * 0.55f);
	__m128i const zero = _mm_setzero_si128(), light = _mm_unpacklo_epi8(_mm_cvtsi32_si128(int(lamp)), zero);
	// a picture goes on over it
	float const picture = m_media ? m_media_show * m_media_lit : 0, through = std::lerp(0.58f, 0.92f, picture), lamp_part = 256 * std::lerp(0.36f, 0.12f, picture);
	auto const at =
			[&] (int x, float &glow, float &dark)
			{
				float const fx = x0 + dx * x, fz = z0 + dz * x, gx = (fx - m_focus) / 4.5f, gz = (fz - 0.8f) / 2.25f;
				glow = lamp_part * pool_of_light(gx * gx + gz * gz);
				dark = through;
				for (shadow const *const s : near)
				{
					float const sx = (fx - s->x) * 2 / s->w, sz = (fz - s->z) * 2 / s->d;
					dark *= 1 - s->strength * pool_of_light(sx * sx + sz * sz);
				}
				dark *= 256;
			};
	float glow, dark;
	at(0, glow, dark);
	for (int i = 0, x = 0; x < width; i++)
	{
		int const end = std::min(x + GRID_X, width);
		float next_glow, next_dark;
		at(x + GRID_X, next_glow, next_dark);
		float const va = std::lerp(v0[i], v1[i], part), vb = std::lerp(v0[i + 1], v1[i + 1], part);
		if ((va >= 0) && (vb >= 0))
			x = end;
		int g = int(glow * 16), d = int(dark * 16);
		int const dg = int(next_glow - glow), dd = int(next_dark - dark);
		for (int k = 0; x < end; x++, k++, g += dg, d += dd)
		{
			if (va + (vb - va) * k / GRID_X >= 0)
				continue;
			__m128i const under = _mm_unpacklo_epi8(_mm_cvtsi32_si128(int(row[x])), zero);
			// the light is on the floor: a shadow takes it away too
			__m128i const both = _mm_add_epi16(_mm_mullo_epi16(under, _mm_set1_epi16(short(d >> 4))), _mm_srli_epi16(_mm_mullo_epi16(_mm_srli_epi16(_mm_mullo_epi16(light, _mm_set1_epi16(short(g >> 4))), 1), _mm_set1_epi16(short(d >> 4))), 7));
			row[x] = std::uint32_t(_mm_cvtsi128_si32(_mm_packus_epi16(_mm_srli_epi16(both, 8), zero))) | 0xff000000U;
		}
		glow = next_glow;
		dark = next_dark;
	}
}


//============================================================
//  a frame
//============================================================

void stage::paint_room(std::uint32_t *frame, int top, int bottom) const
{
	int const width = m_camera->width(), height = m_camera->height();
	for (int y = top; y < bottom; y++)
		paint_wall(frame + std::size_t(y) * width, y);
	for (facet const &f : m_mirrored)
		f.draw(frame, top, bottom);
	for (int y = top; y < bottom; y++)
		paint_floor(frame + std::size_t(y) * width, y);
	for (facet const &f : m_faces)
		f.draw(frame, top, bottom);

	// darker where there are words
	for (int y = top; y < bottom; y++)
	{
		float const down = float(y) / height;
		float const cover = (down < 0.17f) ? (0.69f * (1 - down / 0.17f)) : (down > 0.68f) ? (0.60f * (down - 0.68f) / 0.32f) : 0;
		unsigned const alpha = unsigned(cover * 256);
		if (alpha)
			for (std::uint32_t *pixel = frame + std::size_t(y) * width, *const end = pixel + width; pixel < end; pixel++)
				*pixel = front_draw::mix(*pixel, rgb(0x04050a), alpha);
	}

	// at the end of the flight, the game itself
	float const fade = std::clamp((m_launch - 0.6f) / 0.25f, 0.0f, 1.0f);
	if (fade <= 0)
		return;
	front_image const *const screen = m_media.get();
	int const high = height, wide = screen ? std::min(int(height * m_media_ratio), width) : 0, left = (width - wide) / 2;
	for (int y = top; y < bottom; y++)
	{
		std::uint32_t *const row = frame + std::size_t(y) * width;
		std::uint32_t const *const from = screen ? &screen->pixels[std::size_t(y * screen->height / high) * screen->width] : nullptr;
		for (int x = 0; x < width; x++)
			row[x] = front_draw::mix(row[x], (from && (x >= left) && (x < left + wide)) ? from[(x - left) * screen->width / wide] : rgb(0x04050a), unsigned(fade * 256));
	}
}


// a smaller frame made as large as the screen
void stage::enlarge(std::uint32_t *frame, int width, int height, int top, int bottom) const
{
	int const w = m_camera->width(), h = m_camera->height();
	__m128i const zero = _mm_setzero_si128(), full = _mm_set1_epi16(256);
	int const step = w * 256 / width;
	for (int y = top; y < bottom; y++)
	{
		int const fy = std::clamp((y * 2 + 1) * h * 128 / height - 128, 0, (h - 1) * 256 - 1);
		std::uint32_t const *const above = &m_small[std::size_t(fy >> 8) * w], *const below = above + w;
		std::uint32_t *const row = frame + std::size_t(y) * width;
		__m128i const lower = _mm_set1_epi16(short(fy & 255)), upper = _mm_sub_epi16(full, lower);
		for (int x = 0, fx = step / 2 - 128; x < width; x++, fx += step)
		{
			int const at = std::clamp(fx, 0, (w - 1) * 256 - 1);
			__m128i const a = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<__m128i const *>(above + (at >> 8))), zero), b = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<__m128i const *>(below + (at >> 8))), zero);
			__m128i const two = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(a, upper), _mm_mullo_epi16(b, lower)), 8), right = _mm_set1_epi16(short(at & 255));
			__m128i const pixel = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(two, _mm_sub_epi16(full, right)), _mm_mullo_epi16(_mm_srli_si128(two, 8), right)), 8);
			row[x] = std::uint32_t(_mm_cvtsi128_si32(_mm_packus_epi16(pixel, zero))) | 0xff000000U;
		}
	}
}


void stage::draw(std::uint32_t *frame, int width, int height, std::uint64_t now)
{
	auto const start = std::chrono::steady_clock::now();
	float dt = std::min(float(now - m_now) / 1000.0f, 0.05f);
	bool const first = !m_now;
	// whole milliseconds, read whenever the last frame was done, are not even:
	// what is about one of the display's frames is one
	if (std::abs(dt - FRAME) < 0.0035f)
		dt = FRAME;
	m_now = now;
	m_time = double(now % 86400000U) / 1000.0;
	move(first ? 0 : dt);

	float const quality = QUALITY[m_quality];
	int const w = std::max(int(width * quality), 16) & ~1, h = std::max(int(height * quality), 9);
	build(w, h);
	choose_media();
	m_pictures.end_frame();
	m_workshop.forget(56);
	if (m_present.size() > 64)
		std::erase_if(m_present, [this] (auto const &p) { return p.second.seen != m_now; });
	{
		int const across = w / GRID_X + 2, down = h / GRID_Y + 2;
		m_wall_u.resize(std::size_t(across) * down);
		m_wall_v.resize(m_wall_u.size());
		m_wall_light.resize(m_wall_u.size());
		m_pool.run(unsigned(down + 7) / 8, [this, down] (unsigned part, unsigned) { map_wall(int(part) * 8, std::min(int(part + 1) * 8, down)); });
	}

	if (m_media)
	{
		place_media();
		m_media_light.assign(48, 0xff000000U);
		for (int y = 0; y < 6; y++)
			for (int x = 0; x < 8; x++)
			{
				unsigned sum[3] = { };
				for (int part = 0; part < 16; part++)
				{
					std::uint32_t const pixel = m_media->pixels[std::size_t((y * 4 + part / 4) * m_media->height / 24) * m_media->width + (x * 4 + part % 4) * m_media->width / 32];
					for (int c = 0; c < 3; c++)
						sum[c] += (pixel >> (8 * c)) & 255;
				}
				m_media_light[std::size_t(y) * 8 + x] = 0xff000000U | (sum[2] / 16) << 16 | (sum[1] / 16) << 8 | (sum[0] / 16);
			}
	}

	bool lit = (m_lit_show == m_media_show) || (!m_media && (m_lit_show <= 0));
	bool const hidden = m_media && (m_media_show >= 1) && !m_lit.empty();
	if (!hidden && ((m_art_at < 0) || (m_time - m_art_at > 0.1) || (m_time < m_art_at)))
	{
		m_art_at = m_time;
		draw_place(m_art, m_place, m_time);
		constexpr int W = PLACE_W / 8, H = PLACE_H / 8;
		m_soft.assign(std::size_t(W) * (H + 1) * 3 + 3, 0);
		for (int y = 0; y < PLACE_H; y++)
			for (int x = 0; x < PLACE_W; x++)
				for (int c = 0; c < 3; c++)
					m_soft[(std::size_t(y / 8) * W + x / 8) * 3 + c] += levels()[(m_art[std::size_t(y) * PLACE_W + x] >> (8 * c)) & 255] / 64;
		lit = false;
		m_lit.resize(m_art.size());
		m_gap.resize(m_art.size());
	}
	if (!hidden)
		m_lit_show = m_media_show;
	if (!lit && !hidden)
		m_pool.run(PLACE_H / 12, [this] (unsigned band, unsigned) { light_wall(int(band) * 12, int(band + 1) * 12); });

	bool const whole = (w == width) && (h == height);
	if (!whole)
		m_small.resize(std::size_t(w) * h);
	std::uint32_t *const target = whole ? frame : m_small.data();
	m_pool.run(unsigned(h + BAND - 1) / BAND, [this, target, h] (unsigned band, unsigned) { paint_room(target, int(band) * BAND, std::min(int(band + 1) * BAND, h)); });
	if (!whole)
		m_pool.run(unsigned(height + BAND - 1) / BAND, [this, frame, width, height] (unsigned band, unsigned) { enlarge(frame, width, height, int(band) * BAND, std::min(int(band + 1) * BAND, height)); });

	// what it costs decides how fine it is
	float const cost = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
	m_cost = m_cost ? std::lerp(m_cost, cost, 0.05f) : cost;
	m_frames++;
	if ((m_frames == 300) || (m_frames == 3600))
		log_line("3D: %.1f ms a frame, %d x %d", double(m_cost), w, h);
	m_slow = (m_cost > SLOW) ? (m_slow + 1) : 0;
	if ((m_slow > 90) && !m_hold && (m_quality + 1 < int(std::size(QUALITY))))
	{
		m_quality++;
		m_slow = 0;
		log_line("3D: %.1f ms a frame is too long, on to %d x %d", double(m_cost), int(width * QUALITY[m_quality]), int(height * QUALITY[m_quality]));
		m_cost = 0;
	}
}
