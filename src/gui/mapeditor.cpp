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

#include "mapeditor.h"

// geometry.h (pulled in via mapeditor.h) defines a PI macro which conflicts with Ogre::Math::PI
#undef PI

#include "document.h"
#include "scene.h"
#include "world.h"
#include "sumwarshelper.h"
#include "mapgenerator.h"
#include "ceguiutility.h"
#include "debug.h"
#include "graphicmanager.h"

#include "tinyxml.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <functional>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cctype>
#include <set>

namespace
{

float attrFloat(TiXmlElement* e, const char* name, float def)
{
	if (!e)
		return def;
	double v = 0.0;
	if (e->QueryDoubleAttribute(name, &v) == TIXML_SUCCESS)
		return (float)v;
	return def;
}

int attrInt(TiXmlElement* e, const char* name, int def)
{
	if (!e)
		return def;
	int v = 0;
	if (e->QueryIntAttribute(name, &v) == TIXML_SUCCESS)
		return v;
	return def;
}

std::string attrStr(TiXmlElement* e, const char* name, const std::string& def = "")
{
	if (!e)
		return def;
	const char* a = e->Attribute(name);
	return a ? std::string(a) : def;
}

bool attrBool(TiXmlElement* e, const char* name, bool def)
{
	std::string s = attrStr(e, name, def ? "true" : "false");
	return (s == "true" || s == "1");
}

TiXmlElement* findRegionElement(TiXmlNode* node, int id, const std::string& name)
{
	for (TiXmlNode* c = node->FirstChild(); c != 0; c = c->NextSibling())
	{
		if (c->Type() == TiXmlNode::TINYXML_ELEMENT)
		{
			TiXmlElement* e = c->ToElement();
			if (std::string(e->Value()) == "Region")
			{
				int eid = -1;
				e->QueryIntAttribute("id", &eid);
				std::string ename = attrStr(e, "name");
				if ((id >= 0 && eid == id) || (id < 0 && ename == name))
					return e;
			}
			TiXmlElement* r = findRegionElement(c, id, name);
			if (r != 0)
				return r;
		}
	}
	return 0;
}

std::string xmlEscape(const std::string& s)
{
	std::string r;
	r.reserve(s.size() + 8);
	for (size_t i = 0; i < s.size(); ++i)
	{
		switch (s[i])
		{
			case '&': r += "&amp;"; break;
			case '<': r += "&lt;"; break;
			case '>': r += "&gt;"; break;
			case '"': r += "&quot;"; break;
			case '\'': r += "&apos;"; break;
			default: r += s[i]; break;
		}
	}
	return r;
}

std::string numStr(float v)
{
	std::ostringstream ss;
	ss.precision(7);
	ss << v;
	return ss.str();
}

// TiXmlPrinter escapes whitespace/quote characters in text nodes as numeric/entity
// references. Decode the harmless ones so saved event blocks stay readable.
std::string decodeXmlTextEntities(const std::string& in)
{
	std::string out;
	out.reserve(in.size());
	for (size_t i = 0; i < in.size(); ++i)
	{
		if (in[i] == '&')
		{
			if (in.compare(i, 6, "&#x0A;") == 0) { out += '\n'; i += 5; continue; }
			if (in.compare(i, 6, "&#x0a;") == 0) { out += '\n'; i += 5; continue; }
			if (in.compare(i, 6, "&#x09;") == 0) { out += '\t'; i += 5; continue; }
			if (in.compare(i, 6, "&#x0D;") == 0) { out += '\r'; i += 5; continue; }
			if (in.compare(i, 6, "&quot;") == 0) { out += '"'; i += 5; continue; }
			if (in.compare(i, 6, "&apos;") == 0) { out += '\''; i += 5; continue; }
		}
		out += in[i];
	}
	return out;
}

std::string lower(const std::string& s)
{
	std::string r = s;
	for (size_t i = 0; i < r.size(); ++i)
		r[i] = (char)std::tolower((unsigned char)r[i]);
	return r;
}

std::string trim(const std::string& s)
{
	size_t a = s.find_first_not_of(" \t\r\n");
	if (a == std::string::npos)
		return "";
	size_t b = s.find_last_not_of(" \t\r\n");
	return s.substr(a, b - a + 1);
}

std::vector<std::string> splitComma(const std::string& s)
{
	std::vector<std::string> out;
	std::string cur;
	for (size_t i = 0; i < s.size(); ++i)
	{
		if (s[i] == ',')
		{
			std::string t = trim(cur);
			if (!t.empty())
				out.push_back(t);
			cur.clear();
		}
		else
		{
			cur += s[i];
		}
	}
	std::string t = trim(cur);
	if (!t.empty())
		out.push_back(t);
	return out;
}

std::string joinComma(const std::vector<std::string>& v)
{
	std::string out;
	for (size_t i = 0; i < v.size(); ++i)
	{
		if (i > 0)
			out += ", ";
		out += v[i];
	}
	return out;
}

bool parseFloat(const std::string& s, float& out)
{
	std::string t = trim(s);
	if (t.empty())
		return false;
	char* end = 0;
	double v = std::strtod(t.c_str(), &end);
	if (end == t.c_str())
		return false;
	out = (float)v;
	return true;
}

bool parseInt(const std::string& s, int& out)
{
	std::string t = trim(s);
	if (t.empty())
		return false;
	char* end = 0;
	long v = std::strtol(t.c_str(), &end, 10);
	if (end == t.c_str())
		return false;
	out = (int)v;
	return true;
}

} // namespace

// ---------------------------------------------------------------------------
// MapEditorRegion
// ---------------------------------------------------------------------------

MapEditorRegion::MapEditorRegion()
	: valid(false), isNew(false), folder("custom"), id(-1), name(""),
	  dimx(40), dimy(40), areaPercent(0.5f), complexity(0.5f), granularity(8),
	  ground("grass1"), regionTemplate(""), worldX(0.5f), worldY(0.5f),
	  waypoint(false), north(false), south(false), west(false), east(false),
	  reviveLocation("")
{
	ambient[0] = ambient[1] = ambient[2] = 0.4f;
	hero[0] = hero[1] = hero[2] = 1.0f;
	directional[0] = directional[1] = directional[2] = 0.3f;
}

// ---------------------------------------------------------------------------
// MapEditor
// ---------------------------------------------------------------------------

MapEditor::MapEditor(Document* doc, Scene* scene)
	: m_document(doc), m_scene(scene), m_world(0),
	  m_active(false), m_textInputActive(false),
	  m_camDistance(35.0f), m_camTheta(55.0f), m_camPhi(270.0f),
	  m_hasCursorPos(false), m_moveMode(MOVE_NONE),
	  m_templateDirty(false), m_previewSeed(1000), m_appliedId(-1),
	  m_uiRoot(0), m_window(0), m_regionCombo(0), m_mapList(0), m_mapFilter(0), m_statusLabel(0), m_cursorLabel(0),
	  m_regId(0), m_regName(0), m_regFolder(0), m_regDimX(0), m_regDimY(0),
	  m_regArea(0), m_regComplexity(0), m_regGranularity(0), m_regGround(0),
	  m_regTemplate(0), m_regRevive(0), m_regSeed(0), m_regWorldX(0), m_regWorldY(0),
	  m_regWaypoint(0), m_regDirN(0), m_regDirS(0), m_regDirW(0), m_regDirE(0),
	  m_regMusic(0), m_regAmbient(0), m_regHero(0), m_regDirectional(0),
	  m_exitList(0), m_exitName(0), m_exitDestRegion(0), m_exitDestLoc(0),
	  m_exitShape(0), m_exitRadius(0), m_exitExtentX(0), m_exitExtentY(0),
	  m_namedList(0), m_namedName(0), m_namedGroup(0), m_namedPriority(0), m_namedAngle(0),
	  m_objGroupList(0), m_objGroupGroup(0), m_objGroupPriority(0), m_objGroupNumber(0),
	  m_objGroupProbability(0), m_objGroupDecoration(0),
	  m_spawnList(0), m_spawnGroup(0), m_spawnNumber(0),
	  m_envList(0), m_envName(0), m_envHeight(0),
	  m_templateLabel(0), m_tplObjList(0), m_tplObjSubtype(0), m_tplObjX(0),
	  m_tplObjY(0), m_tplObjHeight(0), m_tplObjAngle(0), m_tplObjProbability(0),
	  m_tplObjProbAngle(0), m_tplLocList(0), m_tplLocName(0), m_tplLocX(0), m_tplLocY(0),
	  m_rightDown(false), m_middleDown(false),
	  m_minimapRoot(0), m_minimapImage(0), m_minimapMarker(0), m_prevLeftDown(false)
{
	m_camFocus = Vector(0.0f, 0.0f);
	m_cursorWorldPos = Vector(0.0f, 0.0f);
}

MapEditor::~MapEditor()
{
}

// ---------------------------------------------------------------------------
// Paths and scanning
// ---------------------------------------------------------------------------

std::string MapEditor::dataWorldPath() const
{
	std::filesystem::path p(SumwarsHelper::gameDataPath().c_str());
	p = p / "data" / "world";
	return p.lexically_normal().string();
}

std::string MapEditor::dataObjectGroupPath(const std::string& name) const
{
	std::filesystem::path p(SumwarsHelper::gameDataPath().c_str());
	p = p / "data" / "object_groups" / (name + ".xml");
	return p.lexically_normal().string();
}

void MapEditor::scanRegions()
{
	m_regionEntries.clear();
	std::filesystem::path root(dataWorldPath());
	std::error_code ec;
	if (!std::filesystem::exists(root, ec))
	{
		setStatus("World data directory not found: " + root.string(), true);
		return;
	}

	std::function<void(TiXmlNode*, const std::string&)> collect =
		[&](TiXmlNode* node, const std::string& path)
	{
		for (TiXmlNode* c = node->FirstChild(); c != 0; c = c->NextSibling())
		{
			if (c->Type() == TiXmlNode::TINYXML_ELEMENT)
			{
				TiXmlElement* e = c->ToElement();
				if (std::string(e->Value()) == "Region")
				{
					RegionEntry re;
					re.id = attrInt(e, "id", -1);
					re.name = attrStr(e, "name");
					re.path = path;
					if (re.id >= 0 && !re.name.empty())
						m_regionEntries.push_back(re);
				}
				collect(c, path);
			}
		}
	};

	for (std::filesystem::recursive_directory_iterator it(root, ec), end; it != end; it.increment(ec))
	{
		if (ec)
			break;
		if (!it->is_regular_file(ec))
			continue;
		if (it->path().extension() != ".xml")
			continue;
		std::string path = it->path().string();
		TiXmlDocument doc(path.c_str());
		if (!doc.LoadFile())
			continue;
		collect(&doc, path);
	}

	std::sort(m_regionEntries.begin(), m_regionEntries.end(),
		[](const RegionEntry& a, const RegionEntry& b)
		{
			if (a.name != b.name)
				return a.name < b.name;
			return a.id < b.id;
		});
	SW_DEBUG("MapEditor: found %d region(s) in %s", (int)m_regionEntries.size(), root.string().c_str());
}

// ---------------------------------------------------------------------------
// XML loading
// ---------------------------------------------------------------------------

bool MapEditor::loadRegionModel(const std::string& path, int id, const std::string& name)
{
	TiXmlDocument doc(path.c_str());
	if (!doc.LoadFile())
	{
		setStatus("Failed to load region file: " + path, true);
		return false;
	}

	TiXmlElement* region = findRegionElement(&doc, id, name);
	if (region == 0)
	{
		setStatus("Region not found in file: " + path, true);
		return false;
	}

	MapEditorRegion m;
	m.valid = true;
	m.isNew = false;
	m.filePath = path;
	std::filesystem::path fp(path);
	m.folder = fp.parent_path().filename().string();
	m.id = attrInt(region, "id", id);
	m.name = attrStr(region, "name", name);

	for (TiXmlNode* child = region->FirstChild(); child != 0; child = child->NextSibling())
	{
		if (child->Type() != TiXmlNode::TINYXML_ELEMENT)
			continue;
		TiXmlElement* e = child->ToElement();
		std::string tag = e->Value();

		if (tag == "Settings")
		{
			m.dimx = attrInt(e, "dimx", 16);
			m.dimy = attrInt(e, "dimy", 16);
			m.areaPercent = attrFloat(e, "area_percent", 0.5f);
			m.complexity = attrFloat(e, "complexity", 0.5f);
			m.granularity = attrInt(e, "granularity", 8);
			m.ground = attrStr(e, "ground");
			m.regionTemplate = attrStr(e, "region_template");
		}
		else if (tag == "AmbientLight")
		{
			m.ambient[0] = attrFloat(e, "red", 0.2f);
			m.ambient[1] = attrFloat(e, "green", 0.2f);
			m.ambient[2] = attrFloat(e, "blue", 0.2f);
		}
		else if (tag == "HeroLight")
		{
			m.hero[0] = attrFloat(e, "red", 1.0f);
			m.hero[1] = attrFloat(e, "green", 1.0f);
			m.hero[2] = attrFloat(e, "blue", 1.0f);
		}
		else if (tag == "DirectionalLight")
		{
			m.directional[0] = attrFloat(e, "red", 0.3f);
			m.directional[1] = attrFloat(e, "green", 0.3f);
			m.directional[2] = attrFloat(e, "blue", 0.3f);
		}
		else if (tag == "Music")
		{
			for (TiXmlNode* c2 = child->FirstChild(); c2 != 0; c2 = c2->NextSibling())
			{
				if (c2->Type() == TiXmlNode::TINYXML_ELEMENT && std::string(c2->Value()) == "Track")
				{
					std::string src = attrStr(c2->ToElement(), "source");
					if (!src.empty())
						m.music.push_back(src);
				}
			}
		}
		else if (tag == "ExitDirections")
		{
			m.north = attrBool(e, "north", false);
			m.south = attrBool(e, "south", false);
			m.west = attrBool(e, "west", false);
			m.east = attrBool(e, "east", false);
		}
		else if (tag == "Exits")
		{
			for (TiXmlNode* c2 = child->FirstChild(); c2 != 0; c2 = c2->NextSibling())
			{
				if (c2->Type() != TiXmlNode::TINYXML_ELEMENT || std::string(c2->Value()) != "Exit")
					continue;
				TiXmlElement* ex = c2->ToElement();
				MapEditorExit item;
				item.name = attrStr(ex, "name");
				item.destinationRegion = attrStr(ex, "destination_region");
				item.destinationLocation = attrStr(ex, "destination_location");
				for (TiXmlNode* c3 = c2->FirstChild(); c3 != 0; c3 = c3->NextSibling())
				{
					if (c3->Type() == TiXmlNode::TINYXML_ELEMENT && std::string(c3->Value()) == "Shape")
					{
						TiXmlElement* sh = c3->ToElement();
						std::string type = attrStr(sh, "shape", "CIRCLE");
						item.rect = (type == "RECT");
						item.radius = attrFloat(sh, "radius", 2.0f);
						item.extentX = attrFloat(sh, "extent_x", 4.0f);
						item.extentY = attrFloat(sh, "extent_y", 4.0f);
					}
				}
				m.exits.push_back(item);
			}
		}
		else if (tag == "Environments")
		{
			for (TiXmlNode* c2 = child->FirstChild(); c2 != 0; c2 = c2->NextSibling())
			{
				if (c2->Type() != TiXmlNode::TINYXML_ELEMENT || std::string(c2->Value()) != "Environment")
					continue;
				MapEditorEnvironment env;
				env.name = attrStr(c2->ToElement(), "name");
				env.height = attrFloat(c2->ToElement(), "height", 1.0f);
				m.environments.push_back(env);
			}
		}
		else if (tag == "ReviveLocation")
		{
			m.reviveLocation = attrStr(e, "location");
		}
		else if (tag == "WorldPosition")
		{
			m.worldX = attrFloat(e, "world_x", 0.5f);
			m.worldY = attrFloat(e, "world_y", 0.5f);
			m.waypoint = attrBool(e, "waypoint", false);
		}
		else if (tag == "NamedObjectGroups")
		{
			for (TiXmlNode* c2 = child->FirstChild(); c2 != 0; c2 = c2->NextSibling())
			{
				if (c2->Type() != TiXmlNode::TINYXML_ELEMENT)
					continue;
				std::string t2 = c2->Value();
				if (t2 != "NameObjectGroup" && t2 != "NamedObjectGroup")
					continue;
				TiXmlElement* g = c2->ToElement();
				MapEditorNamedGroup item;
				item.name = attrStr(g, "name");
				item.group = attrStr(g, "object_group");
				item.priority = attrInt(g, "priority", 0);
				item.angle = attrFloat(g, "angle", 0.0f);
				m.namedGroups.push_back(item);
			}
		}
		else if (tag == "ObjectGroups")
		{
			for (TiXmlNode* c2 = child->FirstChild(); c2 != 0; c2 = c2->NextSibling())
			{
				if (c2->Type() != TiXmlNode::TINYXML_ELEMENT || std::string(c2->Value()) != "ObjectGroup")
					continue;
				TiXmlElement* g = c2->ToElement();
				MapEditorObjectGroup item;
				item.group = attrStr(g, "object_group");
				item.priority = attrInt(g, "priority", 0);
				item.number = attrInt(g, "number", 1);
				item.probability = attrFloat(g, "probability", 1.0f);
				item.decoration = attrBool(g, "decoration", true);
				m.objectGroups.push_back(item);
			}
		}
		else if (tag == "SpawnGroups")
		{
			for (TiXmlNode* c2 = child->FirstChild(); c2 != 0; c2 = c2->NextSibling())
			{
				if (c2->Type() != TiXmlNode::TINYXML_ELEMENT || std::string(c2->Value()) != "SpawnGroup")
					continue;
				TiXmlElement* g = c2->ToElement();
				MapEditorSpawnGroup item;
				item.group = attrStr(g, "group_name");
				item.number = attrInt(g, "number", 1);
				m.spawnGroups.push_back(item);
			}
		}
		else if (tag == "Event")
		{
			TiXmlPrinter printer;
			printer.SetIndent("\t");
			child->Accept(&printer);
			m.rawEvents.push_back(decodeXmlTextEntities(std::string(printer.CStr())));
		}
	}

	m_region = m;
	return true;
}

