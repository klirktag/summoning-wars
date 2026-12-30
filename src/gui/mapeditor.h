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

#ifndef __SUMWARS_GUI_MAPEDITOR_H__
#define __SUMWARS_GUI_MAPEDITOR_H__

#include <string>
#include <vector>
#include <map>
#include <set>

#include "CEGUI/CEGUI.h"
#include "OISKeyboard.h"
#include "OISMouse.h"

#include "region.h"
#include "objectfactory.h"

class Document;
class Scene;
class World;

/**
 * \brief A region definition as edited by the map editor. Mirrors the region XML
 * (share/data/world/**\/*.xml) and preserves raw <Event> blocks for saving.
 */
struct MapEditorExit
{
	std::string name;
	std::string destinationRegion;
	std::string destinationLocation;
	bool rect;
	float radius;
	float extentX;
	float extentY;

	MapEditorExit()
		: rect(true), radius(2.0f), extentX(4.0f), extentY(4.0f)
	{}
};

struct MapEditorNamedGroup
{
	std::string name;
	std::string group;
	int priority;
	float angle; // degrees, as in XML

	MapEditorNamedGroup() : priority(0), angle(0.0f) {}
};

struct MapEditorObjectGroup
{
	std::string group;
	int priority;
	int number;
	float probability;
	bool decoration;

	MapEditorObjectGroup() : priority(0), number(1), probability(1.0f), decoration(true) {}
};

struct MapEditorSpawnGroup
{
	std::string group;
	int number;

	MapEditorSpawnGroup() : number(1) {}
};

struct MapEditorEnvironment
{
	std::string name;
	float height;

	MapEditorEnvironment() : height(1.0f) {}
};

struct MapEditorRegion
{
	bool valid;
	bool isNew;
	std::string filePath;
	std::string folder;
	int id;
	std::string name;
	int dimx;
	int dimy;
	float areaPercent;
	float complexity;
	int granularity;
	std::string ground;
	std::string regionTemplate;
	float worldX;
	float worldY;
	bool waypoint;
	float ambient[3];
	float hero[3];
	float directional[3];
	bool north;
	bool south;
	bool west;
	bool east;
	std::vector<MapEditorExit> exits;
	std::vector<MapEditorNamedGroup> namedGroups;
	std::vector<MapEditorObjectGroup> objectGroups;
	std::vector<MapEditorSpawnGroup> spawnGroups;
	std::vector<MapEditorEnvironment> environments;
	std::string reviveLocation;
	std::vector<std::string> music;
	std::vector<std::string> rawEvents;

	MapEditorRegion();
};

struct MapEditorTemplateObject
{
	std::string subtype;
	std::string name;
	float x;
	float y;
	float height;
	float angle; // degrees
	float probability;
	bool probAngle;

	MapEditorTemplateObject()
		: x(0.0f), y(0.0f), height(0.0f), angle(0.0f), probability(1.0f), probAngle(false)
	{}
};

struct MapEditorTemplateLocation
{
	std::string name;
	float x;
	float y;

	MapEditorTemplateLocation() : x(0.0f), y(0.0f) {}
};

struct MapEditorTemplateArea
{
	std::string name;
	std::string type; // "RECT" or "CIRCLE"
	float cx;
	float cy;
	float extentX;
	float extentY;
	float radius;
	float angle; // degrees

	MapEditorTemplateArea()
		: type("CIRCLE"), cx(0.0f), cy(0.0f), extentX(0.0f), extentY(0.0f), radius(0.0f), angle(0.0f)
	{}
};

struct MapEditorObjectGroupModel
{
	bool valid;
	std::string name;
	std::string filePath;
	bool rect;
	float extentX;
	float extentY;
	float radius;
	float shapeAngle; // degrees
	bool hasWaypoint;
	float waypointX;
	float waypointY;
	std::vector<MapEditorTemplateObject> objects;
	std::vector<MapEditorTemplateLocation> locations;
	std::vector<MapEditorTemplateArea> areas;

	MapEditorObjectGroupModel()
		: valid(false), rect(true), extentX(10.0f), extentY(10.0f), radius(5.0f),
		  shapeAngle(0.0f), hasWaypoint(false), waypointX(0.0f), waypointY(0.0f)
	{}
};

/**
 * \class MapEditor
 * \brief In-game map editor. Allows loading/editing/creating Summoning Wars regions
 * (region XML files) and object groups, previews them in the game's 3D scene and
 * saves the result back to disk.
 */
