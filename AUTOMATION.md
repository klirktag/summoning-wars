# Automated mode (`--automated`)

`--automated` lets a script (or an AI agent) drive the game without real mouse and
keyboard: commands are read from **stdin**, one human-readable command per line, and
screenshots are saved to files.

```
./sumwars --automated < script.txt
```

or interactively through a pipe:

```
(echo "wait 1500"; echo "click 1651,279"; echo "screenshot /tmp/menu.png"; echo "quit") \
  | ./sumwars --automated
```

The flag can be combined with the existing arguments (`./sumwars save.sav -c --automated`).
In automated mode the game keeps updating and rendering even if its window is not focused,
so it also works under a virtual X server (Xvfb, Xephyr) or in CI.

### `--headless`

`--headless` runs the game without showing the window (the window is created but hidden /
unmapped; rendering still goes through the internal game render target, so screenshots
work normally). It can be combined with `--automated`:

```
./sumwars --headless --automated < script.txt
```

`--automated` does not require `--headless`; the window is only hidden if `--headless` is
passed. `--headless` without `--automated` simply runs the game invisibly.

## Commands

Commands are case-insensitive. Coordinates are **window pixels** (origin = top-left of the
game window); in the default windowed setup they are the same as the pixels of the saved
screenshots (e.g. `1920x1080`). Coordinates may be written as `100,100` or `100 100`.

| Command | Description |
|---|---|
| `click X,Y [left\|right\|middle]` | Move the mouse to X,Y and click (default: left). |
| `move X,Y` (alias `mousemove`) | Move the mouse. |
| `mousedown [X,Y] [button]` | Press a mouse button (optionally moving to X,Y first). |
| `mouseup [button]` | Release a mouse button. |
| `wheel 1` / `wheel -1` / `wheel up` / `wheel down` | Mouse wheel (positive = up/zoom in). |
| `sendkey KEY` (aliases `key`, `press`) | Press and release a key. Supports combinations: `sendkey Ctrl+C`, `sendkey Shift+Tab`. |
| `keydown KEY` / `keyup KEY` | Hold / release a key (useful for camera panning: `keydown d`, `wait 1000`, `keyup d`). |
| `text SOME TEXT` | Type text into the focused CEGUI editbox. |
| `screenshot PATH` | Save the game view (scene + CEGUI, including the editor UI) as PNG. If PATH is omitted: `/tmp/sumwars_shot_N.png`. |
| `wait MS` | Delay the following commands by MS milliseconds. |
| `log MESSAGE` | Write a message to the game log (`~/.sumwars/sumwars.log`). |
| `quit` (alias `exit`) | Close the game. |
| `# comment` | Lines starting with `#` are ignored. |

### Key names

* Single characters: `A`-`Z`, `a`-`z`, `0`-`9`, and `. , - = / \ ; ' [ ] `` ` `` and `Space`.
* Named keys: `Return` / `Enter`, `Escape` / `Esc`, `Tab`, `Backspace`, `Delete`, `Insert`,
  `Home`, `End`, `PageUp`, `PageDown`, `Up`, `Down`, `Left`, `Right`, `F1`-`F12`,
  `Shift` / `LShift` / `RShift`, `Ctrl` / `LCtrl` / `RCtrl`, `Alt` / `LAlt` / `RAlt`.
* Modifier combinations use `+`: `sendkey Ctrl+C`, `sendkey Alt+Return`.

### Timing and screenshots

Commands are executed in order on the main thread, once per frame. `wait` delays the
commands that follow it. A screenshot is written **at the end of the frame** in which the
`screenshot` command runs; if another command that changes the view (e.g. `click`) is due
in the same frame, the screenshot will already show the result of that command. Add a
short `wait` after a screenshot when you want to capture the state before the next action:

```
click 1651,279
wait 5000
screenshot /tmp/editor.png
wait 300
click 883,107
```

## Example: open the map editor and navigate

This example assumes a 1920x1080 window (`elCnlLobby` is the start region):

```
# wait until the main menu is ready
wait 1500
# main menu "Map Editor" button
click 1651,279
wait 5000
screenshot /tmp/map_editor.png
wait 300
# click the minimap (top-left area) to move the camera there
click 883,107
wait 500
screenshot /tmp/map_editor_minimap.png
wait 300
# pan right with the D key held for one second
keydown d
wait 1000
keyup d
wait 500
screenshot /tmp/map_editor_pan.png
log done
quit
```

Run it with:

```
./sumwars --automated < script.txt
```

or without showing a window:

```
./sumwars --headless --automated < script.txt
```

## Example: load a map from the Maps tab

The map editor has a **Maps** tab (first tab) listing every region found in
`share/data/world/**/*.xml`, with a filter box and `Load Selected` / `Refresh List`
buttons. The top dropdown also lists all regions. With automation:

```
wait 1500
click 1651,279          # main menu "Map Editor"
wait 5000
click 1200,662          # "aisMeadow (4)" in the Maps list
wait 500
click 1765,313          # "Load Selected"
wait 4000
screenshot /tmp/ais_meadow.png
wait 300
quit
```

## Notes

* Input is injected through the same `MainWindow` handlers used by OIS, so CEGUI and the
  game logic receive normal events (button clicks, editbox text, camera keys, ...).
* The stdin reader is a background thread; commands are queued and executed on the main
  thread so Ogre/CEGUI stay single-threaded.
* Screenshots are taken from the internal game render target (scene + GUI), i.e. the same
  image that is displayed in the window, at the configured game resolution.
* This is a development/testing feature; it has no effect unless `--automated` is passed.