bool MapEditor::loadTemplateModel(const std::string& name)
{
	std::string path = dataObjectGroupPath(name);
	TiXmlDocument doc(path.c_str());
	if (!doc.LoadFile())
	{
		m_template = MapEditorObjectGroupModel();
		return false;
	}

	TiXmlElement* root = doc.RootElement();
	if (root == 0 || std::string(root->Value()) != "ObjectGroup")
	{
		m_template = MapEditorObjectGroupModel();
		return false;
	}

	MapEditorObjectGroupModel m;
	m.valid = true;
	m.name = attrStr(root, "name", name);
	m.filePath = path;

	for (TiXmlNode* child = root->FirstChild(); child != 0; child = child->NextSibling())
	{
		if (child->Type() != TiXmlNode::TINYXML_ELEMENT)
			continue;
		TiXmlElement* e = child->ToElement();
		std::string tag = e->Value();

		if (tag == "Shape")
		{
			std::string type = attrStr(e, "type", "CIRCLE");
			m.rect = (type == "RECT");
			m.extentX = attrFloat(e, "extent_x", 10.0f);
			m.extentY = attrFloat(e, "extent_y", 10.0f);
			m.radius = attrFloat(e, "radius", 5.0f);
			m.shapeAngle = attrFloat(e, "angle", 0.0f);
		}
		else if (tag == "WayPoint")
		{
			m.hasWaypoint = true;
			m.waypointX = attrFloat(e, "pos_x", 0.0f);
			m.waypointY = attrFloat(e, "pos_y", 0.0f);
		}
		else if (tag == "ObjectContent")
		{
			for (TiXmlNode* c2 = child->FirstChild(); c2 != 0; c2 = c2->NextSibling())
			{
				if (c2->Type() != TiXmlNode::TINYXML_ELEMENT || std::string(c2->Value()) != "Object")
					continue;
				TiXmlElement* o = c2->ToElement();
				MapEditorTemplateObject item;
				item.subtype = attrStr(o, "subtype");
				item.name = attrStr(o, "name");
				item.x = attrFloat(o, "center_x", 0.0f);
				item.y = attrFloat(o, "center_y", 0.0f);
				item.height = attrFloat(o, "height", 0.0f);
				item.angle = attrFloat(o, "angle", 0.0f);
				item.probability = attrFloat(o, "probability", 1.0f);
				item.probAngle = attrBool(o, "prob_angle", false);
				m.objects.push_back(item);
			}
		}
		else if (tag == "Locations")
		{
			for (TiXmlNode* c2 = child->FirstChild(); c2 != 0; c2 = c2->NextSibling())
			{
				if (c2->Type() != TiXmlNode::TINYXML_ELEMENT || std::string(c2->Value()) != "Location")
					continue;
				TiXmlElement* l = c2->ToElement();
				MapEditorTemplateLocation item;
				item.name = attrStr(l, "name");
				item.x = attrFloat(l, "pos_x", 0.0f);
				item.y = attrFloat(l, "pos_y", 0.0f);
				m.locations.push_back(item);
			}
		}
		else if (tag == "Areas")
		{
			for (TiXmlNode* c2 = child->FirstChild(); c2 != 0; c2 = c2->NextSibling())
			{
				if (c2->Type() != TiXmlNode::TINYXML_ELEMENT || std::string(c2->Value()) != "Area")
					continue;
				TiXmlElement* a = c2->ToElement();
				MapEditorTemplateArea item;
				item.name = attrStr(a, "name");
				item.type = attrStr(a, "type", "CIRCLE");
				item.cx = attrFloat(a, "center_x", 0.0f);
				item.cy = attrFloat(a, "center_y", 0.0f);
				item.extentX = attrFloat(a, "extent_x", 0.0f);
				item.extentY = attrFloat(a, "extent_y", 0.0f);
				item.radius = attrFloat(a, "radius", 0.0f);
				item.angle = attrFloat(a, "angle", 0.0f);
				m.areas.push_back(item);
			}
		}
	}

	m_template = m;
	return true;
}

// ---------------------------------------------------------------------------
// XML building / saving
// ---------------------------------------------------------------------------

std::string MapEditor::buildRegionXml() const
{
	std::ostringstream ss;
	ss << "<Region id=\"" << m_region.id << "\" name=\"" << xmlEscape(m_region.name) << "\">\n";
	ss << "\t<AmbientLight red=\"" << numStr(m_region.ambient[0]) << "\" green=\"" << numStr(m_region.ambient[1]) << "\" blue=\"" << numStr(m_region.ambient[2]) << "\" />\n";
	ss << "\t<HeroLight red=\"" << numStr(m_region.hero[0]) << "\" green=\"" << numStr(m_region.hero[1]) << "\" blue=\"" << numStr(m_region.hero[2]) << "\" />\n";
	ss << "\t<DirectionalLight red=\"" << numStr(m_region.directional[0]) << "\" green=\"" << numStr(m_region.directional[1]) << "\" blue=\"" << numStr(m_region.directional[2]) << "\" />\n";
	ss << "\t<Settings dimx=\"" << m_region.dimx << "\" dimy=\"" << m_region.dimy
	   << "\" area_percent=\"" << numStr(m_region.areaPercent)
	   << "\" complexity=\"" << numStr(m_region.complexity)
	   << "\" granularity=\"" << m_region.granularity
	   << "\" ground=\"" << xmlEscape(m_region.ground) << "\"";
	if (!m_region.regionTemplate.empty())
		ss << " region_template=\"" << xmlEscape(m_region.regionTemplate) << "\"";
	ss << " />\n";
	ss << "\t<WorldPosition world_x=\"" << numStr(m_region.worldX) << "\" world_y=\"" << numStr(m_region.worldY) << "\"";
	if (m_region.waypoint)
		ss << " waypoint=\"true\"";
	ss << " />\n";

	if (!m_region.music.empty())
	{
		ss << "\t<Music>\n";
		for (size_t i = 0; i < m_region.music.size(); ++i)
			ss << "\t\t<Track source=\"" << xmlEscape(m_region.music[i]) << "\" />\n";
		ss << "\t</Music>\n";
	}

	ss << "\t<ExitDirections north=\"" << (m_region.north ? "true" : "false")
	   << "\" south=\"" << (m_region.south ? "true" : "false")
	   << "\" west=\"" << (m_region.west ? "true" : "false")
	   << "\" east=\"" << (m_region.east ? "true" : "false") << "\" />\n";

	if (!m_region.exits.empty())
	{
		ss << "\t<Exits>\n";
		for (size_t i = 0; i < m_region.exits.size(); ++i)
		{
			const MapEditorExit& ex = m_region.exits[i];
			ss << "\t\t<Exit name=\"" << xmlEscape(ex.name)
			   << "\" destination_region=\"" << xmlEscape(ex.destinationRegion)
			   << "\" destination_location=\"" << xmlEscape(ex.destinationLocation) << "\">\n";
			if (ex.rect)
				ss << "\t\t\t<Shape shape=\"RECT\" extent_x=\"" << numStr(ex.extentX) << "\" extent_y=\"" << numStr(ex.extentY) << "\" />\n";
			else
				ss << "\t\t\t<Shape shape=\"CIRCLE\" radius=\"" << numStr(ex.radius) << "\" />\n";
			ss << "\t\t</Exit>\n";
		}
		ss << "\t</Exits>\n";
	}

	if (!m_region.environments.empty())
	{
		ss << "\t<Environments>\n";
		for (size_t i = 0; i < m_region.environments.size(); ++i)
		{
			ss << "\t\t<Environment height=\"" << numStr(m_region.environments[i].height)
			   << "\" name=\"" << xmlEscape(m_region.environments[i].name) << "\" />\n";
		}
		ss << "\t</Environments>\n";
	}

	if (!m_region.reviveLocation.empty())
		ss << "\t<ReviveLocation location=\"" << xmlEscape(m_region.reviveLocation) << "\" />\n";

	if (!m_region.namedGroups.empty())
	{
		ss << "\t<NamedObjectGroups>\n";
		for (size_t i = 0; i < m_region.namedGroups.size(); ++i)
		{
			const MapEditorNamedGroup& g = m_region.namedGroups[i];
			ss << "\t\t<NameObjectGroup name=\"" << xmlEscape(g.name)
			   << "\" object_group=\"" << xmlEscape(g.group)
			   << "\" priority=\"" << g.priority
			   << "\" angle=\"" << numStr(g.angle) << "\" />\n";
		}
		ss << "\t</NamedObjectGroups>\n";
	}

	if (!m_region.objectGroups.empty())
	{
		ss << "\t<ObjectGroups>\n";
		for (size_t i = 0; i < m_region.objectGroups.size(); ++i)
		{
			const MapEditorObjectGroup& g = m_region.objectGroups[i];
			ss << "\t\t<ObjectGroup object_group=\"" << xmlEscape(g.group)
			   << "\" priority=\"" << g.priority
			   << "\" number=\"" << g.number
			   << "\" probability=\"" << numStr(g.probability)
			   << "\" decoration=\"" << (g.decoration ? "true" : "false") << "\" />\n";
		}
		ss << "\t</ObjectGroups>\n";
	}

	if (!m_region.spawnGroups.empty())
	{
		ss << "\t<SpawnGroups>\n";
		for (size_t i = 0; i < m_region.spawnGroups.size(); ++i)
		{
			ss << "\t\t<SpawnGroup group_name=\"" << xmlEscape(m_region.spawnGroups[i].group)
			   << "\" number=\"" << m_region.spawnGroups[i].number << "\" />\n";
		}
		ss << "\t</SpawnGroups>\n";
	}

	for (size_t i = 0; i < m_region.rawEvents.size(); ++i)
	{
		ss << "\t" << m_region.rawEvents[i] << "\n";
	}

	ss << "</Region>\n";
	return ss.str();
}

std::string MapEditor::buildObjectGroupXml() const
{
	std::ostringstream ss;
	ss << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
	ss << "<ObjectGroup name=\"" << xmlEscape(m_template.name) << "\" version=\"1.0\">\n";
	if (m_template.rect)
		ss << "  <Shape type=\"RECT\" extent_x=\"" << numStr(m_template.extentX) << "\" extent_y=\"" << numStr(m_template.extentY)
		   << "\" angle=\"" << numStr(m_template.shapeAngle) << "\" />\n";
	else
		ss << "  <Shape type=\"CIRCLE\" radius=\"" << numStr(m_template.radius) << "\" angle=\"" << numStr(m_template.shapeAngle) << "\" />\n";
	if (m_template.hasWaypoint)
		ss << "  <WayPoint pos_x=\"" << numStr(m_template.waypointX) << "\" pos_y=\"" << numStr(m_template.waypointY) << "\" />\n";

	ss << "  <ObjectContent>\n";
	for (size_t i = 0; i < m_template.objects.size(); ++i)
	{
		const MapEditorTemplateObject& o = m_template.objects[i];
		ss << "    <Object subtype=\"" << xmlEscape(o.subtype) << "\"";
		if (!o.name.empty())
			ss << " name=\"" << xmlEscape(o.name) << "\"";
		ss << " center_x=\"" << numStr(o.x) << "\" center_y=\"" << numStr(o.y) << "\"";
		if (o.height != 0.0f)
			ss << " height=\"" << numStr(o.height) << "\"";
		ss << " angle=\"" << numStr(o.angle) << "\" probability=\"" << numStr(o.probability)
		   << "\" prob_angle=\"" << (o.probAngle ? "true" : "false") << "\" />\n";
	}
	ss << "  </ObjectContent>\n";

	ss << "  <Locations>\n";
	for (size_t i = 0; i < m_template.locations.size(); ++i)
	{
		const MapEditorTemplateLocation& l = m_template.locations[i];
		ss << "    <Location name=\"" << xmlEscape(l.name) << "\" pos_x=\"" << numStr(l.x) << "\" pos_y=\"" << numStr(l.y) << "\" />\n";
	}
	ss << "  </Locations>\n";

	ss << "  <Areas>\n";
	for (size_t i = 0; i < m_template.areas.size(); ++i)
	{
		const MapEditorTemplateArea& a = m_template.areas[i];
		ss << "    <Area name=\"" << xmlEscape(a.name) << "\" angle=\"" << numStr(a.angle)
		   << "\" center_x=\"" << numStr(a.cx) << "\" center_y=\"" << numStr(a.cy) << "\"";
		if (a.type == "RECT")
			ss << " type=\"RECT\" extent_x=\"" << numStr(a.extentX) << "\" extent_y=\"" << numStr(a.extentY) << "\" />\n";
		else
			ss << " type=\"CIRCLE\" radius=\"" << numStr(a.radius) << "\" />\n";
	}
	ss << "  </Areas>\n";

	ss << "</ObjectGroup>\n";
	return ss.str();
}

