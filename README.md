# Summoning Wars
![Join Discord](https://img.shields.io/discord/632161897759637505)
![release](https://flat.badgen.net/github/release/SummoningWars/summoning-wars)
![contributors](https://flat.badgen.net/github/contributors/SummoningWars/summoning-wars)
![issues-pr](https://flat.badgen.net/github/open-prs/SummoningWars/summoning-wars)
![last commit](https://flat.badgen.net/github/last-commit/SummoningWars/summoning-wars)  
Summoning Wars is an open source role-playing game originally by these wonderful people fusion45, kalimgard, mpreisler, wuha at https://sourceforge.net/projects/sumwars/ as well as the contributors listed on the AUTHORS.md.

## Description
Summoning Wars is an open source role-playing game, featuring both a
single-player and a multiplayer mode for about 2 to 8 players.  It is available
and proved to work for Windows, Mac OS X and GNU/Linux operating systems,
although it might as well work in _BSD_ and similar operating systems.

## Community
* Discord: https://discord.gg/3K7VZbQ

## License
Summoning Wars is free software released under GNU General Public License
version 3 or later (GPLv3+), which means that you can freely use, copy and
modify the software.  Please see LICENSE file for more information about its
license, and AUTHORS.md for copyright holders. To view a full list of all dependencies and their licenses used see DEPENDENCIES.md. If there's a dependencies being used missing from the list feel free to make an issue, or a pull request.

## Future Contributions
If you find something you think you can improve on in our code, please make a pull request. If you find any bugs or want to request a feature to be added, feel free to create an issue or say something in our Discord.  
If you're addition is denied we will try out best to give you a reason behind our decision.

## Map Editor
The game includes an in-game map editor. Start it from the main menu button **Map Editor**.
It renders the real 3D region and lets you:

* list and load any existing region from `share/data/world/**/*.xml` via the **Maps** tab (filterable
  list with `Load Selected` / `Refresh List`) or the top dropdown, and regenerate a live preview;
* edit region settings (dimensions, area %, complexity, granularity, ground material, region template,
  world map position, waypoint, exit directions, revive location, music, RGB lighting, preview seed);
* edit exits, named object groups, random object groups, monster spawn groups and environments;
* for hand-built regions (`region_template` set, e.g. `elCnlLobby`/`councilhall`) edit the ObjectGroup
  XML (`share/data/object_groups/<name>.xml`): move/add/update/delete objects and locations;
* create new regions (`New`) and save them under `share/data/world/<folder>/<name>.xml` (`Save`);
* use a clickable **minimap** (top-left of the 3D view) to move the camera; the red `X` marks the camera
  focus.

Controls: `WASD`/arrows pan, `Q`/`E` rotate, `R`/`F` pitch, mouse wheel zoom, right mouse button drag
rotate, middle mouse button drag pan, `Home` resets the camera. `Apply` regenerates the preview (in
memory), `Save` writes the region XML (and the ObjectGroup XML if it was changed), `Exit` returns to the
main menu. Region `<Event>` Lua blocks are preserved when saving.

See [MAP-EDITOR.md](MAP-EDITOR.md) for implementation notes and the data/XML mapping.

## Automation mode
`./sumwars --automated` reads human-readable commands from stdin (mouse/keyboard injection, screenshots,
`wait`, `quit`) for scripted testing and AI-assisted development. Add `--headless` to run without showing
the window (combine with `--automated` for scripted tests). See [AUTOMATION.md](AUTOMATION.md) for the
full command list and examples.

## General Instructions
Following libraries are required to build Summoning Wars:

* OGRE >= 1.7.3
* OIS
* CEGUI >= 0.7.5
* freealut, openal
* lua5.1
* ogg, vorbis, vorbisfile
* physfs
* boost components: filesystem system date_time chrono thread)

If you are lucky, all libs may be installed via package manager (apt-get, yum, emerge, pacman, ...).
Have a look at the "OS dependant install" section below.

After installing all required libraries type:
```
cmake -DCMAKE_INSTALL_PREFIX=/usr
make
sudo make install
```

Currently, there is no make install, so you have to start the game in the directory where you compiled it.

## OS Dependent Install Tips
__Ubuntu:__

Ogre 1.7 and CEGUI 0.7 are not included in the standard repositories yet. But you may get them from this additional repo:
https://launchpad.net/~andrewfenn/+archive/ogredev

To install all needed dependencies enter the following command into the terminal:  
``sudo apt-get install libogre-dev libcegui-dev libois-dev libalut-dev liblua5.1-0-dev libopenal-dev libvorbis-dev libfreeimage-dev libphysfs-dev``

Then follow the "General Instructions" section above to install the game.

## Troubleshooting
_Problem: Rendering does not work under Windows:_  
_Solution: Try replacing ogre.cfg by this (omit the last and the first line of course):_
```
(Begin of ogre.cfg)
Render System=Direct3D9 Rendering Subsystem

[Direct3D9 Rendering Subsystem]
Full Screen=No
Video Mode=1024 x 768 @ 32-bit colour
(End of ogre.cfg9)
```
