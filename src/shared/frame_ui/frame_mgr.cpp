// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "frame_mgr.h"
#include "frame_layer.h"
#include "layout_xml_loader.h"
#include "button.h"
#include "textfield.h"
#include "default_renderer.h"
#include "line_frame.h"
#include "stage_backdrop.h"
#include "button_renderer.h"
#include "textfield_renderer.h"

#include "base/macros.h"
#include "log/default_log_levels.h"
#include "assets/asset_registry.h"
#include "xml_handler/xml_attributes.h"

#include <set>
#include <string>
#include <utility>

#include "checkbox_renderer.h"
#include "combo_box.h"
#include "combo_box_renderer.h"
#include "geometry_helper.h"
#include "progress_bar.h"
#include "expat/lib/expat.h"
#include "lua/lua.hpp"

#include "luabind_noboost/luabind/luabind.hpp"
#include "scrolling_message_frame.h"
#include "frame_animation.h"
#include "scroll_bar.h"
#include "thumb.h"
#include "luabind/operator.hpp"


namespace mmo
{
	// Forward declaration for detail methods
	void LoadUIFile(const std::string& filename);


	namespace detail
	{
		// TODO: Implement the s_tocFiles check in the AssetRegistry system somehow?
		// This could be useful to prevent loading files twice which seems like a common
		// thing to do for file loading.

		/// A list of files that have been loaded."
		static std::set<std::string> s_tocFiles;


		/// Subroutine for loading a *.lua file for the frame ui.
		/// @param file A file pointer for reading the file contents.
		/// @param filename Name of the file in case it is needed.
		static void LoadFrameScript(std::unique_ptr<std::istream> file, const std::string& filename)
		{
			ASSERT(file);

			// Load the file contents and execute the file
			std::string contents{ std::istreambuf_iterator<char>(*file), std::istreambuf_iterator<char>() };
			FrameManager::Get().ExecuteLua(contents);
		}


		/// The current xml loader.
		static XmlHandler* s_currentXmlLoader = nullptr;
		/// The current xml indent.
		static int32 s_currentXmlIndent;
		/// A xml handler for loading frame layouts using xml.
		static LayoutXmlLoader s_layoutXmlLoader;



		/// Executed when an element is started.
		static void StartElement(void *userData, const XML_Char *name, const XML_Char **atts)
		{
			// If we don't have a current xml loader
			if (s_currentXmlIndent == 0)
			{
				// No current loader, check for tag names
				if (std::string(name) == "UiLayout")
				{
					// Use the layout xml loader from here on
					s_currentXmlLoader = &s_layoutXmlLoader;
				}
			}
			else if(s_currentXmlLoader != nullptr)
			{
				// Parse attribute map
				XmlAttributes attributeMap;
				while (atts && *atts)
				{
					const std::string key{ *(atts++) };
					if (!*atts) break;

					const std::string value{ *(atts++) };
					attributeMap.Add(key, value);
				}

				// Call StartElement on the current xml loader
				s_currentXmlLoader->ElementStart(name, attributeMap);
			}

			// Increase the indent counter
			s_currentXmlIndent++;
		}

		/// Executed when an event ended.
		static void EndElement(void *userData, const XML_Char *name)
		{
			// Reduce the xml indent counter
			s_currentXmlIndent--;

			// Reset current loader if we reached the root element
			if (s_currentXmlIndent == 0)
			{
				// Hacky?
				if (s_currentXmlLoader == &s_layoutXmlLoader)
				{
					// We load script files after we are done with the layout xml file, so that the xml loader is only
					// processing one entire layout xml file at once.
					s_layoutXmlLoader.LoadScriptFiles();
				}

				s_currentXmlLoader = nullptr;
			}
			else if(s_currentXmlLoader != nullptr)
			{
				// Route to current loader
				s_currentXmlLoader->ElementEnd(name);
			}
		}

		/// Executed whenever there is text. Concurrent text data should be concatenated
		/// if there is no other element in between.
		static void CharacterHandler(void *userData, const XML_Char *s, int len)
		{
			if (len > 0)
			{
				const std::string strContent{ s, (const size_t)len };
				s_layoutXmlLoader.Text(strContent);
			}
		}



		/// Subroutine for loading a *.xml file for the frame ui. An xml file describes frames to
		/// be created, but can also reference script files directly.
		/// @param file A file pointer for reading the file contents.
		/// @param filename Name of the file in case it is needed.
		static void LoadFrameXML(std::unique_ptr<std::istream> file, const std::string& filename)
		{
			if (!file)
			{
				ELOG("Could not load file " << filename << " for reading!");
				return;
			}

			// Set the name of the layout file that is currently processed
			s_layoutXmlLoader.SetFilename(filename);

			// Load file content
			file->seekg(0, std::ios::end);
			const auto fileSize = file->tellg();
			file->seekg(0, std::ios::beg);

			// Allocate buffer
			std::vector<char> buffer;

			if (fileSize <= 0)
			{
				ELOG("Could not read file " << filename << ": File is empty");
				return;
			}

			// Read file content
			buffer.resize(fileSize);
			file->read(buffer.data(), buffer.size());
			
			// Create the xml parser
			XML_Parser parser = XML_ParserCreate(nullptr);

			// A depth counter to account the xml layer depth
			int32 depth = 0;
			XML_SetUserData(parser, &depth);

			// Set the element handler
			XML_SetElementHandler(parser, StartElement, EndElement);
			XML_SetCharacterDataHandler(parser, CharacterHandler);

			// Parse the file contents
			if (XML_Parse(parser, &buffer[0], buffer.size(), XML_TRUE) == XML_STATUS_ERROR)
			{
				ELOG("Xml Error: " << XML_ErrorString(XML_GetErrorCode(parser)) << " - File '" << filename << "', Line " << XML_GetErrorLineNumber(parser));
				XML_ParserFree(parser);
				return;
			}

			XML_ParserFree(parser);
		}

