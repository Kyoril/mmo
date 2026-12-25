// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "frame.h"
#include "frame_mgr.h"
#include "font_mgr.h"
#include "default_renderer.h"

#include "base/macros.h"
#include "log/default_log_levels.h"

#include <algorithm>


namespace mmo
{
	static const char* s_buttonNames[] = { "LEFT", "RIGHT", "MIDDLE", "BUTTON4", "BUTTON5" };

	Frame::Frame(const std::string& type, const std::string& name)
		: m_type(type)
		, m_name(name)
		, m_needsRedraw(true)
		, m_visible(true)
		, m_enabled(true)
		, m_clippedByParent(false)
		, m_parent(nullptr)
		, m_needsLayout(true)
		, m_focusable(false)
	{
		// Register text property for frame
		m_propConnections += AddProperty("ClippedByParent").Changed.connect(this, &Frame::OnClippedByParentChanged);
		m_propConnections += AddProperty("Text").Changed.connect(this, &Frame::OnTextPropertyChanged);
		m_propConnections += AddProperty("Focusable").Changed.connect(this, &Frame::OnFocusablePropertyChanged);
		m_propConnections += AddProperty("Enabled").Changed.connect(this, &Frame::OnEnabledPropertyChanged);
		m_propConnections += AddProperty("Visible").Changed.connect(this, &Frame::OnVisiblePropertyChanged);
		m_propConnections += AddProperty("Font").Changed.connect(this, &Frame::OnFontPropertyChanged);
		m_propConnections += AddProperty("Color").Changed.connect(this, &Frame::OnColorPropertyChanged);
		m_propConnections += AddProperty("Clickable").Changed.connect(this, &Frame::OnClickablePropertyChanged);
		m_propConnections += AddProperty("MousePassThrough", "false").Changed.connect(this, &Frame::OnMousePassThroughPropertyChanged);
		m_propConnections += AddProperty("VisibleWhileUiHidden").Changed.connect(this, &Frame::OnVisibleWhileUiHiddenPropertyChanged);
		m_propConnections += AddProperty("DragEnabled").Changed.connect(this, &Frame::OnDragEnabledPropertyChanged);
		m_propConnections += AddProperty("DropEnabled").Changed.connect(this, &Frame::OnDropEnabledPropertyChanged);
		AddProperty("SoundSet");
	}

	void Frame::CopyScriptHandlers(Frame& other) const
	{
		other.m_onLoad = m_onLoad;
		other.m_onUpdate = m_onUpdate;
		other.m_onEnterPressed = m_onEnterPressed;
		other.m_onTabPressed = m_onTabPressed;
		other.m_onSpacePressed = m_onSpacePressed;
		other.m_onEscapePressed = m_onEscapePressed;
		other.m_onEnter = m_onEnter;
		other.m_onLeave = m_onLeave;
		other.m_onTextChanged = m_onTextChanged;
		other.m_onShow = m_onShow;
		other.m_onHide = m_onHide;
		other.m_onClick = m_onClick;
		other.m_onDrag = m_onDrag;
		other.m_onDrop = m_onDrop;
		other.m_onMouseDown = m_onMouseDown;
		other.m_onMouseUp = m_onMouseUp;
		other.m_onMouseMove = m_onMouseMove;
		other.m_onMouseWheel = m_onMouseWheel;
	}

	void Frame::CopyVisuals(Frame& other) const
	{
		if (this == &other)
		{
			return;
		}

		// Layers reference sections, so discard layers before replacing their storage.
		other.m_stateImageriesByName.clear();
		other.m_sectionsByName.clear();

		// Add section reference
		for (const auto& pair : m_sectionsByName)
		{
			auto& added = (other.m_sectionsByName[pair.first] = pair.second);
			added.SetComponentFrame(other);
		}

		// Add state imagery reference
		for (const auto& pair : m_stateImageriesByName)
		{
			auto& added = (other.m_stateImageriesByName[pair.first] = pair.second);

			added.m_layers.clear();

			for (const auto& layer : pair.second.m_layers)
			{
				FrameLayer newLayer;

				for (const auto& section : layer.m_sections)
				{
					auto* otherSection = other.GetImagerySectionByName(section->GetName());
					if (otherSection)
					{
						newLayer.AddSection(*otherSection);
					}
				}

				added.AddLayer(newLayer);
			}
		}

		other.Invalidate(false);
	}

	void Frame::Copy(Frame & other)
	{
		if (m_renderer)
		{
			// Apply renderer property
			other.SetRenderer(m_renderer->GetName());
		}

		// Apply other properties
		other.m_enabled = m_enabled;
		other.m_visible = m_visible;
		other.m_clippedByParent = m_clippedByParent;
		other.m_pixelSize = m_pixelSize;
		other.m_position = m_position;
		other.m_text = m_text;
		other.m_needsLayout = true;
		other.m_needsRedraw = true;
		other.m_textHeightCacheValid = false;

		CopyScriptHandlers(other);

		other.m_id = m_id;
		other.m_focusable = m_focusable;
		other.m_clickable = m_clickable;
		other.m_mousePassThrough = m_mousePassThrough;
		other.m_opacity = m_opacity;
		other.m_dragEnabled = m_dragEnabled;
		other.m_dropEnabled = m_dropEnabled;
		other.RemoveAllChildren();

		// Set all properties
		for (const auto& pair : m_propertiesByName)
		{
			// It is valid to define new property in xml only to refer to them, so
			// not all properties have to exist on the other frame already.
			auto* otherProp = other.GetProperty(pair.first);
			if (!otherProp)
			{
				// Other property doesn't yet exist, add a new one.
				otherProp = &other.AddProperty(pair.first);
				otherProp->Set(pair.second.GetValue());
			}

			// Apply property value
			otherProp->Set(pair.second.GetValue());
		}

		CopyVisuals(other);

		// Copy all children and their children
		for (const auto& child : m_children)
		{
			// Create a copy of the child frame
			FramePtr copiedChild = FrameManager::Get().Create(child->GetType(), other.GetName() + "_" + child->GetName(), true);
			ASSERT(copiedChild);

			// Copy properties over to child frame
			child->Copy(*copiedChild);

			// Add child copy to the copied frame
			copiedChild->m_parent = &other;
			other.m_children.push_back(copiedChild);

			// Copy anchors
			for (auto& anchor : child->m_anchors)
			{
				auto relativeTo = anchor.second->GetRelativeTo();
				if (relativeTo)
				{
					// Check if other frame is part of our template
					if (relativeTo->IsChildOf(*this))
					{
						relativeTo = other.FindChild(other.GetName() + "_" + relativeTo->GetName());
					}
				}

				copiedChild->SetAnchor(anchor.first, anchor.second->GetRelativePoint(), relativeTo, anchor.second->GetOffset());
			}
		}

		// Build a name mapping from original child names to their cloned names so that
		// animation tracks which target children can be updated to use the new names.
		std::map<std::string, std::string> childNameRemap;
		for (const auto& child : m_children)
		{
			childNameRemap[child->GetName()] = other.GetName() + "_" + child->GetName();
		}

		// Deep-copy all owned animations, remapping child target names.
		for (const auto& [name, anim] : m_animations)
		{
			other.m_animations[name] = anim->Clone(&childNameRemap);
		}
	}

