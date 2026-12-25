// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "console.h"
#include "console_commands.h"
#include "console_var.h"
#include "login_account_memory.h"
#include "event_loop.h"
#include "platform.h"
#include "screen.h"
#include "startup_error.h"

#include "base/assign_on_exit.h"
#include "base/system_locale.h"
#include "frame_ui/font_mgr.h"
#include "frame_ui/frame_mgr.h"
#include "frame_ui/geometry_buffer.h"
#include "frame_ui/text_wrap.h"
#include "graphics/graphics_device.h"
#include "graphics/global_shader_parameters.h"
#include "log/default_log_levels.h"

#include "assets/asset_registry.h"

#include <algorithm>
#include <mutex>
#include <sstream>
#include <iomanip>

#include "loading_screen.h"
#include "base/profiler.h"


namespace mmo
{
	ConsoleVar* s_lastRealmVar = nullptr;

	struct ConsoleLogEntry final
	{
		argb_t color;
		std::string message;
	};

	// Static private variables

	/// Map of case insensitive registered console commands.
	std::map<std::string, Console::ConsoleCommand, StrCaseIComp> Console::s_consoleCommands;
	/// Am event that listens for KeyDown events from the event loop to handle console input.
	static scoped_connection_container s_consoleKeyEvents;
	/// Whether the console window is currently visible on screen or not.
	static bool s_consoleVisible = false;
	/// The current height of the console window in pixels, counted from the top edge.
	static int32 s_consoleWindowHeight = 210;
	/// The last viewport width in pixels. Used to detect size changes.
	static int32 s_lastViewportWidth = 0;
	/// The last viewport height in pixels. Used to detect size changes.
	static int32 s_lastViewportHeight = 0;
	/// Scroll offset of the console text in lines.
	static int32 s_consoleScrollOffset = 0;
	/// Width in pixels at which console text lines are wrapped.
	static float s_consoleWrapWidth = 0.0f;
	/// Reference to the layer that has been registered for rendering the client console.
	static ScreenLayerIt s_consoleLayer;
	/// A vertex buffer that is used to render the console geometry (except the text).
	static VertexBufferPtr s_consoleVertBuf;
	/// Index buffer that is used to render the console vertex buffer geometry more efficiently.
	static IndexBufferPtr s_consoleIndBuf;
	/// The font that is used to render the console text.
	static FontPtr s_consoleFont;
	/// A geometry buffer which is populated by the console font's draw commands and then used to
	/// actually draw the console text on screen.
	static std::unique_ptr<GeometryBuffer> s_consoleTextGeom;
	/// A separate geometry buffer for the performance overlay, so it doesn't conflict with console text.
	static std::unique_ptr<GeometryBuffer> s_perfTextGeom;
	/// A flag that indicates that the console text needs to be redrawn. Set on scrolling and text
	/// change events currently.
	static bool s_consoleTextDirty = true;
	/// A list of all console text lines. The list contents are clamped.
	static std::list<ConsoleLogEntry> s_consoleLog;
	/// A mutex to support adding console text lines in a multi threaded environment.
	static std::mutex s_consoleLogMutex;
	/// A connection that binds a function which displays the content of the LOG macros in the console.
	static scoped_connection s_consoleLogConn;

	static std::vector<std::string> s_commandHistory;

	static int32_t s_commandHistoryIndex = 0;

	static std::string s_consoleInput;

	static scoped_connection s_perfChanged;

	static scoped_connection s_vsyncChanged;

	static scoped_connection s_anisotropyChanged;

	/// Connections applying gxWindow, gxMonitor and gxResolution to the game window.
	static scoped_connection_container s_displayModeChanged;

	/// Connection which keeps the remembered account name in sync with the rememberAccountName
	/// setting, so that switching the option off erases the stored name right away.
	static scoped_connection s_rememberAccountNameChanged;

	/// True if no config file provided a resolution, i.e. the game runs for the first time.
	static bool s_firstLaunch = false;

	namespace
	{
		ConsoleVar* s_dataPathCVar = nullptr;

		/// An asset the client cannot boot without. Used as the marker that tells a real game data
		/// directory apart from an existing but unrelated one.
		constexpr const char* ConsoleFontAssetPath = "Fonts/consola.ttf";

		/// Caption for the failures that come from the configured data path itself.
		constexpr const char* DataPathErrorTitle = "Game data not found";

		/// Checks that the configured data path can actually be used as the game data directory.
		/// @param dataPath The configured data path, absolute or relative to the working directory.
		/// @param out_absolutePath Receives the resolved path on success.
		/// @returns true if the path refers to an existing directory, false otherwise. On failure,
		///          the player has already been told what is wrong.
		bool ValidateDataPath(const std::string& dataPath, std::filesystem::path& out_absolutePath)
		{
			if (Trim(dataPath).empty())
			{
				ShowStartupError("No game data directory is configured (the dataPath setting is empty).", DataPathErrorTitle);
				return false;
			}

			std::error_code error;
			out_absolutePath = std::filesystem::absolute(dataPath, error);
			if (error)
			{
				ShowStartupError("The configured game data directory is not a usable path:\n\n" + dataPath, DataPathErrorTitle);
				return false;
			}

			// Note that this has to happen before the asset registry is initialized: the file
			// system archive creates its root directory when it is missing, which would turn a
			// wrong path into an empty but existing one and hide the actual problem.
			if (!std::filesystem::is_directory(out_absolutePath, error))
			{
				ShowStartupError("The configured game data directory does not exist:\n\n" + out_absolutePath.string(), DataPathErrorTitle);
				return false;
			}

			return true;
		}
	}

