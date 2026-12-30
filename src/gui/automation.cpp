/*
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "automation.h"

#include "application.h"
#include "mainwindow.h"
#include "document.h"
#include "debug.h"

#include "OISKeyboard.h"
#include "OISMouse.h"

#include <iostream>
#include <sstream>
#include <vector>
#include <filesystem>
#include <cstdlib>
#include <cctype>

namespace
{

std::string trim(const std::string& s)
{
	size_t a = s.find_first_not_of(" \t\r\n");
	if (a == std::string::npos)
		return "";
	size_t b = s.find_last_not_of(" \t\r\n");
	return s.substr(a, b - a + 1);
}

std::string lower(std::string s)
{
	for (size_t i = 0; i < s.size(); ++i)
		s[i] = (char)std::tolower((unsigned char)s[i]);
	return s;
}

std::vector<std::string> splitWs(const std::string& s)
{
	std::vector<std::string> out;
	std::istringstream ss(s);
	std::string t;
	while (ss >> t)
		out.push_back(t);
	return out;
}

bool parseInt(const std::string& s, int& out)
{
	if (s.empty())
		return false;
	char* end = 0;
	long v = std::strtol(s.c_str(), &end, 10);
	if (end == s.c_str() || *end != '\0')
		return false;
	out = (int)v;
	return true;
}

/**
 * Parses coordinates from either "100,100" or "100 100".
 * \param toks Token list.
 * \param idx  In/out token index; advanced past the consumed tokens.
 */
bool parseCoords(const std::vector<std::string>& toks, size_t& idx, int& x, int& y)
{
	if (idx >= toks.size())
		return false;
	const std::string& t = toks[idx];
	size_t comma = t.find(',');
	if (comma != std::string::npos)
	{
		std::string a = t.substr(0, comma);
		std::string b = t.substr(comma + 1);
		if (parseInt(a, x) && parseInt(b, y))
		{
			++idx;
			return true;
		}
		return false;
	}
	if (idx + 1 < toks.size() && parseInt(t, x) && parseInt(toks[idx + 1], y))
	{
		idx += 2;
		return true;
	}
	return false;
}

bool parseButton(const std::string& s, OIS::MouseButtonID& btn)
{
	std::string l = lower(s);
	if (l == "left" || l == "l" || l == "1") { btn = OIS::MB_Left; return true; }
	if (l == "right" || l == "r" || l == "2") { btn = OIS::MB_Right; return true; }
	if (l == "middle" || l == "m" || l == "3") { btn = OIS::MB_Middle; return true; }
	return false;
}

const OIS::KeyCode g_letterKeys[26] = {
	OIS::KC_A, OIS::KC_B, OIS::KC_C, OIS::KC_D, OIS::KC_E, OIS::KC_F, OIS::KC_G,
	OIS::KC_H, OIS::KC_I, OIS::KC_J, OIS::KC_K, OIS::KC_L, OIS::KC_M, OIS::KC_N,
	OIS::KC_O, OIS::KC_P, OIS::KC_Q, OIS::KC_R, OIS::KC_S, OIS::KC_T, OIS::KC_U,
	OIS::KC_V, OIS::KC_W, OIS::KC_X, OIS::KC_Y, OIS::KC_Z
};

