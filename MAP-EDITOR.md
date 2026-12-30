# Map Editor — implementation notes

This document describes the in-game map editor added to Summoning Wars, how it is
structured, how it maps onto the existing region/object-group data, and how to build
and test it. See `AUTOMATION.md` for the `--automated` / `--headless` test harness.

## Overview

The editor is a mode inside the normal game (no separate binary):

* The main menu has a **Map Editor** button (`MapEditorButton` in `mainmenu.layout`).
* Clicking it starts a local single-player world in **editor mode** (no character,
  no simulation) and opens the editor UI over the 3D view.
* The game renders the *real* region using the existing `Scene`/`GraphicManager`
  pipeline, so the preview is the same as in-game (terrain, static geometry, objects,
  lighting, minimap texture).
* The UI edits the region XML and the ObjectGroup XML directly; `Apply` regenerates
  the preview, `Save` writes the XML back to disk.
* `Exit` returns to the main menu.

## Building and running

The normal build works; for development the standalone build was used:

```
cd /home/ekirprivat/wclone/summoning-wars/add-map-editor
mkdir -p build && cd build
cmake -G Ninja -DSUMWARS_STANDALONE_MODE=ON -DSUMWARS_RANDOM_REGIONS=OFF \
      -DSUMWARS_BUILD_TOOLS=OFF -DCMAKE_BUILD_TYPE=RelWithDebInfo ..
ninja
cd .. && ./build/sumwars
```

Notes:

* `SUMWARS_STANDALONE_MODE=ON` makes the game look for `./share` relative to the
  current working directory, so run the binary from the repository root.
* `SUMWARS_RANDOM_REGIONS=OFF` makes procedural map generation deterministic
  (seed 1000). The editor also has a `Preview seed` field; `Apply` uses that seed.
* `SUMWARS_BUILD_TOOLS=OFF` is used because with `ON` the existing content
  editor/debug panel layouts crash at startup in this environment (CEGUI
  `SMRotateX` editbox validation string without a `RegexMatcher`). The map editor
  does not depend on `SUMWARS_BUILD_TOOLS`.
* A pre-existing case-sensitivity build issue was fixed: the unused
  `#include "guitabs.h"` (file is `guiTabs.h`) was removed from
  `src/gui/application.cpp` (only compiled when `SUMWARS_BUILD_TOOLS=ON`).

## UI layout

Editor frame on the right side of the screen (about 43.5% width), 3D view on the left:

* **Top bar**: region combo box (all regions, dropdown 480 px tall with scrollbar),
  `Load`, `New`, `Save`, `Apply`, `Exit`.
* **Status line**: result of the last action (generated/saved/error).
* **Cursor line**: cursor world position + camera control help.
* **Tabs**:
  1. **Maps** (default): filter box, scrollable list of every region found in
     `share/data/world/**/*.xml` (name, id, folder), `Load Selected`, `Refresh List`.
  2. **Region**: id (read-only for existing), name, folder (new regions), dimx, dimy,
     area %, complexity, granularity, ground material, region template, revive
     location, preview seed, world map position (x/y/waypoint), exit directions
     (N/S/W/E), music tracks, ambient/hero/directional RGB.
  3. **Exits**: list + name, destination region/location, shape (RECT/CIRCLE),
     radius/extents; Add/Update/Delete.
  4. **Named Groups**: list + name, object group, priority, angle (degrees);
     Add/Update/Delete.
  5. **Object Groups**: list + object group, priority, number, probability,
     decoration; Add/Update/Delete.
  6. **Spawns**: list + monster group, number; Add/Update/Delete.
  7. **Environments**: list + environment name, height; Add/Update/Delete.
  8. **Template** (for `region_template` regions): ObjectGroup file label, object
     list (subtype, x, y, angle, height, probability, random angle) with
     Add/Update/Delete/Move, and location list (name, x, y) with
     Add/Update/Delete/Move; `Save ObjectGroup && Regenerate` button.
* **Minimap** (top-left of the 3D view): rendered from the existing top-down
  `minimap_camera` into `minimap_tex`; click to move the camera, red `X` marker shows
  the camera focus. Updates when the region is (re)generated.

The normal game HUD (control panel, minimap window, chat, etc.) is hidden while the
editor is active.

### Controls

* `W`/`S`/`A`/`D` or arrow keys: pan camera (moves the focus on the ground plane).
* `Q`/`E`: rotate around the focus. `R`/`F`: pitch. `Home`: reset camera.
* Mouse wheel: zoom. Right mouse button drag: rotate. Middle mouse button drag: pan.
* Left click on the 3D view: while `Move` is armed for a template object/location,
  places it at the clicked ground point.