	Property & Frame::AddProperty(const std::string& name, std::string defaultValue)
	{
		// First, see if the property already exists and if so, return a reference on it
		Property* prop = GetProperty(name);
		if (prop)
		{
			// Apply the value for existing property
			prop->Set(defaultValue);
			return *prop;
		}

		// Doesn't exist yet, create it and return the reference
		const auto insertElem = m_propertiesByName.insert(std::make_pair(name, Property(std::move(defaultValue))));
		return insertElem.first->second;
	}

	Property * Frame::GetProperty(const std::string & name)
	{
		const auto propertyIt = m_propertiesByName.find(name);
		if (propertyIt != m_propertiesByName.end())
		{
			return &propertyIt->second;
		}

		return nullptr;
	}

	bool Frame::RemoveProperty(const std::string & name)
	{
		const auto it = m_propertiesByName.find(name);
		if (it != m_propertiesByName.end())
		{
			m_propertiesByName.erase(it);
			return true;
		}

		return false;
	}

	bool Frame::Lua_IsVisible() const
	{
		return IsVisible(false);
	}

	Frame::Pointer Frame::Clone()
	{
		static uint32 s_counter = 0;

		// Duplicate list item and copy attributes over
		auto newFrame = FrameManager::Get().Create(m_type, m_name + "_" + std::to_string(s_counter++), true);
		Copy(*newFrame);

		// Return new frame
		return newFrame;
	}

	void Frame::RegisterEvent(const std::string & name, const luabind::object & fn)
	{
		m_eventFunctionsByName[name] = fn;

		FrameManager::Get().FrameRegisterEvent(shared_from_this(), name);
	}

	void Frame::UnregisterEvent(const std::string & name)
	{
		const auto it = m_eventFunctionsByName.find(name);
		if (it != m_eventFunctionsByName.end())
		{
			m_eventFunctionsByName.erase(it);
		}

		FrameManager::Get().FrameUnregisterEvent(shared_from_this(), name);
	}

	void Frame::SetOnLoad(const luabind::object& fn)
	{
		m_onLoad = fn;
	}

	void Frame::SetOnUpdate(const luabind::object& fn)
	{
		m_onUpdate = fn;
	}

	void Frame::OnLoad()
	{
		if (!m_loaded)
		{
			m_loaded = true;
			RunOnLoadScript();
		}

		for (const auto& child : m_children)
		{
			child->OnLoad();
		}
	}

	void Frame::RunOnLoadScript()
	{
		if (!m_onLoad.is_valid())
		{
			return;
		}

		try
		{
			m_onLoad(this);
		}
		catch (const luabind::error& e)
		{
			ELOG("Error calling " << GetName() << ":OnLoad: " << e.what());
		}
	}

	ImagerySection* Frame::AddImagerySection(ImagerySection& section)
	{
		ASSERT(m_sectionsByName.find(section.GetName()) == m_sectionsByName.end());

		return &(m_sectionsByName[section.GetName()] = section);
	}

	void Frame::RemoveImagerySection(const std::string & name)
	{
		const auto it = m_sectionsByName.find(name);
		ASSERT(it != m_sectionsByName.end());

		// TODO: Removing an imagery section will result in undefined behavior if the section
		// is still referenced by a layer in a state imagery.

		m_sectionsByName.erase(it);
	}

	ImagerySection * Frame::GetImagerySectionByName(const std::string & name) const
	{
		const auto it = m_sectionsByName.find(name);
		return (it == m_sectionsByName.end()) ? nullptr : (ImagerySection*)&it->second;
	}

	void Frame::AddStateImagery(StateImagery& stateImagery)
	{
		ASSERT(m_stateImageriesByName.find(stateImagery.GetName()) == m_stateImageriesByName.end());

		m_stateImageriesByName[stateImagery.GetName()] = stateImagery;
	}

	void Frame::RemoveStateImagery(const std::string & name)
	{
		const auto it = m_stateImageriesByName.find(name);
		ASSERT(it != m_stateImageriesByName.end());

		m_stateImageriesByName.erase(it);
	}

	StateImagery * Frame::GetStateImageryByName(const std::string & name) const
	{
		const auto it = m_stateImageriesByName.find(name);
		return (it == m_stateImageriesByName.end()) ? nullptr : (StateImagery*)&it->second;
	}

	namespace
	{
		/// Removes the last UTF-8 code point from a string (multi-byte aware, so truncation
		/// never leaves a broken byte sequence behind).
		void PopUtf8Char(std::string& text)
		{
			while (!text.empty())
			{
				const auto byte = static_cast<unsigned char>(text.back());
				text.pop_back();

				// Stop once the removed byte was a lead byte (not a continuation byte).
				if ((byte & 0xC0) != 0x80)
				{
					break;
				}
			}
		}
	}

	void Frame::SetTruncatedText(const std::string& text)
	{
		const FontPtr font = GetFont();
		const float maxWidth = GetAbsoluteFrameRect().GetWidth();
		if (!font || maxWidth <= 0.0f)
		{
			SetText(text);
			return;
		}

		// Measure with the same scale the text component renders (and wraps) with.
		const float textScale = FrameManager::Get().GetTextScale();
		if (font->GetTextWidth(text, textScale) <= maxWidth)
		{
			SetText(text);
			return;
		}

		static const std::string ellipsis = "...";

		std::string truncated = text;
		while (!truncated.empty() && font->GetTextWidth(truncated + ellipsis, textScale) > maxWidth)
		{
			PopUtf8Char(truncated);
		}

		// Don't leave a gap between the last word and the ellipsis.
		while (!truncated.empty() && truncated.back() == ' ')
		{
			truncated.pop_back();
		}

		SetText(truncated + ellipsis);
	}

	void Frame::SetText(std::string text)
	{
		if (text == m_text)
		{
			return;
		}

		// Apply new text and invalidate rendering
		m_text = std::move(text);

		// Notify observers (also invalidates the cached text height)
		OnTextChanged();

		// Invalidate
		m_needsRedraw = true;
		m_needsLayout = true;
	}

