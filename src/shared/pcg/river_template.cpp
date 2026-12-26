// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "river_template.h"

#include "graph/json_util.h"

#include <cmath>
#include <set>

namespace mmo::pcg
{
	namespace
	{
		using namespace graph::jsonutil;

		constexpr uint32 FormatVersion = 1;

		/// A float as the shortest decimal that reads back as the same float, so files stay readable (0.1, not 0.10000000149).
		double ShortDouble(const float value)
		{
			if (!std::isfinite(value))
			{
				return 0.0;
			}
			for (int digits = 6; digits <= 9; ++digits)
			{
				char buffer[40];
				std::snprintf(buffer, sizeof(buffer), "%.*g", digits, static_cast<double>(value));
				const double parsed = std::strtod(buffer, nullptr);
				if (static_cast<float>(parsed) == value)
				{
					return parsed;
				}
			}
			return static_cast<double>(value);
		}

		template <typename T>
		void WriteNumbers(Json& j, const T& value, const std::vector<RiverNumberField<T>>& fields)
		{
			const T defaults;
			for (const RiverNumberField<T>& f : fields)
			{
				if (value.*f.field != defaults.*f.field)
				{
					j[f.name] = ShortDouble(value.*f.field);
				}
			}
		}

		template <typename T>
		void WriteRanges(Json& j, const T& value, const std::vector<RiverRangeField<T>>& fields)
		{
			const T defaults;
			for (const RiverRangeField<T>& f : fields)
			{
				const RiverRange& range = value.*f.field;
				if (!(range == defaults.*f.field))
				{
					j[f.name] = Json::array({ ShortDouble(range.min), ShortDouble(range.max) });
				}
			}
		}

		template <typename T>
		void WriteTexts(Json& j, const T& value, const std::vector<RiverTextField<T>>& fields)
		{
			for (const RiverTextField<T>& f : fields)
			{
				if (!(value.*f.field).empty())
				{
					j[f.name] = value.*f.field;
				}
			}
		}

		Json WriteScatter(const RiverScatter& rule)
		{
			Json j = Json::object();
			j["name"] = rule.name;
			Json meshes = Json::array();
			for (const RiverMesh& mesh : rule.meshes)
			{
				Json m = Json::object();
				m["asset"] = mesh.asset;
				if (mesh.weight != 1.0f)
				{
					m["weight"] = ShortDouble(mesh.weight);
				}
				m["height"] = ShortDouble(mesh.height);
				if (mesh.radius != 0.0f)
				{
					m["radius"] = ShortDouble(mesh.radius);
				}
				meshes.push_back(std::move(m));
			}
			j["meshes"] = std::move(meshes);
			if (!rule.foliage)
			{
				j["foliage"] = false;
			}
			if (rule.collides)
			{
				j["collides"] = true;
			}
			WriteTexts(j, rule, RiverScatterTexts());
			WriteNumbers(j, rule, RiverScatterNumbers());
			WriteRanges(j, rule, RiverScatterRanges());
			return j;
		}

		/// Fails on the first key nobody asked for.
		bool CheckKeys(const Json& j, const std::set<String>& known, const String& where, String& error)
		{
			for (auto it = j.begin(); it != j.end(); ++it)
			{
				if (known.count(it.key()) == 0)
				{
					error = where + ": unknown key '" + it.key() + "'";
					return false;
				}
			}
			return true;
		}

		template <typename T>
		bool ReadNumbers(const Json& j, T& out, const std::vector<RiverNumberField<T>>& fields, std::set<String>& known, const String& where, String& error)
		{
			for (const RiverNumberField<T>& f : fields)
			{
				known.insert(f.name);
				if (!ReadNumber(j, f.name, out.*f.field, where, error))
				{
					return false;
				}
			}
			return true;
		}

