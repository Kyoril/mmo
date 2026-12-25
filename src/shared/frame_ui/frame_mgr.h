// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "frame.h"
#include "frame_sound.h"
#include "key.h"
#include "localization.h"
#include "localizer.h"

#include "base/non_copyable.h"
#include "base/utilities.h"

#include <string>
#include <functional>
#include <map>
#include <memory>
#include <unordered_set>

extern "C"
{
	struct lua_State;
}


namespace mmo
{
	class ComboBox;

	/// Handler for layout xml.
	class FrameManager final
		: public NonCopyable
	{
	public:
		/// Type for a frame type factory.
		typedef std::function<FramePtr(const std::string& name)> FrameFactory;
		/// Type for a frame renderer factory.
		typedef std::function<std::unique_ptr<FrameRenderer>(const std::string& name)> RendererFactory;

	private:
		/// Contains a hash map of all registered frame factories.
		std::map<std::string, FrameFactory, StrCaseIComp> m_frameFactories;
		/// Contains a hash map of all registered frame renderer facotries.
		std::map<std::string, RendererFactory, StrCaseIComp> m_rendererFactories;

		std::map<std::string, std::vector<std::weak_ptr<Frame>>> m_eventFrames;

	private:
		friend std::unique_ptr<FrameManager> std::make_unique<FrameManager, const Localization&>(const Localization&);
		
		/// Private destructor to avoid instancing.
		FrameManager(const Localization& localization);

	public:
		/// Singleton getter method.
		static FrameManager& Get();

		/// @brief Whether Initialize was called and Destroy has not been called since.
		static bool IsInitialized();

	public:
		/// Initializes the frame manager by registering default frame factories.
		static void Initialize(lua_State* state, const Localization& localization);

		/// Deinitilaizes the frame manager, reverting everything done in Initialize().
		static void Destroy();

		Point GetUIScale() const { return m_uiScale; }

		Size GetUIScaleSize() const { return Size(m_uiScale.x, m_uiScale.y); }

		/// Uniform scale used for text measurement and rendering. Glyphs are never stretched
		/// per-axis, so text has to use the smaller of the two axis scales: horizontal layout
		/// scales with the x scale, and if text were scaled by the (larger) y scale on windows
		/// narrower than the native 16:9 aspect ratio, it would overflow or wrap inside frames
		/// that are sized to hold it.
		float GetTextScale() const { return m_uiScale.x < m_uiScale.y ? m_uiScale.x : m_uiScale.y; }

	public:
		/// Loads files based on a given input stream with file contents.
		void LoadUIFile(const std::string& filename);

		/// Registers a new frame renderer factory by name.
		void RegisterFrameRenderer(const std::string& name, RendererFactory factory);

		/// Removes a registered frame renderer factory.
		void RemoveFrameRenderer(const std::string& name);

		luabind::object CompileFunction(const std::string& name, const std::string& function);

		/// Creates a frame renderer instance by name.
		std::unique_ptr<FrameRenderer> CreateRenderer(const std::string& name);
		
		void SetNativeResolution(const Size& nativeResolution);

		const Size& GetNativeResolution() const { return m_nativeResolution; }

		void SetCursorIcon(TexturePtr cursorIconTexture, const Size size);

	public:
		/// Fired when something happened to a frame that may be heard, with the frame's sound set.
		signal<void(const String& soundSet, FrameSoundEvent event)> FrameSound;

		/// Called by a frame when something happened to it that may be heard. Raises FrameSound unless the
		/// frame has no sound set, or nobody would connect the sound with anything: while the ui is being
		/// loaded, while the ui is hidden, and for the hover of a button that is disabled or gone.
		void NotifyFrameSound(const Frame& frame, FrameSoundEvent event);

	public:
		/// Contains info about a font map.
		struct FontMap final
		{
			std::string FontFile;
			float Size;
			float Outline;
			float ShadowX;
			float ShadowY;
		};

	public:
		/// Creates a new frame using the given type.
		FramePtr Create(const std::string& type, const std::string& name, bool isCopy = false);

		FramePtr CreateOrRetrieve(const std::string& type, const std::string& name);

		FramePtr Find(const std::string& name);

		void SetTopFrame(const FramePtr& topFrame);

		void ResetTopFrame();

		void Draw();

		void Update(float elapsedSeconds);
		
		/// Gets the currently hovered frame. Disabled frames can be hovered (so they can show
		/// tooltips), but they never receive clicks, drops or mouse wheel events.
		inline FramePtr GetHoveredFrame() const { return m_hoverFrame; }

		/// Gets the frame that is currently capturing input events.
		inline FramePtr GetCaptureFrame() const { return m_inputCapture; }

		/// Gets the current mouse cursor position.
		inline Point GetMousePosition() const { return m_mousePos; }

		/// Gets the frame a mouse click at a position would go to: the deepest enabled frame there,
		/// or its nearest clickable ancestor.
		/// @param position The position in screen pixels.
		/// @return The frame, or nullptr if no enabled, clickable frame would take the click.
		FramePtr GetClickTargetAt(const Point& position) const;

		/// Notifies the FrameManager that the mouse cursor has been moved.
		void NotifyMouseMoved(const Point& position);

		/// Notifies the FrameManager that a mouse button was pressed.
		/// @return True if the event was consumed by the UI, false otherwise.
		bool NotifyMouseDown(MouseButton button, const Point& position);

		/// Notifies the FrameManager that a mouse button was released.
		/// @return True if the event was consumed by the UI, false otherwise.
		bool NotifyMouseUp(MouseButton button, const Point& position);

		/// Notifies the FrameManager that the mouse wheel was scrolled.
		/// @return True if the event was consumed by the UI (e.g. an open combo box popup
		///         under the cursor scrolled), false otherwise.
		bool NotifyMouseWheel(int32 delta);

		/// Notifies the FrameManager that a key has been pressed.
		void NotifyKeyDown(Key key);

		/// Notifies the FrameManager that a key char has been generated by keyboard input.
		void NotifyKeyChar(uint16 codepoint);

		/// Notifies the FrameManager that a key has been released.
		void NotifyKeyUp(Key key);

		/// Determines whether a key is currently pressed.
		bool IsKeyDown(Key key) const;

		void NotifyScreenSizeChanged(float width, float height);

		/// Executes lua code.
		void ExecuteLua(const std::string& code);

		/// Triggers a lua event.
		template<typename ...Args>
		void TriggerLuaEvent(const std::string & eventName, Args&&... args)
		{
			auto eventIt = m_eventFrames.find(eventName);
			if (eventIt == m_eventFrames.end())
				return;

			// Iterate through every frame
			for (const auto& weakFrame : eventIt->second)
			{
				if (auto strongFrame = weakFrame.lock())
				{
					// Push this variable
					luabind::object o = luabind::object(m_luaState, strongFrame.get());

					// Raise event script
					strongFrame->TriggerEvent(eventName, o, args...);
				}
			}
		}

		/// Sets the frame that is currently capturing the input.
		void SetCaptureWindow(FramePtr capture);

		/// Hides or restores the whole ui without touching the visibility of any frame, for a
		/// cutscene. While hidden, only frames that are VisibleWhileUiHidden (see
		/// Frame::SetVisibleWhileUiHidden) are drawn, and no frame receives mouse or keyboard input
		/// or is hovered. Whatever was open is back exactly as it was once the ui is shown again.
		void SetUiHidden(bool hidden);

		/// Whether the ui is hidden, see SetUiHidden.
		[[nodiscard]] bool IsUiHidden() const { return m_uiHidden; }

		/// Called by ComboBox::Open() to register itself as the currently active combo.
		/// FrameManager will intercept the next mouse-down outside the combo/popup and dismiss it.
		void SetActiveComboBox(std::shared_ptr<ComboBox> combo);

		/// Called by ComboBox::Close() to deregister. Pass `this` so a stale close from a
		/// previously-active combo cannot accidentally clear a newer one.
		void ClearActiveComboBox(const ComboBox* combo);

		void FrameRegisterEvent(FramePtr frame, const std::string& eventName);

		void FrameUnregisterEvent(FramePtr frame, const std::string& eventName);

		static luabind::object GetGlobal(const std::string& name);

		/// Returns the raw Lua state. Use sparingly — prefer RegisterGlobal / TriggerLuaEvent.
		lua_State* GetLuaState() const { return m_luaState; }

	public:
		/// Registers a new factory for a certain frame type.
		void RegisterFrameFactory(const std::string& elementName, FrameFactory factory);

		/// Removes a registered factory for a certain frame type.
		void UnregisterFrameFactory(const std::string& elementName);

		/// Removes all registered frame factories.
		void ClearFrameFactories();

		/// Adds a new font map.
		void AddFontMap(std::string name, FontMap map);

		/// Removes a font map by it's name.
		void RemoveFontMap(const std::string& name);

		/// Gets a font map by it's name.
		FontMap* GetFontMap(const std::string& name);

	public:
		/// Gets the root frame or nullptr if there is none.
		FramePtr GetTopFrame() const { return m_topFrame; }

		/// Gets the localization instance.
		const Localization& GetLocalization() const { return m_localization; }

	private:
		/// Resolves which frame the cursor rests on right now and delivers the enter / leave
		/// events if that changed. Called after the cursor moved and once per frame, because the
		/// ui may replace the frame underneath a resting cursor.
		void UpdateHoveredFrame();

	private:
		/// A map of mouse-down frames.
		std::map<MouseButton, FramePtr> m_mouseDownFrames;

		/// Mask of mouse buttons whose press was swallowed by a ui element. Their release is
		/// swallowed as well, so a click on the ui never acts on the game world behind it.
		int32 m_consumedPressButtons = 0;

		/// A map of all frames, keyed by their case insensitive name.
		std::map<std::string, FramePtr, StrCaseIComp> m_framesByName;

		/// The current root frame that is the one frame that is rendered.
		FramePtr m_topFrame;

		/// The currently hovered frame.
		FramePtr m_hoverFrame;

		/// Pressed mouse buttons.
		int32 m_pressedButtons;

		/// The lua state instance.
		lua_State* m_luaState;

		/// The frame that is currently capturing input events.
		FramePtr m_inputCapture;

		/// See SetUiHidden.
		bool m_uiHidden = false;

		/// Whether LoadUIFile is running. Frames set themselves up then, which is not to be heard.
		bool m_loadingUi = false;

		/// A map of font infos, keyed by a unique name. This is useful to make
		/// setting fonts in xml easier.
		std::map<std::string, FontMap, StrCaseIComp> m_fontMaps;

		/// The localization data.
		const Localization& m_localization;

		Size m_nativeResolution { 3840.0f, 2160.0f };

		Point m_uiScale { 1.0f, 1.0f };

		Point m_mousePos;

		/// Whether the cursor position above is one the window reported, and not just the default.
		bool m_mousePosKnown = false;

		TexturePtr m_cursorIconTexture;

		Size m_cursorIconSize{ 32.0f, 32.0f };

		GeometryBuffer m_cursorIconBuffer;

		/// Set of currently pressed keys to support modifier-aware controls.
		std::unordered_set<Key> m_pressedKeys;

		/// The ComboBox that is currently open and waiting for an outside-click dismiss.
		std::weak_ptr<ComboBox> m_activeComboBox;
	};
}