	bool Frame::IsVisible(bool localOnly) const
	{
		// If this is the root frame or we only care for local visibility setting...
		if (localOnly || m_parent == nullptr || IsRootFrame())
		{
			// ... return local setting
			return m_visible;
		}

		// Return parent frame visibility AND local setting
		return m_parent->IsVisible(localOnly) && m_visible;
	}

	void Frame::SetVisible(bool visible)
	{
		if (m_visible == visible)
		{
			return;
		}

		m_visible = visible;
		VisibilityChanged();

		if (m_visible && IsVisible(false))
		{
			FrameManager::Get().NotifyFrameSound(*this, frame_sound_event::Show);
			OnShow();
		}
		else if (!m_visible)
		{
			// A hidden frame must not keep the keyboard capture, otherwise key events (like enter)
			// would still be routed to it while it is invisible. This also applies when an ancestor
			// of the capturing frame is hidden.
			const auto captureFrame = FrameManager::Get().GetCaptureFrame();
			if (captureFrame && (captureFrame.get() == this || captureFrame->IsChildOf(*this)))
			{
				FrameManager::Get().SetCaptureWindow(nullptr);
			}

			// We were visible locally before, see if parent was visible as well (not just locally) which means we were actually visible and are now no longer visible
			if (m_parent && m_parent->IsVisible(false))
			{
				FrameManager::Get().NotifyFrameSound(*this, frame_sound_event::Hide);
				OnHide();
			}
		}
	}

	String Frame::GetSoundSet() const
	{
		const auto it = m_propertiesByName.find("SoundSet");
		if (it != m_propertiesByName.end() && !it->second.GetValue().empty())
		{
			return it->second.GetValue();
		}

		return GetDefaultSoundSet();
	}

	bool Frame::IsEnabled(bool localOnly) const
	{
		if (!m_enabled)
		{
			return false;
		}

		if (localOnly || m_parent == nullptr || IsRootFrame())
		{
			return m_enabled;
		}

		return m_parent->IsEnabled(localOnly) && m_enabled;
	}

	void Frame::SetEnabled(bool enable)
	{
		if (m_enabled != enable)
		{
			m_enabled = enable;
			m_needsRedraw = true;

			// Release input on disable
			if (!m_enabled)
			{
				ReleaseInput();
			}

			EnabledStateChanged();
		}
	}

	bool Frame::IsRootFrame() const
	{
		FramePtr rootFrame = FrameManager::Get().GetTopFrame();
		if (rootFrame == nullptr)
			return false;

		return (rootFrame.get() == this);
	}

	void Frame::SetRenderer(const std::string & rendererName)
	{
		if (m_renderer != nullptr)
		{
			m_renderer->NotifyFrameDetached();

			m_renderer->m_frame = nullptr;
			m_renderer.reset();
		}

		// Create the frame renderer instance
		m_renderer = FrameManager::Get().CreateRenderer(rendererName);

		// Attach this frame to the renderer instance
		if (m_renderer)
		{
			m_renderer->m_frame = this;
			m_renderer->NotifyFrameAttached();

			m_needsRedraw = true;
		}

		// TODO: Create new renderer instance by name

		// TODO: Register this frame for the new renderer
	}

	bool Frame::IsClippedByParent() const
	{
		return m_clippedByParent;
	}

	void Frame::SetClippedByParent(bool clipped)
	{
		if (m_clippedByParent != clipped)
		{
			m_clippedByParent = clipped;
			m_needsRedraw = true;

			if (m_parent)
			{
				m_parent->Invalidate(false);
			}
		}
	}

	void Frame::SetPosition(const Point & position)
	{
		m_position = position;

		// If this change somehow affects this frame, invalidate it
		if (!AnchorsSatisfyPosition())
		{
			m_needsRedraw = true;
			m_needsLayout = true;
		}
	}

	bool Frame::AnchorsSatisfyXPosition() const
	{
		return
			m_anchors.find(anchor_point::Left) != m_anchors.end() ||
			m_anchors.find(anchor_point::Right) != m_anchors.end() ||
			m_anchors.find(anchor_point::HorizontalCenter) != m_anchors.end();
	}

	bool Frame::AnchorsSatisfyYPosition() const
	{
		return
			m_anchors.find(anchor_point::Top) != m_anchors.end() ||
			m_anchors.find(anchor_point::Bottom) != m_anchors.end() ||
			m_anchors.find(anchor_point::VerticalCenter) != m_anchors.end();
	}

	bool Frame::AnchorsSatisfyWidth() const
	{
		// For this to work, there need to be an anchor set for left and right
		return 
			m_anchors.find(anchor_point::Left) != m_anchors.end() &&
			m_anchors.find(anchor_point::Right) != m_anchors.end();
	}

	bool Frame::AnchorsSatisfyHeight() const
	{
		// For this to work, there need to be an anchor set for left and right
		return
			m_anchors.find(anchor_point::Top) != m_anchors.end() &&
			m_anchors.find(anchor_point::Bottom) != m_anchors.end();
	}

	void Frame::SetAnchor(AnchorPoint point, AnchorPoint relativePoint, Frame::Pointer relativeTo, float offset)
	{
		// Create a new anchor
		m_anchors[point] = std::make_unique<Anchor>(point, relativePoint, relativeTo, offset);

		Invalidate();
	}

	const Anchor* Frame::GetAnchor(AnchorPoint point) const
	{
		const auto it = m_anchors.find(point);
		if (it != m_anchors.end())
		{
			return it->second.get();
		}
		return nullptr;
	}

	Anchor* Frame::GetAnchor(AnchorPoint point)
	{
		const auto it = m_anchors.find(point);
		if (it != m_anchors.end())
		{
			return it->second.get();
		}
		return nullptr;
	}

	void Frame::SetSize(const float width, const float height)
	{
		m_pixelSize = Size(width, height);

		if (!AnchorsSatisfySize())
		{
			Invalidate();	
		}
	}

	void Frame::SetWidth(const float width)
	{
		if (m_pixelSize.width == width)
		{
			return;
		}

		m_pixelSize.width = width;

		// Mark this frame's own layout cache as dirty so GetAbsoluteFrameRect re-computes
		m_needsLayout = true;

		if (!AnchorsSatisfyWidth())
		{
			Invalidate();

			// Invalidate siblings: any sibling may anchor its LEFT/RIGHT to this frame's edge
			if (m_parent)
			{
				for (auto& sibling : m_parent->m_children)
				{
					sibling->Invalidate(true);
				}
			}
		}
	}