		template <typename T>
		bool ReadRanges(const Json& j, T& out, const std::vector<RiverRangeField<T>>& fields, std::set<String>& known, const String& where, String& error)
		{
			for (const RiverRangeField<T>& f : fields)
			{
				known.insert(f.name);
				const Json* v = Find(j, f.name);
				if (v == nullptr)
				{
					continue;
				}
				RiverRange& range = out.*f.field;
				if (!v->is_array() || v->size() != 2 || !FloatFromJson((*v)[0], range.min) || !FloatFromJson((*v)[1], range.max))
				{
					error = where + ": '" + f.name + "' must be a pair of numbers [from, to]";
					return false;
				}
			}
			return true;
		}

		template <typename T>
		bool ReadTexts(const Json& j, T& out, const std::vector<RiverTextField<T>>& fields, std::set<String>& known, const String& where, String& error)
		{
			for (const RiverTextField<T>& f : fields)
			{
				known.insert(f.name);
				if (!ReadString(j, f.name, out.*f.field, where, error, false))
				{
					return false;
				}
			}
			return true;
		}

		bool ReadBool(const Json& j, const char* key, bool& out, std::set<String>& known, const String& where, String& error)
		{
			known.insert(key);
			const Json* v = Find(j, key);
			if (v == nullptr)
			{
				return true;
			}
			if (!v->is_boolean())
			{
				error = where + ": '" + key + "' must be true or false";
				return false;
			}
			out = v->get<bool>();
			return true;
		}

		bool ReadScatter(const Json& j, RiverScatter& out, const String& parent, String& error)
		{
			if (!j.is_object())
			{
				error = parent + ": a scatter rule must be an object";
				return false;
			}
			std::set<String> known{ "name", "meshes" };
			if (!ReadString(j, "name", out.name, parent + ", scatter", error, true))
			{
				return false;
			}
			const String where = parent + ", scatter '" + out.name + "'";
			const Json* meshes = Find(j, "meshes");
			if (meshes == nullptr || !meshes->is_array())
			{
				error = where + ": 'meshes' must be a list";
				return false;
			}
			for (const Json& entry : *meshes)
			{
				RiverMesh mesh;
				if (!entry.is_object())
				{
					error = where + ": a mesh must be an object";
					return false;
				}
				if (!CheckKeys(entry, { "asset", "weight", "height", "radius" }, where + ", mesh", error)
					|| !ReadString(entry, "asset", mesh.asset, where, error, true)
					|| !ReadNumber(entry, "weight", mesh.weight, where, error)
					|| !ReadNumber(entry, "height", mesh.height, where, error)
					|| !ReadNumber(entry, "radius", mesh.radius, where, error))
				{
					return false;
				}
				out.meshes.push_back(std::move(mesh));
			}
			return ReadBool(j, "foliage", out.foliage, known, where, error)
				&& ReadBool(j, "collides", out.collides, known, where, error)
				&& ReadTexts(j, out, RiverScatterTexts(), known, where, error)
				&& ReadNumbers(j, out, RiverScatterNumbers(), known, where, error)
				&& ReadRanges(j, out, RiverScatterRanges(), known, where, error)
				&& CheckKeys(j, known, where, error);
		}

		bool ReadScatterList(const Json& j, std::vector<RiverScatter>& out, const String& where, String& error)
		{
			const Json* list = Find(j, "scatter");
			if (list == nullptr)
			{
				return true;
			}
			if (!list->is_array())
			{
				error = where + ": 'scatter' must be a list";
				return false;
			}
			for (const Json& entry : *list)
			{
				RiverScatter rule;
				if (!ReadScatter(entry, rule, where, error))
				{
					return false;
				}
				out.push_back(std::move(rule));
			}
			return true;
		}