class MapEditor
{
public:
	MapEditor(Document* doc, Scene* scene);
	~MapEditor();

	/**
	 * \brief Builds the editor UI. The UI is attached to the given parent window
	 * (usually the game screen) and starts hidden.
	 */
	void init(CEGUI::Window* parent);

	void show();
	void hide();
	bool isVisible() const;

	/**
	 * \brief Activates/deactivates editor mode (called when the editor session starts/ends).
	 */
	void setActive(bool active);
	bool isActive() const
	{
		return m_active;
	}

	/**
	 * \brief Per-frame update: camera controls and UI status.
	 */
	void update(float time, OIS::Keyboard* keyboard, OIS::Mouse* mouse);

	/**
	 * \brief Called by MainWindow when the left mouse button was clicked on the 3D view.
	 * \param worldPos Clicked ground position in game units.
	 */
	void onMapLeftClick(const Vector& worldPos);

	/**
	 * \brief Called by MainWindow for mouse wheel events (relative wheel change).
	 */
	void onMouseWheel(int rel);

	/**
	 * \brief Updates the cursor world position shown in the status area.
	 */
	void setCursorWorldPos(const Vector& pos);

	/**
	 * \brief Tells the editor whether CEGUI currently consumes keyboard input (editbox focus).
	 */
	void setTextInputActive(bool active)
	{
		m_textInputActive = active;
	}

	// Event-driven input forwarding (from MainWindow) used for camera controls.
	void onKeyDown(OIS::KeyCode key, bool ceguiConsumed);
	void onKeyUp(OIS::KeyCode key);
	void onMapMouseMove(int relX, int relY);
	void onMapMouseButton(OIS::MouseButtonID btn, bool down);

private:
	struct RegionEntry
	{
		int id;
		std::string name;
		std::string path;
	};

	// ---- XML / file helpers ----
	void scanRegions();
	std::string dataWorldPath() const;
	std::string dataObjectGroupPath(const std::string& name) const;
	bool loadRegionModel(const std::string& path, int id, const std::string& name);
	bool loadTemplateModel(const std::string& name);
	bool saveRegionToFile();
	bool saveTemplateToFile();
	std::string buildRegionXml() const;
	std::string buildObjectGroupXml() const;

	// ---- world/scene integration ----
	RegionData* buildRegionData() const;
	ObjectGroup* buildObjectGroup() const;
	bool applyToWorld(bool resetCamera);
	void setEditorCameraToRegionCenter();

	// ---- UI construction ----
	void buildUi(CEGUI::Window* parent);
	CEGUI::Window* addWidget(CEGUI::Window* parent, const std::string& type, const std::string& name,
	                         float x, float y, float w, float h, const std::string& text = "");
	CEGUI::Window* addLabel(CEGUI::Window* parent, const std::string& name, float x, float y, float w, float h, const std::string& text);
	CEGUI::Editbox* addEdit(CEGUI::Window* parent, const std::string& name, float x, float y, float w, float h, const std::string& text = "");
	CEGUI::Window* addButton(CEGUI::Window* parent, const std::string& name, float x, float y, float w, float h, const std::string& text);
	CEGUI::ToggleButton* addCheck(CEGUI::Window* parent, const std::string& name, float x, float y, float w, float h, const std::string& text);
	CEGUI::Combobox* addCombo(CEGUI::Window* parent, const std::string& name, float x, float y, float w, float h);
	CEGUI::Listbox* addList(CEGUI::Window* parent, const std::string& name, float x, float y, float w, float h);
	void addFormRow(CEGUI::Window* parent, const std::string& prefix, const std::string& label,
	                float x, float y, float labelW, float editX, float editW,
	                CEGUI::Editbox*& outEdit, const std::string& value = "");
	void fillCombos();
	void refreshRegionCombo();
	void refreshMapList();
	void refreshRegionFields();
	void refreshTemplateFields();
	void refreshExitList();
	void refreshNamedList();
	void refreshObjectGroupList();
	void refreshSpawnList();
	void refreshEnvList();
	void refreshTemplateLists();