	void Frame::SetHeight(const float height)
	{
		if (m_pixelSize.height == height)
		{
			return;
		}

		m_pixelSize.height = height;

		// Mark this frame's own layout cache as dirty
		m_needsLayout = true;

		if (!AnchorsSatisfyHeight())
		{
			Invalidate();

			// Invalidate siblings: any sibling may anchor its TOP/BOTTOM to this frame's edge
			if (m_parent)
			{
				for (auto& sibling : m_parent->m_children)
				{
					sibling->Invalidate(true);
				}
			}
		}
	}

	float Frame::GetWidth() const
	{
		if (!AnchorsSatisfyWidth())
		{
			return m_pixelSize.width;
		}

		return m_absRectCache.GetWidth();
	}

	float Frame::GetHeight() const
	{
		if (!AnchorsSatisfyHeight())
		{
			return m_pixelSize.height;
		}

		return m_absRectCache.GetHeight();
	}

	float Frame::GetTextWidth()
	{
		const FontPtr font = GetFont();
		if (!font)
		{
			return 0.0f;
		}

		return font->GetTextWidth(m_text, 1.0f /*FrameManager::Get().GetUIScale().y*/);
	}

	float Frame::GetTextHeight()
	{
		if (m_text.empty())
		{
			return 0.0f;
		}

		const FontPtr font = GetFont();
		if (!font)
		{
			return 0.0f;
		}

		const Rect rect = GetAbsoluteFrameRect();
		const float width = rect.GetWidth();
		const float scale = FrameManager::Get().GetTextScale();

		// Computing the line count walks every glyph of the text, so cache the result.
		// The height only depends on the text, the resolved font, the wrap width and the
		// UI scale. Text changes invalidate the cache explicitly (see SetText); font,
		// width and scale changes are detected by comparing against the cached inputs.
		if (m_textHeightCacheValid &&
			m_textHeightCacheFont == font.get() &&
			m_textHeightCacheWidth == width &&
			m_textHeightCacheScale == scale)
		{
			return m_textHeightCache;
		}

		const uint32 lineCount = font->GetLineCount(m_text, rect, scale);
		const float result = font->GetHeight() * lineCount;

		m_textHeightCache = result;
		m_textHeightCacheFont = font.get();
		m_textHeightCacheWidth = width;
		m_textHeightCacheScale = scale;
		m_textHeightCacheValid = true;

		return result;
	}

	void Frame::ClearAnchor(AnchorPoint point)
	{
		const auto it = m_anchors.find(point);
		if (it != m_anchors.end())
		{
			m_anchors.erase(it);
			m_needsRedraw = true;
			m_needsLayout = true;
		}
	}

	void Frame::ClearAnchors()
	{
		m_anchors.clear();
		m_needsRedraw = true;
		m_needsLayout = true;
	}

	bool Frame::IsHovered() const
	{
		return this == FrameManager::Get().GetHoveredFrame().get();
	}

	bool Frame::IsMouseClickTarget() const
	{
		const FrameManager& frameManager = FrameManager::Get();
		return this == frameManager.GetClickTargetAt(frameManager.GetMousePosition()).get();
	}

	void Frame::Invalidate(bool includeLayout)
	{
		m_needsRedraw = true;

		for (auto& child : m_children)
		{
			child->Invalidate(includeLayout);
		}

		if (includeLayout)
		{
			m_needsLayout = true;
		}
	}

	Frame::Pointer Frame::GetChildFrameAt(const Point & position, bool allowDisabled)
	{
		return GetChildFrameAt(position, allowDisabled ? FrameHitTest::IncludeDisabled : FrameHitTest::EnabledOnly);
	}

	Frame::Pointer Frame::GetChildFrameAt(const Point& position, const FrameHitTest mode)
	{
		// Iterate through all children
		for (auto childIt = m_children.rbegin(); childIt != m_children.rend(); ++childIt)
		{
			const auto& child = *childIt;

			// Decorative overlays must not obscure interactive siblings, including through children.
			if (child->m_mousePassThrough)
			{
				continue;
			}

			// Check the rectangle
			const Rect childRect = child->GetAbsoluteFrameRect();
			if (!childRect.IsPointInRect(position) || !child->IsVisible())
			{
				continue;
			}

			bool hittable = true;
			switch (mode)
			{
			case FrameHitTest::EnabledOnly:
				hittable = child->IsEnabled();
				break;
			case FrameHitTest::IncludeDisabled:
				hittable = true;
				break;
			case FrameHitTest::Hover:
				hittable = child->IsEnabled() || child->IsClickable();
				break;
			}

			if (hittable)
			{
				return child->GetChildFrameAt(position, mode);
			}
		}

		return shared_from_this();
	}

	void Frame::CaptureInput()
	{
		// Only allow input capture if the frame is in the enabled state, focusable is enabled and
		// the frame is effectively visible (including all of its ancestors) — an invisible frame
		// must never receive keyboard input.
		if (m_enabled && m_focusable && IsVisible(false))
		{
			FrameManager::Get().SetCaptureWindow(shared_from_this());
		}
	}

	void Frame::ReleaseInput()
	{
		// Reset capture frame if it is this frame
		if (FrameManager::Get().GetCaptureFrame().get() == this)
		{
			FrameManager::Get().SetCaptureWindow(nullptr);
		}
	}

	bool Frame::HasInputCaptured() const
	{
		return FrameManager::Get().GetCaptureFrame().get() == this;
	}

	void Frame::InvalidateChildren(bool recursive)
	{
		for (auto& child : m_children)
		{
			child->Invalidate();

			if (recursive)
			{
				child->InvalidateChildren(recursive);
			}
		}
	}

	Size Frame::GetIntrinsicSize()
	{
		Size intrinsicSize;

		// Iterate through all child frames and use their intrinsic sizes as well
		for (auto& child : m_children)
		{
			// Grab the child's intrinsic size value
			auto childIntrinsic = child->GetIntrinsicSize();

			// Take the maximum value of it
			intrinsicSize.width = std::max(childIntrinsic.width, intrinsicSize.width);
			intrinsicSize.height = std::max(childIntrinsic.height, intrinsicSize.height);
		}

		return intrinsicSize;
	}

	void Frame::SetProperty(const std::string& name, const std::string& value)
	{
		Property* prop = GetProperty(name);
		if (prop)
		{
			prop->Set(value);
		}
	}

	const char* Frame::GetPropertyValue(const std::string& name)
	{
		const Property* prop = GetProperty(name);
		if (prop)
		{
			return prop->GetValue().c_str();
		}

		return nullptr;
	}

	std::string Frame::GetHoverUnit()
	{
		const char* unit = GetPropertyValue("HoverUnit");
		return unit ? unit : std::string();
	}

	bool Frame::IsChildOf(Frame& parent) const
	{
		if (m_parent == &parent)
		{
			return true;
		}

		if (m_parent == nullptr)
		{
			return false;
		}

		return m_parent->IsChildOf(parent);
	}