bool MapEditor::saveRegionToFile()
{
	if (!m_region.valid)
		return false;

	std::string path = m_region.filePath;
	if (path.empty())
	{
		std::string folder = m_region.folder.empty() ? "custom" : m_region.folder;
		std::string fname = m_region.name;
		// sanitize filename
		for (size_t i = 0; i < fname.size(); ++i)
		{
			if (fname[i] == '/' || fname[i] == '\\' || fname[i] == ':' || fname[i] == ' ')
				fname[i] = '_';
		}
		std::filesystem::path p(dataWorldPath());
		p = p / folder / (fname + ".xml");
		path = p.lexically_normal().string();

		std::error_code ec;
		if (std::filesystem::exists(path, ec))
		{
			setStatus("File already exists: " + path + " (change name/folder or load it)", true);
			return false;
		}
		std::filesystem::create_directories(p.parent_path(), ec);
	}

	std::string regionXml = buildRegionXml();
	TiXmlDocument tmp;
	if (!tmp.Parse(regionXml.c_str()))
	{
		setStatus("Internal XML error while building region", true);
		return false;
	}
	TiXmlElement* newRegion = tmp.RootElement();
	if (newRegion == 0)
	{
		setStatus("Internal XML error: no region element", true);
		return false;
	}

	std::error_code ec;
	bool exists = std::filesystem::exists(path, ec);
	if (exists)
	{
		TiXmlDocument doc(path.c_str());
		if (!doc.LoadFile())
		{
			setStatus("Failed to read existing file: " + path, true);
			return false;
		}
		TiXmlElement* target = findRegionElement(&doc, m_region.id, m_region.name);
		if (target != 0 && target->Parent() != 0)
		{
			target->Parent()->ReplaceChild(target, *newRegion);
		}
		else
		{
			TiXmlElement* root = doc.RootElement();
			if (root == 0)
			{
				setStatus("Invalid region file: " + path, true);
				return false;
			}
			if (std::string(root->Value()) == "Region")
			{
				// single region file without <World> wrapper
				doc.ReplaceChild(root, *newRegion);
			}
			else
			{
				root->LinkEndChild(newRegion->Clone());
			}
		}
		if (!doc.SaveFile(path.c_str()))
		{
			setStatus("Failed to write file: " + path, true);
			return false;
		}
	}
	else
	{
		TiXmlDocument doc;
		doc.InsertEndChild(TiXmlDeclaration("1.0", "UTF-8", ""));
		TiXmlElement* world = new TiXmlElement("World");
		doc.LinkEndChild(world);
		world->LinkEndChild(newRegion->Clone());
		if (!doc.SaveFile(path.c_str()))
		{
			setStatus("Failed to write file: " + path, true);
			return false;
		}
	}

	m_region.filePath = path;
	m_region.isNew = false;
	m_region.folder = std::filesystem::path(path).parent_path().filename().string();
	scanRegions();
	refreshRegionCombo();
	setStatus("Saved region to " + path);
	return true;
}

bool MapEditor::saveTemplateToFile()
{
	if (!m_template.valid)
		return false;
	std::string path = m_template.filePath;
	if (path.empty())
		path = dataObjectGroupPath(m_template.name);

	std::ofstream out(path.c_str(), std::ios::out | std::ios::trunc);
	if (!out.is_open())
	{
		setStatus("Failed to write object group file: " + path, true);
		return false;
	}
	out << buildObjectGroupXml();
	out.close();
	m_templateDirty = false;
	setStatus("Saved object group to " + path);
	return true;
}

// ---------------------------------------------------------------------------
// World / scene integration
// ---------------------------------------------------------------------------

RegionData* MapEditor::buildRegionData() const
{
	RegionData* rd = new RegionData();
	rd->m_id = (short)m_region.id;
	rd->m_name = m_region.name;
	rd->m_dimx = (short)m_region.dimx;
	rd->m_dimy = (short)m_region.dimy;
	rd->m_area_percent = m_region.areaPercent;
	rd->m_complexity = m_region.complexity;
	rd->m_granularity = m_region.granularity;
	rd->m_ground_material = m_region.ground;
	rd->m_region_template = m_region.regionTemplate;
	for (int i = 0; i < 3; ++i)
	{
		rd->m_ambient_light[i] = m_region.ambient[i];
		rd->m_hero_light[i] = m_region.hero[i];
		rd->m_directional_light[i] = m_region.directional[i];
	}
	rd->m_exit_directions[NORTH] = m_region.north;
	rd->m_exit_directions[SOUTH] = m_region.south;
	rd->m_exit_directions[WEST] = m_region.west;
	rd->m_exit_directions[EAST] = m_region.east;
	rd->m_revive_location = m_region.reviveLocation;
	rd->m_has_waypoint = m_region.waypoint;

	for (size_t i = 0; i < m_region.exits.size(); ++i)
	{
		const MapEditorExit& src = m_region.exits[i];
		RegionExit e;
		e.m_exit_name = src.name;
		e.m_destination_region = src.destinationRegion;
		e.m_destination_location = src.destinationLocation;
		e.m_shape.m_type = src.rect ? Shape::RECT : Shape::CIRCLE;
		e.m_shape.m_extent = Vector(src.extentX, src.extentY);
		e.m_shape.m_radius = src.radius;
		rd->addExit(e);
	}

	for (size_t i = 0; i < m_region.namedGroups.size(); ++i)
	{
		const MapEditorNamedGroup& g = m_region.namedGroups[i];
		rd->addNamedObjectGroup(g.group, g.name, g.angle * 3.14159f / 180.0f, g.priority);
	}

	for (size_t i = 0; i < m_region.objectGroups.size(); ++i)
	{
		const MapEditorObjectGroup& g = m_region.objectGroups[i];
		rd->addObjectGroup(g.group, g.priority, g.number, g.probability, g.decoration);
	}

	for (size_t i = 0; i < m_region.spawnGroups.size(); ++i)
	{
		rd->addSpawnGroup(m_region.spawnGroups[i].group, m_region.spawnGroups[i].number);
	}

	for (size_t i = 0; i < m_region.environments.size(); ++i)
	{
		rd->addEnvironment(m_region.environments[i].height, m_region.environments[i].name);
	}

	for (size_t i = 0; i < m_region.music.size(); ++i)
	{
		rd->m_music_tracks.push_back(m_region.music[i]);
	}

	return rd;
}

ObjectGroup* MapEditor::buildObjectGroup() const
{
	ObjectGroup* g = new ObjectGroup();
	g->getShape()->m_type = m_template.rect ? Shape::RECT : Shape::CIRCLE;
	g->getShape()->m_extent = Vector(m_template.extentX, m_template.extentY);
	g->getShape()->m_radius = m_template.radius;
	g->getShape()->m_angle = m_template.shapeAngle * 3.14159f / 180.0f;
	if (m_template.hasWaypoint)
		g->addWaypoint(Vector(m_template.waypointX, m_template.waypointY));

	for (size_t i = 0; i < m_template.objects.size(); ++i)
	{
		const MapEditorTemplateObject& src = m_template.objects[i];
		ObjectGroup::GroupObject o;
		o.m_type = src.subtype;
		o.m_name = src.name;
		o.m_center = Vector(src.x, src.y);
		o.m_angle = src.angle * 3.14159f / 180.0f;
		o.m_probability = src.probability;
		o.m_prob_angle = src.probAngle;
		o.m_height = src.height;
		g->addObject(o);
	}

	for (size_t i = 0; i < m_template.locations.size(); ++i)
	{
		g->addLocation(m_template.locations[i].name, Vector(m_template.locations[i].x, m_template.locations[i].y));
	}

	for (size_t i = 0; i < m_template.areas.size(); ++i)
	{
		const MapEditorTemplateArea& src = m_template.areas[i];
		Shape s;
		s.m_type = (src.type == "RECT") ? Shape::RECT : Shape::CIRCLE;
		s.m_center = Vector(src.cx, src.cy);
		s.m_extent = Vector(src.extentX, src.extentY);
		s.m_radius = src.radius;
		s.m_angle = src.angle * 3.14159f / 180.0f;
		g->addArea(src.name, s);
	}

	return g;
}

void MapEditor::setEditorCameraToRegionCenter()
{
	m_camFocus = Vector(m_region.dimx * 2.0f, m_region.dimy * 2.0f);
	m_camDistance = 35.0f;
	m_camTheta = 55.0f;
	m_camPhi = 270.0f;
}

bool MapEditor::applyToWorld(bool resetCamera)
{
	World* world = World::getWorld();
	if (world == 0)
	{
		setStatus("No world loaded", true);
		return false;
	}
	if (!m_region.valid)
	{
		setStatus("No region loaded", true);
		return false;
	}
	if (m_region.name.empty())
	{
		setStatus("Region name must not be empty", true);
		return false;
	}
	if (m_region.id < 0 || m_region.id > 32767)
	{
		setStatus("Region id must be between 0 and 32767", true);
		return false;
	}
	if (m_region.dimx < 8 || m_region.dimy < 8 || m_region.dimx > 200 || m_region.dimy > 200)
	{
		setStatus("Region dimensions must be between 8 and 200", true);
		return false;
	}
	if (m_region.granularity < 2 || m_region.granularity > 64)
	{
		setStatus("Granularity must be between 2 and 64 (typical values: 4, 6, 8)", true);
		return false;
	}
	if (m_region.areaPercent <= 0.05f || m_region.areaPercent > 0.95f)
	{
		setStatus("Area percent must be between 0.05 and 0.95", true);
		return false;
	}
	if (m_region.complexity <= 0.0f || m_region.complexity > 1.0f)
	{
		setStatus("Complexity must be between 0 and 1", true);
		return false;
	}

	// id collision check for new regions: allow the id we already applied ourselves,
	// but not the id of an existing region.
	if (m_region.isNew && m_region.id != m_appliedId && world->getRegionData(m_region.id) != 0)
	{
		setStatus("Region id " + std::to_string(m_region.id) + " is already used by another region", true);
		return false;
	}

	// Apply template (object group) edits if this is a hand-built region
	if (!m_region.regionTemplate.empty())
	{
		if (!m_template.valid || m_template.name != m_region.regionTemplate)
		{
			if (!loadTemplateModel(m_region.regionTemplate))
			{
				setStatus("Object group '" + m_region.regionTemplate + "' not found in data/object_groups", true);
				return false;
			}
			m_templateDirty = false;
		}
		ObjectGroup* og = buildObjectGroup();
		ObjectFactory::replaceObjectGroup(m_region.regionTemplate, og);
	}

	RegionData* rd = buildRegionData();
	world->setBaseRandomSeed(m_previewSeed);
	Region* newReg = MapGenerator::createRegion(rd);
	if (newReg == 0)
	{
		delete rd;
		setStatus("Map generation failed (object/spawn groups may not fit)", true);
		return false;
	}

	// Remove previous id if it changed
	if (m_appliedId >= 0 && m_appliedId != m_region.id)
	{
		world->removeRegionInstance(m_appliedId);
		world->removeRegionData(m_appliedId);
	}
	world->removeRegionInstance(m_region.id);
	world->replaceRegionData(rd);
	world->insertRegion(newReg, m_region.id);
	m_appliedId = m_region.id;

	m_scene->setEditorMode(true);
	m_scene->setEditorRegion(newReg);
	if (resetCamera)
		setEditorCameraToRegionCenter();
	m_scene->setEditorCamera(m_camFocus, m_camDistance, m_camTheta, m_camPhi);
	setStatus("Region '" + m_region.name + "' generated (id " + std::to_string(m_region.id) + ")");
	return true;
}

// ---------------------------------------------------------------------------
// UI construction helpers
// ---------------------------------------------------------------------------

CEGUI::Window* MapEditor::addWidget(CEGUI::Window* parent, const std::string& type, const std::string& name,
                                    float x, float y, float w, float h, const std::string& text)
{
	CEGUI::WindowManager& wm = CEGUI::WindowManager::getSingleton();
	CEGUI::Window* win = wm.createWindow(type, "MapEditor_" + name);
	win->setArea(CEGUI::UDim(x, 0.0f), CEGUI::UDim(y, 0.0f), CEGUI::UDim(w, 0.0f), CEGUI::UDim(h, 0.0f));
	if (!text.empty())
		win->setText(CEGUI::String(text.c_str()));
	parent->addChild(win);
	return win;
}

CEGUI::Window* MapEditor::addLabel(CEGUI::Window* parent, const std::string& name, float x, float y, float w, float h, const std::string& text)
{
	CEGUI::Window* win = addWidget(parent, "SWB/StaticText", name, x, y, w, h, text);
	win->setProperty("FrameEnabled", "False");
	win->setProperty("BackgroundEnabled", "False");
	win->setProperty("InheritsAlpha", "False");
	win->setProperty("Alpha", "0.95");
	win->setFont("SWB-S");
	win->setMousePassThroughEnabled(true);
	return win;
}

CEGUI::Editbox* MapEditor::addEdit(CEGUI::Window* parent, const std::string& name, float x, float y, float w, float h, const std::string& text)
{
	CEGUI::Window* win = addWidget(parent, "SWB/Editbox", name, x, y, w, h, text);
	win->setFont("SWB-S");
	return static_cast<CEGUI::Editbox*>(win);
}

CEGUI::Window* MapEditor::addButton(CEGUI::Window* parent, const std::string& name, float x, float y, float w, float h, const std::string& text)
{
	CEGUI::Window* win = addWidget(parent, "SWB/Button", name, x, y, w, h, text);
	win->setFont("SWB-S");
	return win;
}

CEGUI::ToggleButton* MapEditor::addCheck(CEGUI::Window* parent, const std::string& name, float x, float y, float w, float h, const std::string& text)
{
	CEGUI::Window* win = addWidget(parent, "SWB/Checkbox", name, x, y, w, h, text);
	win->setFont("SWB-S");
	return static_cast<CEGUI::ToggleButton*>(win);
}

CEGUI::Combobox* MapEditor::addCombo(CEGUI::Window* parent, const std::string& name, float x, float y, float w, float h)
{
	CEGUI::Window* win = addWidget(parent, "SWB/Combobox", name, x, y, w, h);
	win->setFont("SWB-S");
	return static_cast<CEGUI::Combobox*>(win);
}

CEGUI::Listbox* MapEditor::addList(CEGUI::Window* parent, const std::string& name, float x, float y, float w, float h)
{
	CEGUI::Window* win = addWidget(parent, "SWB/Listbox", name, x, y, w, h);
	win->setFont("SWB-S");
	return static_cast<CEGUI::Listbox*>(win);
}

void MapEditor::addFormRow(CEGUI::Window* parent, const std::string& prefix, const std::string& label,
                           float x, float y, float labelW, float editX, float editW,
                           CEGUI::Editbox*& outEdit, const std::string& value)
{
	addLabel(parent, prefix + "Label", x, y, labelW, 0.05f, label);
	outEdit = addEdit(parent, prefix, editX, y, editW, 0.05f, value);
}