		/// Subroutine for loading a *.toc file for the frame ui. A toc file is a text file which
		/// contains file names (one per line), which are then loaded.
		/// @param file A file pointer for reading the file contents.
		/// @param filename Name of the file in case it is needed.
		static void LoadTOCFile(std::unique_ptr<std::istream> file, const std::string& filename)
		{
			ASSERT(file);

			// Extract the directory of the toc file
			std::filesystem::path p = std::filesystem::path(filename).parent_path();

			// Read each line of the file
			std::string line;
			while (std::getline(*file, line))
			{
				// Remove all occurences of \r character as getline only accounts for \n and on
				// windows, lines might end with \r\n
				size_t index = 0;
				while ((index = line.find('\r', index)) != line.npos)
				{
					line.erase(index, 1);
				}

				// Check for empty lines or comments
				if (line.empty() || line[0] == '#')
					continue;

				// Load the ui file
				LoadUIFile((p / line).lexically_normal().generic_string());
			}
		}

		/// This method checks if the given file name is already flagged as being loaded.
		/// If it isn't loaded, it also flags this filename.
		/// @return true if the file wasn't flagged, so loading can proceed.
		static bool LoadCycleCheck(const std::string& filename)
		{
			// Prevent a load cycle and double load
			if (s_tocFiles.find(filename) != s_tocFiles.end())
				return false;

			// Add to the set
			s_tocFiles.insert(filename);
			return true;
		}
	}


	/// Loads a UI file, which can be one of: *.toc, *.xml or *.lua. The respective file is
	/// then handled properly. The file is loaded using the AssetRegistry system.
	/// @param filename Name of the file to load.
	void LoadUIFile(const std::string& filename)
	{
		if (!detail::LoadCycleCheck(filename))
			return;

		// Extract the file extension in lower case letters
		std::string extension = GetFileExtension(filename);
		std::transform(extension.begin(), extension.end(), extension.begin(), ::tolower);

		// Try to open the file using the asset registry system
		auto file = AssetRegistry::OpenFile(filename);
		if (!file)
		{
			ELOG("Failed to load ui file " << filename << ": File not found!");
			return;
		}

		// Call the respective subroutine depending on the file extension
		if (extension == ".toc")
		{
			detail::LoadTOCFile(std::move(file), filename);
		}
		else if (extension == ".lua")
		{
			detail::LoadFrameScript(std::move(file), filename);
		}
		else if (extension == ".xml")
		{
			detail::LoadFrameXML(std::move(file), filename);
		}
	}

	namespace
	{
		/// Registers factory methods for all the supported default frame renderers.
		static void RegisterDefaultRenderers()
		{
			auto& frameMgr = FrameManager::Get();

			// DefaultRenderer
			frameMgr.RegisterFrameRenderer("DefaultRenderer", [](const std::string& name)
			{
				return std::make_unique<DefaultRenderer>(name);
			});

			// ButtonRenderer
			frameMgr.RegisterFrameRenderer("ButtonRenderer", [](const std::string& name)
			{
				return std::make_unique<ButtonRenderer>(name);
			});

			// CheckboxRenderer
			frameMgr.RegisterFrameRenderer("CheckboxRenderer", [](const std::string& name)
				{
					return std::make_unique<CheckboxRenderer>(name);
				});

			// TextFieldRenderer
			frameMgr.RegisterFrameRenderer("TextFieldRenderer", [](const std::string& name)
			{
				return std::make_unique<TextFieldRenderer>(name);
			});

			// ComboBoxRenderer
			frameMgr.RegisterFrameRenderer("ComboBoxRenderer", [](const std::string& name)
			{
				return std::make_unique<ComboBoxRenderer>(name);
			});
		}
	}

	static std::unique_ptr<FrameManager> s_frameMgr;

	FrameManager::FrameManager(const Localization& localization)
		: m_localization(localization)
	{
	}

	FrameManager& FrameManager::Get()
	{
		ASSERT(s_frameMgr);
		return *s_frameMgr;
	}

	bool FrameManager::IsInitialized()
	{
		return s_frameMgr != nullptr;
	}

	namespace
	{
		const std::string& LuaLocalize(const std::string& id)
		{
			return Localize(FrameManager::Get().GetLocalization(), id);
		}
	}
	
	void FrameManager::SetNativeResolution(const Size& nativeResolution)
	{
		m_nativeResolution = nativeResolution;

		if (m_topFrame)
		{
			m_topFrame->InvalidateChildren();
		}
	}

	void FrameManager::SetCursorIcon(TexturePtr cursorIconTexture, const Size size)
	{
		m_cursorIconTexture = cursorIconTexture;
		m_cursorIconSize = size;

		m_cursorIconBuffer.Reset();
		if (m_cursorIconTexture)
		{
			m_cursorIconBuffer.SetActiveTexture(m_cursorIconTexture);
			GeometryHelper::CreateRect(m_cursorIconBuffer,
				Color::White,
				Rect(0.0f, 0.0f, m_cursorIconSize.width, m_cursorIconSize.height),
				Rect(0.0f, 0.0f, m_cursorIconTexture->GetWidth(), m_cursorIconTexture->GetHeight()),
				m_cursorIconTexture->GetWidth(),
				m_cursorIconTexture->GetHeight());
		}
	}