		bool ReadModule(const Json& j, RiverModule& out, String& error)
		{
			if (!j.is_object())
			{
				error = "a module must be an object";
				return false;
			}
			std::set<String> known{ "name", "places", "scatter" };
			if (!ReadString(j, "name", out.name, "module", error, true))
			{
				return false;
			}
			const String where = "module '" + out.name + "'";
			if (const Json* places = Find(j, "places"))
			{
				if (!places->is_array())
				{
					error = where + ": 'places' must be a list";
					return false;
				}
				for (const Json& place : *places)
				{
					bool found = false;
					for (const auto& [name, flag] : RiverPlaceNames())
					{
						if (place.is_string() && place.get<String>() == name)
						{
							out.places |= flag;
							found = true;
						}
					}
					if (!found)
					{
						error = where + ": unknown place " + Dump(place);
						return false;
					}
				}
			}
			return ReadNumbers(j, out, RiverModuleNumbers(), known, where, error)
				&& ReadRanges(j, out, RiverModuleRanges(), known, where, error)
				&& ReadTexts(j, out, RiverModuleTexts(), known, where, error)
				&& ReadScatterList(j, out.scatter, where, error)
				&& CheckKeys(j, known, where, error);
		}

		template <typename T>
		bool CheckNumbers(const T& value, const std::vector<RiverNumberField<T>>& numbers, const std::vector<RiverRangeField<T>>& ranges, const String& where, String& error)
		{
			for (const RiverNumberField<T>& f : numbers)
			{
				const float v = value.*f.field;
				if (!(v >= f.min && v <= f.max))
				{
					error = where + ": '" + f.name + "' must lie between " + std::to_string(f.min) + " and " + std::to_string(f.max);
					return false;
				}
			}
			for (const RiverRangeField<T>& f : ranges)
			{
				const RiverRange& r = value.*f.field;
				if (!(r.min >= f.min && r.max <= f.max && r.min <= r.max))
				{
					error = where + ": '" + f.name + "' must be a rising pair between " + std::to_string(f.min) + " and " + std::to_string(f.max);
					return false;
				}
			}
			return true;
		}

		bool CheckScatterList(const std::vector<RiverScatter>& rules, const String& where, String& error)
		{
			std::set<String> names;
			for (const RiverScatter& rule : rules)
			{
				const String label = where + ", scatter '" + rule.name + "'";
				if (rule.name.empty() || !names.insert(rule.name).second)
				{
					error = label + ": the name must be set and unique";
					return false;
				}
				if (!rule.around.empty() && (rule.around == rule.name || names.count(rule.around) == 0))
				{
					error = label + ": 'around' must name a rule that stands before it in the same list, not '" + rule.around + "'";
					return false;
				}
				if (rule.meshes.empty())
				{
					error = label + ": it needs a mesh";
					return false;
				}
				float weights = 0.0f;
				for (const RiverMesh& mesh : rule.meshes)
				{
					if (mesh.asset.empty() || !(mesh.weight >= 0.0f) || !(mesh.height > 0.0f) || !(mesh.radius >= 0.0f))
					{
						error = label + ": every mesh needs an asset, a height above 0 and no negative weight or radius";
						return false;
					}
					weights += mesh.weight;
				}
				if (!(weights > 0.0f))
				{
					error = label + ": all mesh weights are 0";
					return false;
				}
				if (!CheckNumbers(rule, RiverScatterNumbers(), RiverScatterRanges(), label, error))
				{
					return false;
				}
			}
			return true;
		}
	}