	Frame::Pointer Frame::FindChild(const std::string& name)
	{
		for (auto& child : m_children)
		{
			if (child->GetName() == name)
			{
				return child;
			}

			if (auto found = child->FindChild(name))
			{
				return found;
			}
		}

		return nullptr;
	}

	void Frame::Render(const Rect* inheritedClipRect)
	{
		// If this frame is hidden, we don't have anything to do
		if (!IsVisible())
			return;

		auto& gx = GraphicsDevice::Get();

		// If this is a top level frame, prepare render common render states so that
		// we don't have to care about them in every single child frame or child frame
		// element.
		if (m_parent == nullptr)
		{
			int32 vpW, vpH;
			gx.GetViewport(nullptr, nullptr, &vpW, &vpH);

			gx.SetTopologyType(TopologyType::TriangleList);
			gx.SetBlendMode(BlendMode::Alpha);
			gx.SetTransformMatrix(TransformType::World, Matrix4::Identity);
			gx.SetTransformMatrix(TransformType::View, Matrix4::Identity);
			gx.SetTransformMatrix(TransformType::Projection, gx.MakeOrthographicMatrix(0.0f, 0.0f, static_cast<float>(vpW), static_cast<float>(vpH), 0.0f, 100.0f));
		}

		// Draw self. While the ui is hidden (a cutscene plays), only the frames that asked to stay
		// are drawn; the others still pass the call on, since a frame that stays may be inside them.
		if (!FrameManager::Get().IsUiHidden() || IsVisibleWhileUiHidden())
		{
			DrawSelf();
		}

		// Clip rect applied to clipped children: this frame's rect intersected with any clip rect
		// inherited from ancestors, so nested clipped frames can never draw outside an ancestor's clip area
		Rect childClipRect;
		bool childClipRectComputed = false;

		// Whether a clip rect has been set by this function call to avoid calling ResetClipRect on
		// the graphics library more often than needed
		bool hasClipRectSet = false;

		// Draw children
		for (const auto& child : m_children)
		{
			if (child->IsClippedByParent())
			{
				if (!childClipRectComputed)
				{
					childClipRect = GetAbsoluteFrameRect();
					if (inheritedClipRect)
					{
						childClipRect = childClipRect.GetIntersection(*inheritedClipRect);
					}
					childClipRectComputed = true;
				}

				if (!hasClipRectSet)
				{
					gx.SetClipRect(childClipRect.left, childClipRect.top, childClipRect.right - childClipRect.left, childClipRect.bottom - childClipRect.top);
					hasClipRectSet = true;
				}

				// Render child frame (children of the child inherit the combined clip rect)
				child->Render(&childClipRect);
			}
			else
			{
				if (hasClipRectSet)
				{
					// Restore the inherited clip rect (or clear clipping if there is none)
					if (inheritedClipRect)
					{
						gx.SetClipRect(inheritedClipRect->left, inheritedClipRect->top, inheritedClipRect->right - inheritedClipRect->left, inheritedClipRect->bottom - inheritedClipRect->top);
					}
					else
					{
						gx.ResetClipRect();
					}

					hasClipRectSet = false;
				}

				// Render child frame
				child->Render(inheritedClipRect);
			}
		}

		if (hasClipRectSet)
		{
			// Restore the inherited clip rect (or clear clipping if there is none)
			if (inheritedClipRect)
			{
				gx.SetClipRect(inheritedClipRect->left, inheritedClipRect->top, inheritedClipRect->right - inheritedClipRect->left, inheritedClipRect->bottom - inheritedClipRect->top);
			}
			else
			{
				gx.ResetClipRect();
			}
		}
	}

	void Frame::Update(float elapsed)
	{
		if (!m_visible)
		{
			return;
		}

		// Update all owned animations
		for (auto& [name, anim] : m_animations)
		{
			anim->Update(elapsed, *this);
		}

		// Try to call the renderer's update method if we have a valid renderer
		if (m_renderer != nullptr)
		{
			m_renderer->Update(elapsed);
		}

		if (m_onUpdate.is_valid())
		{
			try
			{
				m_onUpdate(this, elapsed);
			}
			catch(const luabind::error& e)
			{
				ELOG("Error calling OnUpdate: " << e.what());
			}
		}

		// Update child frames
		for (auto& child : m_children)
		{
			child->Update(elapsed);
		}
	}

	void Frame::AddAnimation(std::unique_ptr<FrameAnimation> animation)
	{
		if (!animation)
		{
			return;
		}

		const std::string name = animation->GetName();
		m_animations[name] = std::move(animation);
	}

	FrameAnimation* Frame::GetAnimation(const std::string& name)
	{
		const auto it = m_animations.find(name);
		return it != m_animations.end() ? it->second.get() : nullptr;
	}

	bool Frame::HasAnimation(const std::string& name) const
	{
		return m_animations.find(name) != m_animations.end();
	}

	void Frame::PlayAnimation(const std::string& name)
	{
		const auto it = m_animations.find(name);
		if (it != m_animations.end())
		{
			it->second->Play();
		}
		else
		{
			WLOG("Animation '" << name << "' not found on frame '" << m_name << "'");
		}
	}

	void Frame::StopAnimation(const std::string& name)
	{
		const auto it = m_animations.find(name);
		if (it != m_animations.end())
		{
			it->second->Stop();
		}
	}

	bool Frame::IsAnimationPlaying(const std::string& name) const
	{
		const auto it = m_animations.find(name);
		return it != m_animations.end() && it->second->IsPlaying();
	}

	void Frame::AddChild(const Frame::Pointer frame)
	{
		// We can't add ourself as child frame
		if (frame.get() == this)
		{
			ELOG("Frame can't be it's own child frame!");
			return;
		}

		// Insert before the first sibling with a strictly higher frameLevel so that
		// same-level frames preserve their declaration order (stable sort).
		auto it = m_children.end();
		for (auto jt = m_children.begin(); jt != m_children.end(); ++jt)
		{
			if ((*jt)->m_frameLevel > frame->m_frameLevel)
			{
				it = jt;
				break;
			}
		}
		m_children.insert(it, frame);

		// Register ourself as parent frame
		frame->m_parent = this;

		// A frame that inherits a template already carries the template's OnLoad script here, and
		// while a layout file is parsed this runs before the script files of that layout file have:
		// a function that is not defined yet must only fail this handler, not take the client down.
		// Frame::OnLoad runs the script a second time for frames that are part of the tree when
		// loading ends, so OnLoad handlers have to be safe to run twice.
		frame->RunOnLoadScript();
	}