	void FrameManager::Initialize(lua_State* luaState, const Localization& localization)
	{
		ASSERT(!s_frameMgr);
		s_frameMgr = std::make_unique<FrameManager>(localization);

		// Verify and register lua state
		ASSERT(luaState);
		s_frameMgr->m_luaState = luaState;

		// Expose classes and methods to the lua state
		LUABIND_MODULE(luaState,
			luabind::def("Localize", &LuaLocalize),
			luabind::def("getglobal", &FrameManager::GetGlobal),
			luabind::def<std::function<Point()>>("GetCursorPosition", []()
			{
				// Convert screen coordinates to native resolution coordinates
				// so the position can be used directly with anchor offsets
				const Point mousePos = FrameManager::Get().GetMousePosition();
				const Point uiScale = FrameManager::Get().GetUIScale();
				return Point(mousePos.x / uiScale.x, mousePos.y / uiScale.y);
			}),
			luabind::def<std::function<Point()>>("GetUIScale", []()
			{
				return FrameManager::Get().GetUIScale();
			}),
			luabind::scope(
				luabind::class_<AnchorPoint>("AnchorPoint")
			),

			luabind::scope(
				luabind::class_<ButtonState>("ButtonState")
			),

			luabind::scope(
				luabind::class_<FrameAnimation>("FrameAnimation")
					.def("GetName", &FrameAnimation::GetName)
					.def("GetDuration", &FrameAnimation::GetDuration)
					.def("IsLooping", &FrameAnimation::IsLooping)
					.def("IsPlaying", &FrameAnimation::IsPlaying)
					.def("GetCurrentTime", &FrameAnimation::GetCurrentTime)
					.def("SetOnStart", &FrameAnimation::SetOnStart)
					.def("SetOnFinish", &FrameAnimation::SetOnFinish)
					.def("SetOnStop", &FrameAnimation::SetOnStop)
					.def("SetOnLoop", &FrameAnimation::SetOnLoop)
			),

			luabind::scope(
				luabind::class_<Frame>("Frame")
					.def("SetText", &Frame::SetText)
					.def("SetTruncatedText", &Frame::SetTruncatedText)
					.def("GetText", &Frame::GetText)
					.def("Show", &Frame::Show)
					.def("Hide", &Frame::Hide)
					.def("SetEnabled", &Frame::SetEnabled)
					.def("Enable", &Frame::Enable)
					.def("Disable", &Frame::Disable)
					.def("IsEnabled", &Frame::IsEnabled)
					.def("RegisterEvent", &Frame::RegisterEvent)
					.def("GetName", &Frame::GetName)
					.def("IsHovered", &Frame::IsHovered)
					.def("IsMouseClickTarget", &Frame::IsMouseClickTarget)
					.def("IsVisible", &Frame::Lua_IsVisible)
					.def("RemoveAllChildren", &Frame::RemoveAllChildren)
					.def("Clone", &Frame::Clone)
					.def("CopyVisuals", &Frame::CopyVisuals)
					.def("AddChild", &Frame::AddChild)
					.def("GetChildCount", &Frame::GetChildCount)
					.def("GetChild", &Frame::GetChild)
					.def("GetParent", &Frame::GetParent)
					.def("SetAnchor", &Frame::SetAnchor)
					.def("ClearAnchor", &Frame::ClearAnchor)
					.def("ClearAnchors", &Frame::ClearAnchors)
					.def("SetSize", &Frame::SetSize)
					.def("SetWidth", &Frame::SetWidth)
					.def("SetHeight", &Frame::SetHeight)
					.def("GetWidth", &Frame::GetWidth)
					.def("GetHeight", &Frame::GetHeight)
					.def("GetX", &Frame::GetX)
					.def("GetY", &Frame::GetY)
					.def("GetTextWidth", &Frame::GetTextWidth)
					.def("GetTextHeight", &Frame::GetTextHeight)
					.def("GetRect", &Frame::GetAbsoluteFrameRect)
					.def("CaptureInput", &Frame::CaptureInput)
					.def("HasInputCaptured", &Frame::HasInputCaptured)
					.def("ReleaseInput", &Frame::ReleaseInput)
					.def("SetProperty", &Frame::SetProperty)
					.def("GetProperty", &Frame::GetPropertyValue)
					.property("userData", &Frame::GetUserData, &Frame::SetUserData)
					.property("id", &Frame::GetId, &Frame::SetId)
					.def("SetOnEnterHandler", &Frame::SetOnEnter)
					.def("SetOnLeaveHandler", &Frame::SetOnLeave)
					.def("SetOnTextChangedHandler", &Frame::SetOnTextChanged)
					.def("SetOnDragHandler", &Frame::SetOnDrag)
					.def("SetOnDropHandler", &Frame::SetOnDrop)
					.def("SetOnMouseDownHandler", &Frame::SetOnMouseDown)
					.def("SetOnMouseUpHandler", &Frame::SetOnMouseUp)
					.def("SetOnMouseMoveHandler", &Frame::SetOnMouseMove)
					.def("SetOnMouseWheelHandler", &Frame::SetOnMouseWheel)
					.def("SetOpacity", &Frame::SetOpacity)
					.def("GetOpacity", &Frame::GetOpacity)
					.def("BringToFront", &Frame::BringToFront)
					.def("SendToBack", &Frame::SendToBack)
					.def("SetFrameLevel", &Frame::SetFrameLevel)
					.def("GetFrameLevel", &Frame::GetFrameLevel)
					.def("PlayAnimation", &Frame::PlayAnimation)
					.def("StopAnimation", &Frame::StopAnimation)
					.def("HasAnimation", &Frame::HasAnimation)
					.def("IsAnimationPlaying", &Frame::IsAnimationPlaying)
					.def("GetAnimation", &Frame::GetAnimation)
					.def("__eq", &Frame::IsEqualTo)
			),

			luabind::scope(
				luabind::class_<Button, Frame>("Button")
					.def("IsChecked", &Button::IsChecked)
					.def("SetChecked", &Button::SetChecked)
					.def("IsCheckable", &Button::IsCheckable)
					.def("SetCheckable", &Button::SetCheckable)
					.def("SetClickedHandler", &Button::SetOnClick)
					.def("SetButtonState", &Button::SetButtonState)
					.def("GetButtonState", &Button::GetButtonState)
			),

			luabind::scope(
				luabind::class_<Point>("Point")
				.def(luabind::constructor())
				.def(luabind::constructor<float, float>())
				.def(luabind::constructor<const Point&>())
				.property("x", &Point::x, &Point::x)
				.property("y", &Point::y, &Point::y)
				.def("__eq", &Point::operator==)
			),

			luabind::scope(
				luabind::class_<Rect>("Rect")
					.def(luabind::constructor())
					.def(luabind::constructor<float, float, float, float>())
					.property("bottom", &Rect::bottom, &Rect::bottom)
					.property("left", &Rect::left, &Rect::left)
					.property("top", &Rect::top, &Rect::top)
					.property("right", &Rect::right, &Rect::right)
			),

			luabind::scope(
				luabind::class_<TextField, Frame>("TextField")
					.def("SetAcceptsTab", &TextField::SetAcceptsTab)
					.def("AcceptsTab", &TextField::AcceptsTab)
					.def("SetTextMasked", &TextField::SetTextMasked)
					.def("SetTextAreaOffset", &TextField::SetTextAreaOffset)
					.def("GetTextAreaOffset", &TextField::GetTextAreaOffset)
			),

			luabind::scope(
				luabind::class_<Thumb, Button>("Thumb")
			),

			luabind::scope(
				luabind::class_<ProgressBar, Frame>("ProgressBar")
					.def("SetProgress", &ProgressBar::SetProgress)
					.def("SetProgressInstant", &ProgressBar::SetProgressInstant)
					.def("GetProgress", &ProgressBar::GetProgress)
			),

			luabind::scope(
				luabind::class_<ScrollBar, Frame>("ScrollBar")
				.def("SetMinimum", &ScrollBar::SetMinimumValue)
				.def("SetMaximum", &ScrollBar::SetMaximumValue)
				.def("SetValue", &ScrollBar::SetValue)
				.def("GetValue", &ScrollBar::GetValue)
				.def("GetMinimum", &ScrollBar::GetMinimumValue)
				.def("GetMaximum", &ScrollBar::GetMaximumValue)
				.def("GetStep", &ScrollBar::GetStep)
				.def("SetStep", &ScrollBar::SetStep)
				.def("SetOnValueChangedHandler", &ScrollBar::SetOnValueChangedHandler)
			),

			luabind::scope(
				luabind::class_<ScrollingMessageFrame, Frame>("ScrollingMessageFrame")
					.def("AddMessage", &ScrollingMessageFrame::AddMessage)
					.def("Clear", &ScrollingMessageFrame::Clear)
					.def("ScrollUp", &ScrollingMessageFrame::ScrollUp)
					.def("ScrollDown", &ScrollingMessageFrame::ScrollDown)
					.def("IsAtTop", &ScrollingMessageFrame::IsAtTop)
					.def("IsAtBottom", &ScrollingMessageFrame::IsAtBottom)
					.def("ScrollToTop", &ScrollingMessageFrame::ScrollToTop)
					.def("ScrollToBottom", &ScrollingMessageFrame::ScrollToBottom)
			),

			luabind::scope(
				luabind::class_<ComboBox, Frame>("ComboBox")
					.def("AddItem", &ComboBox::AddItem)
					.def("ClearItems", &ComboBox::ClearItems)
					.def("GetItemCount", &ComboBox::GetItemCount)
					.def("GetItemText", &ComboBox::GetItemText)
					.def("GetItemUserData", &ComboBox::GetItemUserData)
					.def("GetSelectedIndex", &ComboBox::GetSelectedIndex)
					.def("SetSelectedIndex", &ComboBox::SetSelectedIndex)
					.def("GetSelectedText", &ComboBox::GetSelectedText)
					.def("GetSelectedUserData", &ComboBox::GetSelectedUserData)
					.def("IsOpen", &ComboBox::IsOpen)
					.def("Open", &ComboBox::Open)
					.def("Close", &ComboBox::Close)
					.def("Toggle", &ComboBox::Toggle)
					.def("SetPopupFrame", &ComboBox::SetPopupFrame)
					.def("SetOnDismissHandler", &ComboBox::SetOnDismissHandler)
					.def("SetOnClickedHandler", &ComboBox::SetOnClickedHandler)
					.def("SetOnSelectionChanged", &ComboBox::SetOnSelectionChanged)
					.def("SetItemColor", &ComboBox::SetItemColor)
					.def("SetMaxDropHeight", &ComboBox::SetMaxDropHeight)
					.def("GetMaxDropHeight", &ComboBox::GetMaxDropHeight)
			)
		);

		// Manually set enum constants as global variables in Lua to preserve API
		luabind::globals(luaState)["AnchorPoint"] = luabind::newtable(luaState);
		luabind::globals(luaState)["AnchorPoint"]["NONE"] = 0;
		luabind::globals(luaState)["AnchorPoint"]["TOP"] = 1;
		luabind::globals(luaState)["AnchorPoint"]["RIGHT"] = 2;
		luabind::globals(luaState)["AnchorPoint"]["BOTTOM"] = 3;
		luabind::globals(luaState)["AnchorPoint"]["LEFT"] = 4;
		luabind::globals(luaState)["AnchorPoint"]["H_CENTER"] = 5;
		luabind::globals(luaState)["AnchorPoint"]["V_CENTER"] = 6;

		luabind::globals(luaState)["ButtonState"] = luabind::newtable(luaState);
		luabind::globals(luaState)["ButtonState"]["NORMAL"] = 0;
		luabind::globals(luaState)["ButtonState"]["HOVERED"] = 1;
		luabind::globals(luaState)["ButtonState"]["PUSHED"] = 2;
	
		// Register default frame renderer factory methods
		RegisterDefaultRenderers();

		// Register frame factories
		s_frameMgr->RegisterFrameFactory("Frame", [](const std::string& name) -> FramePtr { return std::make_shared<Frame>("Frame", name); });
		s_frameMgr->RegisterFrameFactory(LineFrame::Type, [](const std::string& name) -> FramePtr { return std::make_shared<LineFrame>(LineFrame::Type, name); });
		s_frameMgr->RegisterFrameFactory(StageBackdrop::Type, [](const std::string& name) -> FramePtr { return std::make_shared<StageBackdrop>(StageBackdrop::Type, name); });
		s_frameMgr->RegisterFrameFactory("Button", [](const std::string& name) -> FramePtr { return std::make_shared<Button>(Button::Type, name); });
		s_frameMgr->RegisterFrameFactory("Thumb", [](const std::string& name) -> FramePtr { return std::make_shared<Thumb>("Thumb", name); });
		s_frameMgr->RegisterFrameFactory("ScrollBar", [](const std::string& name) -> FramePtr { return std::make_shared<ScrollBar>("ScrollBar", name); });
		s_frameMgr->RegisterFrameFactory("TextField", [](const std::string& name) -> FramePtr { return std::make_shared<TextField>("TextField", name); });
		s_frameMgr->RegisterFrameFactory("ProgressBar", [](const std::string& name) -> FramePtr { return std::make_shared<ProgressBar>("ProgressBar", name); });
		s_frameMgr->RegisterFrameFactory("ScrollingMessageFrame", [](const std::string& name) -> FramePtr { return std::make_shared<ScrollingMessageFrame>("ScrollingMessageFrame", name); });
		s_frameMgr->RegisterFrameFactory("ComboBox", [](const std::string& name) -> FramePtr { return std::make_shared<ComboBox>(ComboBox::Type, name); });

		// Load localization
		localization.AddToLuaScript(s_frameMgr->m_luaState);
	}