// ---------------------------------------------------------------------------
// UI construction
// ---------------------------------------------------------------------------

void MapEditor::init(CEGUI::Window* parent)
{
	CEGUI::WindowManager& wm = CEGUI::WindowManager::getSingleton();

	// Full screen pass-through root; children are prefixed with "MapEditor/"
	m_uiRoot = wm.createWindow("DefaultWindow", "MapEditorRoot");
	m_uiRoot->setArea(CEGUI::UDim(0, 0), CEGUI::UDim(0, 0), CEGUI::UDim(1, 0), CEGUI::UDim(1, 0));
	m_uiRoot->setMousePassThroughEnabled(true);
	m_uiRoot->setVisible(false);
	parent->addChild(m_uiRoot);

	m_window = addWidget(m_uiRoot, "SWB/FrameWindow", "Window", 0.56f, 0.02f, 0.435f, 0.96f, "Map Editor");
	static_cast<CEGUI::FrameWindow*>(m_window)->setCloseButtonEnabled(false);
	static_cast<CEGUI::FrameWindow*>(m_window)->setSizingEnabled(false);

	// Top row
	m_regionCombo = addCombo(m_window, "RegionCombo", 0.02f, 0.035f, 0.34f, 0.045f);
	// Make the dropdown list large enough to show many entries (with a scrollbar), without
	// being clipped by the combobox itself.
	{
		CEGUI::ComboDropList* regionDrop = m_regionCombo->getDropList();
		if (regionDrop != 0)
		{
			regionDrop->setClippedByParent(false);
			regionDrop->setHeight(CEGUI::UDim(0.0f, 480.0f));
		}
	}
	addButton(m_window, "LoadButton", 0.37f, 0.035f, 0.11f, 0.045f, "Load")->subscribeEvent(
		CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onLoadClicked, this));
	addButton(m_window, "NewButton", 0.49f, 0.035f, 0.11f, 0.045f, "New")->subscribeEvent(
		CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onNewClicked, this));
	addButton(m_window, "SaveButton", 0.61f, 0.035f, 0.11f, 0.045f, "Save")->subscribeEvent(
		CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onSaveClicked, this));
	addButton(m_window, "ApplyButton", 0.73f, 0.035f, 0.13f, 0.045f, "Apply")->subscribeEvent(
		CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onApplyClicked, this));
	addButton(m_window, "ExitButton", 0.87f, 0.035f, 0.11f, 0.045f, "Exit")->subscribeEvent(
		CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onExitClicked, this));

	m_statusLabel = addLabel(m_window, "StatusLabel", 0.02f, 0.085f, 0.96f, 0.035f, "");
	m_statusLabel->setProperty("HorzFormatting", "LeftAligned");
	m_cursorLabel = addLabel(m_window, "CursorLabel", 0.02f, 0.115f, 0.96f, 0.025f, "Cursor: -");
	m_cursorLabel->setProperty("HorzFormatting", "LeftAligned");

	CEGUI::TabControl* tabs = static_cast<CEGUI::TabControl*>(
		addWidget(m_window, "SWB/TabControl", "Tabs", 0.02f, 0.145f, 0.96f, 0.84f));
	tabs->setProperty("TabHeight", "{0,24}");

	// ---------------- Maps tab ----------------
	CEGUI::Window* tabMaps = wm.createWindow("DefaultWindow", "MapEditor_TabMaps");
	tabMaps->setText("Maps");
	tabMaps->setArea(CEGUI::UDim(0, 0), CEGUI::UDim(0, 0), CEGUI::UDim(1, 0), CEGUI::UDim(1, 0));
	tabs->addTab(tabMaps);
	{
		addLabel(tabMaps, "MapFilterLabel", 0.02f, 0.02f, 0.12f, 0.05f, "Filter");
		m_mapFilter = addEdit(tabMaps, "MapFilter", 0.15f, 0.02f, 0.55f, 0.05f);
		m_mapFilter->subscribeEvent(CEGUI::Editbox::EventTextChanged,
			CEGUI::Event::Subscriber(&MapEditor::onMapFilterChanged, this));
		addButton(tabMaps, "MapLoadButton", 0.72f, 0.02f, 0.26f, 0.05f, "Load Selected")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onMapListLoadClicked, this));
		addButton(tabMaps, "MapRefreshButton", 0.72f, 0.08f, 0.26f, 0.05f, "Refresh List")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onMapRefreshClicked, this));
		addLabel(tabMaps, "MapListLabel", 0.02f, 0.08f, 0.60f, 0.05f, "All maps in share/data/world (select one and click Load Selected):");
		m_mapList = addList(tabMaps, "MapList", 0.02f, 0.14f, 0.68f, 0.84f);
		addLabel(tabMaps, "MapHelp", 0.72f, 0.15f, 0.26f, 0.35f,
			"The filter matches part of the region name (case insensitive).\n\n"
			"The same list is also available in the top dropdown.\n\n"
			"Loading a map regenerates it and replaces the current preview.");
	}

	// ---------------- Region tab ----------------
	CEGUI::Window* tabRegion = wm.createWindow("DefaultWindow", "MapEditor_TabRegion");
	tabRegion->setText("Region");
	tabRegion->setArea(CEGUI::UDim(0, 0), CEGUI::UDim(0, 0), CEGUI::UDim(1, 0), CEGUI::UDim(1, 0));
	tabs->addTab(tabRegion);

	{
		float lx = 0.02f, lw = 0.19f, ex = 0.22f, ew = 0.26f;
		float rx = 0.52f, rw = 0.19f, rex = 0.72f, rew = 0.26f;
		float y = 0.015f, dy = 0.062f;
		addFormRow(tabRegion, "RegId", "ID", lx, y, lw, ex, ew, m_regId); y += dy;
		addFormRow(tabRegion, "RegName", "Name", lx, y, lw, ex, ew, m_regName); y += dy;
		addFormRow(tabRegion, "RegFolder", "Folder (new)", lx, y, lw, ex, ew, m_regFolder); y += dy;
		addFormRow(tabRegion, "RegDimX", "Dim X", lx, y, lw, ex, ew, m_regDimX); y += dy;
		addFormRow(tabRegion, "RegDimY", "Dim Y", lx, y, lw, ex, ew, m_regDimY); y += dy;
		addFormRow(tabRegion, "RegArea", "Area %", lx, y, lw, ex, ew, m_regArea); y += dy;
		addFormRow(tabRegion, "RegComplexity", "Complexity", lx, y, lw, ex, ew, m_regComplexity); y += dy;
		addFormRow(tabRegion, "RegGranularity", "Granularity", lx, y, lw, ex, ew, m_regGranularity); y += dy;
		addFormRow(tabRegion, "RegGround", "Ground material", lx, y, lw, ex, ew, m_regGround); y += dy;
		addFormRow(tabRegion, "RegTemplate", "Region template", lx, y, lw, ex, ew, m_regTemplate); y += dy;
		addFormRow(tabRegion, "RegRevive", "Revive location", lx, y, lw, ex, ew, m_regRevive); y += dy;
		addFormRow(tabRegion, "RegSeed", "Preview seed", lx, y, lw, ex, ew, m_regSeed); y += dy;

		y = 0.015f;
		addFormRow(tabRegion, "RegWorldX", "World X", rx, y, rw, rex, rew, m_regWorldX); y += dy;
		addFormRow(tabRegion, "RegWorldY", "World Y", rx, y, rw, rex, rew, m_regWorldY); y += dy;
		m_regWaypoint = addCheck(tabRegion, "RegWaypoint", rx, y, 0.3f, 0.05f, "Waypoint"); y += dy;
		m_regDirN = addCheck(tabRegion, "RegDirN", rx, y, 0.2f, 0.05f, "North"); y += dy;
		m_regDirS = addCheck(tabRegion, "RegDirS", rx, y, 0.2f, 0.05f, "South"); y += dy;
		m_regDirW = addCheck(tabRegion, "RegDirW", rx, y, 0.2f, 0.05f, "West"); y += dy;
		m_regDirE = addCheck(tabRegion, "RegDirE", rx, y, 0.2f, 0.05f, "East"); y += dy;
		addFormRow(tabRegion, "RegMusic", "Music (comma)", rx, y, rw, rex, rew, m_regMusic); y += dy;
		addFormRow(tabRegion, "RegAmbient", "Ambient RGB", rx, y, rw, rex, rew, m_regAmbient); y += dy;
		addFormRow(tabRegion, "RegHero", "Hero RGB", rx, y, rw, rex, rew, m_regHero); y += dy;
		addFormRow(tabRegion, "RegDirectional", "Directional RGB", rx, y, rw, rex, rew, m_regDirectional); y += dy;
		addLabel(tabRegion, "RegHelp", 0.52f, y + 0.01f, 0.46f, 0.06f,
			"RGB values: r,g,b (0..1). Apply = regenerate preview. Save = write XML.");
	}

	// ---------------- Exits tab ----------------
	CEGUI::Window* tabExits = wm.createWindow("DefaultWindow", "MapEditor_TabExits");
	tabExits->setText("Exits");
	tabExits->setArea(CEGUI::UDim(0, 0), CEGUI::UDim(0, 0), CEGUI::UDim(1, 0), CEGUI::UDim(1, 0));
	tabs->addTab(tabExits);
	{
		m_exitList = addList(tabExits, "ExitList", 0.02f, 0.02f, 0.34f, 0.86f);
		m_exitList->subscribeEvent(CEGUI::Listbox::EventSelectionChanged, CEGUI::Event::Subscriber(&MapEditor::onExitSelected, this));
		float lx = 0.38f, lw = 0.18f, ex = 0.57f, ew = 0.40f;
		float y = 0.02f, dy = 0.065f;
		addFormRow(tabExits, "ExitName", "Name", lx, y, lw, ex, ew, m_exitName); y += dy;
		addFormRow(tabExits, "ExitDestRegion", "Destination region", lx, y, lw, ex, ew, m_exitDestRegion); y += dy;
		addFormRow(tabExits, "ExitDestLoc", "Destination loc.", lx, y, lw, ex, ew, m_exitDestLoc); y += dy;
		addLabel(tabExits, "ExitShapeLabel", lx, y, lw, 0.05f, "Shape");
		m_exitShape = addCombo(tabExits, "ExitShape", ex, y, ew, 0.05f); y += dy;
		addFormRow(tabExits, "ExitRadius", "Radius", lx, y, lw, ex, ew, m_exitRadius); y += dy;
		addFormRow(tabExits, "ExitExtentX", "Extent X", lx, y, lw, ex, ew, m_exitExtentX); y += dy;
		addFormRow(tabExits, "ExitExtentY", "Extent Y", lx, y, lw, ex, ew, m_exitExtentY); y += dy;
		addButton(tabExits, "ExitAdd", lx, y, 0.12f, 0.05f, "Add")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onExitAdd, this));
		addButton(tabExits, "ExitUpdate", lx + 0.13f, y, 0.12f, 0.05f, "Update")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onExitUpdate, this));
		addButton(tabExits, "ExitDelete", lx + 0.26f, y, 0.12f, 0.05f, "Delete")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onExitDelete, this));
		y += 0.08f;
		addLabel(tabExits, "ExitHelp", lx, y, 0.60f, 0.20f,
			"Procedural regions place exits automatically at the border in the enabled\n"
			"ExitDirections (locations exit_north/south/west/east). In hand-built regions\n"
			"(region_template set) exits use the exit_* locations of the ObjectGroup;\n"
			"edit those locations in the Template tab (Move to cursor).");
	}

	// ---------------- Named groups tab ----------------
	CEGUI::Window* tabNamed = wm.createWindow("DefaultWindow", "MapEditor_TabNamed");
	tabNamed->setText("Named Groups");
	tabNamed->setArea(CEGUI::UDim(0, 0), CEGUI::UDim(0, 0), CEGUI::UDim(1, 0), CEGUI::UDim(1, 0));
	tabs->addTab(tabNamed);
	{
		m_namedList = addList(tabNamed, "NamedList", 0.02f, 0.02f, 0.34f, 0.86f);
		m_namedList->subscribeEvent(CEGUI::Listbox::EventSelectionChanged, CEGUI::Event::Subscriber(&MapEditor::onNamedSelected, this));
		float lx = 0.38f, lw = 0.18f, ex = 0.57f, ew = 0.40f;
		float y = 0.02f, dy = 0.065f;
		addFormRow(tabNamed, "NamedName", "Name", lx, y, lw, ex, ew, m_namedName); y += dy;
		addLabel(tabNamed, "NamedGroupLabel", lx, y, lw, 0.05f, "Object group");
		m_namedGroup = addCombo(tabNamed, "NamedGroup", ex, y, ew, 0.05f); y += dy;
		addFormRow(tabNamed, "NamedPriority", "Priority", lx, y, lw, ex, ew, m_namedPriority); y += dy;
		addFormRow(tabNamed, "NamedAngle", "Angle (deg)", lx, y, lw, ex, ew, m_namedAngle); y += dy;
		addButton(tabNamed, "NamedAdd", lx, y, 0.12f, 0.05f, "Add")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onNamedAdd, this));
		addButton(tabNamed, "NamedUpdate", lx + 0.13f, y, 0.12f, 0.05f, "Update")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onNamedUpdate, this));
		addButton(tabNamed, "NamedDelete", lx + 0.26f, y, 0.12f, 0.05f, "Delete")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onNamedDelete, this));
		y += 0.08f;
		addLabel(tabNamed, "NamedHelp", lx, y, 0.60f, 0.16f,
			"Named (mandatory) object groups are placed first by the generator.\n"
			"Name is the in-game object name; object group is the template name.");
	}

	// ---------------- Object groups tab ----------------
	CEGUI::Window* tabObj = wm.createWindow("DefaultWindow", "MapEditor_TabObjGroups");
	tabObj->setText("Object Groups");
	tabObj->setArea(CEGUI::UDim(0, 0), CEGUI::UDim(0, 0), CEGUI::UDim(1, 0), CEGUI::UDim(1, 0));
	tabs->addTab(tabObj);
	{
		m_objGroupList = addList(tabObj, "ObjGroupList", 0.02f, 0.02f, 0.34f, 0.86f);
		m_objGroupList->subscribeEvent(CEGUI::Listbox::EventSelectionChanged, CEGUI::Event::Subscriber(&MapEditor::onObjGroupSelected, this));
		float lx = 0.38f, lw = 0.18f, ex = 0.57f, ew = 0.40f;
		float y = 0.02f, dy = 0.065f;
		addLabel(tabObj, "ObjGroupGroupLabel", lx, y, lw, 0.05f, "Object group");
		m_objGroupGroup = addCombo(tabObj, "ObjGroupGroup", ex, y, ew, 0.05f); y += dy;
		addFormRow(tabObj, "ObjGroupPriority", "Priority", lx, y, lw, ex, ew, m_objGroupPriority); y += dy;
		addFormRow(tabObj, "ObjGroupNumber", "Number", lx, y, lw, ex, ew, m_objGroupNumber); y += dy;
		addFormRow(tabObj, "ObjGroupProbability", "Probability", lx, y, lw, ex, ew, m_objGroupProbability); y += dy;
		m_objGroupDecoration = addCheck(tabObj, "ObjGroupDecoration", lx, y, 0.3f, 0.05f, "Decoration"); y += dy;
		addButton(tabObj, "ObjGroupAdd", lx, y, 0.12f, 0.05f, "Add")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onObjGroupAdd, this));
		addButton(tabObj, "ObjGroupUpdate", lx + 0.13f, y, 0.12f, 0.05f, "Update")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onObjGroupUpdate, this));
		addButton(tabObj, "ObjGroupDelete", lx + 0.26f, y, 0.12f, 0.05f, "Delete")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onObjGroupDelete, this));
		y += 0.08f;
		addLabel(tabObj, "ObjGroupHelp", lx, y, 0.60f, 0.18f,
			"Random object groups are placed by the generator.\n"
			"Number = how many attempts, probability = chance per attempt.\n"
			"Decoration groups can host monster spawns.");
	}

	// ---------------- Spawns tab ----------------
	CEGUI::Window* tabSpawn = wm.createWindow("DefaultWindow", "MapEditor_TabSpawns");
	tabSpawn->setText("Spawns");
	tabSpawn->setArea(CEGUI::UDim(0, 0), CEGUI::UDim(0, 0), CEGUI::UDim(1, 0), CEGUI::UDim(1, 0));
	tabs->addTab(tabSpawn);
	{
		m_spawnList = addList(tabSpawn, "SpawnList", 0.02f, 0.02f, 0.34f, 0.86f);
		m_spawnList->subscribeEvent(CEGUI::Listbox::EventSelectionChanged, CEGUI::Event::Subscriber(&MapEditor::onSpawnSelected, this));
		float lx = 0.38f, lw = 0.18f, ex = 0.57f, ew = 0.40f;
		float y = 0.02f, dy = 0.065f;
		addLabel(tabSpawn, "SpawnGroupLabel", lx, y, lw, 0.05f, "Monster group");
		m_spawnGroup = addCombo(tabSpawn, "SpawnGroup", ex, y, ew, 0.05f); y += dy;
		addFormRow(tabSpawn, "SpawnNumber", "Number", lx, y, lw, ex, ew, m_spawnNumber); y += dy;
		addButton(tabSpawn, "SpawnAdd", lx, y, 0.12f, 0.05f, "Add")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onSpawnAdd, this));
		addButton(tabSpawn, "SpawnUpdate", lx + 0.13f, y, 0.12f, 0.05f, "Update")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onSpawnUpdate, this));
		addButton(tabSpawn, "SpawnDelete", lx + 0.26f, y, 0.12f, 0.05f, "Delete")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onSpawnDelete, this));
	}

	// ---------------- Environments tab ----------------
	CEGUI::Window* tabEnv = wm.createWindow("DefaultWindow", "MapEditor_TabEnvs");
	tabEnv->setText("Environments");
	tabEnv->setArea(CEGUI::UDim(0, 0), CEGUI::UDim(0, 0), CEGUI::UDim(1, 0), CEGUI::UDim(1, 0));
	tabs->addTab(tabEnv);
	{
		m_envList = addList(tabEnv, "EnvList", 0.02f, 0.02f, 0.34f, 0.86f);
		m_envList->subscribeEvent(CEGUI::Listbox::EventSelectionChanged, CEGUI::Event::Subscriber(&MapEditor::onEnvSelected, this));
		float lx = 0.38f, lw = 0.18f, ex = 0.57f, ew = 0.40f;
		float y = 0.02f, dy = 0.065f;
		addLabel(tabEnv, "EnvNameLabel", lx, y, lw, 0.05f, "Environment");
		m_envName = addCombo(tabEnv, "EnvName", ex, y, ew, 0.05f); y += dy;
		addFormRow(tabEnv, "EnvHeight", "Height", lx, y, lw, ex, ew, m_envHeight); y += dy;
		addButton(tabEnv, "EnvAdd", lx, y, 0.12f, 0.05f, "Add")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onEnvAdd, this));
		addButton(tabEnv, "EnvUpdate", lx + 0.13f, y, 0.12f, 0.05f, "Update")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onEnvUpdate, this));
		addButton(tabEnv, "EnvDelete", lx + 0.26f, y, 0.12f, 0.05f, "Delete")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onEnvDelete, this));
	}

	// ---------------- Template (ObjectGroup) tab ----------------
	CEGUI::Window* tabTpl = wm.createWindow("DefaultWindow", "MapEditor_TabTemplate");
	tabTpl->setText("Template");
	tabTpl->setArea(CEGUI::UDim(0, 0), CEGUI::UDim(0, 0), CEGUI::UDim(1, 0), CEGUI::UDim(1, 0));
	tabs->addTab(tabTpl);
	{
		m_templateLabel = addLabel(tabTpl, "TemplateLabel", 0.02f, 0.01f, 0.96f, 0.05f, "No region template.");

		// Objects (left)
		addLabel(tabTpl, "TplObjListLabel", 0.02f, 0.06f, 0.44f, 0.04f, "Objects");
		m_tplObjList = addList(tabTpl, "TplObjList", 0.02f, 0.10f, 0.44f, 0.30f);
		m_tplObjList->subscribeEvent(CEGUI::Listbox::EventSelectionChanged, CEGUI::Event::Subscriber(&MapEditor::onTplObjSelected, this));
		float lx = 0.02f, lw = 0.13f, ex = 0.16f, ew = 0.30f;
		float y = 0.42f, dy = 0.062f;
		addLabel(tabTpl, "TplObjSubtypeLabel", lx, y, lw, 0.05f, "Subtype");
		m_tplObjSubtype = addCombo(tabTpl, "TplObjSubtype", ex, y, ew, 0.05f); y += dy;
		addLabel(tabTpl, "TplObjXLabel", lx, y, lw, 0.05f, "X");
		m_tplObjX = addEdit(tabTpl, "TplObjX", ex, y, ew, 0.05f); y += dy;
		addLabel(tabTpl, "TplObjYLabel", lx, y, lw, 0.05f, "Y");
		m_tplObjY = addEdit(tabTpl, "TplObjY", ex, y, ew, 0.05f); y += dy;
		addLabel(tabTpl, "TplObjAngleLabel", lx, y, lw, 0.05f, "Angle");
		m_tplObjAngle = addEdit(tabTpl, "TplObjAngle", ex, y, ew, 0.05f); y += dy;
		addLabel(tabTpl, "TplObjHeightLabel", lx, y, lw, 0.05f, "Height");
		m_tplObjHeight = addEdit(tabTpl, "TplObjHeight", ex, y, ew, 0.05f); y += dy;
		addLabel(tabTpl, "TplObjProbabilityLabel", lx, y, lw, 0.05f, "Probability");
		m_tplObjProbability = addEdit(tabTpl, "TplObjProbability", ex, y, ew, 0.05f); y += dy;
		m_tplObjProbAngle = addCheck(tabTpl, "TplObjProbAngle", lx, y, 0.3f, 0.05f, "Random angle"); y += dy;
		addButton(tabTpl, "TplObjAdd", lx, y, 0.10f, 0.05f, "Add")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onTplObjAdd, this));
		addButton(tabTpl, "TplObjUpdate", lx + 0.105f, y, 0.10f, 0.05f, "Update")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onTplObjUpdate, this));
		addButton(tabTpl, "TplObjDelete", lx + 0.21f, y, 0.10f, 0.05f, "Delete")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onTplObjDelete, this));
		addButton(tabTpl, "TplObjMove", lx + 0.315f, y, 0.12f, 0.05f, "Move")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onTplObjMove, this));

		// Locations (right)
		addLabel(tabTpl, "TplLocListLabel", 0.52f, 0.06f, 0.44f, 0.04f, "Locations (exit_*/entry_* are used by exits)");
		m_tplLocList = addList(tabTpl, "TplLocList", 0.52f, 0.10f, 0.44f, 0.30f);
		m_tplLocList->subscribeEvent(CEGUI::Listbox::EventSelectionChanged, CEGUI::Event::Subscriber(&MapEditor::onTplLocSelected, this));
		float rx = 0.52f, rw = 0.13f, rex = 0.66f, rew = 0.30f;
		y = 0.42f;
		addLabel(tabTpl, "TplLocNameLabel", rx, y, rw, 0.05f, "Name");
		m_tplLocName = addEdit(tabTpl, "TplLocName", rex, y, rew, 0.05f); y += dy;
		addLabel(tabTpl, "TplLocXLabel", rx, y, rw, 0.05f, "X");
		m_tplLocX = addEdit(tabTpl, "TplLocX", rex, y, rew, 0.05f); y += dy;
		addLabel(tabTpl, "TplLocYLabel", rx, y, rw, 0.05f, "Y");
		m_tplLocY = addEdit(tabTpl, "TplLocY", rex, y, rew, 0.05f); y += dy;
		addButton(tabTpl, "TplLocAdd", rx, y, 0.10f, 0.05f, "Add")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onTplLocAdd, this));
		addButton(tabTpl, "TplLocUpdate", rx + 0.105f, y, 0.10f, 0.05f, "Update")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onTplLocUpdate, this));
		addButton(tabTpl, "TplLocDelete", rx + 0.21f, y, 0.10f, 0.05f, "Delete")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onTplLocDelete, this));
		addButton(tabTpl, "TplLocMove", rx + 0.315f, y, 0.12f, 0.05f, "Move")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onTplLocMove, this));

		addButton(tabTpl, "TplSaveButton", 0.02f, 0.93f, 0.96f, 0.05f, "Save ObjectGroup && Regenerate")->subscribeEvent(
			CEGUI::PushButton::EventClicked, CEGUI::Event::Subscriber(&MapEditor::onTplSaveClicked, this));
	}

	// ---------------- Minimap (always visible over the 3D view) ----------------
	m_minimapRoot = addWidget(m_uiRoot, "DefaultWindow", "MinimapRoot", 0.42925f, 0.02f, 0.12375f, 0.245f);
	m_minimapRoot->setMousePassThroughEnabled(true);
	addLabel(m_minimapRoot, "MinimapLabel", 0.0f, 0.0f, 1.0f, 0.10f, "Minimap (click to move)");
	m_minimapImage = addWidget(m_minimapRoot, "SWB/StaticImage", "MinimapImage", 0.0f, 0.10f, 1.0f, 0.90f);
	m_minimapImage->setProperty("FrameEnabled", "True");
	m_minimapImage->setProperty("BackgroundEnabled", "False");
	m_minimapImage->setProperty("InheritsAlpha", "False");
	m_minimapImage->setProperty("Alpha", "0.95");
	m_minimapImage->setProperty("Image", "minimap_img");
	m_minimapImage->setProperty("MousePassThroughEnabled", "False");
	m_minimapMarker = addWidget(m_minimapImage, "SWB/StaticText", "MinimapMarker", 0.46f, 0.46f, 0.08f, 0.08f, "X");
	m_minimapMarker->setProperty("FrameEnabled", "False");
	m_minimapMarker->setProperty("BackgroundEnabled", "False");
	m_minimapMarker->setProperty("InheritsAlpha", "False");
	m_minimapMarker->setProperty("Alpha", "1.0");
	m_minimapMarker->setProperty("HorzFormatting", "HorzCentred");
	m_minimapMarker->setProperty("VertFormatting", "VertCentred");
	m_minimapMarker->setProperty("TextColours", "tl:FFFF3030 tr:FFFF3030 bl:FFFF3030 br:FFFF3030");
	m_minimapMarker->setFont("SWB-S");
	m_minimapMarker->setMousePassThroughEnabled(true);
	m_minimapImage->subscribeEvent(CEGUI::Window::EventMouseButtonDown,
		CEGUI::Event::Subscriber(&MapEditor::onMinimapMouseDown, this));

	// Keep the region combo (and its dropdown) above the tabs in z-order.
	m_regionCombo->moveToFront();

	// Fill static combos that do not depend on world data
	m_exitShape->addItem(new CEGUI::ListboxTextItem("RECT"));
	m_exitShape->addItem(new CEGUI::ListboxTextItem("CIRCLE"));
	m_exitShape->setText("RECT");
}

