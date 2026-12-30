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

#ifndef __SUMWARS_GUI_AUTOMATION_H__
#define __SUMWARS_GUI_AUTOMATION_H__

#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

#include "OgreRenderTarget.h"

class Application;
class MainWindow;
class Document;

/**
 * \brief Optional automation mode (--automated): reads simple text commands from stdin
 * (mouse/keyboard injection, screenshots, quit) and executes them on the main thread.
 *
 * Commands are human readable, one per line (coordinates may be "100,100" or "100 100"):
 *   click 100,100 [left|right|middle]      move mouse and click
 *   move 100,100                           move mouse
 *   mousedown [100,100] [left|right|middle]
 *   mouseup [left|right|middle]
 *   wheel 1 | wheel -1 | wheel up | wheel down
 *   sendkey A | sendkey Return | sendkey Ctrl+C   press+release a key (or combo)
 *   keydown d / keyup d                    hold/release a key (e.g. for camera panning)
 *   text hello world                       type text into the focused CEGUI editbox
 *   screenshot hello.png                   save the game view (default /tmp/sumwars_shot_N.png)
 *   wait 500                               pause before the next command (milliseconds)
 *   log message
 *   quit
 * Lines starting with '#' are comments.
 */
class Automation
{
public:
	static Automation& getInstance();

	/**
	 * \brief Enables automation and starts the stdin reader thread.
	 */
	void enable();

	bool isEnabled() const
	{
		return m_enabled;
	}

	/**
	 * \brief Executes queued stdin commands. Call once per frame on the main thread.
	 */
	void processCommands(Application* app, MainWindow* mainWindow, Document* doc);

	/**
	 * \brief Writes queued screenshots from the given render target (call after rendering).
	 */
	void processScreenshots(Ogre::RenderTarget* target);
	void requestScreenshot(const std::string& path);

private:
	Automation();
	~Automation();
	Automation(const Automation&);
	Automation& operator=(const Automation&);

	void readerLoop();

	struct DelayedCommand
	{
		std::chrono::steady_clock::time_point due;
		std::string line;
	};

	std::atomic<bool> m_enabled;
	std::thread m_thread;
	std::mutex m_mutex;
	std::deque<std::string> m_commands;
	std::deque<DelayedCommand> m_deferred;
	std::chrono::steady_clock::time_point m_lastDue;
	std::deque<std::string> m_screenshots;
	int m_screenshotIndex;
};

#endif // __SUMWARS_GUI_AUTOMATION_H__