bool parseKey(const std::string& name, OIS::KeyCode& key, unsigned int& text)
{
	text = 0;
	if (name.empty())
		return false;

	if (name.size() == 1)
	{
		char c = name[0];
		if (c >= 'a' && c <= 'z')
		{
			key = g_letterKeys[c - 'a'];
			text = (unsigned int)(unsigned char)c;
			return true;
		}
		if (c >= 'A' && c <= 'Z')
		{
			key = g_letterKeys[c - 'A'];
			text = (unsigned int)(unsigned char)c;
			return true;
		}
		if (c >= '0' && c <= '9')
		{
			if (c == '0')
				key = OIS::KC_0;
			else
				key = (OIS::KeyCode)(OIS::KC_1 + (c - '1'));
			text = (unsigned int)(unsigned char)c;
			return true;
		}
		switch (c)
		{
			case ' ': key = OIS::KC_SPACE; text = ' '; return true;
			case '.': key = OIS::KC_PERIOD; text = '.'; return true;
			case ',': key = OIS::KC_COMMA; text = ','; return true;
			case '-': key = OIS::KC_MINUS; text = '-'; return true;
			case '=': key = OIS::KC_EQUALS; text = '='; return true;
			case '/': key = OIS::KC_SLASH; text = '/'; return true;
			case '\\': key = OIS::KC_BACKSLASH; text = '\\'; return true;
			case ';': key = OIS::KC_SEMICOLON; text = ';'; return true;
			case '\'': key = OIS::KC_APOSTROPHE; text = '\''; return true;
			case '[': key = OIS::KC_LBRACKET; text = '['; return true;
			case ']': key = OIS::KC_RBRACKET; text = ']'; return true;
			case '`': key = OIS::KC_GRAVE; text = '`'; return true;
			default:
				// other printable character: inject as text only
				key = OIS::KC_UNASSIGNED;
				text = (unsigned int)(unsigned char)c;
				return true;
		}
	}

	std::string l = lower(name);
	if (l == "return" || l == "enter") { key = OIS::KC_RETURN; return true; }
	if (l == "escape" || l == "esc") { key = OIS::KC_ESCAPE; return true; }
	if (l == "tab") { key = OIS::KC_TAB; return true; }
	if (l == "space" || l == "spacebar") { key = OIS::KC_SPACE; text = ' '; return true; }
	if (l == "backspace" || l == "back") { key = OIS::KC_BACK; return true; }
	if (l == "delete" || l == "del") { key = OIS::KC_DELETE; return true; }
	if (l == "insert" || l == "ins") { key = OIS::KC_INSERT; return true; }
	if (l == "home") { key = OIS::KC_HOME; return true; }
	if (l == "end") { key = OIS::KC_END; return true; }
	if (l == "pageup" || l == "pgup") { key = OIS::KC_PGUP; return true; }
	if (l == "pagedown" || l == "pgdn") { key = OIS::KC_PGDOWN; return true; }
	if (l == "up" || l == "arrowup") { key = OIS::KC_UP; return true; }
	if (l == "down" || l == "arrowdown") { key = OIS::KC_DOWN; return true; }
	if (l == "left" || l == "arrowleft") { key = OIS::KC_LEFT; return true; }
	if (l == "right" || l == "arrowright") { key = OIS::KC_RIGHT; return true; }
	if (l == "lshift" || l == "shift") { key = OIS::KC_LSHIFT; return true; }
	if (l == "rshift") { key = OIS::KC_RSHIFT; return true; }
	if (l == "lctrl" || l == "ctrl" || l == "control") { key = OIS::KC_LCONTROL; return true; }
	if (l == "rctrl") { key = OIS::KC_RCONTROL; return true; }
	if (l == "lalt" || l == "alt") { key = OIS::KC_LMENU; return true; }
	if (l == "ralt") { key = OIS::KC_RMENU; return true; }
	if (l == "f1") { key = OIS::KC_F1; return true; }
	if (l == "f2") { key = OIS::KC_F2; return true; }
	if (l == "f3") { key = OIS::KC_F3; return true; }
	if (l == "f4") { key = OIS::KC_F4; return true; }
	if (l == "f5") { key = OIS::KC_F5; return true; }
	if (l == "f6") { key = OIS::KC_F6; return true; }
	if (l == "f7") { key = OIS::KC_F7; return true; }
	if (l == "f8") { key = OIS::KC_F8; return true; }
	if (l == "f9") { key = OIS::KC_F9; return true; }
	if (l == "f10") { key = OIS::KC_F10; return true; }
	if (l == "f11") { key = OIS::KC_F11; return true; }
	if (l == "f12") { key = OIS::KC_F12; return true; }
	return false;
}

std::vector<std::string> splitCombo(const std::string& s)
{
	std::vector<std::string> parts;
	size_t start = 0;
	while (start <= s.size())
	{
		size_t plus = s.find('+', start);
		if (plus == std::string::npos)
		{
			parts.push_back(s.substr(start));
			break;
		}
		parts.push_back(s.substr(start, plus - start));
		start = plus + 1;
	}
	return parts;
}

} // namespace