void MapEditor::fillCombos()
{
	// object groups + object group templates
	std::set<std::string> groupNames;
	const std::map<ObjectGroupName, ObjectGroup*>& groups = ObjectFactory::getAllObjectGroups();
	for (std::map<ObjectGroupName, ObjectGroup*>::const_iterator it = groups.begin(); it != groups.end(); ++it)
		groupNames.insert(it->first);
	const std::map<ObjectGroupTemplateName, ObjectGroupTemplate*>& groupTemplates = ObjectFactory::getAllObjectGroupTemplates();
	for (std::map<ObjectGroupTemplateName, ObjectGroupTemplate*>::const_iterator it = groupTemplates.begin(); it != groupTemplates.end(); ++it)
		groupNames.insert(it->first);

	std::vector<std::string> groupList(groupNames.begin(), groupNames.end());

	m_namedGroup->resetList();
	m_objGroupGroup->resetList();
	for (size_t i = 0; i < groupList.size(); ++i)
	{
		m_namedGroup->addItem(new CEGUI::ListboxTextItem(CEGUI::String(groupList[i].c_str())));
		m_objGroupGroup->addItem(new CEGUI::ListboxTextItem(CEGUI::String(groupList[i].c_str())));
	}

	// monster groups
	m_spawnGroup->resetList();
	const std::map<MonsterGroupName, MonsterGroup*>& monsterGroups = ObjectFactory::getAllMonsterGroups();
	for (std::map<MonsterGroupName, MonsterGroup*>::const_iterator it = monsterGroups.begin(); it != monsterGroups.end(); ++it)
		m_spawnGroup->addItem(new CEGUI::ListboxTextItem(CEGUI::String(it->first.c_str())));

	// environments
	m_envName->resetList();
	std::vector<std::string> envs = ObjectFactory::getEnvironmentNames();
	for (size_t i = 0; i < envs.size(); ++i)
		m_envName->addItem(new CEGUI::ListboxTextItem(CEGUI::String(envs[i].c_str())));

	// object subtypes (fixed objects + object templates)
	std::set<std::string> subtypes;
	const std::map<GameObject::Subtype, FixedObjectData*>& fixed = ObjectFactory::getAllFixedObjectData();
	for (std::map<GameObject::Subtype, FixedObjectData*>::const_iterator it = fixed.begin(); it != fixed.end(); ++it)
		subtypes.insert(it->first);
	const std::map<ObjectTemplateType, ObjectTemplate*>& templates = ObjectFactory::getAllObjectTemplates();
	for (std::map<ObjectTemplateType, ObjectTemplate*>::const_iterator it = templates.begin(); it != templates.end(); ++it)
		subtypes.insert(it->first);

	m_tplObjSubtype->resetList();
	for (std::set<std::string>::const_iterator it = subtypes.begin(); it != subtypes.end(); ++it)
		m_tplObjSubtype->addItem(new CEGUI::ListboxTextItem(CEGUI::String(it->c_str())));
}

// ---------------------------------------------------------------------------
// UI refresh
// ---------------------------------------------------------------------------

void MapEditor::refreshMapList()
{
	if (m_mapList == 0)
		return;
	m_mapList->resetList();

	std::string filter = "";
	if (m_mapFilter != 0)
		filter = lower(trim(m_mapFilter->getText().c_str()));

	for (size_t i = 0; i < m_regionEntries.size(); ++i)
	{
		const RegionEntry& e = m_regionEntries[i];
		if (!filter.empty())
		{
			if (lower(e.name).find(filter) == std::string::npos)
				continue;
		}
		std::filesystem::path fp(e.path);
		std::string folder = fp.parent_path().filename().string();
		std::ostringstream ss;
		ss << e.name << "  (" << e.id << ")  [" << folder << "]";
		m_mapList->addItem(new CEGUI::ListboxTextItem(CEGUI::String(ss.str().c_str()), (CEGUI::uint)(i + 1)));
	}
}