	void FrameManager::Destroy()
	{
		s_frameMgr.reset();
	}
	
	void FrameManager::LoadUIFile(const std::string& filename)
	{
		// Clear all loaded toc files
		detail::s_tocFiles.clear();

		// Load UI file
		m_loadingUi = true;
		mmo::LoadUIFile(filename);
		m_topFrame->OnLoad();
		m_loadingUi = false;
	}

	void FrameManager::NotifyFrameSound(const Frame& frame, const FrameSoundEvent event)
	{
		if (m_loadingUi || (m_uiHidden && !frame.IsVisibleWhileUiHidden()))
		{
			return;
		}

		if ((event == frame_sound_event::Hover || event == frame_sound_event::HoverEnd)
			&& (!frame.IsEnabled(false) || !frame.IsVisible(false)))
		{
			return;
		}

		const String soundSet = frame.GetSoundSet();
		if (soundSet.empty() || _stricmp(soundSet.c_str(), "None") == 0)
		{
			return;
		}

		FrameSound(soundSet, event);
	}

	void FrameManager::RegisterFrameRenderer(const std::string& name, RendererFactory factory)
	{
		ASSERT(m_rendererFactories.find(name) == m_rendererFactories.end());
		m_rendererFactories[name] = std::move(factory);
	}

	void FrameManager::RemoveFrameRenderer(const std::string & name)
	{
		const auto it = m_rendererFactories.find(name);
		if (it != m_rendererFactories.end())
		{
			m_rendererFactories.erase(it);
		}
	}

