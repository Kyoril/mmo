#include "client_ui_runtime.h"
#include "char_creation/char_select.h"

#include "cursor.h"
#include "event_loop.h"
#include "game_script.h"
#include "log/default_log_levels.h"
#include "frame_ui/frame_mgr.h"
#include "systems/ui_sounds.h"
#include "ui/cooldown_frame.h"
#include "ui/material_progress_bar.h"
#include "ui/minimap.h"
#include "ui/minimap_frame.h"
#include "ui/world_map.h"
#include "ui/world_map_frame.h"
#include "ui/model_frame.h"
#include "ui/model_renderer.h"
#include "ui/unit_model_frame.h"

#include "luabind/iterator_policy.hpp"
#include "luabind/luabind.hpp"
#include "luabind/out_value_policy.hpp"

namespace mmo
{
	/// @copydoc ClientUiRuntime::LoadLocalization
	bool ClientUiRuntime::LoadLocalization()
	{
		if (!m_localization.LoadFromFile())
		{
			ELOG("Failed to initialize localization!");
			return false;
		}

		return true;
	}

	/// @copydoc ClientUiRuntime::Initialize
	bool ClientUiRuntime::Initialize(GameScript& gameScript, Minimap& minimap, WorldMap& worldMap, Cursor& cursor)
	{
		if (m_initialized)
		{
			return true;
		}

		if (const auto window = GraphicsDevice::Get().GetAutoCreatedWindow())
		{
			m_connections += window->Resized.connect([](uint16 width, uint16 height)
				{
					FrameManager::Get().NotifyScreenSizeChanged(width, height);
				});
		}

		FrameManager::Initialize(&gameScript.GetLuaState(), m_localization);

		FrameManager::Get().RegisterFrameRenderer("ModelRenderer", [](const std::string& name)
			{
				return std::make_unique<ModelRenderer>(name);
			});

		FrameManager::Get().RegisterFrameFactory("Model", [](const std::string& name)
			{
				return std::make_shared<ModelFrame>(name);
			});
		CharSelect::RegisterPreviewFrameFactory();
		FrameManager::Get().RegisterFrameFactory("UnitModel", [](const std::string& name)
			{
				return std::make_shared<UnitModelFrame>(name);
			});
		FrameManager::Get().RegisterFrameFactory("Minimap", [&minimap](const std::string& name)
			{
				return std::make_shared<MinimapFrame>(name, minimap);
			});
		FrameManager::Get().RegisterFrameFactory("WorldMap", [&worldMap](const std::string& name)
			{
				return std::make_shared<WorldMapFrame>(name, worldMap);
			});
		FrameManager::Get().RegisterFrameFactory("Cooldown", [](const std::string& name)
			{
				return std::make_shared<CooldownFrame>(name);
			});

		// Progress bars may draw their fill with a material; without one they render like the base type.
		FrameManager::Get().UnregisterFrameFactory("ProgressBar");
		FrameManager::Get().RegisterFrameFactory("ProgressBar", [](const std::string& name)
			{
				return std::make_shared<MaterialProgressBar>(name);
			});

		cursor.LoadCursorTypeFromTexture(CursorType::Pointer, "Interface/Cursor/pointer001.htex");
		cursor.LoadCursorTypeFromTexture(CursorType::Interact, "Interface/Cursor/gears001.htex");
		cursor.LoadCursorTypeFromTexture(CursorType::Attack, "Interface/Cursor/sword001.htex");
		cursor.LoadCursorTypeFromTexture(CursorType::Loot, "Interface/Cursor/bag001.htex");
		cursor.LoadCursorTypeFromTexture(CursorType::Gossip, "Interface/Cursor/talk001.htex");
		cursor.SetCursorType(CursorType::Pointer);

		m_connections += EventLoop::Idle.connect([](float deltaSeconds, GameTime timestamp)
			{
				FrameManager::Get().Update(deltaSeconds);
				UiSounds::Get().Update(timestamp);
			});

		m_connections += FrameManager::Get().FrameSound.connect([](const String& soundSet, const FrameSoundEvent event)
			{
				UiSounds::Get().OnFrameSound(soundSet, event);
			});
		m_connections += cursor.PickedUp.connect([](const CursorItemType type)
			{
				UiSounds::Get().Play(type == CursorItemType::Item ? "ITEM_PICKUP" : "SPELL_PICKUP");
			});
		m_connections += cursor.Released.connect([](const CursorItemType type)
			{
				UiSounds::Get().Play(type == CursorItemType::Item ? "ITEM_DROP" : "SPELL_DROP");
			});

		m_connections += EventLoop::MouseMove.connect([](int32 x, int32 y)
			{
				FrameManager::Get().NotifyMouseMoved(Point(x, y));
				return false;
			});
		// Connect with first=true so the UI handler runs before WorldState's handler.
		// When a UI button is clicked, Button::OnMouseDown calls abort_emission(), which
		// prevents WorldState::OnMouseDown from activating camera-mode / cursor capture.
		m_connections += EventLoop::MouseDown.connect([](EMouseButton button, int32 x, int32 y)
			{
				return FrameManager::Get().NotifyMouseDown(static_cast<MouseButton>(1 << static_cast<int32>(button)), Point(x, y));
			}, true);
		m_connections += EventLoop::MouseUp.connect([](EMouseButton button, int32 x, int32 y)
			{
				return FrameManager::Get().NotifyMouseUp(static_cast<MouseButton>(1 << static_cast<int32>(button)), Point(x, y));
			}, true);
		// Connect with first=true so an open combo box popup under the cursor can consume the
		// wheel (to scroll its list) before WorldState uses it to zoom the camera.
		m_connections += EventLoop::MouseWheel.connect([](int32 delta)
			{
				if (FrameManager::Get().NotifyMouseWheel(delta))
				{
					abort_emission();
					return true;
				}
				return false;
			}, true);
		m_connections += EventLoop::KeyDown.connect([](int32 key, bool)
			{
				FrameManager::Get().NotifyKeyDown(key);
				return true;
			});
		m_connections += EventLoop::KeyChar.connect([](uint16 codepoint)
			{
				FrameManager::Get().NotifyKeyChar(codepoint);
				return false;
			});
		m_connections += EventLoop::KeyUp.connect([](int32 key)
			{
				FrameManager::Get().NotifyKeyUp(key);
				return false;
			});

		LUABIND_MODULE(&gameScript.GetLuaState(),
			luabind::scope(
				luabind::class_<ModelFrame, Frame>("ModelFrame")
				.def("SetModelFile", &ModelFrame::SetModelFile)
				.def("Yaw", &ModelFrame::Yaw)
				.def("SetZoom", &ModelFrame::SetZoom)
				.def("GetZoom", &ModelFrame::GetZoom)
				.def("GetYaw", &ModelFrame::GetYaw)
				.def("ResetYaw", &ModelFrame::ResetYaw)
				.def("InvalidateModel", &ModelFrame::InvalidateModel)
				.def("SetAutoRender", &ModelFrame::SetAutoRender)),

			luabind::scope(
				luabind::class_<UnitModelFrame, ModelFrame>("UnitModelFrame")
				.def("SetUnit", &UnitModelFrame::SetUnit)),

			luabind::scope(
				luabind::class_<CooldownFrame, Frame>("CooldownFrame")
				.def("SetProgress", &CooldownFrame::SetProgress)
				.def("GetProgress", &CooldownFrame::GetProgress)),

			luabind::scope(
				luabind::class_<MaterialProgressBar, ProgressBar>("MaterialProgressBar")));

		m_initialized = true;
		return true;
	}

	/// @copydoc ClientUiRuntime::Shutdown
	void ClientUiRuntime::Shutdown()
	{
		if (!m_initialized)
		{
			return;
		}

		m_connections.disconnect();
		FrameManager::Get().RemoveFrameRenderer("ModelRenderer");
		FrameManager::Get().UnregisterFrameFactory("Model");
		FrameManager::Get().UnregisterFrameFactory("UnitModel");
		FrameManager::Get().UnregisterFrameFactory("Cooldown");
		FrameManager::Destroy();
		m_initialized = false;
	}
}