	// ---- field collection ----
	void collectRegionFields();
	void collectTemplateFields();
	void collectExitFields(MapEditorExit& e);
	void collectNamedFields(MapEditorNamedGroup& g);
	void collectObjectGroupFields(MapEditorObjectGroup& g);
	void collectSpawnFields(MapEditorSpawnGroup& g);
	void collectEnvFields(MapEditorEnvironment& e);
	void collectTemplateObjectFields(MapEditorTemplateObject& o);
	void collectTemplateLocationFields(MapEditorTemplateLocation& l);

	// ---- selection helpers ----
	int getSelectedIndex(CEGUI::Listbox* list) const;
	std::string getComboText(CEGUI::Combobox* combo) const;

	// ---- event handlers ----
	void loadRegionByEntry(int idx);
	bool onLoadClicked(const CEGUI::EventArgs& e);
	bool onMapListLoadClicked(const CEGUI::EventArgs& e);
	bool onMapFilterChanged(const CEGUI::EventArgs& e);
	bool onMapRefreshClicked(const CEGUI::EventArgs& e);
	bool onNewClicked(const CEGUI::EventArgs& e);
	bool onSaveClicked(const CEGUI::EventArgs& e);
	bool onApplyClicked(const CEGUI::EventArgs& e);
	bool onExitClicked(const CEGUI::EventArgs& e);
	bool onExitSelected(const CEGUI::EventArgs& e);
	bool onExitAdd(const CEGUI::EventArgs& e);
	bool onExitUpdate(const CEGUI::EventArgs& e);
	bool onExitDelete(const CEGUI::EventArgs& e);
	bool onNamedSelected(const CEGUI::EventArgs& e);
	bool onNamedAdd(const CEGUI::EventArgs& e);
	bool onNamedUpdate(const CEGUI::EventArgs& e);
	bool onNamedDelete(const CEGUI::EventArgs& e);
	bool onObjGroupSelected(const CEGUI::EventArgs& e);
	bool onObjGroupAdd(const CEGUI::EventArgs& e);
	bool onObjGroupUpdate(const CEGUI::EventArgs& e);
	bool onObjGroupDelete(const CEGUI::EventArgs& e);
	bool onSpawnSelected(const CEGUI::EventArgs& e);
	bool onSpawnAdd(const CEGUI::EventArgs& e);
	bool onSpawnUpdate(const CEGUI::EventArgs& e);
	bool onSpawnDelete(const CEGUI::EventArgs& e);
	bool onEnvSelected(const CEGUI::EventArgs& e);
	bool onEnvAdd(const CEGUI::EventArgs& e);
	bool onEnvUpdate(const CEGUI::EventArgs& e);
	bool onEnvDelete(const CEGUI::EventArgs& e);
	bool onTplObjSelected(const CEGUI::EventArgs& e);
	bool onTplObjAdd(const CEGUI::EventArgs& e);
	bool onTplObjUpdate(const CEGUI::EventArgs& e);
	bool onTplObjDelete(const CEGUI::EventArgs& e);
	bool onTplObjMove(const CEGUI::EventArgs& e);
	bool onTplLocSelected(const CEGUI::EventArgs& e);
	bool onTplLocAdd(const CEGUI::EventArgs& e);
	bool onTplLocUpdate(const CEGUI::EventArgs& e);
	bool onTplLocDelete(const CEGUI::EventArgs& e);
	bool onTplLocMove(const CEGUI::EventArgs& e);
	bool onTplSaveClicked(const CEGUI::EventArgs& e);
	bool onMinimapMouseDown(const CEGUI::EventArgs& e);

	void setStatus(const std::string& text, bool error = false);
	bool isMouseOverEditorUi() const;
	void applyMoveMode();

	void updateMinimapMarker();
	bool minimapPointToWorld(float u, float v, Vector& out) const;

	Document* m_document;
	Scene* m_scene;
	World* m_world;

	bool m_active;
	bool m_textInputActive;

	// editor camera
	Vector m_camFocus;
	float m_camDistance;
	float m_camTheta;
	float m_camPhi;

	// seed used for preview generation (not stored in XML)
	unsigned int m_previewSeed;

	// id currently registered in the world by this editor session (-1 if none)
	int m_appliedId;

	// cursor
	Vector m_cursorWorldPos;
	bool m_hasCursorPos;

	// move mode (click on map moves selected template object/location)
	enum MoveMode
	{
		MOVE_NONE = 0,
		MOVE_TPL_OBJECT,
		MOVE_TPL_LOCATION
	};
	MoveMode m_moveMode;