	luabind::object FrameManager::CompileFunction(const std::string& name, const std::string& function)
	{
		if (luaL_loadbuffer(m_luaState, function.c_str(), function.size(), name.c_str()))
		{
			const String compileError = lua_tostring(m_luaState, -1);
			lua_pop(m_luaState, 1);
			ELOG("Error compiling function " << name << ": " << compileError);
			return {};
		}

		if (lua_pcall(m_luaState, 0, LUA_MULTRET, 0) == 0)
		{
			luabind::object result = luabind::object(luabind::from_stack(m_luaState, -1));
			return result;
		}

		const String executeError = lua_tostring(m_luaState, -1);
		lua_pop(m_luaState, 1);
		ELOG("Error compiling function " << name << ": " << executeError);
		return {};
	}

	std::unique_ptr<FrameRenderer> FrameManager::CreateRenderer(const std::string & name)
	{
		// Try to find the renderer factory by name
		const auto it = m_rendererFactories.find(name);
		if (it == m_rendererFactories.end())
		{
			WLOG("Unable to find frame renderer named '" << name << "'!");
			return nullptr;
		}

		// Execute the factory method and return the result
		return it->second(name);
	}

	FramePtr FrameManager::Create(const std::string& type, const std::string& name, bool isCopy)
	{
		if (!name.empty())
		{
			const auto it = m_framesByName.find(name);
			if (it != m_framesByName.end())
			{
				return nullptr;
			}
		}

		// Retrieve the frame factory by type
		const auto factoryIt = m_frameFactories.find(type);
		if (factoryIt == m_frameFactories.end())
		{
			ELOG("Can not create a frame of type " << type);
			return nullptr;
		}

		// Create the new frame using the frame factory
		auto newFrame = factoryIt->second(name);

		if (!name.empty())
		{
			m_framesByName[name] = newFrame;

			// Expose global variable
			auto globals = luabind::globals(m_luaState);

			// HACK
			if (type == "Button")
			{
				globals[name.c_str()] = std::static_pointer_cast<Button>(newFrame).get();
			}
			else
			{
				globals[name.c_str()] = newFrame.get();
			}
		}

		return newFrame;
	}