	void Frame::BringToFront()
	{
		if (!m_parent)
		{
			return;
		}

		auto& siblings = m_parent->m_children;
		const auto self = shared_from_this();
		siblings.erase(std::remove(siblings.begin(), siblings.end(), self), siblings.end());
		// Raise within this layer without covering tooltips or other higher-level overlays.
		const auto position = std::find_if(siblings.begin(), siblings.end(),
			[this](const Pointer& sibling) { return sibling->m_frameLevel > m_frameLevel; });
		siblings.insert(position, self);
	}

	void Frame::SendToBack()
	{
		if (!m_parent)
		{
			return;
		}

		auto& siblings = m_parent->m_children;
		const auto self = shared_from_this();
		siblings.erase(std::remove(siblings.begin(), siblings.end(), self), siblings.end());
		siblings.insert(siblings.begin(), self);
	}

	void Frame::SetFrameLevel(const int32 level)
	{
		if (m_frameLevel == level)
		{
			return;
		}

		m_frameLevel = level;

		if (!m_parent)
		{
			return;
		}

		// Re-insert at the correct sorted position in the parent's child list.
		auto& siblings = m_parent->m_children;
		const auto self = shared_from_this();
		siblings.erase(std::remove(siblings.begin(), siblings.end(), self), siblings.end());

		auto it = siblings.end();
		for (auto jt = siblings.begin(); jt != siblings.end(); ++jt)
		{
			if ((*jt)->m_frameLevel > m_frameLevel)
			{
				it = jt;
				break;
			}
		}
		siblings.insert(it, self);
	}

	void Frame::RemoveAllChildren()
	{
		// Clear children vector
		m_children.clear();

		// Invalidate
		m_needsLayout = true;
		m_needsRedraw = true;
	}

	void Frame::OnKeyUp(const Key key)
	{
		// Tab
		if (key == 9)
		{
			OnTabPressed();
		}
		// Enter
		else if (key == 13)
		{
			OnEnterPressed();
		}
		else if (key == 0x20)
		{
			OnSpacePressed();
		}
		else if (key == 0x1B)
		{
			OnEscapePressed();
		}
	}

	void Frame::OnDrop(const MouseButton button, const Point& position)
	{
		if (m_onDrop.is_valid())
		{
			const char* buttonName = nullptr;
			switch (button)
			{
			case Left:
				buttonName = s_buttonNames[0];
				break;
			case Right:
				buttonName = s_buttonNames[1];
				break;
			case Middle:
				buttonName = s_buttonNames[2];
				break;
			case Button4:
				buttonName = s_buttonNames[3];
				break;
			case Button5:
				buttonName = s_buttonNames[4];
				break;
			}

			m_onDrop(this, buttonName, position);
		}
	}

	void Frame::OnDrag(const MouseButton button, const Point& position)
	{
		if (m_onDrag.is_valid())
		{
			const char* buttonName = nullptr;
			switch (button)
			{
			case Left:
				buttonName = s_buttonNames[0];
				break;
			case Right:
				buttonName = s_buttonNames[1];
				break;
			case Middle:
				buttonName = s_buttonNames[2];
				break;
			case Button4:
				buttonName = s_buttonNames[3];
				break;
			case Button5:
				buttonName = s_buttonNames[4];
				break;
			}

			m_onDrag(this, buttonName, position);
		}
	}

	void Frame::OnTabPressed()
	{
		if (m_onTabPressed.is_valid())
		{
			try 
			{
				m_onTabPressed(this);
			}
			catch (const luabind::error& e)
			{
				ELOG("Error calling " << m_name << ":OnTabPressed: " << e.what());
			}
			abort_emission();
		}
	}

	void Frame::OnEnterPressed()
	{
		if (m_onEnterPressed.is_valid())
		{
			try
			{
				m_onEnterPressed(this);
			}
			catch (const luabind::error& e)
			{
				ELOG("Error calling " << m_name << ":OnEnterPressed: " << e.what());
			}
			abort_emission();
		}
	}

	void Frame::OnSpacePressed()
	{
		if (m_onSpacePressed.is_valid())
		{
			try 
			{
				m_onSpacePressed(this);
			}
			catch (const luabind::error& e)
			{
				ELOG("Error calling " << m_name << ":OnSpacePressed: " << e.what());
			}
			abort_emission();
		}
	}

	void Frame::OnEscapePressed()
	{
		if (m_onEscapePressed.is_valid())
		{
			try
			{
				m_onEscapePressed(this);
			}
			catch (const luabind::error& e)
			{
				ELOG("Error calling " << m_name << ":OnEscapePressed: " << e.what());
			}
			abort_emission();
		}
	}

	void Frame::SetOnDrag(const luabind::object& func)
	{
		m_onDrag = func;

		if (func.is_valid())
		{
			SetDragEnabled(true);
		}
	}

	void Frame::SetOnClick(const luabind::object& func)
	{
		m_onClick = func;

		if (m_onClick)
		{
			m_focusable = true;
		}
	}

	void Frame::SetDragEnabled(const bool enabled)
	{
		SetProperty("DragEnabled", enabled ? "true" : "false");
	}

	void Frame::SetDropEnabled(const bool enabled)
	{
		SetProperty("DropEnabled", enabled ? "true" : "false");
	}

	bool Frame::IsDragEnabled() const
	{
		return m_dragEnabled;
	}

	bool Frame::IsDropEnabled() const
	{
		return m_dropEnabled;
	}

	void Frame::OnShow()
	{
		if (m_onShow)
		{
			try
			{
				m_onShow(this);
			}
			catch (const luabind::error& e)
			{
				ELOG("Error calling " << GetName() << ":OnShow: " << e.what());
			}
		}

		for(const auto& child : m_children)
		{
			child->OnShow();
		}
	}

	void Frame::OnHide()
	{
		if (m_onHide)
		{
			try
			{
				m_onHide(this);
			}
			catch (const luabind::error& e)
			{
				ELOG("Error calling " << GetName() << ":OnHide: " << e.what());
			}
		}

		for (const auto& child : m_children)
		{
			child->OnHide();
		}
	}

	void Frame::OnMouseEnter()
	{
		if (m_onEnter.is_valid() && luabind::type(m_onEnter) == LUA_TFUNCTION)
		{
			try
			{
				m_onEnter(this);
			}
			catch (const luabind::error& e)
			{
				ELOG("Error calling " << GetName() << ":OnEnter: " << e.what());
			}
		}
	}

	void Frame::OnMouseLeave()
	{
		if (m_onLeave.is_valid() && luabind::type(m_onLeave) == LUA_TFUNCTION)
		{
			try
			{
				m_onLeave(this);
			}
			catch (const luabind::error& e)
			{
				ELOG("Error calling " << GetName() << ":OnLeave: " << e.what());
			}
		}
	}

