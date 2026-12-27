// license:BSD-3-Clause
//============================================================
//
//  stage.h - the 3D theme: a dark hall with a wall of lights,
//  where consoles, cabinets and boxes stand
//
//  Everything is drawn by the processor, in bands shared out
//  among a few threads.  The words over it are the two screens'
//  own (systems.h and ps5ui.h).
//
//============================================================
#ifndef PROSPEROFRONT_STAGE_H
#define PROSPEROFRONT_STAGE_H

#pragma once

#include "models.h"
#include "pictures.h"
#include "solid.h"
#include "video.h"

#include "ps5pool.h"
#include "ps5ui.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>


struct stage_system
{
	std::string id;
	std::string background;             // which photograph
	std::string place;                  // on the wall; see places.h
	std::uint32_t color = 0;
	std::vector<front_game> games;      // up to three that stand for it, when it has no photograph
};


class stage
{
public:
	// [consoles] are the title's photographs, by background, and outlive this
	stage(std::string home, std::map<std::string, std::string> const &consoles, pictures &source);

	void set_systems(std::vector<stage_system> systems);
	void set_videos(bool videos) { m_videos = videos; }
	void set_italian(bool italian) { m_italian = italian; }

	// the first screen with one system in front, or the games of a list
	void show_system(int index);
	void show_games(front_ui const &list, int system);
	void launch(bool going);            // toward the selected game
	bool arrived() const { return m_launch >= 1; }

	void draw(std::uint32_t *frame, int width, int height, std::uint64_t now);

	ps5_pool &pool() { return m_pool; }
	void hold(bool sharp) { m_hold = sharp; }   // never fewer pixels, however long it takes
	float milliseconds() const { return m_cost; }   // that a frame takes, lately
	bool playing() const { return m_playing; }      // a video, rather than a picture

private:
	struct shown_game { int index; front_game game; };
	struct shadow { float x, z, w, d, strength; };
	struct matrix { vec3 x, y, z, at; };
	struct presence                     // of a game, however much of it is there
	{
		std::shared_ptr<model const> now, before;
		float show = 0;                 // from [before] to [now]
		std::uint64_t since = 0, seen = 0;
	};
	struct glide                        // starts gently, and stops without swinging
	{
		float at = 0, speed = 0;
		void follow(float target, float time, float dt);
		void put(float where) { at = where; speed = 0; }
	};

	void move(float dt);
	void choose_media();
	std::shared_ptr<model const> game_model(front_game const &game, bool selected, bool network, bool &more);
	presence const &appear(front_game const &game, bool selected, bool network);
	std::shared_ptr<model const> console_model(std::string const &background);

	void build(int width, int height);
	void add_photo(model const &m, float height, vec3 const &at, float turn, float dim, float fade, int layers);
	void add_box(model const &m, vec3 const &at, float turn, float size, float dim, float fade);
	void add_cabinet(model const &m, vec3 const &at, float turn, float size, float dim, float fade, bool lit);
	void add(matrix const &place, texture const &picture, vec3 const &origin, vec3 const &side, vec3 const &up, paint how, unsigned joined, bool both_sides, bool mirror = true);
	paint light(vec3 const &normal, vec3 const &at, float dim, float wrap, float emit, float fade) const;

	void map_wall(int first, int last);
	void place_media();
	void spread_media();                // makes m_wide
	void light_wall(int top, int bottom);
	void paint_room(std::uint32_t *frame, int top, int bottom) const;
	void paint_wall(std::uint32_t *row, int y) const;
	void paint_floor(std::uint32_t *row, int y) const;
	void enlarge(std::uint32_t *frame, int width, int height, int top, int bottom) const;

	pictures &m_pictures;
	std::string const m_home;
	std::map<std::string, std::string> const &m_consoles;
	bool m_videos = true, m_italian = false;

	std::vector<stage_system> m_systems;
	std::vector<shown_game> m_games;    // around the selected one
	std::string m_game;                 // the selected one's key
	int m_system = 0, m_selected = 0;
	bool m_in_games = false, m_going = false, m_turned = false;

	// where everything is on its way there
	std::uint64_t m_now = 0;
	std::uint64_t m_game_since = 0;
	double m_time = 0;
	glide m_ring, m_row, m_turn;
	float m_mix = 0, m_launch = 0;
	std::map<std::string, presence> m_present;
	vec3 m_lamp{ 0.6f, 0.6f, 0.6f };
	vec3 m_lamp_to{ 0.6f, 0.6f, 0.6f };

	// the wall: a place in big dots, and in front of it a video or a picture
	std::string m_place;
	float m_dip = 1;                    // it goes dark to change
	std::vector<std::uint32_t> m_art;
	double m_art_at = -1;
	std::vector<float> m_soft;          // the same, blurred: light around the dots
	std::vector<std::uint32_t> m_lit, m_gap;    // the dots, and what is between them
	std::shared_ptr<front_image const> m_media;
	float m_media_ratio = 0, m_media_show = 0;     // how much of it covers the wall
	float m_media_lit = 0;              // and how bright it is: it waits in the dark for the next
	std::string m_media_of;
	bool m_playing = false;
	float m_media_box[4] = { };         // left, right, bottom and top on the wall, all that is seen; it goes on below the floor
	front_image m_wide;                 // the picture whole, and around it what it goes on into
	std::shared_ptr<front_image const> m_wide_of;
	float m_wide_ratio = 0;
	std::vector<std::uint32_t> m_media_light;

	// this frame's
	std::unique_ptr<camera> m_camera;
	std::vector<facet> m_mirrored, m_faces;
	std::vector<shadow> m_shadows;
	std::vector<float> m_wall_u, m_wall_v, m_wall_light;
	float m_lit_show = -1;              // m_media_show when the dots were lit
	float m_focus = 0;                  // where the light on the floor is
	std::vector<std::shared_ptr<model const> > m_used;

	std::shared_ptr<texture const> m_plain, m_side, m_side_back, m_door, m_controls;

	std::vector<std::uint32_t> m_small;
	int m_quality = 0;
	unsigned m_slow = 0, m_frames = 0;
	float m_cost = 0;
	bool m_hold = false;

	video_player m_player;
	workshop m_workshop;
	ps5_pool m_pool;                    // last: it uses all of the above
};

#endif // PROSPEROFRONT_STAGE_H