	FramePtr FrameManager::CreateOrRetrieve(const std::string& type, const std::string& name)
	{
		auto it = m_framesByName.find(name);
		if (it != m_framesByName.end())
		{
			return it->second;
		}

		// Retrieve the frame factory by type
		const auto factoryIt = m_frameFactories.find(type);
		if (factoryIt == m_frameFactories.end())
		{
			ELOG("Can not create a frame of type " << type);
			return nullptr;
		}

		auto newFrame = factoryIt->second(name);
		m_framesByName[name] = newFrame;

		return newFrame;
	}

	FramePtr FrameManager::Find(const std::string & name)
	{
		const auto it = m_framesByName.find(name);
		if (it != m_framesByName.end())
		{
			return it->second;
		}

		return nullptr;
	}

	void FrameManager::SetTopFrame(const FramePtr& topFrame)
	{
		if (topFrame == m_topFrame)
		{
			return;
		}

		ResetTopFrame();
		m_topFrame = topFrame;

		if (m_topFrame)
		{
			m_framesByName[m_topFrame->GetName()] = m_topFrame;
		}
	}

	void FrameManager::ResetTopFrame()
	{
		m_eventFrames.clear();
		m_fontMaps.clear();
		m_hoverFrame = nullptr;
		m_inputCapture = nullptr;
		m_mouseDownFrames.clear();
		m_consumedPressButtons = 0;
		m_framesByName.clear();
		m_pressedKeys.clear();
		m_inputCapture.reset();
		m_activeComboBox.reset();

		m_topFrame.reset();
	}

	void FrameManager::Draw()
	{
		// Disable depth test & write
		GraphicsDevice::Get().SetDepthEnabled(false);
		GraphicsDevice::Get().SetDepthWriteEnabled(false);
		GraphicsDevice::Get().SetFaceCullMode(FaceCullMode::None);

		// Render top frame if there is any
		if (m_topFrame != nullptr)
		{
			m_topFrame->Render();
		}

		// What the cursor carries is part of the ui and hidden with it
		if (m_cursorIconTexture && !m_uiHidden)
		{
			// Ensure the cursor icon is drawn at the cursor location
			const Matrix4 world = Matrix4::GetTrans(m_mousePos.x, m_mousePos.y, 0.0f) * Matrix4::GetScale(m_uiScale.x, m_uiScale.y, 1.0f);
			GraphicsDevice::Get().SetTransformMatrix(World, world);
			m_cursorIconBuffer.Draw();
		}
	}

	void FrameManager::Update(float elapsedSeconds)
	{
		// The ui replaces frames underneath a resting cursor (the inventory rebuilds its slot
		// buttons whenever the equipment changes, for example), so the hovered frame has to be
		// resolved anew every frame and not only when the cursor moved. Otherwise the destroyed
		// frame stays hovered: it never gets its leave event, and the frame which took its place
		// never gets its enter event, leaving e.g. the previous item's tooltip on screen.
		UpdateHoveredFrame();

		if (m_topFrame)
		{
			m_topFrame->Update(elapsedSeconds);
		}
	}

	void FrameManager::UpdateHoveredFrame()
	{
		// Before the first cursor movement the cursor position is simply unknown, and resolving
		// hover for the default position would enter whatever sits in the top left corner.
		if (m_topFrame == nullptr || !m_mousePosKnown)
		{
			return;
		}

		// Hover tracking (enter / leave, tooltips, IsHovered) also includes disabled frames that are
		// clickable, so that e.g. a locked button can still show a tooltip explaining why it is locked.
		// Disabled, non-clickable frames stay transparent so hover lands on their parent (nameplates).
		FramePtr hoverFrame = m_uiHidden ? nullptr : m_topFrame->GetChildFrameAt(m_mousePos, FrameHitTest::Hover);
		if (hoverFrame == m_hoverFrame)
		{
			return;
		}

		auto prevFrame = m_hoverFrame;
		m_hoverFrame = std::move(hoverFrame);

		if (prevFrame)
		{
			prevFrame->OnMouseLeave();
		}

		if (m_hoverFrame)
		{
			m_hoverFrame->OnMouseEnter();
		}

		// Invalidate the old hover frame if there was any
		if (prevFrame)
		{
			prevFrame->Invalidate(false);
		}

		// Invalidate the new hover frame if there is any
		if (m_hoverFrame)
		{
			m_hoverFrame->Invalidate(false);
		}
	}