	const std::vector<RiverNumberField<RiverScatter>>& RiverScatterNumbers()
	{
		static const std::vector<RiverNumberField<RiverScatter>> fields{
			{ "density", &RiverScatter::density, 0.0f, 400.0f, "Placements per 100 square metres" },
			{ "clump", &RiverScatter::clump, 0.0f, 0.95f, "Share of the area left empty; the rest grows in patches" },
			{ "clumpSize", &RiverScatter::clumpSize, 1.0f, 200.0f, "Size of the patches (m)" },
			{ "stretch", &RiverScatter::stretch, 1.0f, 10.0f, "How much longer the patches are along the current" },
			{ "taper", &RiverScatter::taper, 0.0f, 0.95f, "How much smaller the meshes get towards the rim of a patch or group" },
			{ "lee", &RiverScatter::lee, -1.0f, 1.0f, "Side of the other mesh: 1 = downstream, -1 = upstream, 0 = all around" },
			{ "cover", &RiverScatter::cover, -20.0f, 20.0f, "Water above the top (m); negative = may rise out of the water" },
			{ "sink", &RiverScatter::sink, 0.0f, 1.0f, "Share of the height that is buried" },
			{ "tilt", &RiverScatter::tilt, 0.0f, 90.0f, "Largest random tilt (degrees)" },
			{ "slope", &RiverScatter::slope, 0.0f, 1.0f, "0 = upright, 1 = lies on the slope of the ground" },
			{ "align", &RiverScatter::align, 0.0f, 1.0f, "0 = any direction, 1 = along the current" },
			{ "turn", &RiverScatter::turn, -180.0f, 180.0f, "Turns that direction towards the middle of the river (degrees)" },
			{ "lean", &RiverScatter::lean, -60.0f, 60.0f, "Leans towards the middle of the river (degrees)" },
			{ "spacing", &RiverScatter::spacing, 0.0f, 50.0f, "Radius (m) kept free of other meshes" } };
		return fields;
	}

	const std::vector<RiverTextField<RiverScatter>>& RiverScatterTexts()
	{
		static const std::vector<RiverTextField<RiverScatter>> fields{
			{ "around", &RiverScatter::around, "", "Name of an earlier rule: meshes are set around each of its placements" } };
		return fields;
	}

	const std::vector<RiverRangeField<RiverScatter>>& RiverScatterRanges()
	{
		static const std::vector<RiverRangeField<RiverScatter>> fields{
			{ "count", &RiverScatter::count, 0.0f, 200.0f, "Meshes around each placement of the other rule" },
			{ "gap", &RiverScatter::gap, -20.0f, 60.0f, "Distance (m) from the radius the other rule keeps free" },
			{ "depth", &RiverScatter::depth, -100.0f, 100.0f, "Water depth at the position (m); negative = above the water" },
			{ "shore", &RiverScatter::shore, -100.0f, 1000.0f, "Distance from the waterline (m); negative = on the bank" },
			{ "bend", &RiverScatter::bend, -1.0f, 1.0f, "Side of the bend: -1 = outside, 0 = straight stretch, 1 = inside" },
			{ "current", &RiverScatter::current, 0.0f, 1.0f, "Strength of the current: 0 = still, 1 = fastest" },
			{ "scale", &RiverScatter::scale, 0.01f, 50.0f, "Random scale" },
			{ "fitDepth", &RiverScatter::fitDepth, 0.0f, 2.0f, "Share of the water depth the mesh is scaled to; 0..0 = off" } };
		return fields;
	}

	const std::vector<RiverNumberField<RiverModule>>& RiverModuleNumbers()
	{
		static const std::vector<RiverNumberField<RiverModule>> fields{
			{ "weight", &RiverModule::weight, 0.0f, 1000.0f, "Relative chance" },
			{ "width", &RiverModule::width, 0.2f, 4.0f, "Factor on the width" },
			{ "depth", &RiverModule::depth, 0.1f, 5.0f, "Factor on the depth" },
			{ "shape", &RiverModule::shape, 0.5f, 12.0f, "Cross section: 1 = wedge, 2 = bowl, 6 = flat floor" },
			{ "shift", &RiverModule::shift, 0.0f, 0.8f, "Moves the deepest line to one side" },
			{ "roughness", &RiverModule::roughness, 0.0f, 5.0f, "Height (m) of bumps on the bed" },
			{ "roughnessSize", &RiverModule::roughnessSize, 2.0f, 100.0f, "Size (m) of the bumps" },
			{ "dunes", &RiverModule::dunes, 0.0f, 5.0f, "Height (m) of ridges across the current" },
			{ "duneLength", &RiverModule::duneLength, 4.0f, 200.0f, "Distance (m) between ridges" },
			{ "bar", &RiverModule::bar, 0.0f, 0.95f, "Ridge along the middle, share of the depth" },
			{ "mounds", &RiverModule::mounds, 0.0f, 100.0f, "Single mounds per 100 m" },
			{ "current", &RiverModule::current, 0.0f, 1.0f, "Speed of the water in the middle: 0 = still, 1 = riffle" },
			{ "silt", &RiverModule::silt, 0.0f, 1.0f, "Silt settles where the current is weaker than this" },
			{ "bank", &RiverModule::bank, 0.1f, 10.0f, "Factor on the bank slope" } };
		return fields;
	}

