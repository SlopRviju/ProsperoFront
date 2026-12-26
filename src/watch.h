// license:BSD-3-Clause
//============================================================
//
//  watch.h - when to start what
//
//  The service's decisions, apart from the calls that carry them
//  out, so that they can be tried on a PC.  step() is called a
//  few times a second with the number of the application that is
//  running, 0 when there is none.
//
//============================================================
#ifndef PROSPEROFRONT_WATCH_H
#define PROSPEROFRONT_WATCH_H

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>


class console
{
public:
	virtual ~console() = default;
	virtual int start(std::string const &title, std::vector<std::string> const &arguments) = 0; // its number, or an error when negative
	virtual void stop(int running) = 0;
};


class watch
{
	static constexpr std::uint64_t CLOSE_TIME = 4000, SETTLE_TIME = 700, START_TIME = 25000;

public:
	watch(console &system, std::string frontend) : m_system(system), m_frontend(std::move(frontend)) { }

	// [running] is the frontend, which is about to close
	void request(std::string title, std::vector<std::string> arguments, bool come_back, int running, std::uint64_t now, unsigned gap = SETTLE_TIME)
	{
		m_title = std::move(title);
		m_arguments = std::move(arguments);
		m_come_back = come_back;
		m_gap = gap;
		m_asked_by = running;
		m_since = now;
		m_stopped = false;
		m_state = state::CLOSING;
		m_last = "none";
	}

	void step(int running, std::uint64_t now)
	{
		switch (m_state)
		{
		case state::IDLE:
			break;

		case state::CLOSING:
			// the frontend closes by itself; it is helped when it does not
			if ((running > 0) && (running == m_asked_by))
			{
				if (!m_stopped && (now - m_since >= CLOSE_TIME))
				{
					m_system.stop(running);
					m_stopped = true;
				}
				if (now - m_since < CLOSE_TIME * 2)
					break;
			}
			else if ((running > 0) && (m_asked_by > 0))
			{
				m_state = state::IDLE;  // something else was started meanwhile
				break;
			}
			else if (!m_gone_at)
			{
				m_gone_at = now;        // a moment for the system to tidy up
				break;
			}
			else if (now - m_gone_at < SETTLE_TIME)
				break;
			m_gone_at = 0;
			m_app = m_system.start(m_title, m_arguments);
			m_since = now;
			if (m_app < 0)
				fail(m_app);
			else
				m_state = state::STARTING;
			break;

		case state::STARTING:
			if ((running > 0) && (running != m_asked_by))
			{
				m_app = running;
				m_state = state::RUNNING;
			}
			else if (now - m_since >= START_TIME)
				fail(-1);
			break;

		case state::RUNNING:
			if (running == m_app)
				m_gone_at = 0;
			else if (running > 0)
				m_state = state::IDLE;  // the user went on to something else
			else if (!m_gone_at)
				m_gone_at = now;
			else if (now - m_gone_at >= m_gap)
			{
				m_gone_at = 0;
				m_state = state::IDLE;
				if (m_come_back)
				{
					m_last = "back";
					m_system.start(m_frontend, { });
				}
			}
			break;
		}
	}

	// how the last start went; said once
	std::string last() { return std::exchange(m_last, "none"); }
	bool idle() const { return m_state == state::IDLE; }

private:
	enum class state { IDLE, CLOSING, STARTING, RUNNING };

	void fail(int code)
	{
		static constexpr char const *HEX = "0123456789abcdef";
		std::string text = "failed 0x";
		for (int shift = 28; shift >= 0; shift -= 4)
			text.push_back(HEX[(unsigned(code) >> shift) & 15]);
		m_last = text;
		m_state = state::IDLE;
		m_system.start(m_frontend, { });    // to say so
	}

	console &m_system;
	std::string const m_frontend;
	std::string m_title;
	std::vector<std::string> m_arguments;
	bool m_come_back = true;
	std::uint64_t m_gap = 0;
	int m_asked_by = 0;
	int m_app = 0;
	bool m_stopped = false;
	std::uint64_t m_since = 0;
	std::uint64_t m_gone_at = 0;
	state m_state = state::IDLE;
	std::string m_last = "none";
};


// a question to the service, taken apart
struct question
{
	std::string version;
	std::string what;
	std::vector<std::string> words;     // after what is asked
	std::vector<std::string> arguments;

	static question read(std::string const &text)
	{
		question result;
		std::size_t at = 0;
		for (unsigned number = 0; at < text.size(); number++)
		{
			std::size_t const end = text.find('\n', at);
			std::string const line = text.substr(at, end - at);
			at = (end == std::string::npos) ? text.size() : (end + 1);
			if (line.empty())
				break;
			std::size_t const space = line.find(' ');
			std::string const first = line.substr(0, space), rest = (space == std::string::npos) ? std::string() : line.substr(space + 1);
			if (!number)
			{
				if (first != "PROSPEROFRONT")
					break;
				result.version = rest;
			}
			else if (number == 1)
			{
				result.what = first;
				for (std::size_t from = 0; from < rest.size(); )
				{
					std::size_t const until = std::min(rest.find(' ', from), rest.size());
					result.words.push_back(rest.substr(from, until - from));
					from = until + 1;
				}
			}
			else if (first == "ARG")
				result.arguments.push_back(rest);
		}
		return result;
	}
};

inline bool is_title_id(std::string const &text)
{
	if (text.size() != 9)
		return false;
	for (unsigned i = 0; i < 9; i++)
		if ((i < 4) ? ((text[i] < 'A') || (text[i] > 'Z')) : ((text[i] < '0') || (text[i] > '9')))
			return false;
	return true;
}

#endif // PROSPEROFRONT_WATCH_H