	void FrameManager::NotifyMouseMoved(const Point & position)
	{
		// TODO: Determine the currently hovered frame and set it as the 
		// hovered frame.

		// Only works if we have a top frame
		if (m_topFrame == nullptr)
		{
			return;
		}

		const Point delta = position - m_mousePos;
		m_mousePos = position;
		m_mousePosKnown = true;

		// Notify every frame that currently has a mouse button held down, even when the cursor has moved
		// off it. This lets a frame implement click-drag interactions (e.g. canvas panning) with any
		// mouse button, not just the left one.
		for (const auto& [button, downFrame] : m_mouseDownFrames)
		{
			if (downFrame)
			{
				downFrame->OnMouseMoved(m_mousePos, delta);
			}
		}

		// Find the deepest enabled frame for the given point. It receives the mouse moved events.
		const FramePtr enabledFrame = m_topFrame->GetChildFrameAt(position, false);

		// Trigger mouse moved events, skipping any frame already notified above as a pressed frame.
		Frame* frame = enabledFrame.get();
		while (frame)
		{
			bool alreadyNotified = false;
			for (const auto& [button, downFrame] : m_mouseDownFrames)
			{
				if (downFrame.get() == frame)
				{
					alreadyNotified = true;
					break;
				}
			}

			if (!alreadyNotified)
			{
				frame->OnMouseMoved(m_mousePos, delta);
			}
			frame = frame->GetParent();
		}

		UpdateHoveredFrame();
	}

	bool FrameManager::NotifyMouseDown(MouseButton button, const Point & position)
	{
		bool consumed = false;

		// Every press decides anew whether the ui owns this button, so a release which never
		// arrived (e.g. because the window lost focus) can not swallow a later world click.
		m_consumedPressButtons &= ~static_cast<int32>(button);

		// A hidden ui cannot be clicked
		if (m_uiHidden)
		{
			return false;
		}

		if (const auto activeCombo = m_activeComboBox.lock())
		{
			// Determine whether the click is inside the ComboBox widget itself or its popup frame.
			const bool insideCombo = activeCombo->GetAbsoluteFrameRect().IsPointInRect(position);

			bool insidePopup = false;
			if (const auto popup = activeCombo->GetPopupFrame())
			{
				insidePopup = popup->IsVisible() && popup->GetAbsoluteFrameRect().IsPointInRect(position);
			}

			if (!insideCombo && !insidePopup)
			{
				// Click is outside both — dismiss the combo and consume the click so it does
				// not bleed through to the game world.
				activeCombo->Dismiss();
				return true;
			}

			if (insidePopup && !insideCombo)
			{
				// Click landed inside the popup: clear the tracking so the normal path handles
				// it (popup item click fires, which will call Close() via Lua).
				m_activeComboBox.reset();
			}
		}

		if (const FramePtr clickableFrame = GetClickTargetAt(position))
		{
			m_mouseDownFrames[button] = clickableFrame;
			m_pressedButtons |= static_cast<int32>(button);
			const bool handled = clickableFrame->OnMouseDown(button, m_pressedButtons, position);

			// The ui swallows a press which landed on one of its elements, so the game world
			// never acts on it as well (which would clear the player's target). A press on the
			// top frame means there was no ui element under the cursor, and a frame which
			// declines the press (the world frame) wants it to reach the game world.
			consumed = handled && clickableFrame.get() != m_topFrame.get();
			if (consumed)
			{
				m_consumedPressButtons |= static_cast<int32>(button);
				abort_emission();
			}
		}

		return consumed;
	}

	FramePtr FrameManager::GetClickTargetAt(const Point& position) const
	{
		// Only works if we have a top frame
		if (m_topFrame == nullptr)
		{
			return nullptr;
		}

		// Find the child frame at the given position (this may also return the top frame itself).
		const auto targetFrame = m_topFrame->GetChildFrameAt(position, true);
		if (targetFrame == nullptr)
		{
			return nullptr;
		}

		Frame* clickableFrame = targetFrame.get();
		while (clickableFrame && !clickableFrame->IsClickable())
		{
			clickableFrame = clickableFrame->GetParent();
		}

		if (clickableFrame && clickableFrame->IsClickable() && clickableFrame->IsEnabled(false))
		{
			return clickableFrame->shared_from_this();
		}

		return nullptr;
	}

	bool FrameManager::NotifyMouseUp(MouseButton button, const Point & position)
	{
		bool consumed = false;

		// The release belongs to whoever got the press: a click whose press was swallowed by the ui
		// must not act on the game world when the button comes back up either.
		const bool pressConsumed = (m_consumedPressButtons & static_cast<int32>(button)) != 0;
		m_consumedPressButtons &= ~static_cast<int32>(button);

		if (m_uiHidden)
		{
			return false;
		}

		// For mouse button up, we want to notify the same frame that received the corresponding
		// MouseDown event, even if the new position doesn't hit the old frame. This is done so
		// that the old frame can correctly update it's state.
		const auto it = m_mouseDownFrames.find(button);
		if (it != m_mouseDownFrames.end())
		{
			m_pressedButtons &= ~static_cast<int32>(button);
			if (it->second)
			{
				consumed = it->second->OnMouseUp(button, m_pressedButtons, position);

				if (button == Left && it->second->IsHovered() && !it->second->GetAbsoluteFrameRect().IsPointInRect(position))
				{
					it->second->OnMouseLeave();
				}

				m_mouseDownFrames.erase(it);
			}
		}

		if (pressConsumed)
		{
			abort_emission();
			consumed = true;
		}

		return consumed;
	}

	bool FrameManager::NotifyMouseWheel(const int32 delta)
	{
		if (m_uiHidden)
		{
			return false;
		}

		// Route the wheel to an open combo box popup if the cursor is hovering over it.
		if (const auto activeCombo = m_activeComboBox.lock())
		{
			if (const auto popup = activeCombo->GetPopupFrame())
			{
				if (popup->IsVisible() && popup->GetAbsoluteFrameRect().IsPointInRect(m_mousePos))
				{
					return activeCombo->OnPopupMouseWheel(delta);
				}
			}
		}

		// Otherwise dispatch to the deepest enabled frame under the cursor (disabled frames can be
		// hovered, but never receive input) and let the event bubble up the parent chain until a
		// frame consumes it (e.g. a ScrollingMessageFrame scrolling its contents).
		if (!m_topFrame)
		{
			return false;
		}

		const FramePtr wheelFrame = m_topFrame->GetChildFrameAt(m_mousePos, false);
		Frame* frame = wheelFrame.get();
		while (frame)
		{
			if (frame->OnMouseWheel(delta))
			{
				return true;
			}

			frame = frame->GetParent();
		}

		return false;
	}