	// Graphics CVar stuff
	namespace
	{
		ConsoleVar* s_gxResolutionCVar = nullptr;
		ConsoleVar* s_gxWindowedCVar = nullptr;
		ConsoleVar* s_gxMonitorCVar = nullptr;
		ConsoleVar* s_gxVSyncCVar = nullptr;
		ConsoleVar* s_gxApiCVar = nullptr;
		ConsoleVar* s_gxPerfCVar = nullptr;
		ConsoleVar* s_gxAnisotropyCVar = nullptr;

		/// Helper struct for automatic gx cvar table.
		struct GxCVarHelper
		{
			std::string name;
			std::string description;
			std::string defaultValue;
			ConsoleVar** outputVar = nullptr;
		};
		/// A list of automatically registered and unregistered console variables that are also
		/// serialized when the games config file is serialized.
		const std::vector<GxCVarHelper> s_gxCVars = 
		{
			{"gxApi",			"Which graphics api should be used.",					"",			&s_gxApiCVar },
			{"gxResolution",	"Client size of the game window in windowed mode (WIDTHxHEIGHT). A fullscreen window always uses the monitor's resolution.",	"",	&s_gxResolutionCVar },
			{"gxWindow",		"Display mode: 1 = window, 0 = fullscreen (a borderless window covering the monitor). Applies immediately.",	"0",	&s_gxWindowedCVar },
			{"gxMonitor",		"Index of the monitor to show the game on: 0 = primary monitor, the others from left to right. Applies immediately.",	"0",	&s_gxMonitorCVar },
			{"gxVSync",			"Whether the application will run with vsync enabled.",	"1",		&s_gxVSyncCVar },
			{"gxAnisotropy",	"Maximum anisotropic texture filtering (1, 2, 4, 8 or 16). Lower values are faster, especially on integrated GPUs.",	"8",	&s_gxAnisotropyCVar },

			{ "perf", "Toggles whether performance counters are visible", "0", &s_gxPerfCVar },

			// Note: Sound cvars (SoundEnabled, MasterVolume, MusicEnabled, ...) are owned by
			// the AudioSettings class (audio_settings.h) which also applies them to the audio
			// system. Do not register them here a second time.

			// TODO: Add more graphics cvars here that should be registered and unregistered automatically
			// as well as being serialized when saving the graphics settings of the game.
		};

		/// Moves the game window to match gxWindow, gxMonitor and gxResolution. Defined below.
		void ApplyDisplayMode();

		/// Triggered when a gxcvar is changed to invalidate the current graphics settings.
		static void GxCVarChanged(ConsoleVar& var, const std::string& oldValue)
		{
			// TODO: Set pending graphics changes so that they can be submitted all at once.
		}
		/// Registers the automatically managed gx cvars from the table above.
		void RegisterGraphicsCVars()
		{
			std::for_each(s_gxCVars.cbegin(), s_gxCVars.cend(), [](const GxCVarHelper& x) {
				ConsoleVar* output = ConsoleVarMgr::RegisterConsoleVar(x.name, x.description, x.defaultValue);

				if (x.outputVar != nullptr)
				{
					*x.outputVar = output;
				}
			});

			s_perfChanged = s_gxPerfCVar->Changed.connect([](ConsoleVar& var, const std::string&) { Profiler::GetInstance().SetEnabled(var.GetBoolValue()); });

			// The config file runs before the cvars above are registered, so a "set perf 1" in it has
			// already assigned the value without anyone listening. Apply what is there now, or the
			// overlay shows up empty because the profiler never got switched on.
			Profiler::GetInstance().SetEnabled(s_gxPerfCVar->GetBoolValue());

			// VSync can be switched without recreating the device: it only changes how frames are
			// presented, so apply changes immediately instead of waiting for a restart.
			s_vsyncChanged = s_gxVSyncCVar->Changed.connect([](ConsoleVar& var, const std::string&)
			{
				if (GraphicsDevice::HasInstance())
				{
					GraphicsDevice::Get().SetVSyncEnabled(var.GetBoolValue());
				}
			});

			s_anisotropyChanged = s_gxAnisotropyCVar->Changed.connect([](ConsoleVar& var, const std::string&)
			{
				if (GraphicsDevice::HasInstance())
				{
					GraphicsDevice::Get().SetMaxAnisotropy(static_cast<uint32>(std::max(1, var.GetIntValue())));
				}
			});

			// The game never takes the display exclusively, so window mode, monitor and window size
			// are all just window placement and apply without recreating the device.
			const auto displayModeChanged = [](ConsoleVar&, const std::string&) { ApplyDisplayMode(); };
			s_displayModeChanged += s_gxWindowedCVar->Changed.connect(displayModeChanged);
			s_displayModeChanged += s_gxMonitorCVar->Changed.connect(displayModeChanged);
			s_displayModeChanged += s_gxResolutionCVar->Changed.connect(displayModeChanged);
		}