	const std::vector<RiverRangeField<RiverModule>>& RiverModuleRanges()
	{
		static const std::vector<RiverRangeField<RiverModule>> fields{
			{ "length", &RiverModule::length, 4.0f, 1000.0f, "Length of a stretch (m)" },
			{ "moundRadius", &RiverModule::moundRadius, 1.0f, 60.0f, "Radius of a mound (m)" },
			{ "moundHeight", &RiverModule::moundHeight, 0.0f, 1.0f, "Height of a mound, share of the depth" } };
		return fields;
	}

	const std::vector<RiverTextField<RiverModule>>& RiverModuleTexts()
	{
		static const std::vector<RiverTextField<RiverModule>> fields{
			{ "bedTexture", &RiverModule::bedTexture, ".htex", "Bed texture; empty = the template's" },
			{ "section", &RiverModule::section, ".hsec", "Hand-built section laid on the bed; empty = none" } };
		return fields;
	}

	const std::vector<RiverNumberField<RiverTemplate>>& RiverTemplateNumbers()
	{
		static const std::vector<RiverNumberField<RiverTemplate>> fields{
			{ "cover", &RiverTemplate::cover, 0.0f, 20.0f, "Water that stays above mounds and ridges (m)" },
			{ "shoreSlope", &RiverTemplate::shoreSlope, 0.05f, 3.0f, "Slope of the bed at the waterline" },
			{ "bankSlope", &RiverTemplate::bankSlope, 0.05f, 5.0f, "Steepest slope of the banks" },
			{ "bankWidth", &RiverTemplate::bankWidth, 0.5f, 60.0f, "Least width of a bank (m)" },
			{ "bendShift", &RiverTemplate::bendShift, 0.0f, 1.0f, "How far bends push the deepest line outwards" },
			{ "wander", &RiverTemplate::wander, 0.0f, 10.0f, "How far the shoreline wanders (m)" },
			{ "source", &RiverTemplate::source, 0.05f, 1.0f, "Share of the width a spring starts with" },
			{ "shoreWidth", &RiverTemplate::shoreWidth, 0.0f, 30.0f, "Width of the painted shore (m)" },
			{ "pointBar", &RiverTemplate::pointBar, 0.0f, 20.0f, "How far gravel reaches onto the bank inside a bend (m)" },
			{ "bankVariation", &RiverTemplate::bankVariation, 0.0f, 1.0f, "How much the steepness of the banks changes" },
			{ "mouthFlare", &RiverTemplate::mouthFlare, 0.0f, 6.0f, "How much the river widens where it meets a lake or the sea" },
			{ "blend", &RiverTemplate::blend, 0.0f, 100.0f, "Length over which modules blend (m)" } };
		return fields;
	}

	const std::vector<RiverTextField<RiverTemplate>>& RiverTemplateTexts()
	{
		static const std::vector<RiverTextField<RiverTemplate>> fields{
			{ "bedTexture", &RiverTemplate::bedTexture, ".htex", "Texture of the bed" },
			{ "siltTexture", &RiverTemplate::siltTexture, ".htex", "Texture of silt patches" },
			{ "shoreTexture", &RiverTemplate::shoreTexture, ".htex", "Texture of the shore" },
			{ "tileMaterial", &RiverTemplate::tileMaterial, ".hmat;.hmi", "Terrain material with these textures as layers" },
			{ "waterMaterial", &RiverTemplate::waterMaterial, ".hmat;.hmi", "Water material" } };
		return fields;
	}