Automation& Automation::getInstance()
{
	static Automation instance;
	return instance;
}

Automation::Automation()
	: m_enabled(false), m_screenshotIndex(0)
{
	m_lastDue = std::chrono::steady_clock::now();
}

Automation::~Automation()
{
}

void Automation::enable()
{
	if (m_enabled)
		return;
	m_enabled = true;
	SW_DEBUG("Automation mode enabled; reading commands from stdin");
	m_thread = std::thread(&Automation::readerLoop, this);
	m_thread.detach();
}

void Automation::readerLoop()
{
	std::string line;
	while (std::getline(std::cin, line))
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_commands.push_back(line);
	}
}

void Automation::processCommands(Application* app, MainWindow* mw, Document* doc)
{
	if (!m_enabled || mw == 0)
		return;

	const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();

	std::deque<std::string> newCommands;
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		newCommands.swap(m_commands);
	}

	// Schedule newly arrived lines; "wait MS" delays the following commands.
	std::chrono::steady_clock::time_point due = m_lastDue;
	if (due < now)
		due = now;
	for (size_t i = 0; i < newCommands.size(); ++i)
	{
		std::string line = trim(newCommands[i]);
		if (line.empty() || line[0] == '#')
			continue;
		std::string cmd;
		size_t sp = line.find_first_of(" \t");
		cmd = (sp == std::string::npos) ? line : line.substr(0, sp);
		std::string rest = (sp == std::string::npos) ? "" : trim(line.substr(sp + 1));
		if (lower(cmd) == "wait")
		{
			std::vector<std::string> t = splitWs(rest);
			int ms = 0;
			if (!t.empty() && parseInt(t[0], ms))
				due += std::chrono::milliseconds(ms);
			continue;
		}
		DelayedCommand dc;
		dc.due = due;
		dc.line = line;
		m_deferred.push_back(dc);
	}
	m_lastDue = due;

	// Collect due commands and execute them in order.
	std::vector<std::string> toRun;
	while (!m_deferred.empty() && m_deferred.front().due <= now)
	{
		toRun.push_back(m_deferred.front().line);
		m_deferred.pop_front();
	}

	for (size_t ci = 0; ci < toRun.size(); ++ci)
	{
		const std::string& line = toRun[ci];
		size_t sp = line.find_first_of(" \t");
		std::string cmd = (sp == std::string::npos) ? line : line.substr(0, sp);
		std::string rest = (sp == std::string::npos) ? "" : trim(line.substr(sp + 1));
		std::string lcmd = lower(cmd);

		SW_DEBUG("Automation: command [%s]", line.c_str());

		if (lcmd == "move" || lcmd == "mousemove")
		{
			std::vector<std::string> t = splitWs(rest);
			size_t idx = 0;
			int x = 0, y = 0;
			if (parseCoords(t, idx, x, y))
				mw->injectMouseMove(x, y);
		}
		else if (lcmd == "click")
		{
			std::vector<std::string> t = splitWs(rest);
			size_t idx = 0;
			int x = 0, y = 0;
			if (parseCoords(t, idx, x, y))
			{
				OIS::MouseButtonID btn = OIS::MB_Left;
				if (idx < t.size())
					parseButton(t[idx], btn);
				mw->injectMouseMove(x, y);
				mw->injectMouseButton(btn, true);
				mw->injectMouseButton(btn, false);
			}
		}
		else if (lcmd == "mousedown")
		{
			std::vector<std::string> t = splitWs(rest);
			size_t idx = 0;
			int x = 0, y = 0;
			OIS::MouseButtonID btn = OIS::MB_Left;
			if (parseCoords(t, idx, x, y))
				mw->injectMouseMove(x, y);
			if (idx < t.size())
				parseButton(t[idx], btn);
			mw->injectMouseButton(btn, true);
		}
		else if (lcmd == "mouseup")
		{
			std::vector<std::string> t = splitWs(rest);
			OIS::MouseButtonID btn = OIS::MB_Left;
			if (!t.empty())
				parseButton(t[0], btn);
			mw->injectMouseButton(btn, false);
		}
		else if (lcmd == "wheel")
		{
			std::vector<std::string> t = splitWs(rest);
			int n = 0;
			if (!t.empty())
			{
				std::string a = lower(t[0]);
				if (a == "up")
					n = 1;
				else if (a == "down")
					n = -1;
				else
					parseInt(t[0], n);
				mw->injectMouseWheel(n);
			}
		}
		else if (lcmd == "sendkey" || lcmd == "key" || lcmd == "press")
		{
			std::vector<std::string> t = splitWs(rest);
			if (!t.empty())
			{
				std::vector<std::string> combo = splitCombo(t[0]);
				std::vector<OIS::KeyCode> mods;
				OIS::KeyCode key = OIS::KC_UNASSIGNED;
				unsigned int text = 0;
				bool ok = true;
				for (size_t i = 0; i < combo.size(); ++i)
				{
					OIS::KeyCode k = OIS::KC_UNASSIGNED;
					unsigned int tx = 0;
					if (!parseKey(combo[i], k, tx))
					{
						ok = false;
						break;
					}
					if (i + 1 < combo.size())
					{
						// modifier (Ctrl/Shift/Alt)
						mods.push_back(k);
					}
					else
					{
						key = k;
						text = tx;
					}
				}
				if (ok && key != OIS::KC_UNASSIGNED)
				{
					if (!mods.empty())
						text = 0;
					for (size_t i = 0; i < mods.size(); ++i)
						mw->injectKey(mods[i], true, 0);
					mw->injectKey(key, true, text);
					mw->injectKey(key, false, text);
					for (size_t i = mods.size(); i > 0; --i)
						mw->injectKey(mods[i - 1], false, 0);
				}
				else
				{
					SW_DEBUG("Automation: unknown key '%s'", t[0].c_str());
				}
			}
		}
		else if (lcmd == "keydown")
		{
			std::vector<std::string> t = splitWs(rest);
			if (!t.empty())
			{
				OIS::KeyCode key = OIS::KC_UNASSIGNED;
				unsigned int text = 0;
				if (parseKey(t[0], key, text))
					mw->injectKey(key, true, text);
				else
					SW_DEBUG("Automation: unknown key '%s'", t[0].c_str());
			}
		}
		else if (lcmd == "keyup")
		{
			std::vector<std::string> t = splitWs(rest);
			if (!t.empty())
			{
				OIS::KeyCode key = OIS::KC_UNASSIGNED;
				unsigned int text = 0;
				if (parseKey(t[0], key, text))
					mw->injectKey(key, false, text);
				else
					SW_DEBUG("Automation: unknown key '%s'", t[0].c_str());
			}
		}
		else if (lcmd == "text")
		{
			mw->injectText(rest);
		}
		else if (lcmd == "screenshot")
		{
			requestScreenshot(rest);
		}
		else if (lcmd == "log")
		{
			SW_DEBUG("Automation: %s", rest.c_str());
		}
		else if (lcmd == "quit" || lcmd == "exit")
		{
			if (doc != 0)
				doc->setState(Document::END_GAME);
		}
		else
		{
			SW_DEBUG("Automation: unknown command '%s'", cmd.c_str());
		}
	}
}

void Automation::requestScreenshot(const std::string& path)
{
	std::lock_guard<std::mutex> lock(m_mutex);
	m_screenshots.push_back(path);
}

void Automation::processScreenshots(Ogre::RenderTarget* target)
{
	if (!m_enabled || target == 0)
		return;

	std::deque<std::string> shots;
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		shots.swap(m_screenshots);
	}

	for (size_t i = 0; i < shots.size(); ++i)
	{
		std::string path = shots[i];
		if (path.empty())
		{
			std::ostringstream ss;
			ss << "/tmp/sumwars_shot_" << m_screenshotIndex++ << ".png";
			path = ss.str();
		}
		std::error_code ec;
		std::filesystem::path fp(path);
		if (fp.has_parent_path())
			std::filesystem::create_directories(fp.parent_path(), ec);
		target->writeContentsToFile(path.c_str());
		SW_DEBUG("Automation: screenshot saved to %s", path.c_str());
	}
}