		/// Unregisters the automatically managed gx cvars from the table above.
		void UnregisterGraphicsCVars()
		{
			s_perfChanged.disconnect();
			s_vsyncChanged.disconnect();
			s_anisotropyChanged.disconnect();
			s_displayModeChanged.disconnect();

			std::for_each(s_gxCVars.cbegin(), s_gxCVars.cend(), [](const GxCVarHelper& x) {
				ConsoleVarMgr::UnregisterConsoleVar(x.name);
			});
		}
	}

	// Console helpers
	namespace
	{
		/// Splits a console log message into the lines it occupies on screen at the current wrap width.
		std::vector<std::string> WrapConsoleMessage(const std::string& message)
		{
			return WrapTextToLines(message, s_consoleWrapWidth, [](uint32_t codepoint)
			{
				const FontGlyph* glyph = s_consoleFont->GetGlyphData(codepoint);
				return glyph ? glyph->GetAdvance(1.0f) : 0.0f;
			});
		}

		/// Counts the lines all console log messages occupy on screen at the current wrap width.
		int32 CountConsoleLines()
		{
			int32 lineCount = 0;
			for (const auto& entry : s_consoleLog)
			{
				lineCount += static_cast<int32>(WrapConsoleMessage(entry.message).size());
			}

			return lineCount;
		}

		/// Changes the console scrolling value by an amount and ensures that the scroll index
		/// stays in the expected range so that no overflow / underflow occurrs.
		inline void ApplyConsoleScrolling(int32 Amount)
		{
			AssignOnExit<bool> invalidateGraphics{ s_consoleTextDirty, true };

			s_consoleScrollOffset += Amount;
			s_consoleScrollOffset = std::max(0, s_consoleScrollOffset);

			const int32 maxVisibleLines = s_consoleWindowHeight / s_consoleFont->GetHeight();
			const int32 lineCount = CountConsoleLines();

			if (lineCount < maxVisibleLines)
			{
				s_consoleScrollOffset = 0;
				return;
			}

			s_consoleScrollOffset = std::min(s_consoleScrollOffset, lineCount - maxVisibleLines);
		}

		void ExtractResolution(const std::string& resolutionString, uint16& out_width, uint16& out_height)
		{
			const auto delimiter = resolutionString.find('x');
			if (delimiter == std::string::npos)
			{
				return;
			}

			// Split string and handle both parts separately
			out_width = static_cast<uint16>(std::atoi(resolutionString.substr(0, delimiter).c_str()));
			out_height = static_cast<uint16>(std::atoi(resolutionString.substr(delimiter + 1).c_str()));
		}

		void ApplyDisplayMode()
		{
			if (!GraphicsDevice::HasInstance())
			{
				return;
			}

			const RenderWindowPtr window = GraphicsDevice::Get().GetAutoCreatedWindow();
			if (!window)
			{
				return;
			}

			uint16 width = 1280, height = 720;
			ExtractResolution(s_gxResolutionCVar->GetStringValue(), width, height);
			window->SetDisplayMode(!s_gxWindowedCVar->GetBoolValue(), static_cast<uint32>(std::max(0, s_gxMonitorCVar->GetIntValue())), width, height);
		}
	}

	bool Console::IsFirstLaunch()
	{
		return s_firstLaunch;
	}

	
	void ConsoleCommand_Clear(const std::string& cmd, const std::string& args)
	{
		s_consoleLog.clear();
	}
	
	// Console implementation