* `Move` uses the region centre `(dimx*2, dimy*2)` as the ObjectGroup origin, i.e.
  the object/location coordinates stored in XML are `worldPos - centre`.

## Data model and XML

### Region XML (`share/data/world/<area>/<file>.xml`)

`MapEditorRegion` mirrors the region definition:

* `<Settings>`: dimx, dimy, area_percent, complexity, granularity, ground,
  region_template
* `<AmbientLight>` / `<HeroLight>` / `<DirectionalLight>`: RGB
* `<WorldPosition world_x world_y [waypoint="true"]>`
* `<Music><Track source="..."/></Music>`
* `<ExitDirections north south west east>`
* `<Exits><Exit name destination_region destination_location><Shape .../></Exit></Exits>`
* `<Environments><Environment name height/></Environments>`
* `<ReviveLocation location="..."/>`
* `<NamedObjectGroups><NameObjectGroup name object_group priority angle/></NamedObjectGroups>`
* `<ObjectGroups><ObjectGroup object_group priority number probability decoration/></ObjectGroups>`
* `<SpawnGroups><SpawnGroup group_name number/></SpawnGroups>`
* `<Event ...>` blocks: kept as raw XML text in `rawEvents` and re-emitted on save,
  so Lua quest/cutscene triggers are not lost.

Loading parses the XML with TinyXML (not `WorldLoader`) so the editor can keep
`WorldPosition` and raw events, which are not round-tripped by `RegionData`.

Saving:

* Existing regions: the file is loaded into a `TiXmlDocument`, the `<Region>` element
  with the matching id/name is replaced by the generated XML (so other regions in the
  same file, comments, and formatting of the rest of the document are preserved), and
  the file is saved.
* New regions: a new file `share/data/world/<folder>/<name>.xml` is created (default
  folder `custom/`); the filename is derived from the region name with `/ \ :` and
  spaces replaced by `_`. Saving refuses to overwrite an existing new file.
* After saving, the region list and combo are rescanned/refreshed.

### ObjectGroup XML (`share/data/object_groups/<name>.xml`)

`MapEditorObjectGroupModel` mirrors `<ObjectGroup>`: shape (RECT/CIRCLE, extents,
radius, angle), optional WayPoint, `<ObjectContent><Object subtype name center_x
center_y height angle probability prob_angle/></ObjectContent>`, `<Locations>`,
`<Areas>`.

* Objects and locations are editable; areas and the shape/waypoint are preserved on
  save. Angles in XML are degrees; they are converted to radians when building the
  runtime `ObjectGroup`.
* `Apply` builds a new `ObjectGroup` from the model and calls
  `ObjectFactory::replaceObjectGroup(name, group)` so `MapGenerator` uses it
  immediately; the region is then regenerated.
* `Save` writes the ObjectGroup file if the template was modified; the Template tab
  also has a dedicated `Save ObjectGroup && Regenerate` button.
* New object subtypes/object groups can be typed into the editable combo boxes;
  the lists are populated from `ObjectFactory` (fixed objects, object templates,
  object groups, group templates, monster groups, environment names).

### Procedural vs hand-built regions

* **Procedural regions**: the XML defines generator inputs (`Settings`, object groups,
  spawn groups, environments, exit directions). The map generator creates the
  layout deterministically from the seed + region id (`Random::setRandomSeed`).
  Exit positions are chosen by the generator at the border in the enabled directions
  (`exit_north/south/west/east` locations); exits in the XML must match those names.
* **Template regions** (`region_template="..."`): the whole region is one ObjectGroup
  placed at the region centre (e.g. `elCnlLobby` → `councilhall`). The Template tab
  edits that group; exits use the `exit_*` locations defined in the ObjectGroup.
  `Move` on a location (e.g. `exit_north`) is the way to reposition an exit in these
  regions.

## Editor session lifecycle

* `MainMenu::onStartMapEditor` → `Document::onButtonStartMapEditor()`:
  sets `m_editor_mode = true`, `m_single_player = true`, `setServer(true)`,
  state `START_GAME`.
* `Document::startGame()` detects `m_editor_mode` after `World::createWorld(...)`:
  sets `World::setEditorMode(true)`, `setBaseRandomSeed(1000)`, jumps straight to
  `RUNNING` with GUI sheet `GAME_SCREEN` and `shown_windows = 0` (no savegame/player).
* `World::update()` returns immediately in editor mode (no AI/events/timers).
* `MainWindow::update()` detects `Document::isEditorMode()`, shows the game screen,
  hides the main menu root explicitly (so the viewport camera switches back to the
  scene camera), hides HUD windows, calls `MapEditor::update()` and `Scene::update()`.