	bool Frame::OnClick(MouseButton button)
	{
		if (m_onClick.is_valid())
		{
			try
			{
				const char* buttonName = nullptr;
				switch(button)
				{
				case Left:
					buttonName = s_buttonNames[0];
					break;
				case Right:
					buttonName = s_buttonNames[1];
					break;
				case Middle:
					buttonName = s_buttonNames[2];
					break;
				case Button4:
					buttonName = s_buttonNames[3];
					break;
				case Button5:
					buttonName = s_buttonNames[4];
					break;
				}

				luabind::object result = m_onClick(this, buttonName);
				
				// Check if the handler returned false (event not consumed)
				if (result.is_valid() && luabind::type(result) == LUA_TBOOLEAN)
				{
					bool consumed = luabind::object_cast<bool>(result);
					Clicked();
					return consumed;
				}
				
				// Handler didn't return a boolean, assume consumed
				Clicked();
				return true;
			}
			catch(const luabind::error& e)
			{
				ELOG("Error calling " << GetName() << ":OnClick: " << e.what());
			}
		}

		// No click handler, don't consume the event
		Clicked();
		return false;
	}

	Rect Frame::GetRelativeFrameRect(const bool withScale)
	{
		// Use the internal size property as the default value
		Size mySize = GetPixelSize();
		if (withScale)
		{
			mySize *= FrameManager::Get().GetUIScaleSize();
		}

		// Return the rectangle with the calculated size
		return Rect(Point(), mySize);
	}

	static void AdjustRectToAnchor(Rect& r, const Rect& parentRect, AnchorPoint p, const Point& offset)
	{
		switch (p)
		{
		case AnchorPoint::Top:
			r.Offset(Point(0.0f, offset.y));
			break;
		case AnchorPoint::Left:
			r.Offset(Point(offset.x, 0.0f));
			break;
		case AnchorPoint::Right:
			r.Offset(Point(
				parentRect.GetWidth() - r.GetWidth() - offset.x,
				0.0f));
			break;
		case AnchorPoint::Bottom:
			r.Offset(Point(
				0.0f,
				parentRect.bottom - r.GetHeight() - offset.y));
			break;

		case AnchorPoint::HorizontalCenter:
			r.Offset(Point(
				parentRect.GetWidth() * 0.5f - r.GetWidth() * 0.5f + offset.x,
				0.0f
			));
			break;

		case AnchorPoint::VerticalCenter:
			r.Offset(Point(
				0.0f,
				parentRect.GetHeight() * 0.5f - r.GetHeight() * 0.5f + offset.y
			));
			break;
		}
	}

	Rect Frame::GetAbsoluteFrameRect()
	{
		// Try to use cached abs rect
		if (!m_needsLayout)
		{
			return m_absRectCache;
		}
		
		// First, obtain the relative frame rect
		m_absRectCache = GetRelativeFrameRect();

		// This rect will contain the absolute parent rectangle
		const Rect parentRect = GetParentRect();
		
		// Add parent rect offset to the relative rect
		m_absRectCache.Offset(parentRect.GetPosition());

		if (!AnchorsSatisfyPosition())
		{
			m_absRectCache.Offset(m_position * FrameManager::Get().GetUIScale());
		}

		// Apply anchor points
		for (const auto& anchor : m_anchors)
		{
			bool hasOpposite = false;

			const AnchorPoint oppositePoint = OppositeAnchorPoint(anchor.first);
			if (oppositePoint != anchor_point::None)
			{
				hasOpposite = m_anchors.find(oppositePoint) != m_anchors.end();
			}

			// Try to use other frame's rectangle if referenced
			Rect anchorParentRect = parentRect;
			if (anchor.second->GetRelativeTo() != nullptr)
			{
				anchorParentRect = anchor.second->GetRelativeTo()->GetAbsoluteFrameRect();
			}

			anchor.second->ApplyToAbsRect(
				m_absRectCache, anchorParentRect, hasOpposite);
		}

		// Move rectangle
		m_needsLayout = false;

		OnAreaChanged(m_absRectCache);

		// Return the current rect
		return m_absRectCache;
	}

	FontPtr Frame::GetFont() const
	{
		if (m_font)
		{
			return m_font;
		}

		if (m_parent)
		{
			return m_parent->GetFont();
		}

		// No font!
		return nullptr;
	}

	float Frame::GetOpacity(bool inherit) const
	{
		if (inherit && m_parent)
		{
			return m_opacity * m_parent->GetOpacity(true);
		}

		return m_opacity;
	}

	void Frame::DrawSelf()
	{
		BufferGeometry();
		QueueGeometry();
	}

	void Frame::BufferGeometry()
	{
		if (m_needsRedraw)
		{
			// dispose of already cached geometry.
			if (!(m_flags & static_cast<uint32>(FrameFlags::ManualResetBuffer)))
			{
				m_geometryBuffer.Reset();
			}

			// Signal rendering started
			RenderingStarted();

			// If there is a renderer created, use it to render this frame, otherwise call the frame's internal
			// PopulateGeometryBuffer virtual method.
			if (m_renderer != nullptr)
			{
				Color color = m_color;
				color.SetAlpha(GetOpacity(true));
				m_renderer->Render(optional<Color>(color));
			}
			else
			{
				PopulateGeometryBuffer();
			}

			// mark ourselves as no longer needed a redraw.
			m_needsRedraw = false;

			// Signal rendering ended
			RenderingEnded();
		}
	}

	void Frame::QueueGeometry()
	{
		// Draw the geometry buffer
		m_geometryBuffer.Draw();
	}

	Rect Frame::GetParentRect()
	{
		Rect parentRect;

		if (m_parent == nullptr)
		{
			// Obtain the current viewport size in pixels in case this 
			int32 vpW, vpH;
			GraphicsDevice::Get().GetViewport(nullptr, nullptr, &vpW, &vpH);

			// No parent frame available, then the screen rect is the parent rect
			parentRect.SetSize(Size(vpW, vpH));
		}
		else
		{
			// Use the absolute frame rect of the parent
			parentRect = m_parent->GetAbsoluteFrameRect();
		}

		return parentRect;
	}

	void Frame::OnTextChanged()
	{
		// Any text mutation routes through here (SetText as well as the in-place
		// edits in TextField), so this is the single point to drop the cached
		// text height.
		m_textHeightCacheValid = false;

		// Invoke the signal
		TextChanged();

		// Notify the lua handler, if any. Note that a handler which changes this frame's text
		// again will re-enter this method, so handlers have to guard against that themselves.
		if (m_onTextChanged.is_valid() && luabind::type(m_onTextChanged) == LUA_TFUNCTION)
		{
			try
			{
				m_onTextChanged(this);
			}
			catch (const luabind::error& e)
			{
				ELOG("Error calling " << m_name << ":OnTextChanged: " << e.what());
			}
		}
	}

