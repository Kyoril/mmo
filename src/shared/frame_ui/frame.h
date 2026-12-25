// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "geometry_buffer.h"
#include "rect.h"
#include "anchor_point.h"
#include "frame_renderer.h"
#include "mouse_event_args.h"
#include "property.h"
#include "key.h"
#include "font.h"

#include "imagery_section.h"
#include "state_imagery.h"
#include "frame_animation.h"

#include "base/typedefs.h"
#include "base/utilities.h"
#include "base/signal.h"
#include "log/default_log_levels.h"

#include <memory>
#include <string>
#include <vector>
#include <map>

#include "lua.hpp"
#include "luabind/object.hpp"
#include "luabind/operator.hpp"


namespace mmo
{
	/// Enumerated type used for specifying Frame::update mode to be used. Note that
	/// the setting specified will also have an effect on child window content; for
	/// Never and Visible, if the parent's update function is not called, then no
	/// child frame will have it's update function called either - even if it
	/// specifies Always as it's FrameUpdateMode.
	enum class FrameUpdateMode
	{
		/// Always call the Frame::Update function for this frame.
		Always,
		/// Never call the Frame::Update function for this frame.
		Never,
		/// Only call the Frame::Update function for this frame if it is visible.
		Visible,
	};

	/// Selects which frames a hit test (Frame::GetChildFrameAt) may descend into.
	enum class FrameHitTest
	{
		/// Only enabled frames are hit (input dispatch: mouse moved, mouse wheel).
		EnabledOnly,
		/// Disabled frames are hit as well (mouse down, which then bubbles to a clickable ancestor).
		IncludeDisabled,
		/// Enabled frames, plus disabled frames that are clickable (e.g. a locked button that should
		/// still show its tooltip). Disabled, non-clickable frames stay transparent, so that hover
		/// lands on their parent (nameplate parts, chat bubbles).
		Hover,
	};

	enum class FrameFlags
	{
		None = 0,

		ManualResetBuffer = 0x01
	};