	bool Console::Initialize(const String& configFile)
	{
		RegisterCommand("ver", console_commands::ConsoleCommand_Ver, ConsoleCommandCategory::Default, "Displays the client version.");
		RegisterCommand("run", console_commands::ConsoleCommand_Run, ConsoleCommandCategory::Default, "Runs a console script.");
		RegisterCommand("quit", console_commands::ConsoleCommand_Quit, ConsoleCommandCategory::Default, "Shutdown the game client immediately.");
		RegisterCommand("list", console_commands::ConsoleCommand_List, ConsoleCommandCategory::Default, "Shows all available console commands.");
		RegisterCommand("clear", ConsoleCommand_Clear, ConsoleCommandCategory::Default, "Clears the console text.");


		ConsoleVarMgr::Initialize();
		
		// The default is deliberately relative so that it stays relative when the config is saved.
		// It is resolved against the working directory when the asset registry is initialized. A
		// player who wants the data elsewhere sets an absolute path explicitly, and that absolute
		// path is then theirs to keep working.
		s_dataPathCVar = ConsoleVarMgr::RegisterConsoleVar("dataPath", "The path of the client data directory.", "Data");
		s_lastRealmVar = ConsoleVarMgr::RegisterConsoleVar("lastRealm", "Id of the last realm connected to.", "-1");
		ConsoleVarMgr::RegisterConsoleVar("lastCharacters", "Last played character per realm, as realmId:characterGuid;realmId:characterGuid.", "");
		
		// Without a saved choice, from the options or from the launcher, the client speaks the language of
		// the operating system.
		auto* const localeCVar = ConsoleVarMgr::RegisterConsoleVar("locale", "The locale of the game client. Changing this requires a restart!", LocaleCode(GetSystemLocale()));

		// The login screen can remember the account name of the last login. The password is never
		// stored, so there is no cvar for it.
		auto* const rememberAccountNameCVar = ConsoleVarMgr::RegisterConsoleVar(RememberAccountNameCVar, "Whether the login screen remembers the account name of the last login.", "0");
		auto* const accountNameCVar = ConsoleVarMgr::RegisterConsoleVar(RememberedAccountNameCVar, "Account name of the last login, shown on the login screen while rememberAccountName is enabled.", "");

		console_commands::ConsoleCommand_Run("run", configFile);

		// Config.cfg is plain text and may carry an account name while the option is off, either
		// because it was hand edited or because the option was switched off by an older build.
		(void)ApplyRememberedAccountName(*rememberAccountNameCVar, *accountNameCVar, accountNameCVar->GetStringValue());

		s_rememberAccountNameChanged = rememberAccountNameCVar->Changed.connect(
			[accountNameCVar](ConsoleVar& var, const std::string&)
			{
				(void)ApplyRememberedAccountName(var, *accountNameCVar, accountNameCVar->GetStringValue());
			});

		RegisterGraphicsCVars();

		s_consoleVisible = false;
		s_consoleWindowHeight = 210;

		const auto localeArchive = "Locales/Locale_" + localeCVar->GetStringValue();
		ILOG("Locale: " << localeCVar->GetStringValue());

		// A missing or wrong data path is a configuration problem, not a defect, so it has to be
		// reported to the player instead of being left to blow up somewhere further down in asset
		// loading where it would produce a crash report that nobody can act on.
		std::filesystem::path absoluteDataPath;
		if (!ValidateDataPath(s_dataPathCVar->GetStringValue(), absoluteDataPath))
		{
			return false;
		}

		AssetRegistry::Initialize(s_dataPathCVar->GetStringValue(),
			{
				"Misc.hpak",
				"ClientDB.hpak",
				"Interface.hpak",
				"Fonts.hpak",
				"Models.hpak",
				"Textures.hpak",
				"Worlds.hpak",
				"Sound.hpak",
				"Particles.hpak",
				"Kits.hpak",
				localeArchive,
				localeArchive + ".hpak",
			});

		// The data path exists but might still point at something that isn't game data at all, so
		// check for an asset the client cannot boot without before we start relying on any.
		if (!AssetRegistry::HasFile(ConsoleFontAssetPath))
		{
			ShowStartupError("The configured game data directory does not contain any game data:\n\n"
				+ absoluteDataPath.string(), DataPathErrorTitle);
			return false;
		}

		const GraphicsApi defaultApi =
#if PLATFORM_WINDOWS
			GraphicsApi::D3D11;
#elif PLATFORM_APPLE
            GraphicsApi::Metal;
#else
			GraphicsApi::Null;
#endif
		
		auto api = defaultApi;
#if PLATFORM_WINDOWS
		if (_stricmp(s_gxApiCVar->GetStringValue().c_str(), "d3d11") == 0)
		{
			api = GraphicsApi::D3D11;
		}
#endif
        
#if PLATFORM_APPLE
        if (_stricmp(s_gxApiCVar->GetStringValue().c_str(), "metal") == 0)
        {
            api = GraphicsApi::Metal;
        }
#endif
        
		if (_stricmp(s_gxApiCVar->GetStringValue().c_str(), "gl") == 0)
		{
			api = GraphicsApi::OpenGL;
		}
		// On first launch the resolution cvar is empty because no config has been saved yet.
		// In that case, default to the native desktop resolution in fullscreen.
		if (s_gxResolutionCVar->GetStringValue().empty())
		{
			const auto [w, h] = Platform::GetPrimaryDisplayResolution();
			s_gxResolutionCVar->Set(std::to_string(w) + "x" + std::to_string(h));
			s_gxWindowedCVar->Set("0");
			s_firstLaunch = true;
			ILOG("First launch: defaulting to native display resolution " << w << "x" << h << " fullscreen");
		}

		GraphicsDeviceDesc desc;
		ExtractResolution(s_gxResolutionCVar->GetStringValue(), desc.width, desc.height);
		desc.windowed = s_gxWindowedCVar->GetBoolValue();
		desc.monitor = static_cast<uint32>(std::max(0, s_gxMonitorCVar->GetIntValue()));
		desc.vsync = s_gxVSyncCVar->GetBoolValue();

		switch (api)
		{
#if PLATFORM_WINDOWS
		case GraphicsApi::D3D11:
			GraphicsDevice::CreateD3D11(desc);
			break;
#endif
#if PLATFORM_APPLE
        case GraphicsApi::Metal:
            GraphicsDevice::CreateMetal(desc);
            break;
#endif
        case GraphicsApi::Null:
            GraphicsDevice::CreateNull(desc);
            break;
		case GraphicsApi::OpenGL:
			throw std::runtime_error("OpenGL device creation is not currently supported!");
		default:
			throw std::runtime_error("Unsupported graphics API value used!");
		}
		auto& device = GraphicsDevice::Get();
		device.GetAutoCreatedWindow()->SetTitle("Alestia Online");
		device.SetMaxAnisotropy(static_cast<uint32>(std::max(1, s_gxAnisotropyCVar->GetIntValue())));

		// Load the project-wide global shader parameter registry so every material can reference
		// the shared globals. A missing file simply leaves the registry empty.
		GlobalShaderParameters::Get().LoadFromAsset(GlobalShaderParametersAssetPath);

		device.GetAutoCreatedWindow()->Closed.connect([]()
		{
			EventLoop::Terminate(0);
		});

		device.GetAutoCreatedWindow()->Resized.connect([](uint16 width, uint16 height) 
		{
			FrameManager::Get().NotifyScreenSizeChanged(width, height);
			if (auto topFrame = FrameManager::Get().GetTopFrame(); topFrame)
			{
				topFrame->Invalidate();
				topFrame->InvalidateChildren();
			}
		});
		
		device.GetViewport(nullptr, nullptr, &s_lastViewportWidth, &s_lastViewportHeight, nullptr, nullptr);
		
		const POS_COL_VERTEX vertices[] = {
			{ { 0.0f, 0.0f, 0.0f }, 0xc0000000 },
			{ { static_cast<float>(s_lastViewportWidth), 0.0f, 0.0f }, 0xc0000000 },
			{ { static_cast<float>(s_lastViewportWidth), static_cast<float>(s_consoleWindowHeight), 0.0f }, 0xc0000000 },
			{ { 0.0f, static_cast<float>(s_consoleWindowHeight), 0.0f }, 0xc0000000 }
		};
		
		s_consoleVertBuf = device.CreateVertexBuffer(4, sizeof(POS_COL_VERTEX), BufferUsage::DynamicWriteOnlyDiscardable, vertices);
		
		const uint16 indices[] = { 0, 1, 2, 2, 3, 0 };
		s_consoleIndBuf = device.CreateIndexBuffer(6, IndexBufferSize::Index_16, BufferUsage::DynamicWriteOnlyDiscardable, indices);
		
		s_consoleFont = FontManager::Get().CreateOrRetrieve(ConsoleFontAssetPath, 16.0f, 0.0f);
		
		s_consoleTextGeom = std::make_unique<GeometryBuffer>();
		s_perfTextGeom = std::make_unique<GeometryBuffer>();
		s_consoleTextDirty = true;
		s_consoleLog.clear();
		
		Screen::Initialize();
		LoadingScreen::Init();
		
		s_consoleLogConn = mmo::g_DefaultLog.signal().connect([](const mmo::LogEntry & entry) {
			std::scoped_lock lock{ s_consoleLogMutex };

			// Determine color value
			argb_t color = Color(1.0f, 1.0f, 1.0f);
			switch (entry.level->color)
			{
			case log_color::Yellow:		color = Color(1.0f, 1.0f, 0.0f);	break;
			case log_color::Green:		color = Color(0.0f, 1.0f, 0.0f);	break;
			case log_color::Red:		color = Color(1.0f, 0.0f, 0.0f);	break;
			case log_color::Purple:		color = Color(0.65f, 0.0f, 0.65f);	break;
			case log_color::Black:		color = Color(0.0f, 0.0f, 0.0f);	break;
			case log_color::Blue:		color = Color(0.4f, 0.5f, 1.0f);	break;
			case log_color::Grey:		color = Color(0.75, 0.75f, 0.75f);	break;
			default: break;
			}

			// Push log entry
			s_consoleLog.push_front({ color, entry.message });

			// Ensure log size doesn't explode
			if (s_consoleLog.size() > 50)
			{
				s_consoleLog.pop_back();
			}

			s_consoleTextDirty = true;
		});
		
		s_consoleLayer = Screen::AddLayer(&Console::Paint, 100.0f, IdentityTransform);
		
		s_consoleKeyEvents += 
		{
			EventLoop::KeyDown.connect(&Console::KeyDown, true),
			EventLoop::KeyChar.connect(&Console::KeyChar, true),
			EventLoop::KeyUp.connect(&Console::KeyUp, true),
		};

		return true;
	}
	