* `Scene` gained editor mode: `setEditorMode`, `setEditorRegion`, `setEditorCamera`,
  `invalidateRegion`, `updateMinimap`; `getCurrentRegion()` returns the editor region
  instead of the local player's region. The minimap camera setup in `createScene()`
  is reused for the editor minimap.
* `MapEditor::setActive(true)` scans `share/data/world`, fills combos, loads the
  world start region (`World::getPlayerStartLocation().first`, normally
  `elCnlLobby`) or the first region, and applies it. `setActive(false)` hides the UI,
  clears held keys/mouse state, leaves editor mode and invalidates the scene.
* `Exit` → `Document::exitMapEditor()` → state `SHUTDOWN` → `World::deleteWorld()`,
  editor mode cleared, main menu shown.

### Applying changes

`MapEditor::applyToWorld()` validates fields, rebuilds the template `ObjectGroup`
(if any), builds a fresh `RegionData`, calls `MapGenerator::createRegion(rd)`
*before* removing the old region (so a failed generation keeps the old preview),
then swaps: `World::removeRegionInstance(id)`, `World::replaceRegionData(rd)`,
`World::insertRegion(newReg, id)`, `Scene::setEditorRegion(newReg)`. The old region
instance is deleted; since editor mode has no player, no detach logic is needed.

Validation: non-empty name, id 0..32767, dims 8..200, granularity 2..64 (existing
maps use 4, 6, 8), area 0.05..0.95, complexity 0..1; new region ids must not collide
with existing regions.

## Files added / modified

New:

* `src/gui/mapeditor.h`, `src/gui/mapeditor.cpp` — editor model, XML I/O, UI,
  camera, minimap, preview/save logic.
* `src/gui/automation.h`, `src/gui/automation.cpp` — `--automated` stdin harness.
* `AUTOMATION.md`, `MAP-EDITOR.md`.

Modified:

* `src/core/world.{h,cpp}` — editor mode flag, region data map access,
  `replaceRegionData`, `removeRegionData`, `removeRegionInstance`,
  `setBaseRandomSeed`.
* `src/core/document.{h,cpp}` — editor session start/exit, editor state handling.
* `src/core/objectfactory.{h,cpp}` — accessors for object groups, group templates,
  monster groups, object templates, environment names; `replaceObjectGroup`;
  environment getters on `ObjectTemplate`/`ObjectGroupTemplate`.
* `src/gui/scene.{h,cpp}` — editor region/camera/minimap support, `getCurrentRegion`.
* `src/gui/mainwindow.{h,cpp}` — editor UI lifetime, input forwarding, HUD hiding,
  synthetic input injection for automation.
* `src/gui/mainmenu.{h,cpp}`, `share/resources/gui*/layouts/**/mainmenu.layout` —
  Map Editor button.
* `src/gui/application.{h,cpp}`, `src/gui/main_gui.cpp`, `src/core/sumwarshelper.{h,cpp}`
  — `--automated`, `--headless` (hidden/unmapped X11 window), argument parsing,
  frame-loop hooks.
* `CMakeLists.txt` — new source files.

## Testing done

Tested with `--automated` / `--headless` on a virtual X display:

* Main menu → Map Editor opens, loads `elCnlLobby` and renders the 3D region.
* Region dropdown shows all 56 regions with scrollbar; Maps tab lists/filters them.
* Loading `aisMeadow` (procedural) regenerates and renders the meadow.
* Moving a `councilhall` object via `Move` + click, then `Apply`, regenerates the
  region; saving writes the region XML and ObjectGroup XML (verified counts of
  objects/locations/areas and preserved `<Event>` Lua blocks; test changes reverted).
* Creating a new region (`New` → `Save`) writes a valid XML file; test file removed.
* Minimap click moves the camera, marker follows; `keydown d` pans the camera.
* Typing into editboxes (`text`, `sendkey`) works.
* `Exit` returns to the main menu.
* `--headless --automated` runs without a visible window and still produces
  screenshots.

## Known limitations / ideas

* Procedural regions cannot have individual generated objects moved (their layout is
  regenerated from settings/groups); use a `region_template` ObjectGroup for fully
  hand-placed maps.
* ObjectGroup areas and shape/waypoint are preserved but not editable in the UI.
* `Exits` in procedural regions require the exit name to match the generator's
  `exit_<direction>` locations; mismatches are silently rejected by `Region::addExit`
  (the generator logs an error).
* Renaming a region does not update exit references in other regions.
* No undo/redo; changes are applied to the in-memory model and written on Save.
* The `Maps` list is rescanned on `Refresh List` / region save; new files added
  externally while the editor is open require `Refresh List`.