	void Frame::OnClippedByParentChanged(const Property& property)
	{
		SetClippedByParent(property.GetBoolValue());
	}

	void Frame::OnTextPropertyChanged(const Property & property)
	{
		SetText(property.GetValue());
	}

	void Frame::OnFocusablePropertyChanged(const Property & property)
	{
		m_focusable = property.GetBoolValue();

		// If this frame is no longer focusable and has input captured, release it
		if (!m_focusable && HasInputCaptured())
		{
			ReleaseInput();
		}
	}

	void Frame::OnEnabledPropertyChanged(const Property & property)
	{
		SetEnabled(property.GetBoolValue());
	}

	void Frame::OnVisiblePropertyChanged(const Property & property)
	{
		SetVisible(property.GetBoolValue());
	}

	void Frame::OnFontPropertyChanged(const Property & property)
	{
		// Reset current font
		m_font.reset();

		// Try to find named font
		auto* fontMap = FrameManager::Get().GetFontMap(property.GetValue());
		if (!fontMap)
		{
			return;
		}

		// Try to load font
		m_font = FontManager::Get().CreateOrRetrieve(fontMap->FontFile, fontMap->Size, fontMap->Outline, fontMap->ShadowX, fontMap->ShadowY);

		// Invalidate
		m_needsRedraw = true;
		m_needsLayout = true;

		// Invalidate all children as they might depend on our font
		InvalidateChildren(true);
	}

	void Frame::OnColorPropertyChanged(const Property& property)
	{
		argb_t argb;

		std::stringstream colorStream;
		colorStream.str(property.GetValue());
		colorStream.clear();
		colorStream >> std::hex >> argb;

		m_color = argb;

		Invalidate(false);
	}

	void Frame::OnClickablePropertyChanged(const Property& property)
	{
		m_clickable = property.GetBoolValue();
	}

	void Frame::OnMousePassThroughPropertyChanged(const Property& property)
	{
		m_mousePassThrough = property.GetBoolValue();
	}

	void Frame::OnVisibleWhileUiHiddenPropertyChanged(const Property& property)
	{
		SetVisibleWhileUiHidden(property.GetBoolValue());
	}

	bool Frame::IsVisibleWhileUiHidden() const
	{
		for (const Frame* frame = this; frame != nullptr; frame = frame->m_parent)
		{
			if (frame->m_visibleWhileUiHidden >= 0)
			{
				return frame->m_visibleWhileUiHidden != 0;
			}
		}

		return false;
	}

	void Frame::OnDragEnabledPropertyChanged(const Property& property)
	{
		m_dragEnabled = property.GetBoolValue();
	}

	void Frame::OnDropEnabledPropertyChanged(const Property& property)
	{
		m_dropEnabled = property.GetBoolValue();
	}

	GeometryBuffer & Frame::GetGeometryBuffer()
	{ 
		return m_geometryBuffer;
	}

	bool Frame::OnMouseDown(MouseButton button, int32 buttons, const Point & position)
	{
		// Capture the input if this frame is focusable
		if (m_focusable)
		{
			CaptureInput();
		}

		if (!m_isDragging)
		{
			m_dragButton = button;
			m_dragStartPosition = position;
		}

		// Simply raise the signal
		MouseDown(MouseEventArgs(buttons, position.x, position.y));

		// If we have an OnMouseDown handler, call it and check the return value
		if (m_onMouseDown.is_valid())
		{
			try
			{
				const luabind::object result = luabind::call_function<luabind::object>(m_onMouseDown, this, static_cast<int32>(button));
				if (result.is_valid() && luabind::type(result) == LUA_TBOOLEAN)
				{
					const bool consumed = luabind::object_cast<bool>(result);
					if (consumed)
					{
						abort_emission();
					}
					return consumed;
				}
			}
			catch (const luabind::error& e)
			{
				ELOG("Error calling OnMouseDown: " << e.what());
			}
		}

		// If we have a click handler but no mouse down handler, consume by default (legacy behavior)
		if (m_onClick.is_valid())
		{
			abort_emission();
			return true;
		}

		// A press which landed on a ui element belongs to the ui even when that element has no
		// handler of its own (e.g. the gap between two action bar buttons). A frame which wants the
		// press to reach the game world instead returns false from its OnMouseDown script, like the
		// world frame does. FrameManager decides what to do with this, as only it knows whether the
		// press hit an actual ui element or just the top frame.
		return true;
	}

	bool Frame::OnMouseUp(MouseButton button, int32 buttons, const Point & position)
	{
		bool consumed = false;

		if (const Rect frame = GetAbsoluteFrameRect(); frame.IsPointInRect(position))
		{
			// Trigger lua clicked event handler if there is any
			consumed = OnClick(button);
		}

		// Simply raise the signal
		MouseUp(MouseEventArgs(buttons, position.x, position.y));
		if (m_onMouseUp.is_valid())
		{
			try
			{
				m_onMouseUp(this, static_cast<int32>(button));
				consumed = true;
			}
			catch (const luabind::error& e)
			{
				ELOG("Error calling OnMouseUp: " << e.what());
			}
		}

		if (m_isDragging)
		{
			FramePtr hovered = FrameManager::Get().GetHoveredFrame();
			if (hovered && hovered->IsEnabled() && hovered->IsDropEnabled())
			{
				hovered->OnDrop(m_dragButton, position);
			}
		}

		m_isDragging = false;
		m_dragButton = MouseButton::None;
		
		if (m_onClick.is_valid())
		{
			abort_emission();
		}
		
		return consumed;
	}

	void Frame::OnMouseMoved(const Point& position, const Point& delta)
	{
		if (m_onMouseMove.is_valid())
		{
			try
			{
				m_onMouseMove(this, position.x, position.y, delta.x, delta.y);
			}
			catch (const luabind::error& e)
			{
				ELOG("Error calling OnMouseMove: " << e.what());
			}
		}

		if (m_isDragging || !IsDragEnabled() || m_dragButton == None)
		{
			return;
		}

		const float dist = position.DistanceTo(m_dragStartPosition);
		if (dist > 16.0f)
		{
			m_isDragging = true;
			OnDrag(m_dragButton, m_dragStartPosition);
		}
	}

	bool Frame::OnMouseWheel(const int32 delta)
	{
		if (!m_onMouseWheel.is_valid())
		{
			return false;
		}

		try
		{
			m_onMouseWheel(this, delta);
			return true;
		}
		catch (const luabind::error& e)
		{
			ELOG("Error calling OnMouseWheel: " << e.what());
		}
		return false;
	}
}