	void Console::Destroy()
	{
		s_consoleKeyEvents.disconnect();
		
		Screen::RemoveLayer(s_consoleLayer);
		LoadingScreen::Destroy();
		
		Screen::Destroy();
		
		s_consoleLogConn.disconnect();
		
		s_consoleTextGeom.reset();
		s_perfTextGeom.reset();
		
		s_consoleFont.reset();
		
		s_consoleIndBuf.reset();
		s_consoleVertBuf.reset();
		s_consoleLog.clear();
		
		UnregisterGraphicsCVars();
		
		GraphicsDevice::Destroy();
		
		ConsoleVarMgr::Destroy();
		
		UnregisterCommand("clear");
		UnregisterCommand("run");
		UnregisterCommand("ver");
		UnregisterCommand("quit");
	}

	void Console::ListCommands()
	{
		ILOG("Console commands available:");

		bool first = true;
		std::ostringstream streamCommands;
		for (const auto& kvp : s_consoleCommands)
		{
			if (!first)
			{
				streamCommands << ", ";
			}
			streamCommands << kvp.first;
			first = false;
		}

		ILOG(streamCommands.str());
	}

	inline void Console::RegisterCommand(const std::string & command, ConsoleCommandHandler handler, ConsoleCommandCategory category, const std::string & help)
	{
		if (const auto it = s_consoleCommands.find(command); it != s_consoleCommands.end())
		{
			return;
		}
		
		ConsoleCommand cmd;
		cmd.category = category;
		cmd.help = help;
		cmd.handler = std::move(handler);
		s_consoleCommands.emplace(command, cmd);
	}