void MapEditor::refreshRegionCombo()
{
	m_regionCombo->resetList();
	for (size_t i = 0; i < m_regionEntries.size(); ++i)
	{
		std::ostringstream ss;
		ss << m_regionEntries[i].name << " (" << m_regionEntries[i].id << ")";
		m_regionCombo->addItem(new CEGUI::ListboxTextItem(CEGUI::String(ss.str().c_str()), (CEGUI::uint)(i + 1)));
	}
	if (m_region.valid)
	{
		for (size_t i = 0; i < m_regionEntries.size(); ++i)
		{
			if (m_regionEntries[i].id == m_region.id && m_regionEntries[i].name == m_region.name)
			{
				m_regionCombo->setItemSelectState(i, true);
				break;
			}
		}
	}
	refreshMapList();
}

void MapEditor::refreshRegionFields()
{
	if (!m_region.valid)
		return;

	m_regId->setText(CEGUI::String(std::to_string(m_region.id).c_str()));
	m_regId->setReadOnly(true);
	m_regName->setText(CEGUI::String(m_region.name.c_str()));
	m_regFolder->setText(CEGUI::String(m_region.folder.c_str()));
	m_regFolder->setReadOnly(!m_region.isNew);
	m_regDimX->setText(CEGUI::String(std::to_string(m_region.dimx).c_str()));
	m_regDimY->setText(CEGUI::String(std::to_string(m_region.dimy).c_str()));
	m_regArea->setText(CEGUI::String(numStr(m_region.areaPercent).c_str()));
	m_regComplexity->setText(CEGUI::String(numStr(m_region.complexity).c_str()));
	m_regGranularity->setText(CEGUI::String(std::to_string(m_region.granularity).c_str()));
	m_regGround->setText(CEGUI::String(m_region.ground.c_str()));
	m_regTemplate->setText(CEGUI::String(m_region.regionTemplate.c_str()));
	m_regRevive->setText(CEGUI::String(m_region.reviveLocation.c_str()));
	m_regSeed->setText(CEGUI::String(std::to_string(m_previewSeed).c_str()));
	m_regWorldX->setText(CEGUI::String(numStr(m_region.worldX).c_str()));
	m_regWorldY->setText(CEGUI::String(numStr(m_region.worldY).c_str()));
	m_regWaypoint->setSelected(m_region.waypoint);
	m_regDirN->setSelected(m_region.north);
	m_regDirS->setSelected(m_region.south);
	m_regDirW->setSelected(m_region.west);
	m_regDirE->setSelected(m_region.east);
	m_regMusic->setText(CEGUI::String(joinComma(m_region.music).c_str()));

	std::ostringstream amb, hero, dir;
	amb << numStr(m_region.ambient[0]) << "," << numStr(m_region.ambient[1]) << "," << numStr(m_region.ambient[2]);
	hero << numStr(m_region.hero[0]) << "," << numStr(m_region.hero[1]) << "," << numStr(m_region.hero[2]);
	dir << numStr(m_region.directional[0]) << "," << numStr(m_region.directional[1]) << "," << numStr(m_region.directional[2]);
	m_regAmbient->setText(CEGUI::String(amb.str().c_str()));
	m_regHero->setText(CEGUI::String(hero.str().c_str()));
	m_regDirectional->setText(CEGUI::String(dir.str().c_str()));

	refreshExitList();
	refreshNamedList();
	refreshObjectGroupList();
	refreshSpawnList();
	refreshEnvList();
}

void MapEditor::refreshTemplateFields()
{
	if (m_template.valid)
	{
		std::ostringstream ss;
		ss << "ObjectGroup: " << m_template.name << " (" << m_template.filePath << ")";
		m_templateLabel->setText(CEGUI::String(ss.str().c_str()));
	}
	else
	{
		m_templateLabel->setText("No region template loaded (procedural region).");
	}
	refreshTemplateLists();
}

void MapEditor::refreshExitList()
{
	m_exitList->resetList();
	for (size_t i = 0; i < m_region.exits.size(); ++i)
	{
		const MapEditorExit& ex = m_region.exits[i];
		std::ostringstream ss;
		ss << ex.name << " -> " << ex.destinationRegion << ":" << ex.destinationLocation;
		m_exitList->addItem(new CEGUI::ListboxTextItem(CEGUI::String(ss.str().c_str()), (CEGUI::uint)(i + 1)));
	}
}

void MapEditor::refreshNamedList()
{
	m_namedList->resetList();
	for (size_t i = 0; i < m_region.namedGroups.size(); ++i)
	{
		const MapEditorNamedGroup& g = m_region.namedGroups[i];
		std::ostringstream ss;
		ss << g.name << " [" << g.group << "] prio " << g.priority;
		m_namedList->addItem(new CEGUI::ListboxTextItem(CEGUI::String(ss.str().c_str()), (CEGUI::uint)(i + 1)));
	}
}

void MapEditor::refreshObjectGroupList()
{
	m_objGroupList->resetList();
	for (size_t i = 0; i < m_region.objectGroups.size(); ++i)
	{
		const MapEditorObjectGroup& g = m_region.objectGroups[i];
		std::ostringstream ss;
		ss << g.group << " x" << g.number << " p=" << numStr(g.probability) << " prio " << g.priority;
		m_objGroupList->addItem(new CEGUI::ListboxTextItem(CEGUI::String(ss.str().c_str()), (CEGUI::uint)(i + 1)));
	}
}

void MapEditor::refreshSpawnList()
{
	m_spawnList->resetList();
	for (size_t i = 0; i < m_region.spawnGroups.size(); ++i)
	{
		std::ostringstream ss;
		ss << m_region.spawnGroups[i].group << " x" << m_region.spawnGroups[i].number;
		m_spawnList->addItem(new CEGUI::ListboxTextItem(CEGUI::String(ss.str().c_str()), (CEGUI::uint)(i + 1)));
	}
}

void MapEditor::refreshEnvList()
{
	m_envList->resetList();
	for (size_t i = 0; i < m_region.environments.size(); ++i)
	{
		std::ostringstream ss;
		ss << m_region.environments[i].name << " h=" << numStr(m_region.environments[i].height);
		m_envList->addItem(new CEGUI::ListboxTextItem(CEGUI::String(ss.str().c_str()), (CEGUI::uint)(i + 1)));
	}
}

void MapEditor::refreshTemplateLists()
{
	m_tplObjList->resetList();
	if (m_template.valid)
	{
		for (size_t i = 0; i < m_template.objects.size(); ++i)
		{
			const MapEditorTemplateObject& o = m_template.objects[i];
			std::ostringstream ss;
			ss << o.subtype << " @ (" << numStr(o.x) << ", " << numStr(o.y) << ") a=" << numStr(o.angle);
			m_tplObjList->addItem(new CEGUI::ListboxTextItem(CEGUI::String(ss.str().c_str()), (CEGUI::uint)(i + 1)));
		}
	}
	m_tplLocList->resetList();
	if (m_template.valid)
	{
		for (size_t i = 0; i < m_template.locations.size(); ++i)
		{
			const MapEditorTemplateLocation& l = m_template.locations[i];
			std::ostringstream ss;
			ss << l.name << " @ (" << numStr(l.x) << ", " << numStr(l.y) << ")";
			m_tplLocList->addItem(new CEGUI::ListboxTextItem(CEGUI::String(ss.str().c_str()), (CEGUI::uint)(i + 1)));
		}
	}
}

// ---------------------------------------------------------------------------
// Field collection
// ---------------------------------------------------------------------------

void MapEditor::collectRegionFields()
{
	if (!m_region.valid)
		return;

	if (m_region.isNew)
	{
		int v = 0;
		if (parseInt(m_regId->getText().c_str(), v))
			m_region.id = v;
		m_region.folder = trim(m_regFolder->getText().c_str());
		if (m_region.folder.empty())
			m_region.folder = "custom";
	}
	m_region.name = trim(m_regName->getText().c_str());
	int iv = 0;
	float fv = 0.0f;
	if (parseInt(m_regDimX->getText().c_str(), iv)) m_region.dimx = iv;
	if (parseInt(m_regDimY->getText().c_str(), iv)) m_region.dimy = iv;
	if (parseFloat(m_regArea->getText().c_str(), fv)) m_region.areaPercent = fv;
	if (parseFloat(m_regComplexity->getText().c_str(), fv)) m_region.complexity = fv;
	if (parseInt(m_regGranularity->getText().c_str(), iv)) m_region.granularity = iv;
	m_region.ground = trim(m_regGround->getText().c_str());
	m_region.regionTemplate = trim(m_regTemplate->getText().c_str());
	m_region.reviveLocation = trim(m_regRevive->getText().c_str());
	unsigned int seed = 1000;
	{
		std::string s = trim(m_regSeed->getText().c_str());
		if (!s.empty())
			seed = (unsigned int)std::strtoul(s.c_str(), 0, 10);
	}
	m_previewSeed = seed;
	if (parseFloat(m_regWorldX->getText().c_str(), fv)) m_region.worldX = fv;
	if (parseFloat(m_regWorldY->getText().c_str(), fv)) m_region.worldY = fv;
	m_region.waypoint = m_regWaypoint->isSelected();
	m_region.north = m_regDirN->isSelected();
	m_region.south = m_regDirS->isSelected();
	m_region.west = m_regDirW->isSelected();
	m_region.east = m_regDirE->isSelected();
	m_region.music = splitComma(m_regMusic->getText().c_str());

	// RGB triples
	const CEGUI::Editbox* rgbEdits[3] = { m_regAmbient, m_regHero, m_regDirectional };
	float* rgbDst[3] = { m_region.ambient, m_region.hero, m_region.directional };
	for (int i = 0; i < 3; ++i)
	{
		std::vector<std::string> parts = splitComma(rgbEdits[i]->getText().c_str());
		if (parts.size() == 3)
		{
			for (int c = 0; c < 3; ++c)
			{
				float v = 0.0f;
				if (parseFloat(parts[c], v))
					rgbDst[i][c] = v;
			}
		}
	}
}

void MapEditor::collectTemplateFields()
{
	// Object group shape/waypoint/areas are preserved from the loaded model.
	// Objects and locations are edited through the list buttons.
}

void MapEditor::collectExitFields(MapEditorExit& e)
{
	e.name = trim(m_exitName->getText().c_str());
	e.destinationRegion = trim(m_exitDestRegion->getText().c_str());
	e.destinationLocation = trim(m_exitDestLoc->getText().c_str());
	std::string shape = trim(m_exitShape->getText().c_str());
	e.rect = (shape == "RECT" || shape.empty());
	float v = 0.0f;
	if (parseFloat(m_exitRadius->getText().c_str(), v)) e.radius = v;
	if (parseFloat(m_exitExtentX->getText().c_str(), v)) e.extentX = v;
	if (parseFloat(m_exitExtentY->getText().c_str(), v)) e.extentY = v;
}

void MapEditor::collectNamedFields(MapEditorNamedGroup& g)
{
	g.name = trim(m_namedName->getText().c_str());
	g.group = trim(m_namedGroup->getText().c_str());
	int v = 0;
	if (parseInt(m_namedPriority->getText().c_str(), v)) g.priority = v;
	float f = 0.0f;
	if (parseFloat(m_namedAngle->getText().c_str(), f)) g.angle = f;
}

void MapEditor::collectObjectGroupFields(MapEditorObjectGroup& g)
{
	g.group = trim(m_objGroupGroup->getText().c_str());
	int v = 0;
	if (parseInt(m_objGroupPriority->getText().c_str(), v)) g.priority = v;
	if (parseInt(m_objGroupNumber->getText().c_str(), v)) g.number = v;
	float f = 0.0f;
	if (parseFloat(m_objGroupProbability->getText().c_str(), f)) g.probability = f;
	g.decoration = m_objGroupDecoration->isSelected();
}

void MapEditor::collectSpawnFields(MapEditorSpawnGroup& g)
{
	g.group = trim(m_spawnGroup->getText().c_str());
	int v = 0;
	if (parseInt(m_spawnNumber->getText().c_str(), v)) g.number = v;
}

void MapEditor::collectEnvFields(MapEditorEnvironment& e)
{
	e.name = trim(m_envName->getText().c_str());
	float f = 0.0f;
	if (parseFloat(m_envHeight->getText().c_str(), f)) e.height = f;
}

void MapEditor::collectTemplateObjectFields(MapEditorTemplateObject& o)
{
	o.subtype = trim(m_tplObjSubtype->getText().c_str());
	float f = 0.0f;
	if (parseFloat(m_tplObjX->getText().c_str(), f)) o.x = f;
	if (parseFloat(m_tplObjY->getText().c_str(), f)) o.y = f;
	if (parseFloat(m_tplObjAngle->getText().c_str(), f)) o.angle = f;
	if (parseFloat(m_tplObjHeight->getText().c_str(), f)) o.height = f;
	if (parseFloat(m_tplObjProbability->getText().c_str(), f)) o.probability = f;
	o.probAngle = m_tplObjProbAngle->isSelected();
}

void MapEditor::collectTemplateLocationFields(MapEditorTemplateLocation& l)
{
	l.name = trim(m_tplLocName->getText().c_str());
	float f = 0.0f;
	if (parseFloat(m_tplLocX->getText().c_str(), f)) l.x = f;
	if (parseFloat(m_tplLocY->getText().c_str(), f)) l.y = f;
}

// ---------------------------------------------------------------------------
// Selection helpers
// ---------------------------------------------------------------------------

int MapEditor::getSelectedIndex(CEGUI::Listbox* list) const
{
	if (list == 0)
		return -1;
	CEGUI::ListboxItem* it = list->getFirstSelectedItem();
	if (it == 0)
		return -1;
	return (int)it->getID() - 1;
}

std::string MapEditor::getComboText(CEGUI::Combobox* combo) const
{
	if (combo == 0)
		return "";
	return trim(combo->getText().c_str());
}

// ---------------------------------------------------------------------------
// Status / mouse helpers
// ---------------------------------------------------------------------------

void MapEditor::setStatus(const std::string& text, bool error)
{
	SW_DEBUG("MapEditor: %s", text.c_str());
	if (m_statusLabel)
		m_statusLabel->setText(CEGUI::String(text.c_str()));
}

bool MapEditor::isMouseOverEditorUi() const
{
	CEGUI::System* sys = CEGUI::System::getSingletonPtr();
	if (sys == 0)
		return false;
	CEGUI::Window* w = CEGUIUtility::getWindowContainingMouse(sys);
	if (w == 0)
		return false;
	std::string name = w->getName().c_str();
	return (name.compare(0, 10, "MapEditor_") == 0);
}