	void FrameManager::NotifyKeyDown(Key key)
	{
		m_pressedKeys.insert(key);

		// We need an active input capture to handle key down events
		if (!m_inputCapture || m_uiHidden)
		{
			return;
		}

		// Forward the event
		m_inputCapture->OnKeyDown(key);
	}

	void FrameManager::NotifyKeyChar(uint16 codepoint)
	{
		// We need an active input capture to handle key up events
		if (!m_inputCapture || m_uiHidden)
		{
			return;
		}

		// Forward the event
		m_inputCapture->OnKeyChar(codepoint);
	}

	void FrameManager::NotifyKeyUp(Key key)
	{
		m_pressedKeys.erase(key);

		// We need an active input capture to handle key up events
		if (!m_inputCapture || m_uiHidden)
		{
			return;
		}

		// Forward the event
		m_inputCapture->OnKeyUp(key);
	}

	bool FrameManager::IsKeyDown(Key key) const
	{
		return m_pressedKeys.find(key) != m_pressedKeys.end();
	}

	void FrameManager::NotifyScreenSizeChanged(float width, float height)
	{
		m_uiScale = Point(width / m_nativeResolution.width, height / m_nativeResolution.height);
	}

	void FrameManager::ExecuteLua(const std::string & code)
	{
		ASSERT(m_luaState);

		if (luaL_dostring(m_luaState, code.c_str()))
		{
			std::string errMsg = lua_tostring(m_luaState, -1);
			ELOG("Lua Error: " << errMsg);
		}
	}

	void FrameManager::SetActiveComboBox(std::shared_ptr<ComboBox> combo)
	{
		m_activeComboBox = combo;
	}

	void FrameManager::ClearActiveComboBox(const ComboBox* combo)
	{
		if (m_activeComboBox.lock().get() == combo)
		{
			m_activeComboBox.reset();
		}
	}

	void FrameManager::SetUiHidden(const bool hidden)
	{
		if (m_uiHidden == hidden)
		{
			return;
		}

		m_uiHidden = hidden;

		if (hidden)
		{
			// A text field that was being typed into must not keep swallowing the keyboard
			SetCaptureWindow(nullptr);
		}

		// Leaves the hovered frame when hiding, finds the one under the cursor again when showing
		UpdateHoveredFrame();
	}

	void FrameManager::SetCaptureWindow(FramePtr capture)
	{
		// Notify the previous input capture frame that it no longer captures the input
		if (m_inputCapture)
		{
			m_inputCapture->OnInputReleased();
			m_inputCapture = nullptr;
		}

		// Set the new input capture frame
		m_inputCapture = std::move(capture);

		// Notify the new one if there is any
		if (m_inputCapture)
		{
			m_inputCapture->OnInputCaptured();
		}
	}

	void FrameManager::FrameRegisterEvent(FramePtr frame, const std::string & eventName)
	{
		// A frame registering the same event again only replaces its handler (Frame::RegisterEvent);
		// listing it twice would fire that handler twice per event.
		auto& frames = m_eventFrames[eventName];
		for (const auto& weakFrame : frames)
		{
			if (const auto strongFrame = weakFrame.lock(); strongFrame.get() == frame.get())
			{
				return;
			}
		}

		frames.emplace_back(std::move(frame));
	}

	void FrameManager::FrameUnregisterEvent(FramePtr frame, const std::string & eventName)
	{
		auto it = m_eventFrames.find(eventName);
		if (it != m_eventFrames.end())
		{
			for (auto frameIt = it->second.begin(); frameIt != it->second.end();)
			{
				auto strongFrame = frameIt->lock();
				if (!strongFrame)
				{
					frameIt = it->second.erase(frameIt);
					continue;
				}

				if (strongFrame.get() == frame.get())
				{
					frameIt = it->second.erase(frameIt);
					return;
				}
				
				frameIt++;
			}
		}
	}

	luabind::object FrameManager::GetGlobal(const std::string& name)
	{
		return luabind::globals(FrameManager::Get().m_luaState)[name];
	}

	void FrameManager::RegisterFrameFactory(const std::string & elementName, FrameFactory factory)
	{
		const auto it = m_frameFactories.find(elementName);
		FATAL(it == m_frameFactories.end(), "Frame factory already registered!");

		// Register factory
		m_frameFactories[elementName] = std::move(factory);
	}

	void FrameManager::UnregisterFrameFactory(const std::string & elementName)
	{
		auto it = m_frameFactories.find(elementName);
		if (it != m_frameFactories.end())
		{
			m_frameFactories.erase(it);
		}
	}

	void FrameManager::ClearFrameFactories()
	{
		m_frameFactories.clear();
	}

	void FrameManager::AddFontMap(std::string name, FrameManager::FontMap map)
	{
		m_fontMaps.emplace(std::make_pair(std::move(name), std::move(map)));
	}

	void FrameManager::RemoveFontMap(const std::string & name)
	{
		const auto it = m_fontMaps.find(name);
		if (it != m_fontMaps.end())
		{
			m_fontMaps.erase(it);
		}
	}

	FrameManager::FontMap * FrameManager::GetFontMap(const std::string & name)
	{
		const auto it = m_fontMaps.find(name);
		if (it != m_fontMaps.end())
		{
			return &it->second;
		}

		return nullptr;
	}


}