	void Console::UnregisterCommand(const std::string & command)
	{
		if (const auto it = s_consoleCommands.find(command); it != s_consoleCommands.end())
		{
			s_consoleCommands.erase(it);
		}
	}

	void Console::ExecuteCommand(const std::string& commandLine)
	{
		std::string command;
		std::string arguments;
		
		const auto space = commandLine.find(' ');
		if (space == std::string::npos)
		{
			command = commandLine;
		}
		else
		{
			command = commandLine.substr(0, space);
			arguments = commandLine.substr(space + 1);
		}
		
		if (command.empty())
		{
			return;
		}
		
		const auto it = s_consoleCommands.find(command);
		if (it == s_consoleCommands.end())
		{
			// No such command exists. Treat the input as a macro and try to run "<command>.cfg"
			// instead. This allows defining reusable macros as cfg script files (e.g. typing
			// "oakenshire" runs "oakenshire.cfg" which may contain a "worldport ..." command).
			const std::string scriptFile = command + ".cfg";
			if (AssetRegistry::OpenFile(scriptFile))
			{
				console_commands::ConsoleCommand_Run("run", scriptFile);
				return;
			}

			ELOG("Unknown console command \"" << command << "\"");
			return;
		}
		
		if (it->second.handler)
		{
			it->second.handler(command, arguments);
		}
	}

	bool Console::KeyUp(const int32 key)
	{
		if (s_consoleVisible)
		{
			abort_emission();
		}

		return !s_consoleVisible;
	}

	bool Console::KeyDown(const int32 key, bool repeat)
	{
		// Console key will toggle the console visibility
		if (key == 0xC0 || key == 0xDC)
		{
			// While a ui frame which turns typed characters into text (like the chat text field)
			// captures keyboard input, the key belongs to that frame instead of toggling the
			// console. Frames which merely hold the focus (buttons, or frames made focusable for
			// their enter or escape handler) keep the capture until something else takes it, so
			// they must not block the console key.
			const FramePtr captureFrame = FrameManager::Get().GetCaptureFrame();
			if (!s_consoleVisible && captureFrame && captureFrame->AcceptsTextInput())
			{
				return true;
			}

			s_consoleVisible = !s_consoleVisible;
			if (s_consoleVisible && s_consoleWindowHeight <= 0)
			{
				s_consoleWindowHeight = 200;
			}

			return false;
		}

		if (!s_consoleVisible)
		{
			return true;
		}

		// Escape key handler
		if (key == 0x1B)
		{
			if (s_consoleInput.empty())
			{
				s_consoleVisible = false;
			}
			else
			{
				s_consoleInput.resize(0);
				s_consoleTextDirty = true;
			}
			
			abort_emission();
			return false;
		}
		
		if (key == 0x0D && !s_consoleInput.empty())
		{
			ExecuteCommand(s_consoleInput);
			
			s_commandHistory.emplace_back(std::move(s_consoleInput));
			if (s_commandHistory.size() > 50)
			{
				s_commandHistory.erase(s_commandHistory.begin());
			}

			s_commandHistoryIndex = s_commandHistory.size();
			s_consoleTextDirty = true;
			
			abort_emission();
		}

		if (key == 0x26)	// UP
		{
			s_commandHistoryIndex = std::max(0, s_commandHistoryIndex - 1);
			if (s_commandHistoryIndex >= s_commandHistory.size())
			{
				return false;
			}

			s_consoleInput = s_commandHistory[s_commandHistoryIndex];
			s_consoleTextDirty = true;

			abort_emission();
		}
		else if (key == 0x28) // DOWN
		{
			s_commandHistoryIndex = std::min<int>(s_commandHistoryIndex + 1, s_commandHistory.size());
			if (s_commandHistoryIndex >= s_commandHistory.size())
			{
				return false;
			}

			s_consoleInput = s_commandHistory[s_commandHistoryIndex];
			s_consoleTextDirty = true;

			abort_emission();
		}
		
		if (key == 0x08)
		{
			if (s_consoleInput.empty())
				return false;

			s_consoleInput.pop_back();
			s_consoleTextDirty = true;

			abort_emission();
		}

		// Enable console scrolling by pressing the PAGE_UP / PAGE_DOWN keys
		if (key == 0x21 || key == 0x22)
		{
			if (key == 0x21)
			{
				ApplyConsoleScrolling(1);
			}
			else
			{

				ApplyConsoleScrolling(-1);
			}

			abort_emission();
		}

		abort_emission();
		return false;
	}

	bool Console::KeyChar(uint16 codepoint)
	{
		if (s_consoleVisible)
		{
			abort_emission();

			if (codepoint == 0xf6 || codepoint == 0xC0 || codepoint == 0xDC || codepoint == 0x0D || codepoint == 0x8 || codepoint == 0x26 || codepoint == 0x28 || codepoint == 0x1B)
				return false;

			s_consoleInput.push_back(static_cast<char>(codepoint & 0xff));
			s_consoleTextDirty = true;

			return false;
		}

		return true;
	}
	