	/// This is the base class to represent a simple frame.
	class Frame
		: public std::enable_shared_from_this<Frame>
		, public NonCopyable
	{
	public:
		typedef std::shared_ptr<Frame> Pointer;

	public:
		/// Fired when rendering of the frame began.
		signal<void()> RenderingStarted;

		/// Fired when rendering of the frame ended.
		signal<void()> RenderingEnded;

		/// Fired when the text of this frame was changed.
		signal<void()> TextChanged;

		/// Fired when the enabled state of this frame was changed.
		signal<void()> EnabledStateChanged;

		/// Fired when the frame's visibility changed.
		signal<void()> VisibilityChanged;

		/// Fired when the mouse button was pressed on this frame.
		signal<void(const MouseEventArgs& args)> MouseDown;

		/// Fired when the mouse button was released after being pressed on this frame.
		signal<void(const MouseEventArgs& args)> MouseUp;

		/// Triggered when the button was clicked.
		signal<void()> Clicked;


	public:
		/// Special luabind operator overload function to implement shared_ptr comparison which does otherwise simply not work in luabind
		///	as a shared_ptr<T> is not a T* and thus the == operator does not exist (which results in a lua error when trying to compare).
		bool IsEqualTo(const Pointer& rhs) const { return this == rhs.get(); }

	public:
		Frame(const std::string& type, const std::string& name);
		virtual ~Frame() override = default;

	public:
		/// Called to copy this frame's properties over to another frame.
		virtual void Copy(Frame& other);

		/// Replaces another frame's imagery with independent copies bound to that frame.
		/// Does not copy layout, properties, renderer, children, or script handlers.
		void CopyVisuals(Frame& other) const;

		/// Copies just the script handlers of this frame onto another one.
		/// @remarks Split out of Copy because a frame inheriting from a template declared in the
		///          same layout file is created before that template's handlers have been
		///          compiled: the layout loader defers script compilation until the file has been
		///          parsed. The loader therefore repeats this step once the handlers exist.
		/// @param other The frame that receives this frame's handlers.
		void CopyScriptHandlers(Frame& other) const;

	public:
		/// Adds a property definition to this frame.
		Property& AddProperty(const std::string& name, std::string defaultValue = "");

		/// Tries to get a property by name.
		Property* GetProperty(const std::string& name);

		/// Removes a property from the frame.
		bool RemoveProperty(const std::string& name);

	public:
		// Lua wrappers
		bool Lua_IsVisible() const;

		inline void SetUserData(const luabind::object& data) { m_userData = data; }

		inline const luabind::object& GetUserData() const { return m_userData; }

		Pointer Clone();

	public:
		/// Register a lua function as an event handler.
		void RegisterEvent(const std::string& name, const luabind::object& fn);

		/// Removes a registered event function for a given event name.
		void UnregisterEvent(const std::string& name);

		/// 
		template<typename ...Args>
		bool TriggerEvent(const std::string& name, Args&&... args)
		{
			const auto it = m_eventFunctionsByName.find(name);
			if (it == m_eventFunctionsByName.end())
				return false;

			try
			{
				it->second(std::forward<Args>(args)...);
			}
			catch (const luabind::error& e)
			{
				ELOG("Lua error: " << e.what());
			}
			return true;
		}

		void SetOnLoad(const luabind::object& fn);

		void SetOnUpdate(const luabind::object& fn);

		virtual void OnLoad();

	public:
		/// Adds a new state imagery.
		ImagerySection* AddImagerySection(ImagerySection& section);

		/// Removes a state imagery by name.
		void RemoveImagerySection(const std::string& name);

		/// Gets an imagery section by name.
		/// @param name Name of the imagery section.
		/// @return nullptr if no such imagery section exists.
		ImagerySection* GetImagerySectionByName(const std::string& name) const;

		/// Adds a new state imagery.
		void AddStateImagery(StateImagery& stateImagery);

		/// Removes a state imagery by name.
		void RemoveStateImagery(const std::string& name);

		/// Gets a state imagery by name. Don't keep a pointer on the result, as it is destroyed when
		/// the style instance is destroyed!
		/// @param name Name of the state imagery.
		/// @return nullptr if no such state imagery exists.
		StateImagery* GetStateImageryByName(const std::string& name) const;

	public:
		/// Gets the type name of this frame.
		inline const std::string& GetType() const { return m_type; }

		/// Gets the text of this frame.
		inline const std::string& GetText() const { return m_text; }

		/// Gets the text that is actually rendered.
		virtual const std::string& GetVisualText() const { return m_text; }

		/// Sets the text of this frame.
		virtual void SetText(std::string text);

		/// Sets the text of this frame, shortened with a trailing ellipsis if it does not fit
		/// into a single line of the frame's current width. Used by frames whose layout only
		/// has room for one line, because a text component does not clip to its frame.
		void SetTruncatedText(const std::string& text);

		/// Determines whether the frame is currently visible.
		/// @param localOnly If set to true, the parent frame's visibility setting is ignored.
		/// @returns true, if this frame is currently visible.
		bool IsVisible(bool localOnly = true) const;

		/// Sets the visibility of this frame.
		/// @param visible Whether the frame will be visible or not.
		void SetVisible(bool visible);

		/// Syntactic sugar for SetVisible(true).
		inline void Show() { SetVisible(true); }

		/// Syntactic sugar for SetVisible(false).
		inline void Hide() { SetVisible(false); }

		/// Determines whether the frame is currently enabled.
		/// @param localOnly If set to true, the parent frame's enabled setting is ignored.
		/// @returns true, if this frame is currently enabled.
		bool IsEnabled(bool localOnly = true) const;

		/// Enables or disables this frame.
		/// @param enable Whether the frame should be enabled or disabled.
		void SetEnabled(bool enable);

		/// Syntactic sugar for SetEnabled(true).
		inline void Enable() { SetEnabled(true); }

		/// Syntactic sugar for SetEnabled(false).
		inline void Disable() { SetEnabled(false); }

		/// Determines if this window is the root frame.
		bool IsRootFrame() const;

		/// Sets the renderer by name.
		void SetRenderer(const std::string& rendererName);

		/// Gets the renderer instance if there is any.
		inline const FrameRenderer* GetRenderer() const { return m_renderer.get(); }

		/// Determines whether this frame is clipped by the parent frame.
		inline bool IsClippedByParent() const;

		/// Sets whether this frame is clipped by it's parent frame.
		void SetClippedByParent(bool clipped);

		int32 GetX() const { return static_cast<int32>(m_absRectCache.GetPosition().x); }

		int32 GetY() const { return static_cast<int32>(m_absRectCache.GetPosition().y); }

		/// Returns the position of this frame set by the position property. Keep in mind, that
		/// this might not represent the actual frame position on screen, as Anchors have higher
		/// priority than this setting, which is only a fallback if no anchors are set.
		inline const Point& GetPosition() const { return m_position; }

		/// Sets the position of this frame. Note that anchors have higher priority, so this function
		/// might have no effect at all.
		void SetPosition(const Point& position);

		/// Determines if the set anchors can be used to determine the frame's x position.
		bool AnchorsSatisfyXPosition() const;

		/// Determines if the anchors can be used to determine the frame's y position.
		bool AnchorsSatisfyYPosition() const;

		/// Determines if the set anchors can be used to determine the frame position.
		inline bool AnchorsSatisfyPosition() const { return AnchorsSatisfyXPosition() && AnchorsSatisfyYPosition(); }

		/// Determines if the width of this frame can be derived from anchors.
		bool AnchorsSatisfyWidth() const;

		/// Determines if the height of this frame can be derived from anchors.
		bool AnchorsSatisfyHeight() const;

		/// Determines if the set anchors can be used to determine the frame size.
		inline bool AnchorsSatisfySize() const { return AnchorsSatisfyWidth() && AnchorsSatisfyHeight(); }

		/// Sets an anchor for this frame.
		void SetAnchor(AnchorPoint point, AnchorPoint relativePoint = AnchorPoint::None, Pointer relativeTo = nullptr, float offset = 0.0f);

		const Anchor* GetAnchor(AnchorPoint point) const;

		Anchor* GetAnchor(AnchorPoint point);

		void ClearAnchors();

		/// Sets the size for this frame.
		void SetSize(float width, float height);

		/// Sets an width for this frame.
		void SetWidth(float width);

		/// Sets the height for this frame.
		void SetHeight(float height);
		
		float GetWidth() const;

		float GetHeight() const;

		float GetTextWidth();

		float GetTextHeight();

		/// Clears an anchor point.
		void ClearAnchor(AnchorPoint point);

		/// Gets the parent frame.
		inline Frame* GetParent() const { return m_parent; }

		/// Determines whether the frame is currently hovered.
		bool IsHovered() const;

		/// Determines whether a mouse click at the current cursor position would go to this frame,
		/// i.e. no other frame would take it first. Unlike IsHovered, this sees through frames that
		/// are not clickable, as clicks do.
		bool IsMouseClickTarget() const;

		/// Invalidates the frame, causing a complete redraw the next time it is rendered.
		void Invalidate(bool includeLayout = true);

		/// Tries to retrieve a child frame at the given position, skipping MousePassThrough subtrees.
		/// @param allowDisabled True to behave like FrameHitTest::IncludeDisabled, false like FrameHitTest::EnabledOnly.
		Pointer GetChildFrameAt(const Point& position, bool allowDisabled = true);

		/// Tries to retrieve the deepest child frame at the given position, skipping MousePassThrough subtrees.
		/// @param position The position in screen pixels.
		/// @param mode Which frames the hit test may descend into.
		/// @returns The deepest matching frame, or this frame if no child matches.
		Pointer GetChildFrameAt(const Point& position, FrameHitTest mode);

		/// Makes this frame capture input events.
		void CaptureInput();

		/// Stops this frame from receiving input events.
		void ReleaseInput();

		/// Determines whether this frame currently received input events.
		bool HasInputCaptured() const;

		/// Called when the input was captured.
		virtual void OnInputCaptured() {}

		/// Called when the input was released.
		virtual void OnInputReleased() {}

		/// Whether this frame can receive the input focus.
		inline bool IsFocusable() const { return m_focusable; }

		/// Whether this frame turns typed characters into text while it captures the keyboard.
		/// Focusable frames which only react to keys like enter or escape (buttons, or frames
		/// with a script handler) return false, so a typed key still reaches the game.
		virtual bool AcceptsTextInput() const { return false; }

		/// Invalidates all children.
		void InvalidateChildren(bool recursive = true);

		/// Calculates the intrinsic frame size.
		Size GetIntrinsicSize();

		void SetProperty(const std::string& name, const std::string& value);

		const char* GetPropertyValue(const std::string& name);

		/// Gets the unit token (e.g. "player" or "target") this frame stands in for, taken from its
		/// "HoverUnit" property. Hovering such a frame counts as hovering that unit.
		/// @returns The unit token, or an empty string if the frame does not represent a unit.
		std::string GetHoverUnit();

		bool IsChildOf(Frame& parent) const;

		Pointer FindChild(const std::string& name);

		int32 GetId() const { return m_id; }

		void SetId(const int32 id) { m_id = id; }

	public:
		/// Gets a string object holding the name of this frame.
		inline const std::string& GetName() const { return m_name; }

		/// Renders the frame and it's child frames if it needs to be rendered.
		/// @param inheritedClipRect Clip rect inherited from an ancestor frame, or nullptr if no ancestor clips this frame.
		void Render(const Rect* inheritedClipRect = nullptr);

		/// Updates animation logic of the frame and it's component (like the frame renderer if there is any). 
		/// Should be called once per frame.
		virtual void Update(float elapsed);

		/// Gets the pixel size of this frame.
		virtual inline Size GetPixelSize() const { return m_pixelSize; }

		/// Sets the pixel size of this frame.
		virtual inline void SetPixelSize(Size newSize) { m_pixelSize = newSize; m_needsRedraw = true; }

		/// Adds a frame to the list of child frames.
		virtual void AddChild(Pointer frame);
		
		/// Adds a frame to the list of child frames.
		virtual uint32 GetChildCount() const { return m_children.size(); }

		/// Adds a frame to the list of child frames.
		virtual Frame* GetChild(uint32 index) const { return index < m_children.size() ? m_children[index].get() : nullptr; }

		/// Removes all child frames.
		void RemoveAllChildren();

		/// Gets the geometry buffer that is used to render this frame.
		GeometryBuffer& GetGeometryBuffer();

		/// Called when a mouse button is pressed on this frame.
		/// @return True if the event was consumed, false to let it bubble up.
		virtual bool OnMouseDown(MouseButton button, int32 buttons, const Point& position);

		/// Called when a mouse button is released on this frame.
		/// @return True if the event was consumed, false to let it bubble up.
		virtual bool OnMouseUp(MouseButton button, int32 buttons, const Point& position);

		virtual void OnMouseMoved(const Point& position, const Point& delta);

		/// Called when the mouse wheel is scrolled while this frame (or one of its children)
		/// is hovered. The event bubbles up the parent chain until a frame consumes it.
		/// @param delta Number of wheel notches; positive = wheel up, negative = wheel down.
		/// @return True if the event was consumed, false to let it bubble up to the parent.
		virtual bool OnMouseWheel(int32 delta);

		///
		virtual void OnKeyDown(Key key) {}

		/// 
		virtual void OnKeyChar(uint16 codepoint) {}

		/// 
		virtual void OnKeyUp(Key key);

		virtual void OnDrag(MouseButton button, const Point& position);

		virtual void OnDrop(MouseButton button, const Point& position);

	public:
		virtual Rect GetRelativeFrameRect(bool withScale = true);

		/// Used to get the frame rectangle.
		virtual Rect GetAbsoluteFrameRect();

		/// Gets the font of this frame, or it's parent frames.
		FontPtr GetFont() const;

		inline uint32 GetFlags() const { return m_flags; }

		inline void AddFlags(uint32 flags) { m_flags |= flags; }

		inline void RemoveFlags(uint32 flags) { m_flags &= ~flags; }

		inline void SetFlags(uint32 flags) { m_flags = flags; }

		void SetOnTabPressed(const luabind::object& func) { m_onTabPressed = func; }

		void SetOnEnterPressed(const luabind::object& func) { m_onEnterPressed = func; }

		void SetOnEscapePressed(const luabind::object& func) { m_onEscapePressed = func; }

		void SetOnSpacePressed(const luabind::object& func) { m_onSpacePressed = func; }

		void SetOnEnter(const luabind::object& func) { m_onEnter = func; }

		void SetOnLeave(const luabind::object& func) { m_onLeave = func; }

		void SetOnShow(const luabind::object& func) { m_onShow = func; }

		void SetOnHide(const luabind::object& func) { m_onHide = func; }

		/// Sets the lua handler which is invoked whenever this frame's text changes,
		/// including in-place edits made by the user in a TextField.
		void SetOnTextChanged(const luabind::object& func) { m_onTextChanged = func; }

		void SetOnDrag(const luabind::object& func);

		void SetOnDrop(const luabind::object& func) { m_onDrop = func; }

		void SetOnClick(const luabind::object& func);

		void SetOnMouseDown(const luabind::object& func) { m_onMouseDown = func; }

		void SetOnMouseUp(const luabind::object& func) { m_onMouseUp = func; }

		void SetOnMouseMove(const luabind::object& func) { m_onMouseMove = func; }

		void SetOnMouseWheel(const luabind::object& func) { m_onMouseWheel = func; }

		void SetClickable(const bool clickable) { m_clickable = clickable; }

		/// Decides whether this frame, and what it contains, is still drawn while the ui is hidden
		/// (FrameManager::SetUiHidden): the world viewport and the overlay of a cutscene are, the rest
		/// of the ui is not. A frame that was never told either way follows its parent.
		void SetVisibleWhileUiHidden(const bool visible) { m_visibleWhileUiHidden = visible ? 1 : 0; Invalidate(false); }

		/// Whether this frame is drawn while the ui is hidden: the setting of the nearest frame up the
		/// parent chain (this one included) that has one, false if none has.
		[[nodiscard]] bool IsVisibleWhileUiHidden() const;

		bool IsClickable() const { return m_clickable; }

		/// The set of interface sounds this frame uses: the value of its "SoundSet" property, or what its
		/// type uses if the property is empty. "None" makes a frame silent, see FrameManager::NotifyFrameSound.
		[[nodiscard]] String GetSoundSet() const;

		void SetDragEnabled(bool enabled);

		void SetDropEnabled(bool enabled);

		bool IsDragEnabled() const;

		bool IsDropEnabled() const;

		virtual void OnShow();

		virtual void OnHide();

		virtual void OnMouseEnter();

		virtual void OnMouseLeave();

		/// Called when the frame is clicked.
		/// @return True if the event was consumed, false to let it bubble up.
		virtual bool OnClick(MouseButton button);

		void SetOpacity(const float opacity) { m_opacity = Clamp(opacity, 0.0f, 1.0f); Invalidate(); }

		[[nodiscard]] float GetOpacity(bool inherit = true) const;

		const Color& GetColor() const { return m_color; }

		void SetColor(const Color& color) { m_color = color; Invalidate(); }

	public:
		/// Adds an owned animation to this frame. Replaces any existing animation with the same name.
		void AddAnimation(std::unique_ptr<FrameAnimation> animation);

		/// Returns the animation with the given name, or nullptr if none exists.
		FrameAnimation* GetAnimation(const std::string& name);

		/// Returns true if an animation with the given name exists on this frame.
		bool HasAnimation(const std::string& name) const;

		/// Starts playing the named animation from the beginning.
		void PlayAnimation(const std::string& name);

		/// Stops the named animation and resets its time to zero.
		void StopAnimation(const std::string& name);

		/// Returns true if the named animation is currently playing.
		bool IsAnimationPlaying(const std::string& name) const;

		/// Moves this frame to the end of its parent's child list so it renders on top of all siblings.
		void BringToFront();

		/// Moves this frame to the start of its parent's child list so it renders behind all siblings.
		void SendToBack();

		/// Sets the frame level used for render ordering among siblings. Higher values render on top.
		void SetFrameLevel(int32 level);

		/// Gets the frame level used for render ordering.
		[[nodiscard]] int32 GetFrameLevel() const { return m_frameLevel; }

	protected:
		/// The set of interface sounds this type of frame uses unless its "SoundSet" property says
		/// otherwise. Empty means none.
		[[nodiscard]] virtual const char* GetDefaultSoundSet() const { return ""; }

		virtual void DrawSelf();

		void BufferGeometry();

		void QueueGeometry();

		/// Allows for custom geometry buffer population for custom frame classes.
		virtual void PopulateGeometryBuffer() {}

		/// Gets the parent rectangle.
		Rect GetParentRect();

		/// Executed when the text was changed.
		virtual void OnTextChanged();

		void OnTabPressed();

		void OnEnterPressed();

		void OnSpacePressed();

		void OnEscapePressed();

		virtual void OnAreaChanged(const Rect& newArea) { }

	private:
		/// Runs the Lua OnLoad script of this frame, if it has one. A Lua error in the script is
		/// logged and does not leave this method.
		void RunOnLoadScript();

		/// Executed when the clippedByParent property was changed.
		void OnClippedByParentChanged(const Property& property);

		/// Executed when the text property was changed.
		void OnTextPropertyChanged(const Property& property);

		/// Executed when the focusable property was changed.
		void OnFocusablePropertyChanged(const Property& property);

		/// Executed when the enabled property was changed.
		void OnEnabledPropertyChanged(const Property& property);

		/// Executed when the visible property was changed.
		void OnVisiblePropertyChanged(const Property& property);

		/// 
		void OnFontPropertyChanged(const Property& property);

		void OnColorPropertyChanged(const Property& property);

		void OnClickablePropertyChanged(const Property& property);

		void OnMousePassThroughPropertyChanged(const Property& property);

		void OnVisibleWhileUiHiddenPropertyChanged(const Property& property);

		void OnDragEnabledPropertyChanged(const Property& property);

		void OnDropEnabledPropertyChanged(const Property& property);

	protected:
		typedef std::vector<Pointer> ChildList;

		/// The type name of this frame.
		std::string m_type;
		/// The name of this frame. Must be unique.
		std::string m_name;
		/// Whether the frame needs to be fully redrawn (geometry recreated).
		bool m_needsRedraw;
		/// The text of this frame that is rendered by TextComponents in the frame's style.
		std::string m_text;
		/// Whether the frame is visibile and thus can be rendered (can be used to hide the frame).
		bool m_visible;
		/// Whether the frame is enabled and thus responds to click events and can receive the input focus.
		bool m_enabled;
		/// Whether the frame is clipped by it's parent frame.
		bool m_clippedByParent;
		/// The frame's position if no or not enough anchor points are set.
		Point m_position;
		/// A container of attached child frames.
		ChildList m_children;
		/// The geometry buffer of this frame.
		GeometryBuffer m_geometryBuffer;
		/// The current size of this frame in pixels.
		Size m_pixelSize = { 200.0f, 96.0f };
		/// The parent frame (or nullptr if there is no parent frame).
		Frame* m_parent;
		/// Window renderer instance.
		std::unique_ptr<FrameRenderer> m_renderer;
		/// A map of anchor points.
		std::map<AnchorPoint, std::unique_ptr<Anchor>> m_anchors;
		/// Whether the layout needs to be recalculated.
		bool m_needsLayout;
		/// The cached absolute frame rect.
		Rect m_absRectCache;
		/// Cached result of the last GetTextHeight() call.
		float m_textHeightCache = 0.0f;
		/// Whether m_textHeightCache holds a valid value (invalidated on text change).
		bool m_textHeightCacheValid = false;
		/// The font the cached text height was computed for.
		const Font* m_textHeightCacheFont = nullptr;
		/// The wrap width the cached text height was computed for.
		float m_textHeightCacheWidth = 0.0f;
		/// The UI scale the cached text height was computed for.
		float m_textHeightCacheScale = 0.0f;
		/// Contains all state imageries of this style by name.
		std::map<std::string, StateImagery> m_stateImageriesByName;
		/// Contains all state imagery sections of this style by name.
		std::map<std::string, ImagerySection> m_sectionsByName;
		/// Event function callbacks by name.
		std::map<std::string, luabind::object, StrCaseIComp> m_eventFunctionsByName;
		/// 
		std::map<std::string, Property, StrCaseIComp> m_propertiesByName;
		/// Whether this frame can receive the input focus on click.
		bool m_focusable;
		/// Sets the font of this frame.
		FontPtr m_font;
		/// User data used by lua.
		luabind::object m_userData{};

		luabind::object m_onLoad{};

		luabind::object m_onUpdate{};

		luabind::object m_onShow{};

		luabind::object m_onHide{};

		luabind::object m_onDrag{};

		luabind::object m_onDrop{};

		uint32 m_flags = 0;

		bool m_loaded = false;

		luabind::object m_onEnterPressed;

		luabind::object m_onTabPressed;

		luabind::object m_onSpacePressed;

		luabind::object m_onEscapePressed;

		luabind::object m_onEnter;

		luabind::object m_onLeave;

		luabind::object m_onTextChanged;

		luabind::object m_onClick;

		luabind::object m_onMouseDown;
		luabind::object m_onMouseUp;
		luabind::object m_onMouseMove;
		luabind::object m_onMouseWheel;

		int32 m_id = 0;

		float m_opacity{ 1.0f };

		/// See SetVisibleWhileUiHidden: -1 = follows the parent, 0 = hidden with the ui, 1 = stays.
		int8 m_visibleWhileUiHidden{ -1 };

		Color m_color { Color::White };

		int32 m_frameLevel{ 0 };

		bool m_clickable = true;

		/// Whether mouse hit testing skips this frame and all its children.
		bool m_mousePassThrough = false;

		bool m_dragEnabled = false;

		bool m_dropEnabled = false;

		bool m_isDragging = false;

		MouseButton m_dragButton{ MouseButton::None };

		Point m_dragStartPosition{ };

		/// Owned named animations keyed by animation name.
		std::map<std::string, std::unique_ptr<FrameAnimation>> m_animations;

	protected:
		scoped_connection_container m_propConnections;
	};


	/// A shared pointer of a frame.
	typedef Frame::Pointer FramePtr;
}
