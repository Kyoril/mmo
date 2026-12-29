// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "prop_kit_job.h"
#include "placement_reach_job.h"

#include "assets/asset_registry.h"
#include "binary_io/reader.h"
#include "binary_io/stream_sink.h"
#include "binary_io/stream_source.h"
#include "binary_io/writer.h"
#include "game_common/world_entity_loader.h"
#include "log/default_log_levels.h"
#include "nlohmann/json.hpp"
#include "scene_graph/mesh.h"
#include "scene_graph/mesh_manager.h"
#include "scene_graph/prop_kit.h"
#include "scene_graph/prop_kit_checks.h"
#include "scene_graph/prop_kit_serializer.h"
#include "scene_graph/world_model.h"
#include "scene_graph/world_model_flatten.h"
#include "scene_graph/world_model_serializer.h"
#include "terrain/constants.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace mmo
{
	namespace
	{
		using json = nlohmann::json;

		bool readString(const json& object, const char* key, String& out, const bool required)
		{
			const auto it = object.find(key);
			if (it == object.end() || it->is_null())
			{
				if (required)
				{
					ELOG("Prop kit job: missing '" << key << "'");
				}

				return !required;
			}

			if (!it->is_string())
			{
				ELOG("Prop kit job: '" << key << "' must be a string");
				return false;
			}

			out = it->get<String>();
			return true;
		}

		bool readFloatArray(const json& value, const size_t count, float* out)
		{
			if (!value.is_array() || value.size() != count)
			{
				return false;
			}

			for (size_t i = 0; i < count; ++i)
			{
				if (!value[i].is_number())
				{
					return false;
				}

				out[i] = value[i].get<float>();
			}

			return true;
		}

		bool readVector3(const json& object, const char* key, Vector3& out)
		{
			const auto it = object.find(key);
			if (it == object.end())
			{
				return true;
			}

			float values[3];
			if (!readFloatArray(*it, 3, values))
			{
				ELOG("Prop kit job: '" << key << "' must be an array of 3 numbers");
				return false;
			}

			out = Vector3(values[0], values[1], values[2]);
			return true;
		}

		bool readFloat(const json& object, const char* key, float& out)
		{
			const auto it = object.find(key);
			if (it == object.end())
			{
				return true;
			}

			if (!it->is_number())
			{
				ELOG("Prop kit job: '" << key << "' must be a number");
				return false;
			}

			out = it->get<float>();
			return true;
		}

		bool readQuaternion(const json& value, const char* key, Quaternion& out)
		{
			float q[4];
			if (!readFloatArray(value, 4, q))
			{
				ELOG("Prop kit job: '" << key << "' must be an array of 4 numbers [w,x,y,z]");
				return false;
			}

			out = Quaternion(q[0], q[1], q[2], q[3]);
			return true;
		}

		bool parseProp(const json& entry, WorldModelMeshRef& prop)
		{
			if (!entry.is_object())
			{
				ELOG("Prop kit job: props must be objects");
				return false;
			}

			if (!readString(entry, "mesh", prop.meshPath, true) || prop.meshPath.empty())
			{
				ELOG("Prop kit job: every prop needs a 'mesh'");
				return false;
			}

			if (!readString(entry, "name", prop.name, false) || !readString(entry, "material", prop.materialOverride, false))
			{
				return false;
			}

			if (!readVector3(entry, "position", prop.position))
			{
				return false;
			}

			// 'rotation' and 'yaw' are alternatives, 'rotation' wins
			const auto rotationIt = entry.find("rotation");
			const auto yawIt = entry.find("yaw");
			if (rotationIt != entry.end())
			{
				if (!readQuaternion(*rotationIt, "rotation", prop.rotation))
				{
					return false;
				}
			}
			else if (yawIt != entry.end())
			{
				if (!yawIt->is_number())
				{
					ELOG("Prop kit job: 'yaw' must be a number");
					return false;
				}

				prop.rotation = Quaternion(Radian(Degree(yawIt->get<float>())), Vector3::UnitY);
			}

			const auto scaleIt = entry.find("scale");
			if (scaleIt != entry.end())
			{
				if (scaleIt->is_number())
				{
					const float s = scaleIt->get<float>();
					prop.scale = Vector3(s, s, s);
				}
				else
				{
					float values[3];
					if (!readFloatArray(*scaleIt, 3, values))
					{
						ELOG("Prop kit job: 'scale' must be a number or an array of 3 numbers");
						return false;
					}

					prop.scale = Vector3(values[0], values[1], values[2]);
				}
			}

			const auto visibleIt = entry.find("visible");
			if (visibleIt != entry.end())
			{
				if (!visibleIt->is_boolean())
				{
					ELOG("Prop kit job: 'visible' must be a boolean");
					return false;
				}

				prop.visible = visibleIt->get<bool>();
			}

			return true;
		}

		bool parseLight(const json& entry, WorldModelLight& light)
		{
			if (!entry.is_object())
			{
				ELOG("Prop kit job: lights must be objects");
				return false;
			}

			light = WorldModelLight();
			light.type = WorldModelLight::LightType::Omni;
			light.useAttenuation = true;
			light.color = 0xFFFFFFFF;
			light.position = Vector3::Zero;
			light.intensity = 1.0f;
			light.rotation = Quaternion::Identity;
			light.attenuationStart = 0.0f;
			light.attenuationEnd = 10.0f;

			String type = "omni";
			if (!readString(entry, "type", type, false))
			{
				return false;
			}

			if (type == "omni")
			{
				light.type = WorldModelLight::LightType::Omni;
			}
			else if (type == "spot")
			{
				light.type = WorldModelLight::LightType::Spot;
			}
			else if (type == "direct")
			{
				light.type = WorldModelLight::LightType::Direct;
			}
			else if (type == "ambient")
			{
				light.type = WorldModelLight::LightType::Ambient;
			}
			else
			{
				ELOG("Prop kit job: unknown light type '" << type << "'");
				return false;
			}

			String color;
			if (!readString(entry, "color", color, false))
			{
				return false;
			}

			if (!color.empty())
			{
				if (color.size() > 8 || color.find_first_not_of("0123456789abcdefABCDEF") != String::npos)
				{
					ELOG("Prop kit job: light color '" << color << "' must be up to 8 hex digits");
					return false;
				}

				light.color = static_cast<uint32>(std::stoul(color, nullptr, 16));
			}

			float range = light.attenuationEnd;
			if (!readVector3(entry, "position", light.position) ||
				!readFloat(entry, "intensity", light.intensity) ||
				!readFloat(entry, "range", range) ||
				!readFloat(entry, "innerCone", light.innerConeAngle) ||
				!readFloat(entry, "outerCone", light.outerConeAngle) ||
				!readFloat(entry, "fogScattering", light.fogScattering) ||
				!readFloat(entry, "flicker", light.flicker))
			{
				return false;
			}

			light.attenuationEnd = range;

			const auto rotationIt = entry.find("rotation");
			if (rotationIt != entry.end() && !readQuaternion(*rotationIt, "rotation", light.rotation))
			{
				return false;
			}

			return true;
		}

		bool loadWorldModel(const String& path, WorldModel& model)
		{
			const std::unique_ptr<std::istream> stream = AssetRegistry::OpenFile(path);
			if (!stream)
			{
				ELOG("Prop kit job: cannot open world model " << path);
				return false;
			}

			io::StreamSource source{ *stream };
			io::Reader reader{ source };
			WorldModelDeserializer deserializer(model);
			if (!deserializer.Read(reader))
			{
				ELOG("Prop kit job: cannot read world model " << path);
				return false;
			}

			return true;
		}

		/// Collision bounds of a mesh from its collision tree, nothing for meshes without collision.
		std::optional<AABB> collisionBoundsOfMesh(std::map<String, std::optional<AABB>>& cache, const String& meshPath)
		{
			const auto it = cache.find(meshPath);
			if (it != cache.end())
			{
				return it->second;
			}

			std::optional<AABB> bounds;
			if (const MeshPtr mesh = MeshManager::Get().Load(meshPath))
			{
				const AABBTree& tree = mesh->GetCollisionTree();
				if (!tree.IsEmpty())
				{
					bounds = tree.GetBoundingBox();
				}
			}
			else
			{
				WLOG("Prop kit job: cannot load mesh " << meshPath << " for the clearance check");
			}

			cache[meshPath] = bounds;
			return bounds;
		}

		bool writeKit(const String& path, const PropKit& kit)
		{
			const std::unique_ptr<std::ostream> out = AssetRegistry::CreateNewFile(path);
			if (!out)
			{
				ELOG("Prop kit job: cannot write kit " << path);
				return false;
			}

			io::StreamSink sink{ *out };
			io::Writer writer{ sink };
			PropKitSerializer serializer;
			serializer.Serialize(kit, writer);
			sink.Flush();

			ILOG("Prop kit job: wrote kit " << path << " (" << kit.props.size() << " props, " << kit.lights.size() << " lights)");
			return true;
		}

		/// Finds the placement file of a unique id below the world's entity folders.
		String findPlacementFile(const String& world, const String& uniqueId)
		{
			const String prefix = "Worlds/" + world + "/" + world + "/Entities/";
			const String suffix = "/" + uniqueId + ".wobj";
			for (const String& file : AssetRegistry::ListFiles(prefix, ".wobj"))
			{
				if (file.ends_with(suffix))
				{
					return file;
				}
			}

			return String();
		}

		bool assignKits(const json& entry)
		{
			String world;
			if (!entry.is_object() || !readString(entry, "world", world, true) || world.empty())
			{
				ELOG("Prop kit job: every assign entry needs a 'world'");
				return false;
			}

			// The id is a decimal string, 64 bit ids do not survive json numbers
			const auto idIt = entry.find("uniqueId");
			if (idIt == entry.end() || !idIt->is_string() || idIt->get<String>().empty())
			{
				ELOG("Prop kit job: every assign entry needs a 'uniqueId' string");
				return false;
			}

			const String uniqueId = idIt->get<String>();
			if (uniqueId.find_first_not_of("0123456789") != String::npos)
			{
				ELOG("Prop kit job: uniqueId '" << uniqueId << "' must consist of digits only");
				return false;
			}

			const auto kitsIt = entry.find("kits");
			const auto zoneIt = entry.find("zone");
			const bool hasKits = kitsIt != entry.end();
			const bool hasZone = zoneIt != entry.end();
			if ((!hasKits && !hasZone) || (hasKits && !kitsIt->is_array()))
			{
				ELOG("Prop kit job: every assign entry needs a 'kits' array or a 'zone'");
				return false;
			}

			if (hasZone && !zoneIt->is_number_unsigned())
			{
				ELOG("Prop kit job: 'zone' must be a zone id");
				return false;
			}

			std::vector<String> kits;
			if (hasKits)
			{
				for (const json& kitPath : *kitsIt)
				{
					if (!kitPath.is_string())
					{
						ELOG("Prop kit job: kit paths must be strings");
						return false;
					}

					kits.push_back(kitPath.get<String>());
					if (!AssetRegistry::HasFile(kits.back()))
					{
						WLOG("Prop kit job: assigned kit " << kits.back() << " does not exist");
					}
				}
			}

			const String file = findPlacementFile(world, uniqueId);
			if (file.empty())
			{
				ELOG("Prop kit job: no placement " << uniqueId << " found in world " << world);
				return false;
			}

			WorldEntityLoader loader;
			{
				const std::unique_ptr<std::istream> stream = AssetRegistry::OpenFile(file);
				if (!stream)
				{
					ELOG("Prop kit job: cannot open placement " << file);
					return false;
				}

				io::StreamSource source{ *stream };
				io::Reader reader{ source };
				if (!loader.Read(reader))
				{
					ELOG("Prop kit job: cannot read placement " << file);
					return false;
				}
			}

			WorldEntityLoader::MapEntity placement = loader.GetEntity();
			if (placement.entityType != WorldEntityType::WorldModel)
			{
				ELOG("Prop kit job: placement " << file << " is not a world model");
				return false;
			}

			if (hasKits)
			{
				placement.kitPaths = kits;
			}
			if (hasZone)
			{
				placement.zoneId = zoneIt->get<uint32>();
			}

			const std::unique_ptr<std::ostream> out = AssetRegistry::CreateNewFile(file);
			if (!out)
			{
				ELOG("Prop kit job: cannot write placement " << file);
				return false;
			}

			io::StreamSink sink{ *out };
			io::Writer writer{ sink };
			WriteWorldModelPlacement(writer, placement);
			sink.Flush();

			ILOG("Prop kit job: " << file << " has " << placement.kitPaths.size() << " kit(s) and zone " << placement.zoneId);
			return true;
		}

		/// Writes a changed world model back, as the world model editor's Save does.
		bool saveWorldModel(const String& path, WorldModel& model)
		{
			model.RecalculateBoundingBox();
			const std::unique_ptr<std::ostream> out = AssetRegistry::CreateNewFile(path);
			if (!out)
			{
				ELOG("Prop kit job: cannot write world model " << path);
				return false;
			}

			io::StreamSink sink{ *out };
			io::Writer writer{ sink };
			WorldModelSerializer serializer;
			serializer.Serialize(model, writer);
			sink.Flush();
			return true;
		}

		bool removeMeshRefs(const json& entry)
		{
			String path;
			if (!readString(entry, "worldModel", path, true) || path.empty())
			{
				ELOG("Prop kit job: removeMeshRefs needs a 'worldModel'");
				return false;
			}

			std::set<String> names;
			const auto namesIt = entry.find("names");
			if (namesIt != entry.end())
			{
				if (!namesIt->is_array())
				{
					ELOG("Prop kit job: removeMeshRefs 'names' must be an array");
					return false;
				}

				for (const json& name : *namesIt)
				{
					if (!name.is_string())
					{
						ELOG("Prop kit job: removeMeshRefs names must be strings");
						return false;
					}

					names.insert(name.get<String>());
				}
			}

			bool removeLights = false;
			const auto lightsIt = entry.find("removeLights");
			if (lightsIt != entry.end())
			{
				if (!lightsIt->is_boolean())
				{
					ELOG("Prop kit job: removeMeshRefs 'removeLights' must be a boolean");
					return false;
				}

				removeLights = lightsIt->get<bool>();
			}

			std::optional<AABB> within;
			const auto withinIt = entry.find("within");
			if (withinIt != entry.end())
			{
				Vector3 min;
				Vector3 max;
				if (!withinIt->is_object() || !withinIt->contains("min") || !withinIt->contains("max") ||
					!readVector3(*withinIt, "min", min) || !readVector3(*withinIt, "max", max))
				{
					ELOG("Prop kit job: removeMeshRefs 'within' must be an object with 'min' and 'max'");
					return false;
				}

				if (min.x > max.x || min.y > max.y || min.z > max.z)
				{
					ELOG("Prop kit job: removeMeshRefs 'within' has a 'min' above its 'max'");
					return false;
				}

				within = AABB(min, max);
			}

			// Read straight from disk, a cached manager instance could be stale
			WorldModel model;
			if (!loadWorldModel(path, model))
			{
				return false;
			}

			const MeshRefRemoval removal = RemoveMeshRefsByName(model, names, within);
			for (const String& name : removal.unmatchedNames)
			{
				WLOG("Prop kit job: no mesh ref named '" << name << "' in " << path << (within ? " within the box" : ""));
			}

			const bool clearsLights = removeLights && !model.GetLights().empty();
			if (clearsLights)
			{
				ILOG("Prop kit job: clearing " << model.GetLights().size() << " light(s) of " << path);
				model.GetLights().clear();
			}

			ILOG("Prop kit job: removed " << removal.removed << " mesh ref(s) from " << path);

			// A re-run finds nothing left to remove: leave the file untouched.
			if (removal.removed == 0 && !clearsLights)
			{
				ILOG("Prop kit job: " << path << " is unchanged, not rewriting it");
				return true;
			}

			return saveWorldModel(path, model);
		}

		/// Replaces the areas (zones inside the building) of a world model.
		bool setAreas(const json& entry)
		{
			String path;
			const auto areasIt = entry.is_object() ? entry.find("areas") : entry.end();
			if (!entry.is_object() || !readString(entry, "worldModel", path, true) || path.empty() ||
				areasIt == entry.end() || !areasIt->is_array())
			{
				ELOG("Prop kit job: every worldModelAreas entry needs a 'worldModel' and an 'areas' array");
				return false;
			}

			std::vector<WorldModelArea> areas;
			for (const json& areaEntry : *areasIt)
			{
				WorldModelArea area;
				if (!areaEntry.is_object() || !readString(areaEntry, "name", area.name, false))
				{
					ELOG("Prop kit job: areas must be objects");
					return false;
				}

				if (const auto zoneIt = areaEntry.find("zone"); zoneIt != areaEntry.end())
				{
					if (!zoneIt->is_number_unsigned())
					{
						ELOG("Prop kit job: 'zone' must be a zone id");
						return false;
					}

					area.zoneId = zoneIt->get<uint32>();
				}

				const auto volumesIt = areaEntry.find("volumes");
				if (volumesIt == areaEntry.end() || !volumesIt->is_array() || volumesIt->empty())
				{
					ELOG("Prop kit job: area '" << area.name << "' of " << path << " needs 'volumes'");
					return false;
				}

				for (const json& volumeEntry : *volumesIt)
				{
					String name;
					Vector3 min;
					Vector3 max;
					if (!volumeEntry.is_object() || !volumeEntry.contains("min") || !volumeEntry.contains("max") ||
						!readString(volumeEntry, "name", name, false) ||
						!readVector3(volumeEntry, "min", min) || !readVector3(volumeEntry, "max", max))
					{
						ELOG("Prop kit job: volumes must be objects with 'min' and 'max'");
						return false;
					}

					if (min.x >= max.x || min.y >= max.y || min.z >= max.z)
					{
						ELOG("Prop kit job: volume '" << name << "' of " << path << " has a 'min' above its 'max'");
						return false;
					}

					area.volumes.push_back(ContainmentVolume::FromAABB(AABB(min, max), name));
				}

				areas.push_back(std::move(area));
			}

			// Read straight from disk, a cached manager instance could be stale
			WorldModel model;
			if (!loadWorldModel(path, model))
			{
				return false;
			}

			model.GetAreas() = std::move(areas);
			if (!saveWorldModel(path, model))
			{
				return false;
			}

			ILOG("Prop kit job: " << path << " has " << model.GetAreas().size() << " area(s)");
			return true;
		}

		/// Bounds of a mesh reference in world model space: the mesh bounds for meshes, a box of
		/// ParticleRefExtent around the origin for particle systems (their extent is not known).
		AABB boundsOfRef(const WorldModelMeshRef& ref)
		{
			constexpr float ParticleRefExtent = 1.5f;

			AABB local;
			if (IsParticleSystemPath(ref.meshPath))
			{
				local = AABB(Vector3(-ParticleRefExtent, 0.0f, -ParticleRefExtent), Vector3(ParticleRefExtent, 2.0f * ParticleRefExtent, ParticleRefExtent));
			}
			else if (const MeshPtr mesh = MeshManager::Get().Load(ref.meshPath))
			{
				local = mesh->GetBounds();
			}
			else
			{
				WLOG("Prop kit job: cannot load mesh " << ref.meshPath << " for the world model bounds");
				local = AABB(Vector3(-0.5f, 0.0f, -0.5f), Vector3(0.5f, 1.0f, 0.5f));
			}

			Matrix4 transform;
			transform.MakeTransform(ref.position, ref.scale, ref.rotation);
			local.Transform(transform);
			return local;
		}

		/// Adds props, particle systems and lights to a group of an existing world model.
		bool addMeshRefs(const json& entry)
		{
			String path;
			String groupName;
			String owner;
			if (!entry.is_object() || !readString(entry, "worldModel", path, true) || path.empty() ||
				!readString(entry, "group", groupName, true) || !readString(entry, "owner", owner, true) || owner.empty())
			{
				ELOG("Prop kit job: every addMeshRefs entry needs a 'worldModel', a 'group' and an 'owner'");
				return false;
			}

			std::vector<WorldModelMeshRef> refs;
			if (const auto propsIt = entry.find("props"); propsIt != entry.end())
			{
				if (!propsIt->is_array())
				{
					ELOG("Prop kit job: addMeshRefs 'props' must be an array");
					return false;
				}

				for (const json& propEntry : *propsIt)
				{
					WorldModelMeshRef ref;
					if (!parseProp(propEntry, ref))
					{
						return false;
					}

					refs.push_back(std::move(ref));
				}
			}

			std::vector<WorldModelLight> lights;
			if (const auto lightsIt = entry.find("lights"); lightsIt != entry.end())
			{
				if (!lightsIt->is_array())
				{
					ELOG("Prop kit job: addMeshRefs 'lights' must be an array");
					return false;
				}

				for (const json& lightEntry : *lightsIt)
				{
					WorldModelLight light;
					if (!parseLight(lightEntry, light))
					{
						return false;
					}

					lights.push_back(light);
				}
			}

			// Read straight from disk, a cached manager instance could be stale
			WorldModel model;
			if (!loadWorldModel(path, model))
			{
				return false;
			}

			if (!ReplaceOwnedMeshRefs(model, groupName, owner, refs, lights))
			{
				ELOG("Prop kit job: " << path << " has no group '" << groupName << "'");
				return false;
			}

			for (size_t g = 0; g < model.GetGroupCount(); ++g)
			{
				WorldModelGroup* group = model.GetGroup(g);
				if (group && group->GetName() == groupName)
				{
					AABB bounds = group->GetBoundingBox();
					for (const WorldModelMeshRef& ref : refs)
					{
						bounds.Combine(boundsOfRef(ref));
					}

					group->SetBoundingBox(bounds);
					break;
				}
			}

			ILOG("Prop kit job: put " << refs.size() << " mesh ref(s) and " << lights.size() << " light(s) into " << path);
			return saveWorldModel(path, model);
		}

		/// Parses the 'worldModel' object: a new world model with one exterior group holding 'props'
		/// (meshes and .hpar particle systems) and the model lights 'lights'.
		bool parseWorldModel(const json& entry, String& path, WorldModel& model)
		{
			if (!entry.is_object())
			{
				ELOG("Prop kit job: 'worldModel' must be an object");
				return false;
			}

			String name;
			if (!readString(entry, "path", path, true) || path.empty() || !readString(entry, "name", name, false))
			{
				ELOG("Prop kit job: 'worldModel' needs a 'path'");
				return false;
			}

			model.SetName(name.empty() ? path : name);

			WorldModelGroup& group = model.AddGroup();
			group.SetName(name.empty() ? "Exterior" : name);
			group.SetFlags(WorldModelGroupFlags::Exterior);

			AABB bounds;
			bounds.SetNull();

			const auto propsIt = entry.find("props");
			if (propsIt != entry.end())
			{
				if (!propsIt->is_array())
				{
					ELOG("Prop kit job: 'worldModel.props' must be an array");
					return false;
				}

				for (const json& propEntry : *propsIt)
				{
					WorldModelMeshRef ref;
					if (!parseProp(propEntry, ref))
					{
						return false;
					}

					bounds.Combine(boundsOfRef(ref));
					group.AddMeshRef(ref);
				}
			}

			const auto lightsIt = entry.find("lights");
			if (lightsIt != entry.end())
			{
				if (!lightsIt->is_array())
				{
					ELOG("Prop kit job: 'worldModel.lights' must be an array");
					return false;
				}

				for (const json& lightEntry : *lightsIt)
				{
					WorldModelLight light;
					if (!parseLight(lightEntry, light))
					{
						return false;
					}

					bounds.Combine(light.position);
					model.GetLights().push_back(light);
				}
			}

			if (bounds.IsNull())
			{
				ELOG("Prop kit job: 'worldModel' " << path << " has neither props nor lights");
				return false;
			}

			group.SetBoundingBox(bounds);
			return true;
		}

		bool writeWorldModel(const String& path, WorldModel& model)
		{
			// As the world model editor's Save does
			model.RecalculateBoundingBox();

			const std::unique_ptr<std::ostream> out = AssetRegistry::CreateNewFile(path);
			if (!out)
			{
				ELOG("Prop kit job: cannot write world model " << path);
				return false;
			}

			io::StreamSink sink{ *out };
			io::Writer writer{ sink };
			WorldModelSerializer serializer;
			serializer.Serialize(model, writer);
			sink.Flush();

			const WorldModelGroup* group = model.GetGroup(0);
			ILOG("Prop kit job: wrote world model " << path << " (" << (group ? group->GetMeshRefs().size() : 0) << " mesh refs, " << model.GetLights().size() << " lights)");
			return true;
		}

		/// Writes (or rewrites) one world model placement, in the entity folder of the page its
		/// position falls into, as the world editor's Save does. A placement file of the same unique id
		/// in another page folder is removed, so moving a placement and re-running the job is safe.
		bool placeWorldModel(const json& entry)
		{
			WorldEntityLoader::MapEntity placement;
			placement.entityType = WorldEntityType::WorldModel;
			placement.position = Vector3::Zero;
			placement.rotation = Quaternion::Identity;
			placement.scale = Vector3(1.0f, 1.0f, 1.0f);

			String world;
			if (!entry.is_object() || !readString(entry, "world", world, true) || world.empty() ||
				!readString(entry, "worldModel", placement.meshName, true) || placement.meshName.empty())
			{
				ELOG("Prop kit job: every place entry needs a 'world' and a 'worldModel'");
				return false;
			}

			// The id is a decimal string, 64 bit ids do not survive json numbers
			const auto idIt = entry.find("uniqueId");
			if (idIt == entry.end() || !idIt->is_string() || idIt->get<String>().empty() ||
				idIt->get<String>().find_first_not_of("0123456789") != String::npos)
			{
				ELOG("Prop kit job: every place entry needs a 'uniqueId' string of digits");
				return false;
			}

			const String uniqueId = idIt->get<String>();
			placement.uniqueId = std::stoull(uniqueId);

			// Reuse the prop parser for the transform; 'worldModel' takes the place of 'mesh'
			json transformEntry = entry;
			transformEntry["mesh"] = placement.meshName;
			WorldModelMeshRef transform;
			if (!parseProp(transformEntry, transform))
			{
				return false;
			}

			placement.position = transform.position;
			placement.rotation = transform.rotation;
			placement.scale = transform.scale;
			if (!readString(entry, "name", placement.name, false) || !readString(entry, "category", placement.category, false))
			{
				return false;
			}

			if (!AssetRegistry::HasFile(placement.meshName))
			{
				WLOG("Prop kit job: placed world model " << placement.meshName << " does not exist");
			}

			const int32 pageX = static_cast<int32>(std::floor(placement.position.x / terrain::constants::PageSize)) + 32;
			const int32 pageZ = static_cast<int32>(std::floor(placement.position.z / terrain::constants::PageSize)) + 32;
			if (pageX < 0 || pageZ < 0 || pageX >= static_cast<int32>(terrain::constants::MaxPages) || pageZ >= static_cast<int32>(terrain::constants::MaxPages))
			{
				ELOG("Prop kit job: placement " << uniqueId << " lies outside the world");
				return false;
			}

			const uint32 pageIndex = (static_cast<uint32>(pageX) << 8) | static_cast<uint32>(pageZ);
			const String file = "Worlds/" + world + "/" + world + "/Entities/" + std::to_string(pageIndex) + "/" + uniqueId + ".wobj";

			const String existing = findPlacementFile(world, uniqueId);
			if (!existing.empty() && existing != file)
			{
				ILOG("Prop kit job: placement " << uniqueId << " moved from " << existing);
				AssetRegistry::RemoveFile(existing);
			}

			const std::unique_ptr<std::ostream> out = AssetRegistry::CreateNewFile(file);
			if (!out)
			{
				ELOG("Prop kit job: cannot write placement " << file);
				return false;
			}

			io::StreamSink sink{ *out };
			io::Writer writer{ sink };
			WriteWorldModelPlacement(writer, placement);
			sink.Flush();

			ILOG("Prop kit job: placed " << placement.meshName << " as " << file);
			return true;
		}
	}

	bool ApplyPropKitJob(const String& jsonPath)
	{
		std::ifstream file(jsonPath, std::ios::binary);
		if (!file)
		{
			ELOG("Prop kit job: cannot open " << jsonPath);
			return false;
		}

		std::stringstream text;
		text << file.rdbuf();

		const json job = json::parse(text.str(), nullptr, false);
		if (job.is_discarded() || !job.is_object())
		{
			ELOG("Prop kit job: " << jsonPath << " is not a valid JSON object");
			return false;
		}

		// Validate and build everything before touching any asset
		String kitPath;
		PropKit kit;
		bool hasKit = false;
		if (job.contains("kit"))
		{
			if (!readString(job, "kit", kitPath, true) || kitPath.empty() ||
				!readString(job, "name", kit.name, false) || !readString(job, "preview", kit.previewWorldModel, false))
			{
				return false;
			}

			hasKit = true;

			const auto propsIt = job.find("props");
			if (propsIt != job.end())
			{
				if (!propsIt->is_array())
				{
					ELOG("Prop kit job: 'props' must be an array");
					return false;
				}

				for (const json& entry : *propsIt)
				{
					WorldModelMeshRef prop;
					if (!parseProp(entry, prop))
					{
						return false;
					}

					kit.props.push_back(std::move(prop));
				}
			}

			const auto lightsIt = job.find("lights");
			if (lightsIt != job.end())
			{
				if (!lightsIt->is_array())
				{
					ELOG("Prop kit job: 'lights' must be an array");
					return false;
				}

				for (const json& entry : *lightsIt)
				{
					WorldModelLight light;
					if (!parseLight(entry, light))
					{
						return false;
					}

					kit.lights.push_back(light);
				}
			}
		}

		String worldModelPath;
		WorldModel worldModel;
		const bool hasWorldModel = job.contains("worldModel");
		if (hasWorldModel && !parseWorldModel(job["worldModel"], worldModelPath, worldModel))
		{
			return false;
		}

		const auto placeIt = job.find("place");
		if (placeIt != job.end() && !placeIt->is_array())
		{
			ELOG("Prop kit job: 'place' must be an array");
			return false;
		}

		const auto assignIt = job.find("assign");
		if (assignIt != job.end() && !assignIt->is_array())
		{
			ELOG("Prop kit job: 'assign' must be an array");
			return false;
		}

		const auto removeIt = job.find("removeMeshRefs");
		if (removeIt != job.end() && !removeIt->is_object())
		{
			ELOG("Prop kit job: 'removeMeshRefs' must be an object");
			return false;
		}

		const auto addIt = job.find("addMeshRefs");
		if (addIt != job.end() && !addIt->is_array())
		{
			ELOG("Prop kit job: 'addMeshRefs' must be an array");
			return false;
		}

		const auto areasIt = job.find("worldModelAreas");
		if (areasIt != job.end() && !areasIt->is_array())
		{
			ELOG("Prop kit job: 'worldModelAreas' must be an array");
			return false;
		}

		bool success = true;

		if (hasKit)
		{
			// Doorway clearance against the preview world model: warnings only
			if (!kit.previewWorldModel.empty())
			{
				WorldModel preview;
				if (loadWorldModel(kit.previewWorldModel, preview))
				{
					std::map<String, std::optional<AABB>> boundsCache;
					const auto issues = FindPropsNearPortals(preview, kit,
						[&boundsCache](const String& meshPath) { return collisionBoundsOfMesh(boundsCache, meshPath); });
					for (const PortalClearanceIssue& issue : issues)
					{
						WLOG("Prop kit job: prop '" << issue.propName << "' is " << issue.distance << " m from portal " << issue.portalIndex << " of " << kit.previewWorldModel);
					}
				}
				else
				{
					WLOG("Prop kit job: skipped the doorway check, preview world model could not be loaded");
				}
			}

			success = writeKit(kitPath, kit) && success;
		}

		if (hasWorldModel)
		{
			success = writeWorldModel(worldModelPath, worldModel) && success;
		}

		if (placeIt != job.end())
		{
			for (const json& entry : *placeIt)
			{
				success = placeWorldModel(entry) && success;
			}
		}

		if (assignIt != job.end())
		{
			for (const json& entry : *assignIt)
			{
				success = assignKits(entry) && success;
			}
		}

		if (removeIt != job.end())
		{
			success = removeMeshRefs(*removeIt) && success;
		}

		if (addIt != job.end())
		{
			for (const json& entry : *addIt)
			{
				success = addMeshRefs(entry) && success;
			}
		}

		if (areasIt != job.end())
		{
			for (const json& entry : *areasIt)
			{
				success = setAreas(entry) && success;
			}
		}

		// A placed model may reach far over the page its origin lies in. Last, when all models are written.
		if (placeIt != job.end())
		{
			std::set<String> worlds;
			for (const json& entry : *placeIt)
			{
				String world;
				if (entry.is_object() && readString(entry, "world", world, false) && !world.empty())
				{
					worlds.insert(world);
				}
			}
			for (const String& world : worlds)
			{
				success = BakePlacementReach("Worlds/" + world + "/" + world) && success;
			}
		}

		return success;
	}
}