	void Console::Paint()
	{
		auto& gx = GraphicsDevice::Get();

		const bool showPerf = s_gxPerfCVar->GetBoolValue();

		// Nothing to show here
		if (!showPerf && !s_consoleVisible)
		{
			return;
		}

		// Rebuild the perf overlay geometry every frame since the data changes each frame
		if (showPerf)
		{
			s_perfTextGeom->Reset();

			auto& profiler = Profiler::GetInstance();
			const auto& metrics = profiler.GetMetrics();

			const float lineHeight = s_consoleFont->GetHeight();
			const float xPadding = 8.0f;
			float yOffset = 4.0f;

			// Header: FPS and frame time
			const double fps = profiler.GetAverageFPS();
			const double frameTime = profiler.GetAverageFrameTimeMs();
			const double currentFrameTime = profiler.GetFrameTimeMs();
			const double cpuFrameTime = profiler.GetCpuFrameTimeMs();

			// Color the FPS value based on performance
			argb_t fpsColor;
			if (fps >= 60.0)
			{
				fpsColor = Color(0.0f, 1.0f, 0.0f); // Green: 60+ fps
			}
			else if (fps >= 30.0)
			{
				fpsColor = Color(1.0f, 1.0f, 0.0f); // Yellow: 30-59 fps
			}
			else
			{
				fpsColor = Color(1.0f, 0.3f, 0.3f); // Red: below 30 fps
			}

			{
				std::ostringstream strm;
				strm << std::fixed << std::setprecision(1);
				strm << "FPS: " << fps << "  Frame: " << frameTime << " ms (cur: " << currentFrameTime << " ms)";
				s_consoleFont->DrawText(strm.str(), Point(xPadding, yOffset), *s_perfTextGeom, 1.0f, fpsColor);
				yOffset += lineHeight;
			}

			// CPU work time vs real frame time. If CPU is much lower than the real frame time, the
			// frame is GPU-bound (the CPU is idle waiting on Present/VSync).
			{
				const double gpuBound = currentFrameTime - cpuFrameTime;
				std::ostringstream strm;
				strm << std::fixed << std::setprecision(1);
				strm << "CPU: " << cpuFrameTime << " ms   GPU-wait: " << (gpuBound > 0.0 ? gpuBound : 0.0) << " ms";
				// Highlight in yellow when the GPU wait dominates the frame.
				const bool gpuBoundDominant = gpuBound > cpuFrameTime;
				s_consoleFont->DrawText(strm.str(), Point(xPadding, yOffset), *s_perfTextGeom, 1.0f,
					gpuBoundDominant ? Color(1.0f, 1.0f, 0.0f) : Color(0.7f, 0.7f, 0.7f));
				yOffset += lineHeight;
			}

			// Batch count and the whole-frame GPU time (scene, UI and post-processing together)
			{
				std::ostringstream strm;
				strm << std::fixed << std::setprecision(1);
				strm << "Batches: " << gx.GetBatchCount();

				const auto& counters = profiler.GetCounters();
				const bool hasGpuFrame = counters.find("GPU frame (ms)") != counters.end();
				const double gpuFrameMs = hasGpuFrame ? counters.find("GPU frame (ms)")->second : 0.0;
				if (hasGpuFrame)
				{
					strm << "   GPU frame: " << gpuFrameMs << " ms";
				}

				s_consoleFont->DrawText(strm.str(), Point(xPadding, yOffset), *s_perfTextGeom, 1.0f,
					(hasGpuFrame && gpuFrameMs > frameTime * 0.8) ? Color(1.0f, 1.0f, 0.0f) : Color(0.7f, 0.7f, 0.7f));
				yOffset += lineHeight;
			}

			// Separator
			yOffset += 2.0f;
			s_consoleFont->DrawText("----------------------------------------------", Point(xPadding, yOffset), *s_perfTextGeom, 1.0f, Color(0.4f, 0.4f, 0.4f));
			yOffset += lineHeight;

			// Column header
			{
				std::ostringstream strm;
				strm << std::left << std::setw(30) << "Metric"
					<< std::right << std::setw(10) << "Time(ms)"
					<< std::setw(8) << "Avg"
					<< std::setw(8) << "Calls"
					<< "  " << std::left << std::setw(12) << "Thread";
				s_consoleFont->DrawText(strm.str(), Point(xPadding, yOffset), *s_perfTextGeom, 1.0f, Color(0.8f, 0.8f, 0.8f));
				yOffset += lineHeight;
			}

			// Target frame budget for bar visualization (16.67ms = 60fps)
			constexpr double frameBudgetMs = 16.667;

			// Metrics (already sorted by totalTimeMs descending from profiler)
			for (const auto& m : metrics)
			{
				// Choose color based on time cost
				argb_t metricColor;
				if (m.totalTimeMs < 1.0)
				{
					metricColor = Color(0.0f, 1.0f, 0.0f);   // Green: < 1ms
				}
				else if (m.totalTimeMs < 4.0)
				{
					metricColor = Color(1.0f, 1.0f, 0.0f);   // Yellow: 1-4ms
				}
				else
				{
					metricColor = Color(1.0f, 0.3f, 0.3f);   // Red: >= 4ms
				}

				const double avgTime = m.GetAverageTimeMs();

				// Build a simple bar: each '#' represents ~1ms of frame budget
				const int barLength = static_cast<int>((m.totalTimeMs / frameBudgetMs) * 20.0);
				const int clampedBar = std::min(barLength, 20);
				std::string bar(clampedBar, '#');

				// Format: MetricName              Time    Avg   Calls  Thread  |####|
				std::ostringstream strm;
				strm << std::fixed << std::setprecision(2);
				strm << std::left << std::setw(30) << m.name
					<< std::right << std::setw(8) << m.totalTimeMs
					<< std::setw(8) << avgTime
					<< std::setw(6) << m.callCount
					<< "  " << std::left << std::setw(12) << (m.threadName.size() > 12 ? m.threadName.substr(0, 12) : m.threadName)
					<< "|" << std::left << std::setw(20) << bar << "|";

				s_consoleFont->DrawText(strm.str(), Point(xPadding, yOffset), *s_perfTextGeom, 1.0f, metricColor);
				yOffset += lineHeight;
			}
		}

		auto vpWidth = 0, vpHeight = 0;
		gx.GetViewport(nullptr, nullptr, &vpWidth, &vpHeight, nullptr, nullptr);

		// Rewrap the console text when the screen width changes
		if (static_cast<float>(vpWidth) != s_consoleWrapWidth)
		{
			s_consoleWrapWidth = static_cast<float>(vpWidth);
			ApplyConsoleScrolling(0);
		}

		if (s_consoleTextDirty)
		{
			s_consoleTextGeom->Reset();

			// Calculate start point
			Point startPoint{ 0.0f, static_cast<float>(s_consoleWindowHeight) - s_consoleFont->GetHeight() };
			
			// Draw line of text
			s_consoleFont->DrawText("> ", startPoint, *s_consoleTextGeom, 1.0f);
			s_consoleFont->DrawText(s_consoleInput, startPoint + Point(16.0f, 0.0f), *s_consoleTextGeom, 1.0f);

			auto index = 0;

			for (auto& it : s_consoleLog)
			{
				// Entries are drawn bottom-up, so the wrapped lines of an entry are too
				const std::vector<std::string> lines = WrapConsoleMessage(it.message);
				for (auto line = lines.rbegin(); line != lines.rend(); ++line)
				{
					// Skip as many lines as required to reach the console scroll offset
					if (index++ < s_consoleScrollOffset)
					{
						continue;
					}

					// Reduce line by one
					startPoint.y -= s_consoleFont->GetHeight();

					// Draw line of text
					s_consoleFont->DrawText(*line, startPoint, *s_consoleTextGeom, 1.0f, it.color);

					// Stop it here
					if (startPoint.y < 0.0f)
					{
						break;
					}
				}

				if (startPoint.y < 0.0f)
				{
					break;
				}
			}

			s_consoleTextDirty = false;
		}

		if (s_consoleVisible)
		{
			if (vpWidth != s_lastViewportWidth || vpHeight != s_lastViewportHeight)
			{
				s_lastViewportWidth = vpWidth;
				s_lastViewportHeight = vpHeight;

				// Create the vertex buffer for the console background
				const POS_COL_VERTEX vertices[] = {
					{ { 0.0f, 0.0f, 0.0f }, 0xc0000000 },
					{ { static_cast<float>(s_lastViewportWidth), 0.0f, 0.0f }, 0xc0000000 },
					{ { static_cast<float>(s_lastViewportWidth), static_cast<float>(s_consoleWindowHeight), 0.0f }, 0xc0000000 },
					{ { 0.0f, static_cast<float>(s_consoleWindowHeight), 0.0f }, 0xc0000000 }
				};

				// Update vertex buffer data
				CScopedGxBufferLock<POS_COL_VERTEX> lock { *s_consoleVertBuf, LockOptions::Discard };
				*lock[0] = vertices[0];
				*lock[1] = vertices[1];
				*lock[2] = vertices[2];
				*lock[3] = vertices[3];
			}

			gx.SetClipRect(0, 0, s_lastViewportWidth, s_consoleWindowHeight);
			gx.SetTransformMatrix(Projection, gx.MakeOrthographicMatrix(0.0f, 0.0f, vpWidth, vpHeight, 0.0f, 100.0f));

			gx.SetVertexFormat(VertexFormat::PosColor);
			gx.SetTopologyType(TopologyType::TriangleList);
			gx.SetBlendMode(BlendMode::Alpha);

			s_consoleVertBuf->Set(0);
			s_consoleIndBuf->Set(0);
			gx.DrawIndexed();

			s_consoleTextGeom->Draw();

			gx.ResetClipRect();
		}

		// Draw perf overlay on top of everything (no clip, no background quad)
		if (showPerf)
		{
			gx.SetTransformMatrix(Projection, gx.MakeOrthographicMatrix(0.0f, 0.0f, vpWidth, vpHeight, 0.0f, 100.0f));
			gx.SetBlendMode(BlendMode::Alpha);
			s_perfTextGeom->Draw();
		}
	}
}