void MapEditor::updateMinimapMarker()
{
	if (m_minimapMarker == 0 || !m_region.valid)
		return;

	float cx = m_region.dimx * 2.0f;
	float cy = m_region.dimy * 2.0f;
	float S = (float)std::max(m_region.dimx, m_region.dimy) * 4.0f;
	if (S <= 0.0f)
		return;

	float u = (m_camFocus.m_x - (cx - S * 0.5f)) / S;
	float v = (m_camFocus.m_y - (cy - S * 0.5f)) / S;
	float sz = 0.08f;
	if (u < 0.0f) u = 0.0f;
	if (u > 1.0f) u = 1.0f;
	if (v < 0.0f) v = 0.0f;
	if (v > 1.0f) v = 1.0f;
	float pu = u - sz * 0.5f;
	float pv = v - sz * 0.5f;
	if (pu < 0.0f) pu = 0.0f;
	if (pu > 1.0f - sz) pu = 1.0f - sz;
	if (pv < 0.0f) pv = 0.0f;
	if (pv > 1.0f - sz) pv = 1.0f - sz;
	m_minimapMarker->setPosition(CEGUI::UVector2(CEGUI::UDim(pu, 0.0f), CEGUI::UDim(pv, 0.0f)));
}

bool MapEditor::minimapPointToWorld(float u, float v, Vector& out) const
{
	if (!m_region.valid)
		return false;
	float cx = m_region.dimx * 2.0f;
	float cy = m_region.dimy * 2.0f;
	float S = (float)std::max(m_region.dimx, m_region.dimy) * 4.0f;
	out.m_x = cx - S * 0.5f + u * S;
	out.m_y = cy - S * 0.5f + v * S;
	return true;
}

void MapEditor::onKeyDown(OIS::KeyCode key, bool ceguiConsumed)
{
	if (!ceguiConsumed)
		m_heldKeys.insert((int)key);
}

void MapEditor::onKeyUp(OIS::KeyCode key)
{
	m_heldKeys.erase((int)key);
}

void MapEditor::onMapMouseButton(OIS::MouseButtonID btn, bool down)
{
	if (btn == OIS::MB_Right)
		m_rightDown = down;
	else if (btn == OIS::MB_Middle)
		m_middleDown = down;
}

void MapEditor::onMapMouseMove(int relX, int relY)
{
	if (!m_active)
		return;

	if (m_rightDown)
	{
		m_camPhi += relX * 0.3f;
		m_camTheta += relY * 0.3f;
		if (m_camTheta < 5.0f)
			m_camTheta = 5.0f;
		if (m_camTheta > 89.0f)
			m_camTheta = 89.0f;
	}
	if (m_middleDown)
	{
		float k = m_camDistance * 0.0025f;
		float phi = m_camPhi * 3.14159f / 180.0f;
		float fx = -cos(phi);
		float fy = sin(phi);
		float rx = -sin(phi);
		float ry = -cos(phi);
		m_camFocus.m_x -= rx * relX * k;
		m_camFocus.m_y -= ry * relX * k;
		m_camFocus.m_x -= fx * relY * k;
		m_camFocus.m_y -= fy * relY * k;
	}
	if ((m_rightDown || m_middleDown) && m_scene != 0)
		m_scene->setEditorCamera(m_camFocus, m_camDistance, m_camTheta, m_camPhi);
}

// ---------------------------------------------------------------------------
// Show / hide / activate
// ---------------------------------------------------------------------------

void MapEditor::show()
{
	if (m_uiRoot)
		m_uiRoot->setVisible(true);
}

void MapEditor::hide()
{
	if (m_uiRoot)
		m_uiRoot->setVisible(false);
}

bool MapEditor::isVisible() const
{
	return m_uiRoot != 0 && m_uiRoot->isVisible();
}

void MapEditor::setActive(bool active)
{
	if (active == m_active)
		return;
	if (active && World::getWorld() == 0)
		return;

	m_active = active;
	if (active)
	{
		World* world = World::getWorld();
		if (world != 0 && world->isServer() && !world->isEditorMode())
			world->setEditorMode(true);

		fillCombos();
		scanRegions();
		refreshRegionCombo();

		m_scene->setEditorMode(true);
		m_scene->invalidateRegion();

		// Pick the start region (or the first one)
		int pick = -1;
		if (World::getWorld() != 0)
		{
			std::string startName = World::getWorld()->getPlayerStartLocation().first;
			for (size_t i = 0; i < m_regionEntries.size(); ++i)
			{
				if (m_regionEntries[i].name == startName)
				{
					pick = (int)i;
					break;
				}
			}
		}
		if (pick < 0 && !m_regionEntries.empty())
			pick = 0;

		if (pick >= 0)
		{
			const RegionEntry& e = m_regionEntries[pick];
			if (loadRegionModel(e.path, e.id, e.name))
			{
				m_templateDirty = false;
				if (!m_region.regionTemplate.empty())
					loadTemplateModel(m_region.regionTemplate);
				else
					m_template = MapEditorObjectGroupModel();
				refreshRegionFields();
				refreshTemplateFields();
				refreshRegionCombo();
				applyToWorld(true);
			}
		}
		else
		{
			onNewClicked(CEGUI::EventArgs());
		}
		show();
	}
	else
	{
		hide();
		if (m_scene)
		{
			m_scene->setEditorRegion(0);
			m_scene->setEditorMode(false);
			m_scene->invalidateRegion();
		}
		m_moveMode = MOVE_NONE;
		m_appliedId = -1;
		m_heldKeys.clear();
		m_rightDown = false;
		m_middleDown = false;
	}
}

// ---------------------------------------------------------------------------
// Per-frame update (camera, cursor)
// ---------------------------------------------------------------------------

void MapEditor::update(float time, OIS::Keyboard* keyboard, OIS::Mouse* mouse)
{
	if (!m_active)
		return;

	float dt = time / 1000.0f;
	if (dt < 0.0f)
		dt = 0.0f;
	if (dt > 0.1f)
		dt = 0.1f;

	if (!m_textInputActive && !m_heldKeys.empty())
	{
		float speed = m_camDistance * 1.5f * dt;
		float phi = m_camPhi * 3.14159f / 180.0f;
		// forward (camera -> focus) and right projected on the ground plane
		float fx = -cos(phi);
		float fy = sin(phi);
		float rx = -sin(phi);
		float ry = -cos(phi);

		if (m_heldKeys.count(OIS::KC_W) || m_heldKeys.count(OIS::KC_UP))
		{
			m_camFocus.m_x += fx * speed;
			m_camFocus.m_y += fy * speed;
		}
		if (m_heldKeys.count(OIS::KC_S) || m_heldKeys.count(OIS::KC_DOWN))
		{
			m_camFocus.m_x -= fx * speed;
			m_camFocus.m_y -= fy * speed;
		}
		if (m_heldKeys.count(OIS::KC_A) || m_heldKeys.count(OIS::KC_LEFT))
		{
			m_camFocus.m_x -= rx * speed;
			m_camFocus.m_y -= ry * speed;
		}
		if (m_heldKeys.count(OIS::KC_D) || m_heldKeys.count(OIS::KC_RIGHT))
		{
			m_camFocus.m_x += rx * speed;
			m_camFocus.m_y += ry * speed;
		}
		if (m_heldKeys.count(OIS::KC_Q))
			m_camPhi -= 90.0f * dt;
		if (m_heldKeys.count(OIS::KC_E))
			m_camPhi += 90.0f * dt;
		if (m_heldKeys.count(OIS::KC_R))
			m_camTheta += 60.0f * dt;
		if (m_heldKeys.count(OIS::KC_F))
			m_camTheta -= 60.0f * dt;
		if (m_heldKeys.count(OIS::KC_HOME))
			setEditorCameraToRegionCenter();

		if (m_camTheta < 5.0f)
			m_camTheta = 5.0f;
		if (m_camTheta > 89.0f)
			m_camTheta = 89.0f;
	}

	if (m_scene != 0)
		m_scene->setEditorCamera(m_camFocus, m_camDistance, m_camTheta, m_camPhi);

	updateMinimapMarker();

	if (m_cursorLabel != 0)
	{
		if (m_hasCursorPos)
		{
			std::ostringstream ss;
			ss << "Cursor: (" << numStr(m_cursorWorldPos.m_x) << ", " << numStr(m_cursorWorldPos.m_y) << ")"
			   << "  |  Camera: WASD/arrows pan, Q/E rotate, R/F pitch, wheel zoom, RMB rotate, MMB pan, Home reset";
			if (m_moveMode != MOVE_NONE)
				ss << "  |  Click on the map to place";
			m_cursorLabel->setText(CEGUI::String(ss.str().c_str()));
		}
	}
}

void MapEditor::setCursorWorldPos(const Vector& pos)
{
	m_cursorWorldPos = pos;
	m_hasCursorPos = true;
}

void MapEditor::onMouseWheel(int rel)
{
	if (!m_active || rel == 0)
		return;
	float factor = std::pow(0.9f, (float)rel);
	m_camDistance *= factor;
	if (m_camDistance < 5.0f)
		m_camDistance = 5.0f;
	if (m_camDistance > 250.0f)
		m_camDistance = 250.0f;
	if (m_scene != 0)
		m_scene->setEditorCamera(m_camFocus, m_camDistance, m_camTheta, m_camPhi);
}

void MapEditor::onMapLeftClick(const Vector& worldPos)
{
	m_cursorWorldPos = worldPos;
	m_hasCursorPos = true;

	if (m_moveMode == MOVE_TPL_OBJECT && m_template.valid)
	{
		int idx = getSelectedIndex(m_tplObjList);
		if (idx >= 0 && idx < (int)m_template.objects.size())
		{
			MapEditorTemplateObject& o = m_template.objects[idx];
			o.x = worldPos.m_x - m_region.dimx * 2.0f;
			o.y = worldPos.m_y - m_region.dimy * 2.0f;
			m_templateDirty = true;
			refreshTemplateLists();
			m_tplObjList->setItemSelectState((size_t)idx, true);
			// update fields
			m_tplObjX->setText(CEGUI::String(numStr(o.x).c_str()));
			m_tplObjY->setText(CEGUI::String(numStr(o.y).c_str()));
			setStatus("Moved object '" + o.subtype + "' to (" + numStr(o.x) + ", " + numStr(o.y) + "). Press Apply to regenerate.");
		}
		m_moveMode = MOVE_NONE;
	}
	else if (m_moveMode == MOVE_TPL_LOCATION && m_template.valid)
	{
		int idx = getSelectedIndex(m_tplLocList);
		if (idx >= 0 && idx < (int)m_template.locations.size())
		{
			MapEditorTemplateLocation& l = m_template.locations[idx];
			l.x = worldPos.m_x - m_region.dimx * 2.0f;
			l.y = worldPos.m_y - m_region.dimy * 2.0f;
			m_templateDirty = true;
			refreshTemplateLists();
			m_tplLocList->setItemSelectState((size_t)idx, true);
			m_tplLocX->setText(CEGUI::String(numStr(l.x).c_str()));
			m_tplLocY->setText(CEGUI::String(numStr(l.y).c_str()));
			setStatus("Moved location '" + l.name + "' to (" + numStr(l.x) + ", " + numStr(l.y) + "). Press Apply to regenerate.");
		}
		m_moveMode = MOVE_NONE;
	}
}

// ---------------------------------------------------------------------------
// Top bar handlers
// ---------------------------------------------------------------------------

void MapEditor::loadRegionByEntry(int idx)
{
	if (idx < 0 || idx >= (int)m_regionEntries.size())
	{
		setStatus("Select a region first", true);
		return;
	}

	const RegionEntry& entry = m_regionEntries[idx];
	if (!loadRegionModel(entry.path, entry.id, entry.name))
		return;

	m_templateDirty = false;
	if (!m_region.regionTemplate.empty())
		loadTemplateModel(m_region.regionTemplate);
	else
		m_template = MapEditorObjectGroupModel();

	refreshRegionFields();
	refreshTemplateFields();
	refreshRegionCombo();
	applyToWorld(true);
}

bool MapEditor::onLoadClicked(const CEGUI::EventArgs& e)
{
	int idx = -1;
	CEGUI::ListboxItem* sel = m_regionCombo->getSelectedItem();
	if (sel != 0)
	{
		idx = (int)sel->getID() - 1;
	}
	else
	{
		std::string txt = getComboText(m_regionCombo);
		for (size_t i = 0; i < m_regionEntries.size(); ++i)
		{
			if (m_regionEntries[i].name == txt)
			{
				idx = (int)i;
				break;
			}
		}
	}
	loadRegionByEntry(idx);
	return true;
}

bool MapEditor::onMapListLoadClicked(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_mapList);
	loadRegionByEntry(idx);
	return true;
}

bool MapEditor::onMapFilterChanged(const CEGUI::EventArgs& e)
{
	refreshMapList();
	return true;
}

bool MapEditor::onMapRefreshClicked(const CEGUI::EventArgs& e)
{
	scanRegions();
	refreshRegionCombo();
	refreshMapList();
	setStatus("Found " + std::to_string(m_regionEntries.size()) + " region(s)");
	return true;
}

bool MapEditor::onNewClicked(const CEGUI::EventArgs& e)
{
	int maxId = -1;
	for (size_t i = 0; i < m_regionEntries.size(); ++i)
	{
		if (m_regionEntries[i].id > maxId)
			maxId = m_regionEntries[i].id;
	}
	if (World::getWorld() != 0)
	{
		const std::map<int, RegionData*>& rd = World::getWorld()->getRegionDataMap();
		for (std::map<int, RegionData*>::const_iterator it = rd.begin(); it != rd.end(); ++it)
		{
			if (it->first > maxId)
				maxId = it->first;
		}
	}

	MapEditorRegion m;
	m.valid = true;
	m.isNew = true;
	m.id = maxId + 1;
	m.name = "newregion" + std::to_string(m.id);
	m.folder = "custom";
	m.filePath = "";
	m.dimx = 40;
	m.dimy = 40;
	m.areaPercent = 0.5f;
	m.complexity = 0.5f;
	m.granularity = 8;
	m.ground = "grass1";
	m.north = true;
	m.south = true;
	m.west = false;
	m.east = false;
	m.worldX = 0.5f;
	m.worldY = 0.5f;
	m.waypoint = false;
	MapEditorEnvironment env;
	env.name = "meadow";
	env.height = 1.0f;
	m.environments.push_back(env);

	m_region = m;
	m_template = MapEditorObjectGroupModel();
	m_templateDirty = false;
	m_previewSeed = 1000;

	refreshRegionFields();
	refreshTemplateFields();
	applyToWorld(true);
	setStatus("New region created (unsaved). Adjust settings/groups and press Apply, then Save.");
	return true;
}

bool MapEditor::onSaveClicked(const CEGUI::EventArgs& e)
{
	if (!m_region.valid)
		return true;
	collectRegionFields();
	if (!saveRegionToFile())
		return true;
	if (m_templateDirty && m_template.valid)
		saveTemplateToFile();
	return true;
}

bool MapEditor::onApplyClicked(const CEGUI::EventArgs& e)
{
	if (!m_region.valid)
		return true;
	collectRegionFields();
	collectTemplateFields();
	if (applyToWorld(false))
	{
		// A newly entered template name may have loaded a new object group
		refreshTemplateFields();
	}
	return true;
}

bool MapEditor::onExitClicked(const CEGUI::EventArgs& e)
{
	if (m_document != 0)
		m_document->exitMapEditor();
	return true;
}

// ---------------------------------------------------------------------------
// Exits tab
// ---------------------------------------------------------------------------