	// data
	std::vector<RegionEntry> m_regionEntries;
	MapEditorRegion m_region;
	MapEditorObjectGroupModel m_template;
	bool m_templateDirty;

	// UI root + widgets
	CEGUI::Window* m_uiRoot;
	CEGUI::Window* m_window;
	CEGUI::Combobox* m_regionCombo;
	CEGUI::Listbox* m_mapList;
	CEGUI::Editbox* m_mapFilter;
	CEGUI::Window* m_statusLabel;
	CEGUI::Window* m_cursorLabel;

	// region tab
	CEGUI::Editbox* m_regId;
	CEGUI::Editbox* m_regName;
	CEGUI::Editbox* m_regFolder;
	CEGUI::Editbox* m_regDimX;
	CEGUI::Editbox* m_regDimY;
	CEGUI::Editbox* m_regArea;
	CEGUI::Editbox* m_regComplexity;
	CEGUI::Editbox* m_regGranularity;
	CEGUI::Editbox* m_regGround;
	CEGUI::Editbox* m_regTemplate;
	CEGUI::Editbox* m_regRevive;
	CEGUI::Editbox* m_regSeed;
	CEGUI::Editbox* m_regWorldX;
	CEGUI::Editbox* m_regWorldY;
	CEGUI::ToggleButton* m_regWaypoint;
	CEGUI::ToggleButton* m_regDirN;
	CEGUI::ToggleButton* m_regDirS;
	CEGUI::ToggleButton* m_regDirW;
	CEGUI::ToggleButton* m_regDirE;
	CEGUI::Editbox* m_regMusic;
	CEGUI::Editbox* m_regAmbient;
	CEGUI::Editbox* m_regHero;
	CEGUI::Editbox* m_regDirectional;

	// exits tab
	CEGUI::Listbox* m_exitList;
	CEGUI::Editbox* m_exitName;
	CEGUI::Editbox* m_exitDestRegion;
	CEGUI::Editbox* m_exitDestLoc;
	CEGUI::Combobox* m_exitShape;
	CEGUI::Editbox* m_exitRadius;
	CEGUI::Editbox* m_exitExtentX;
	CEGUI::Editbox* m_exitExtentY;

	// named groups tab
	CEGUI::Listbox* m_namedList;
	CEGUI::Editbox* m_namedName;
	CEGUI::Combobox* m_namedGroup;
	CEGUI::Editbox* m_namedPriority;
	CEGUI::Editbox* m_namedAngle;

	// object groups tab
	CEGUI::Listbox* m_objGroupList;
	CEGUI::Combobox* m_objGroupGroup;
	CEGUI::Editbox* m_objGroupPriority;
	CEGUI::Editbox* m_objGroupNumber;
	CEGUI::Editbox* m_objGroupProbability;
	CEGUI::ToggleButton* m_objGroupDecoration;

	// spawns tab
	CEGUI::Listbox* m_spawnList;
	CEGUI::Combobox* m_spawnGroup;
	CEGUI::Editbox* m_spawnNumber;

	// environments tab
	CEGUI::Listbox* m_envList;
	CEGUI::Combobox* m_envName;
	CEGUI::Editbox* m_envHeight;

	// template tab
	CEGUI::Window* m_templateLabel;
	CEGUI::Listbox* m_tplObjList;
	CEGUI::Combobox* m_tplObjSubtype;
	CEGUI::Editbox* m_tplObjX;
	CEGUI::Editbox* m_tplObjY;
	CEGUI::Editbox* m_tplObjHeight;
	CEGUI::Editbox* m_tplObjAngle;
	CEGUI::Editbox* m_tplObjProbability;
	CEGUI::ToggleButton* m_tplObjProbAngle;
	CEGUI::Listbox* m_tplLocList;
	CEGUI::Editbox* m_tplLocName;
	CEGUI::Editbox* m_tplLocX;
	CEGUI::Editbox* m_tplLocY;

	// held keys / mouse drag state (event driven, also works for --automated)
	std::set<int> m_heldKeys;
	bool m_rightDown;
	bool m_middleDown;

	// minimap
	CEGUI::Window* m_minimapRoot;
	CEGUI::Window* m_minimapImage;
	CEGUI::Window* m_minimapMarker;
	bool m_prevLeftDown;
};

#endif // __SUMWARS_GUI_MAPEDITOR_H__