	const std::vector<std::pair<const char*, uint8>>& RiverPlaceNames()
	{
		static const std::vector<std::pair<const char*, uint8>> names{
			{ "straight", river_place::Straight },
			{ "bend", river_place::Bend },
			{ "source", river_place::Source },
			{ "mouth", river_place::Mouth },
			{ "junction", river_place::Junction } };
		return names;
	}

	String WriteRiverTemplate(const RiverTemplate& source)
	{
		Json j = Json::object();
		j["version"] = FormatVersion;
		j["name"] = source.name;
		WriteNumbers(j, source, RiverTemplateNumbers());
		WriteTexts(j, source, RiverTemplateTexts());

		Json modules = Json::array();
		for (const RiverModule& module : source.modules)
		{
			Json m = Json::object();
			m["name"] = module.name;
			WriteNumbers(m, module, RiverModuleNumbers());
			WriteRanges(m, module, RiverModuleRanges());
			WriteTexts(m, module, RiverModuleTexts());
			if (module.places != river_place::Any)
			{
				Json places = Json::array();
				for (const auto& [name, flag] : RiverPlaceNames())
				{
					if ((module.places & flag) != 0)
					{
						places.push_back(name);
					}
				}
				m["places"] = std::move(places);
			}
			if (!module.scatter.empty())
			{
				Json scatter = Json::array();
				for (const RiverScatter& rule : module.scatter)
				{
					scatter.push_back(WriteScatter(rule));
				}
				m["scatter"] = std::move(scatter);
			}
			modules.push_back(std::move(m));
		}
		j["modules"] = std::move(modules);

		Json scatter = Json::array();
		for (const RiverScatter& rule : source.scatter)
		{
			scatter.push_back(WriteScatter(rule));
		}
		j["scatter"] = std::move(scatter);
		return Dump(j) + "\n";
	}

	bool ReadRiverTemplate(const String& text, RiverTemplate& out, String& error)
	{
		out = RiverTemplate();
		const Json j = Json::parse(text, nullptr, false);
		if (j.is_discarded() || !j.is_object())
		{
			error = "the file is not valid JSON";
			return false;
		}

		uint32 version = 0;
		if (!ReadUInt(j, "version", version, "template", error, true))
		{
			return false;
		}
		if (version != FormatVersion)
		{
			error = "unsupported version " + std::to_string(version);
			return false;
		}

		std::set<String> known{ "version", "name", "modules", "scatter" };
		if (!ReadString(j, "name", out.name, "template", error, true)
			|| !ReadNumbers(j, out, RiverTemplateNumbers(), known, "template", error)
			|| !ReadTexts(j, out, RiverTemplateTexts(), known, "template", error)
			|| !ReadScatterList(j, out.scatter, "template", error)
			|| !CheckKeys(j, known, "template", error))
		{
			return false;
		}

		const Json* modules = Find(j, "modules");
		if (modules == nullptr || !modules->is_array())
		{
			error = "template: 'modules' must be a list";
			return false;
		}
		for (const Json& entry : *modules)
		{
			RiverModule module;
			if (!ReadModule(entry, module, error))
			{
				return false;
			}
			out.modules.push_back(std::move(module));
		}
		return CheckRiverTemplate(out, error);
	}

	bool CheckRiverTemplate(const RiverTemplate& source, String& error)
	{
		if (!CheckNumbers<RiverTemplate>(source, RiverTemplateNumbers(), {}, "template", error))
		{
			return false;
		}
		if (source.modules.empty())
		{
			error = "template: it needs a module";
			return false;
		}
		std::set<String> names;
		for (const RiverModule& module : source.modules)
		{
			const String where = "module '" + module.name + "'";
			if (module.name.empty() || module.name.find(',') != String::npos || !names.insert(module.name).second)
			{
				error = where + ": the name must be set, unique and free of commas";
				return false;
			}
			if (!CheckNumbers(module, RiverModuleNumbers(), RiverModuleRanges(), where, error) || !CheckScatterList(module.scatter, where, error))
			{
				return false;
			}
		}
		return CheckScatterList(source.scatter, "template", error);
	}
}