bool MapEditor::onExitSelected(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_exitList);
	if (idx < 0 || idx >= (int)m_region.exits.size())
		return true;
	const MapEditorExit& ex = m_region.exits[idx];
	m_exitName->setText(CEGUI::String(ex.name.c_str()));
	m_exitDestRegion->setText(CEGUI::String(ex.destinationRegion.c_str()));
	m_exitDestLoc->setText(CEGUI::String(ex.destinationLocation.c_str()));
	m_exitShape->setText(ex.rect ? "RECT" : "CIRCLE");
	m_exitRadius->setText(CEGUI::String(numStr(ex.radius).c_str()));
	m_exitExtentX->setText(CEGUI::String(numStr(ex.extentX).c_str()));
	m_exitExtentY->setText(CEGUI::String(numStr(ex.extentY).c_str()));
	return true;
}

bool MapEditor::onExitAdd(const CEGUI::EventArgs& e)
{
	MapEditorExit ex;
	collectExitFields(ex);
	if (ex.name.empty())
	{
		setStatus("Exit name must not be empty", true);
		return true;
	}
	m_region.exits.push_back(ex);
	refreshExitList();
	m_exitList->setItemSelectState(m_region.exits.size() - 1, true);
	setStatus("Added exit '" + ex.name + "'. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onExitUpdate(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_exitList);
	if (idx < 0 || idx >= (int)m_region.exits.size())
		return true;
	collectExitFields(m_region.exits[idx]);
	refreshExitList();
	m_exitList->setItemSelectState((size_t)idx, true);
	setStatus("Updated exit. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onExitDelete(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_exitList);
	if (idx < 0 || idx >= (int)m_region.exits.size())
		return true;
	m_region.exits.erase(m_region.exits.begin() + idx);
	refreshExitList();
	setStatus("Deleted exit. Press Apply to regenerate.");
	return true;
}

// ---------------------------------------------------------------------------
// Named groups tab
// ---------------------------------------------------------------------------

bool MapEditor::onNamedSelected(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_namedList);
	if (idx < 0 || idx >= (int)m_region.namedGroups.size())
		return true;
	const MapEditorNamedGroup& g = m_region.namedGroups[idx];
	m_namedName->setText(CEGUI::String(g.name.c_str()));
	m_namedGroup->setText(CEGUI::String(g.group.c_str()));
	m_namedPriority->setText(CEGUI::String(std::to_string(g.priority).c_str()));
	m_namedAngle->setText(CEGUI::String(numStr(g.angle).c_str()));
	return true;
}

bool MapEditor::onNamedAdd(const CEGUI::EventArgs& e)
{
	MapEditorNamedGroup g;
	collectNamedFields(g);
	if (g.name.empty() || g.group.empty())
	{
		setStatus("Named group needs a name and an object group", true);
		return true;
	}
	m_region.namedGroups.push_back(g);
	refreshNamedList();
	m_namedList->setItemSelectState(m_region.namedGroups.size() - 1, true);
	setStatus("Added named group '" + g.name + "'. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onNamedUpdate(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_namedList);
	if (idx < 0 || idx >= (int)m_region.namedGroups.size())
		return true;
	collectNamedFields(m_region.namedGroups[idx]);
	refreshNamedList();
	m_namedList->setItemSelectState((size_t)idx, true);
	setStatus("Updated named group. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onNamedDelete(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_namedList);
	if (idx < 0 || idx >= (int)m_region.namedGroups.size())
		return true;
	m_region.namedGroups.erase(m_region.namedGroups.begin() + idx);
	refreshNamedList();
	setStatus("Deleted named group. Press Apply to regenerate.");
	return true;
}

// ---------------------------------------------------------------------------
// Object groups tab
// ---------------------------------------------------------------------------

bool MapEditor::onObjGroupSelected(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_objGroupList);
	if (idx < 0 || idx >= (int)m_region.objectGroups.size())
		return true;
	const MapEditorObjectGroup& g = m_region.objectGroups[idx];
	m_objGroupGroup->setText(CEGUI::String(g.group.c_str()));
	m_objGroupPriority->setText(CEGUI::String(std::to_string(g.priority).c_str()));
	m_objGroupNumber->setText(CEGUI::String(std::to_string(g.number).c_str()));
	m_objGroupProbability->setText(CEGUI::String(numStr(g.probability).c_str()));
	m_objGroupDecoration->setSelected(g.decoration);
	return true;
}

bool MapEditor::onObjGroupAdd(const CEGUI::EventArgs& e)
{
	MapEditorObjectGroup g;
	collectObjectGroupFields(g);
	if (g.group.empty())
	{
		setStatus("Object group name must not be empty", true);
		return true;
	}
	m_region.objectGroups.push_back(g);
	refreshObjectGroupList();
	m_objGroupList->setItemSelectState(m_region.objectGroups.size() - 1, true);
	setStatus("Added object group '" + g.group + "'. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onObjGroupUpdate(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_objGroupList);
	if (idx < 0 || idx >= (int)m_region.objectGroups.size())
		return true;
	collectObjectGroupFields(m_region.objectGroups[idx]);
	refreshObjectGroupList();
	m_objGroupList->setItemSelectState((size_t)idx, true);
	setStatus("Updated object group. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onObjGroupDelete(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_objGroupList);
	if (idx < 0 || idx >= (int)m_region.objectGroups.size())
		return true;
	m_region.objectGroups.erase(m_region.objectGroups.begin() + idx);
	refreshObjectGroupList();
	setStatus("Deleted object group. Press Apply to regenerate.");
	return true;
}

// ---------------------------------------------------------------------------
// Spawns tab
// ---------------------------------------------------------------------------

bool MapEditor::onSpawnSelected(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_spawnList);
	if (idx < 0 || idx >= (int)m_region.spawnGroups.size())
		return true;
	const MapEditorSpawnGroup& g = m_region.spawnGroups[idx];
	m_spawnGroup->setText(CEGUI::String(g.group.c_str()));
	m_spawnNumber->setText(CEGUI::String(std::to_string(g.number).c_str()));
	return true;
}

bool MapEditor::onSpawnAdd(const CEGUI::EventArgs& e)
{
	MapEditorSpawnGroup g;
	collectSpawnFields(g);
	if (g.group.empty())
	{
		setStatus("Monster group name must not be empty", true);
		return true;
	}
	m_region.spawnGroups.push_back(g);
	refreshSpawnList();
	m_spawnList->setItemSelectState(m_region.spawnGroups.size() - 1, true);
	setStatus("Added spawn group '" + g.group + "'. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onSpawnUpdate(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_spawnList);
	if (idx < 0 || idx >= (int)m_region.spawnGroups.size())
		return true;
	collectSpawnFields(m_region.spawnGroups[idx]);
	refreshSpawnList();
	m_spawnList->setItemSelectState((size_t)idx, true);
	setStatus("Updated spawn group. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onSpawnDelete(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_spawnList);
	if (idx < 0 || idx >= (int)m_region.spawnGroups.size())
		return true;
	m_region.spawnGroups.erase(m_region.spawnGroups.begin() + idx);
	refreshSpawnList();
	setStatus("Deleted spawn group. Press Apply to regenerate.");
	return true;
}

// ---------------------------------------------------------------------------
// Environments tab
// ---------------------------------------------------------------------------

bool MapEditor::onEnvSelected(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_envList);
	if (idx < 0 || idx >= (int)m_region.environments.size())
		return true;
	const MapEditorEnvironment& env = m_region.environments[idx];
	m_envName->setText(CEGUI::String(env.name.c_str()));
	m_envHeight->setText(CEGUI::String(numStr(env.height).c_str()));
	return true;
}

bool MapEditor::onEnvAdd(const CEGUI::EventArgs& e)
{
	MapEditorEnvironment env;
	collectEnvFields(env);
	if (env.name.empty())
	{
		setStatus("Environment name must not be empty", true);
		return true;
	}
	m_region.environments.push_back(env);
	refreshEnvList();
	m_envList->setItemSelectState(m_region.environments.size() - 1, true);
	setStatus("Added environment '" + env.name + "'. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onEnvUpdate(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_envList);
	if (idx < 0 || idx >= (int)m_region.environments.size())
		return true;
	collectEnvFields(m_region.environments[idx]);
	refreshEnvList();
	m_envList->setItemSelectState((size_t)idx, true);
	setStatus("Updated environment. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onEnvDelete(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_envList);
	if (idx < 0 || idx >= (int)m_region.environments.size())
		return true;
	m_region.environments.erase(m_region.environments.begin() + idx);
	refreshEnvList();
	setStatus("Deleted environment. Press Apply to regenerate.");
	return true;
}

// ---------------------------------------------------------------------------
// Template (ObjectGroup) tab
// ---------------------------------------------------------------------------

bool MapEditor::onTplObjSelected(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_tplObjList);
	if (!m_template.valid || idx < 0 || idx >= (int)m_template.objects.size())
		return true;
	const MapEditorTemplateObject& o = m_template.objects[idx];
	m_tplObjSubtype->setText(CEGUI::String(o.subtype.c_str()));
	m_tplObjX->setText(CEGUI::String(numStr(o.x).c_str()));
	m_tplObjY->setText(CEGUI::String(numStr(o.y).c_str()));
	m_tplObjAngle->setText(CEGUI::String(numStr(o.angle).c_str()));
	m_tplObjHeight->setText(CEGUI::String(numStr(o.height).c_str()));
	m_tplObjProbability->setText(CEGUI::String(numStr(o.probability).c_str()));
	m_tplObjProbAngle->setSelected(o.probAngle);
	return true;
}

bool MapEditor::onTplObjAdd(const CEGUI::EventArgs& e)
{
	if (!m_template.valid)
	{
		setStatus("No object group loaded (set Region template first)", true);
		return true;
	}
	MapEditorTemplateObject o;
	collectTemplateObjectFields(o);
	if (o.subtype.empty())
	{
		setStatus("Object subtype must not be empty", true);
		return true;
	}
	m_template.objects.push_back(o);
	m_templateDirty = true;
	refreshTemplateLists();
	m_tplObjList->setItemSelectState(m_template.objects.size() - 1, true);
	setStatus("Added object '" + o.subtype + "'. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onTplObjUpdate(const CEGUI::EventArgs& e)
{
	if (!m_template.valid)
		return true;
	int idx = getSelectedIndex(m_tplObjList);
	if (idx < 0 || idx >= (int)m_template.objects.size())
		return true;
	collectTemplateObjectFields(m_template.objects[idx]);
	m_templateDirty = true;
	refreshTemplateLists();
	m_tplObjList->setItemSelectState((size_t)idx, true);
	setStatus("Updated object. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onTplObjDelete(const CEGUI::EventArgs& e)
{
	if (!m_template.valid)
		return true;
	int idx = getSelectedIndex(m_tplObjList);
	if (idx < 0 || idx >= (int)m_template.objects.size())
		return true;
	m_template.objects.erase(m_template.objects.begin() + idx);
	m_templateDirty = true;
	refreshTemplateLists();
	setStatus("Deleted object. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onTplObjMove(const CEGUI::EventArgs& e)
{
	if (!m_template.valid)
		return true;
	int idx = getSelectedIndex(m_tplObjList);
	if (idx < 0 || idx >= (int)m_template.objects.size())
	{
		setStatus("Select an object first", true);
		return true;
	}
	m_moveMode = MOVE_TPL_OBJECT;
	setStatus("Click on the map to move the selected object there.");
	return true;
}

bool MapEditor::onTplLocSelected(const CEGUI::EventArgs& e)
{
	int idx = getSelectedIndex(m_tplLocList);
	if (!m_template.valid || idx < 0 || idx >= (int)m_template.locations.size())
		return true;
	const MapEditorTemplateLocation& l = m_template.locations[idx];
	m_tplLocName->setText(CEGUI::String(l.name.c_str()));
	m_tplLocX->setText(CEGUI::String(numStr(l.x).c_str()));
	m_tplLocY->setText(CEGUI::String(numStr(l.y).c_str()));
	return true;
}

bool MapEditor::onTplLocAdd(const CEGUI::EventArgs& e)
{
	if (!m_template.valid)
	{
		setStatus("No object group loaded (set Region template first)", true);
		return true;
	}
	MapEditorTemplateLocation l;
	collectTemplateLocationFields(l);
	if (l.name.empty())
	{
		setStatus("Location name must not be empty", true);
		return true;
	}
	m_template.locations.push_back(l);
	m_templateDirty = true;
	refreshTemplateLists();
	m_tplLocList->setItemSelectState(m_template.locations.size() - 1, true);
	setStatus("Added location '" + l.name + "'. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onTplLocUpdate(const CEGUI::EventArgs& e)
{
	if (!m_template.valid)
		return true;
	int idx = getSelectedIndex(m_tplLocList);
	if (idx < 0 || idx >= (int)m_template.locations.size())
		return true;
	collectTemplateLocationFields(m_template.locations[idx]);
	m_templateDirty = true;
	refreshTemplateLists();
	m_tplLocList->setItemSelectState((size_t)idx, true);
	setStatus("Updated location. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onTplLocDelete(const CEGUI::EventArgs& e)
{
	if (!m_template.valid)
		return true;
	int idx = getSelectedIndex(m_tplLocList);
	if (idx < 0 || idx >= (int)m_template.locations.size())
		return true;
	m_template.locations.erase(m_template.locations.begin() + idx);
	m_templateDirty = true;
	refreshTemplateLists();
	setStatus("Deleted location. Press Apply to regenerate.");
	return true;
}

bool MapEditor::onTplLocMove(const CEGUI::EventArgs& e)
{
	if (!m_template.valid)
		return true;
	int idx = getSelectedIndex(m_tplLocList);
	if (idx < 0 || idx >= (int)m_template.locations.size())
	{
		setStatus("Select a location first", true);
		return true;
	}
	m_moveMode = MOVE_TPL_LOCATION;
	setStatus("Click on the map to move the selected location there.");
	return true;
}

bool MapEditor::onMinimapMouseDown(const CEGUI::EventArgs& e)
{
	const CEGUI::MouseEventArgs& me = static_cast<const CEGUI::MouseEventArgs&>(e);
	if (me.button != CEGUI::LeftButton)
		return false;
	if (m_minimapImage == 0 || !m_region.valid)
		return true;

	CEGUI::Rectf r = m_minimapImage->getUnclippedOuterRect().get();
	CEGUI::Vector2f mp = CEGUI::System::getSingleton().getDefaultGUIContext().getMouseCursor().getPosition();
	if (r.getWidth() <= 0.0f || r.getHeight() <= 0.0f)
		return true;

	float u = (mp.d_x - r.d_min.d_x) / r.getWidth();
	float v = (mp.d_y - r.d_min.d_y) / r.getHeight();
	if (u < 0.0f) u = 0.0f;
	if (u > 1.0f) u = 1.0f;
	if (v < 0.0f) v = 0.0f;
	if (v > 1.0f) v = 1.0f;

	Vector w;
	if (minimapPointToWorld(u, v, w))
	{
		m_camFocus = w;
		setStatus("Camera moved to (" + numStr(w.m_x) + ", " + numStr(w.m_y) + ")");
	}
	return true;
}

bool MapEditor::onTplSaveClicked(const CEGUI::EventArgs& e)
{
	if (!m_template.valid)
	{
		setStatus("No object group loaded", true);
		return true;
	}
	collectRegionFields();
	collectTemplateFields();
	if (saveTemplateToFile())
	{
		applyToWorld(false);
	}
	return true;
}
