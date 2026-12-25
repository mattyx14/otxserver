/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Windows GUI: Native Windows administration interface.
 * Provides server controls, module reloads, player management,
 * real-time server logging, log selection and clipboard support,
 * shutdown confirmation and GUI help/about utilities.
 */

#include "otpch.h"
#include "windows_gui.h"
#include "runtimepaths.h"
#ifdef _WIN32
#include "windows_window_focus.h"
#include <windows.h>
#include <GL/gl.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_win32.h"
#include "configmanager.h"
#include "iologindata.h"
#include "game.h"

extern class Game g_game;
extern ConfigManager g_config;
extern std::ostream& tclog();
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

namespace
{
std::atomic<WindowsGui*> activeGui{nullptr};
WindowsGui* startupGui = nullptr;
std::mutex startupGuiLock;
windows_gui_detail::DuplicateReviewChannel duplicateReview;
const char* const windowClassName = "TheOTXServerDearImGui";
HANDLE nativeConsoleInput = nullptr;
std::mutex pendingLogLock;
std::vector<std::pair<std::string, std::string>> pendingLogLines;

void showTooltip(const char* text)
{
	if (!ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		return;

	ImGui::BeginTooltip();
	ImGui::PushTextWrapPos(520.0f);
	ImGui::TextUnformatted(text);
	ImGui::PopTextWrapPos();
	ImGui::EndTooltip();
}

void ensureNativeConsole()
{
	DWORD mode = 0;
	if (GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode))
		nativeConsoleInput = CreateFileA("CONIN$", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
	SetConsoleTitleA("The OTX Server - Console");
}

bool submitConsoleResponse(const std::string& response)
{
	if (!nativeConsoleInput)
	{
		tclog() << "[GUI] Input is redirected or no console is available; send the response to standard input.\n";
		return false;
	}
	if (response.empty())
		return false;

	const char value = response.front();
	if (value != 'y' && value != 'Y' && value != 'n' && value != 'N')
	{
		tclog() << "[GUI] Server response must be Y or N.\n";
		return false;
	}

	INPUT_RECORD records[4] = {};
	records[0].EventType = KEY_EVENT;
	records[0].Event.KeyEvent.bKeyDown = TRUE;
	records[0].Event.KeyEvent.wRepeatCount = 1;
	records[0].Event.KeyEvent.uChar.AsciiChar = value;
	records[1].EventType = KEY_EVENT;
	records[1].Event.KeyEvent.bKeyDown = FALSE;
	records[1].Event.KeyEvent.wRepeatCount = 1;
	records[1].Event.KeyEvent.uChar.AsciiChar = value;
	records[2].EventType = KEY_EVENT;
	records[2].Event.KeyEvent.bKeyDown = TRUE;
	records[2].Event.KeyEvent.wRepeatCount = 1;
	records[2].Event.KeyEvent.wVirtualKeyCode = VK_RETURN;
	records[2].Event.KeyEvent.uChar.AsciiChar = '\r';
	records[3].EventType = KEY_EVENT;
	records[3].Event.KeyEvent.bKeyDown = FALSE;
	records[3].Event.KeyEvent.wRepeatCount = 1;
	records[3].Event.KeyEvent.wVirtualKeyCode = VK_RETURN;
	records[3].Event.KeyEvent.uChar.AsciiChar = '\r';
	DWORD written = 0;
	if (!WriteConsoleInputA(nativeConsoleInput, records, 4, &written) || written != 4)
	{
		tclog() << "[GUI] Failed to send server response to the console.\n";
		return false;
	}

	return true;
}

struct OpenGLContext final
{
	HDC deviceContext = nullptr;
	HGLRC renderingContext = nullptr;
};

bool createOpenGLContext(HWND window, OpenGLContext& context)
{
	context.deviceContext = GetDC(window);
	if (!context.deviceContext)
		return false;

	PIXELFORMATDESCRIPTOR pfd = {};
	pfd.nSize = sizeof(PIXELFORMATDESCRIPTOR);
	pfd.nVersion = 1;
	pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
	pfd.iPixelType = PFD_TYPE_RGBA;
	pfd.cColorBits = 32;
	pfd.cAlphaBits = 8;
	pfd.cDepthBits = 24;
	pfd.iLayerType = PFD_MAIN_PLANE;
	const int pf = ChoosePixelFormat(context.deviceContext, &pfd);
	if (pf == 0 || !SetPixelFormat(context.deviceContext, pf, &pfd))
	{
		ReleaseDC(window, context.deviceContext);
		context.deviceContext = nullptr;
		return false;
	}
	context.renderingContext = wglCreateContext(context.deviceContext);
	if (!context.renderingContext || !wglMakeCurrent(context.deviceContext, context.renderingContext))
	{
		if (context.renderingContext)
			wglDeleteContext(context.renderingContext);
		ReleaseDC(window, context.deviceContext);
		context.renderingContext = nullptr;
		context.deviceContext = nullptr;
		return false;
	}

	return true;
}

void destroyOpenGLContext(HWND window, OpenGLContext& context)
{
	wglMakeCurrent(nullptr, nullptr);
	if (context.renderingContext)
		wglDeleteContext(context.renderingContext);
	if (context.deviceContext)
		ReleaseDC(window, context.deviceContext);
	context.renderingContext = nullptr;
	context.deviceContext = nullptr;
}
}

void windowsGuiRefreshPlayers()
{
	WindowsGui* gui = activeGui.load();
	if (!gui)
		return;

	std::vector<std::string> currentPlayers;
	currentPlayers.reserve(Player::autoList.size());
	for (const auto& entry : Player::autoList)
		currentPlayers.push_back(entry.second->getName());
	std::sort(currentPlayers.begin(), currentPlayers.end());
	gui->setPlayers(currentPlayers);
}

void windowsGuiAddLogLine(const std::string& line, const std::string& prefix)
{
	WindowsGui* gui = activeGui;
	if (gui)
	{
		gui->addLogLine(line, prefix);
		return;
	}

	std::lock_guard<std::mutex> lock(pendingLogLock);
	pendingLogLines.emplace_back(line, prefix);
	while (pendingLogLines.size() > 3000)
		pendingLogLines.erase(pendingLogLines.begin());
}

void windowsGuiSetStartupMode(bool loginServerMode)
{
	std::lock_guard<std::mutex> lock(startupGuiLock);
	if (startupGui)
		startupGui->setLoginServerMode(loginServerMode);
}

void windowsGuiSetSerialReviewMode()
{
	std::lock_guard<std::mutex> lock(startupGuiLock);
	if (startupGui)
	{
		startupGui->setSerialReviewMode();
		startupGui->setVisible(true);
	}
}

DuplicateReviewDecision windowsGuiReviewPrompt(DuplicateReviewPrompt prompt, const std::string& message)
{
	uint64_t request = 0;
	{
		std::lock_guard<std::mutex> lock(startupGuiLock);
		if (!startupGui || !startupGui->isRunning() || startupGui->isGuiThread())
		{
			std::clog << "[SERIAL REVIEW] The administration GUI is unavailable; review stopped.\n";
			return DuplicateReviewDecision::Stop;
		}
		request = duplicateReview.begin(message, prompt);
		if (request)
			startupGui->setVisible(true);
		else
			std::clog << "[SERIAL REVIEW] Unable to display the review request; review stopped.\n";
	}
	return duplicateReview.wait(request);
}

void WindowsGui::setVisible(bool value)
{
	visible.store(value);
}

void WindowsGui::setLoginServerMode(bool value)
{
	loginServerMode.store(value);
}

void WindowsGui::addLogLine(const std::string& line, const std::string& prefix)
{
	if (!loginServerMode.load() && (line.rfind("[WORLD] World ", 0) == 0 || line.rfind("[GUI] Starting world ", 0) == 0))
		return;

	std::lock_guard<std::mutex> lock(dataLock);
	logLines.push_back(prefix + line);
	while (logLines.size() > 3000)
		logLines.erase(logLines.begin());
	const bool startsStartupSection =
		line.rfind("[LOAD]", 0) == 0 || line.rfind("[CONFIG]", 0) == 0 || line.rfind("[INIT]", 0) == 0 || line.rfind("[SQL]", 0) == 0;
	if (startsStartupSection)
		startupBlockInProgress = line;
	else if (!startupBlockInProgress.empty())
		startupBlockInProgress += "\n" + line;
	const std::size_t errorMarker = line.find("[ERROR]");
	if (errorMarker != std::string::npos)
	{
		startupErrorDescription = line.substr(errorMarker);
		startupErrorBlock = startupBlockInProgress;
	}
	if (line.find("(y/N)") != std::string::npos || line.find("(Y/N)") != std::string::npos)
	{
		consoleResponseRequired = true;
	}
	logUpdated = true;
}

void WindowsGui::drawServerLog()
{
	std::vector<std::string> lines;
	bool shouldScroll = false;
	bool responseRequired = false;
	{
		std::lock_guard<std::mutex> lock(dataLock);
		lines = logLines;
		shouldScroll = logUpdated;
		responseRequired = consoleResponseRequired;
		logUpdated = false;
	}

	if (logSelection.size() != lines.size())
	{
		logSelection.assign(lines.size(), false);
		logSelectionAnchor = -1;
	}

	const auto copySelected = [&]()
	{
		std::string text;
		for (size_t i = 0; i < lines.size(); ++i)
		{
			if (!logSelection[i])
				continue;
			text += lines[i];
			if (text.empty() || text.back() != '\n')
				text.push_back('\n');
		}
		if (!text.empty())
			ImGui::SetClipboardText(text.c_str());
	};

	const float controlsHeight = ImGui::GetFrameHeightWithSpacing() * 2.0f + ImGui::GetStyle().ItemSpacing.y;
	const float responseHeight = responseRequired ? 120.0f : 0.0f;
	ImGui::BeginChild("ServerLogView", ImVec2(0, -(controlsHeight + responseHeight)), true, ImGuiWindowFlags_HorizontalScrollbar);

	const bool logFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
	ImGuiIO& io = ImGui::GetIO();
	if (logFocused && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false))
	{
		std::fill(logSelection.begin(), logSelection.end(), true);
		logSelectionAnchor = lines.empty() ? -1 : 0;
	}
	if (logFocused && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false))
		copySelected();

	for (size_t i = 0; i < lines.size(); ++i)
	{
		ImGui::PushID(static_cast<int>(i));
		const bool selected = logSelection[i];
		if (ImGui::Selectable(lines[i].c_str(), selected, ImGuiSelectableFlags_AllowDoubleClick))
		{
			if (io.KeyShift && logSelectionAnchor >= 0)
			{
				const size_t anchor = static_cast<size_t>(logSelectionAnchor);
				const size_t first = std::min(anchor, i);
				const size_t last = std::max(anchor, i);
				if (!io.KeyCtrl)
					std::fill(logSelection.begin(), logSelection.end(), false);
				for (size_t j = first; j <= last; ++j)
					logSelection[j] = true;
			}
			else if (io.KeyCtrl)
			{
				logSelection[i] = !logSelection[i];
				logSelectionAnchor = static_cast<int>(i);
			}
			else
			{
				std::fill(logSelection.begin(), logSelection.end(), false);
				logSelection[i] = true;
				logSelectionAnchor = static_cast<int>(i);
			}
		}
		ImGui::PopID();
	}

	if (shouldScroll)
		ImGui::SetScrollHereY(1.0f);
	ImGui::EndChild();
	ImGui::Spacing();

	if (ImGui::Button("Select All"))
	{
		std::fill(logSelection.begin(), logSelection.end(), true);
		logSelectionAnchor = lines.empty() ? -1 : 0;
	}
	showTooltip("Select every visible line in the server log.");
	ImGui::SameLine();
	if (ImGui::Button("Copy Selected"))
		copySelected();
	showTooltip("Copy the selected server log lines to the clipboard.");
	ImGui::SameLine();
	if (ImGui::Button("Clear Selection"))
	{
		std::fill(logSelection.begin(), logSelection.end(), false);
		logSelectionAnchor = -1;
	}
	showTooltip("Clear the current server log selection.");
	ImGui::TextDisabled("Ctrl+A: select all | Ctrl+C: copy | Shift: range | Ctrl: multiple");
}

void WindowsGui::setPlayers(const std::vector<std::string>& value)
{
	std::lock_guard<std::mutex> lock(dataLock);
	players = value;
}

void WindowsGui::setCommandSink(const std::function<void(Command)>& sink)
{
	std::lock_guard<std::mutex> lock(dataLock);
	commandSink = sink;
}

void WindowsGui::setShutdownSink(const std::function<void()>& sink)
{
	std::lock_guard<std::mutex> lock(dataLock);
	shutdownSink = sink;
}

void WindowsGui::setWorlds(const std::vector<WorldInfo>& value)
{
	std::lock_guard<std::mutex> lock(dataLock);
	worlds = value;
}

void WindowsGui::setWorldStates(const std::vector<WorldInfo>& value)
{
	std::lock_guard<std::mutex> lock(dataLock);
	worlds = value;
}

void WindowsGui::setWorldLaunchSink(const std::function<void(uint32_t)>& sink)
{
	std::lock_guard<std::mutex> lock(dataLock);
	worldLaunchSink = sink;
}

void WindowsGui::execute(Command command)
{
	if (!startupComplete.load())
	{
		tclog() << "[GUI] Server controls are unavailable during startup or maintenance.\n";
		return;
	}
	std::function<void(Command)> sink;
	{
		std::lock_guard<std::mutex> lock(dataLock);
		sink = commandSink;
	}
	if (sink)
		sink(std::move(command));
}

void WindowsGui::requestShutdown()
{
	if (!shutdownConfirmation && !shutdownCommandSent)
		shutdownConfirmation = true;
}

void WindowsGui::drawLoginWorlds()
{
	std::vector<WorldInfo> currentWorlds;
	std::function<void(uint32_t)> launch;
	{
		std::lock_guard<std::mutex> lock(dataLock);
		currentWorlds = worlds;
		launch = worldLaunchSink;
	}

	if (currentWorlds.empty())
	{
		ImGui::TextUnformatted("No worlds configured in servers.xml.");
		return;
	}
	if (ImGui::BeginTable("LoginWorldTable", 4, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings))
	{
		for (const WorldInfo& world : currentWorlds)
		{
			const std::string label = world.name + (world.open ? " (Open)" : " (Closed)");
			ImGui::TableNextColumn();
			ImGui::PushID(static_cast<int>(world.id));
			if (world.open)
				ImGui::BeginDisabled();
			const bool clicked = ImGui::Button(label.c_str(), ImVec2(-FLT_MIN, 24.0f));
			if (world.open)
				showTooltip("This world is already running. Its button is disabled until the world process closes.");
			else
				showTooltip("Click to start this configured world. The Login Server must remain running to coordinate it.");
			if (clicked && !world.open && launch)
				launch(world.id);
			if (world.open)
				ImGui::EndDisabled();
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
}

void WindowsGui::drawActions()
{
	ImGui::TextUnformatted("Server Controls");
	ImGui::Separator();
	char broadcastBuffer[512] = {};
	std::strncpy(broadcastBuffer, broadcastText.c_str(), sizeof(broadcastBuffer) - 1);
	if (ImGui::InputText("Broadcast message", broadcastBuffer, sizeof(broadcastBuffer)))
		broadcastText = broadcastBuffer;
	showTooltip("Enter the message that will be sent to all players.");
	if (ImGui::Button("Send Broadcast"))
	{
		const std::string message = broadcastText;
		auto broadcast = [message]
		{
			if (message.empty())
			{
				tclog() << "[GUI] Broadcast message cannot be empty.\n";
				return;
			}

			g_game.broadcastMessage(message, MSG_STATUS_WARNING);
			tclog() << "[GUI] Broadcast message sent.\n";
		};
		execute(std::move(broadcast));
	}
	showTooltip("Send the entered message to all players.");
	ImGui::Separator();
	if (ImGui::Button("Save Server"))
	{
		auto saveServer = []
		{
			tclog() << "[GUI] Saving server state...\n";
			if (g_game.saveGameState(uint8_t(SAVE_PLAYERS) | uint8_t(SAVE_MAP) | uint8_t(SAVE_STATE)))
			{
				g_game.broadcastMessage("The server has been saved.", MSG_EVENT_ADVANCE);
				tclog() << "[GUI] Server state saved.\n";
			}
			else
			{
				tclog() << "[GUI] Server save failed; check the server log.\n";
			}
		};
		execute(std::move(saveServer));
	}
	showTooltip("Save players, map, and server state.");
	ImGui::SameLine();
	if (ImGui::Button("Clean Map"))
	{
		auto cleanMap = []
		{
			uint32_t count = 0;
			g_game.cleanMapEx(count);
			g_game.broadcastMessage("The map has been cleaned.", MSG_EVENT_ADVANCE);
			tclog() << "[GUI] Map cleaned, collected " << count << " items.\n";
		};
		execute(std::move(cleanMap));
	}
	showTooltip("Remove cleanable items from the map.");
	ImGui::SameLine();
	if (ImGui::Button("Refresh Map"))
	{
		auto refreshMap = []
		{
			g_game.proceduralRefresh();
			tclog() << "[GUI] Map refresh scheduled.\n";
		};
		execute(std::move(refreshMap));
	}
	showTooltip("Schedule a procedural map refresh.");
	ImGui::Separator();
	if (g_game.getGameState() == GAMESTATE_CLOSED)
	{
		if (ImGui::Button("Open Server"))
		{
			auto openServer = []
			{
				g_game.setGameState(GAMESTATE_NORMAL);
				tclog() << "[GUI] Server opened.\n";
			};
			execute(std::move(openServer));
		}
		showTooltip("Open the server and allow normal gameplay.");
	}
	else
	{
		if (ImGui::Button("Close Server"))
		{
			auto closeServer = []
			{
				g_game.setGameState(GAMESTATE_CLOSED);
				tclog() << "[GUI] Server closed.\n";
			};
			execute(std::move(closeServer));
		}
		showTooltip("Close the server to new gameplay without terminating the process.");
	}
	ImGui::SameLine();
	if (ImGui::Button("Shutdown"))
		requestShutdown();
	showTooltip("Request a complete server shutdown after confirmation.");
	ImGui::Separator();
	ImGui::TextUnformatted("World Type");
	if (ImGui::Button("Optional PVP"))
	{
		auto setOptionalPvp = []
		{
			g_game.setWorldType(WORLDTYPE_OPTIONAL);
			g_game.broadcastMessage("WorldType set to Optional PVP.", MSG_EVENT_ADVANCE);
			tclog() << "[GUI] World type set to Optional PVP.\n";
		};
		execute(std::move(setOptionalPvp));
	}
	showTooltip("Set the world to Optional PVP mode.");
	ImGui::SameLine();
	if (ImGui::Button("Open PVP"))
	{
		auto setOpenPvp = []
		{
			g_game.setWorldType(WORLDTYPE_OPEN);
			g_game.broadcastMessage("WorldType set to Open PVP.", MSG_EVENT_ADVANCE);
			tclog() << "[GUI] World type set to Open PVP.\n";
		};
		execute(std::move(setOpenPvp));
	}
	showTooltip("Set the world to Open PVP mode.");
	ImGui::SameLine();
	if (ImGui::Button("Hardcore PVP"))
	{
		auto setHardcorePvp = []
		{
			g_game.setWorldType(WORLDTYPE_HARDCORE);
			g_game.broadcastMessage("WorldType set to HardCore PVP.", MSG_EVENT_ADVANCE);
			tclog() << "[GUI] World type set to Hardcore PVP.\n";
		};
		execute(std::move(setHardcorePvp));
	}
	showTooltip("Set the world to Hardcore PVP mode.");
	ImGui::Separator();
	ImGui::TextUnformatted("Player Actions");
	char playerBuffer[128] = {};
	std::strncpy(playerBuffer, actionPlayerName.c_str(), sizeof(playerBuffer) - 1);
	if (ImGui::InputText("Player name", playerBuffer, sizeof(playerBuffer)))
		actionPlayerName = playerBuffer;
	showTooltip("Enter the name of the player affected by the next action.");
	if (ImGui::Button("Premium Account"))
	{
		const std::string name = actionPlayerName;
		auto addPremium = [name]
		{
			Player* player = g_game.getPlayerByName(name);
			if (!player)
			{
				tclog() << "[GUI] Player not found: " << name << "\n";
				return;
			}

			Account account = IOLoginData::getInstance()->loadAccount(player->getAccount());
			account.premiumDays += 1;
			if (IOLoginData::getInstance()->saveAccount(account))
				tclog() << "[GUI] Premium account added for " << name << ".\n";
		};
		execute(std::move(addPremium));
	}
	showTooltip("Add exactly one day of premium time to the named player.");
	ImGui::SameLine();
	if (ImGui::Button("Kick Player"))
	{
		const std::string name = actionPlayerName;
		auto kickPlayer = [name]
		{
			Player* player = g_game.getPlayerByName(name);
			if (!player)
			{
				tclog() << "[GUI] Player not found: " << name << "\n";
				return;
			}

			player->kick(true, true);
			tclog() << "[GUI] Player kicked: " << name << "\n";
		};
		execute(std::move(kickPlayer));
	}
	showTooltip("Disconnect the named player from the server.");
}

void WindowsGui::drawReloads()
{
	ImGui::TextUnformatted("Reload Server Modules");
	ImGui::Separator();
	const auto reloadTooltip = [](ReloadInfo_t type)
	{
		switch (type)
		{
			case RELOAD_LIBS:
				return "Reload libraries only. System XML files are not rebuilt.";
			case RELOAD_ACTIONS:
				return "Reload actions and their registered mods.";
			case RELOAD_CHAT:
				return "Reload chat channels.";
			case RELOAD_CONFIG:
				return "Reload the server configuration.";
			case RELOAD_CREATUREEVENTS:
				return "Reload creature events and their registered mods.";
			case RELOAD_GAMESERVERS:
				return "Reload game server definitions.";
			case RELOAD_GLOBALEVENTS:
				return "Reload global events and their registered mods.";
			case RELOAD_HIGHSCORES:
				return "Reload highscore data from the database.";
			case RELOAD_GROUPS:
				return "Reload player groups and update online players.";
			case RELOAD_ITEMS:
				return "Reload items, rebuild equipment defaults, and reload mods.";
			case RELOAD_MONSTERS:
				return "Reload monsters and their cached names.";
			case RELOAD_MOVEEVENTS:
				return "Reload movement events and their registered mods.";
			case RELOAD_NPCS:
				return "Reload NPCs and their registered mods.";
			case RELOAD_OUTFITS:
				return "Reload outfits.";
			case RELOAD_QUESTS:
				return "Reload quests.";
			case RELOAD_RAIDS:
				return "Reload raid definitions and restart raids.";
			case RELOAD_SPELLS:
				return "Reload spells, their registered mods, and monsters.";
			case RELOAD_STAGES:
				return "Reload experience stages.";
			case RELOAD_TALKACTIONS:
				return "Reload talkactions and their registered mods.";
			case RELOAD_VOCATIONS:
				return "Reload vocations and update online players.";
			case RELOAD_EQUIPMENT:
				return "Reload items, rebuild equipment defaults, and reload mods.";
			case RELOAD_MODS:
				return "Reload system modules, items, equipment, and mods.";
			case RELOAD_ALL:
				return "Reload libraries, all core modules, and mods last.";
			default:
				return "Reload the selected server module.";
		}
	};
	const auto reload = [this, reloadTooltip](const char* label, ReloadInfo_t type, const char* description)
	{
		const bool clicked = ImGui::Button(label, ImVec2(-1.0f, 32.0f));
		showTooltip(reloadTooltip(type));
		if (!clicked)
			return;
		auto reloadModule = [type, description]
		{
			if (g_game.getGameState() == GAMESTATE_STARTUP)
			{
				tclog() << "[GUI] Cannot reload " << description << " during startup.\n";
				return;
			}

			tclog() << (g_game.reloadInfo(type) ? "[GUI] Reloaded " : "[GUI] Failed to reload ") << description << ".\n";
		};
		execute(std::move(reloadModule));
	};
	if (ImGui::BeginTable("ReloadModules", 4, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings))
	{
		const auto tableReload = [&](const char* label, ReloadInfo_t type, const char* description)
		{
			ImGui::TableNextColumn();
			reload(label, type, description);
		};

		tableReload("Actions", RELOAD_ACTIONS, "actions");
		tableReload("Chat", RELOAD_CHAT, "chat channels");
		tableReload("Config", RELOAD_CONFIG, "config");
		tableReload("Creature Events", RELOAD_CREATUREEVENTS, "creature events");
		tableReload("Global Events", RELOAD_GLOBALEVENTS, "global events");
		tableReload("Highscores", RELOAD_HIGHSCORES, "highscores");
		tableReload("Game Servers", RELOAD_GAMESERVERS, "game servers");
		tableReload("Groups", RELOAD_GROUPS, "groups");
		tableReload("Items", RELOAD_ITEMS, "items");
		tableReload("Monsters", RELOAD_MONSTERS, "monsters");
		tableReload("Movements", RELOAD_MOVEEVENTS, "movements");
		tableReload("NPCs", RELOAD_NPCS, "npcs");
		tableReload("Outfits", RELOAD_OUTFITS, "outfits");
		tableReload("Quests", RELOAD_QUESTS, "quests");
		tableReload("Raids", RELOAD_RAIDS, "raids");
		tableReload("Spells", RELOAD_SPELLS, "spells");
		tableReload("Stages", RELOAD_STAGES, "stages");
		tableReload("Talk Actions", RELOAD_TALKACTIONS, "talk actions");
		tableReload("Vocations", RELOAD_VOCATIONS, "vocations");
		tableReload("Equipment", RELOAD_EQUIPMENT, "equipment, items, and mods");
		tableReload("Mods", RELOAD_MODS, "mods");
		ImGui::EndTable();
	}

	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();
	reload("Libraries", RELOAD_LIBS, "libraries");
	ImGui::Spacing();
	reload("Reload All", RELOAD_ALL, "all modules");
}

void WindowsGui::drawPlayers()
{
	std::vector<std::string> currentPlayers;
	{
		std::lock_guard<std::mutex> lock(dataLock);
		currentPlayers = players;
	}
	ImGui::Text("Players online: %u", static_cast<unsigned int>(currentPlayers.size()));
	ImGui::Separator();
	if (currentPlayers.empty())
	{
		ImGui::TextUnformatted("No players online.");
		return;
	}
	ImGui::BeginChild("##OnlinePlayers", ImVec2(0.0f, 0.0f), true);
	for (const auto& player : currentPlayers)
	{
		if (ImGui::Selectable(player.c_str()))
			actionPlayerName = player;
		showTooltip("Select this player for the Premium Account or Kick Player actions.");
	}
	ImGui::EndChild();
}

void WindowsGui::draw()
{
	ImGui::Begin("OTX Server Administration", nullptr, ImGuiWindowFlags_NoCollapse);
	if (startupFailed.load())
	{
		ImGui::TextUnformatted("Server startup failed. Review the Server Log below.");
		ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.25f, 1.0f), "The GUI will remain open until you manually copy the error and close it.");
		std::string errorDescription;
		{
			std::lock_guard<std::mutex> lock(dataLock);
			errorDescription = startupErrorDescription;
		}
		if (!errorDescription.empty())
		{
			ImGui::TextUnformatted("Startup error:");
			ImGui::TextWrapped("%s", errorDescription.c_str());
		}
		ImGui::TextUnformatted("Fix the reported error, then close this window.");
		if (ImGui::Button("Copy error"))
		{
			std::string errorBlock;
			{
				std::lock_guard<std::mutex> lock(dataLock);
				errorBlock = startupErrorBlock;
			}
			if (errorBlock.empty())
				errorBlock = errorDescription;
			if (!errorBlock.empty())
				ImGui::SetClipboardText(errorBlock.c_str());
		}
		ImGui::SameLine();
		if (ImGui::Button("Close GUI"))
			running.store(false);
		ImGui::Separator();
		ImGui::TextUnformatted("Server Log");
		drawServerLog();
		ImGui::End();
		return;
	}
	if (serialReviewMode.load())
	{
		ImGui::TextUnformatted("Duplicate serial review - maintenance mode");
		ImGui::TextUnformatted("The world and player services are not running.");
		ImGui::Separator();
		windows_gui_detail::DuplicateReviewChannel::Snapshot review;
		if (duplicateReview.snapshot(review))
		{
			const ImVec2 available = ImGui::GetContentRegionAvail();
			const float wrapWidth = std::max(1.0f, available.x - 2.0f * ImGui::GetStyle().WindowPadding.x - ImGui::GetStyle().ScrollbarSize);
			const float contentHeight = ImGui::CalcTextSize(review.message.c_str(), nullptr, false, wrapWidth).y +
				2.0f * ImGui::GetStyle().WindowPadding.y;
			const float minimumHeight = 3.0f * ImGui::GetTextLineHeightWithSpacing();
			const float maximumHeight = std::max(minimumHeight, available.y * 0.4f);
			const float detailsHeight = std::max(minimumHeight, std::min(contentHeight, maximumHeight));
			ImGui::BeginChild("Serial review details", ImVec2(0.0f, detailsHeight), true);
			if (lastReviewRequest != review.id)
			{
				ImGui::SetScrollY(0.0f);
				lastReviewRequest = review.id;
			}
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextUnformatted(review.message.c_str());
			ImGui::PopTextWrapPos();
			ImGui::EndChild();
			if ((review.prompt == DuplicateReviewPrompt::Item || review.prompt == DuplicateReviewPrompt::PlayerBatch) && review.confirming)
			{
				ImGui::TextWrapped(review.prompt == DuplicateReviewPrompt::Item ?
					"Delete the selected row? This cannot be undone automatically; an audit copy will be saved." :
					"Delete the listed rows? Each successful deletion is committed and audited separately.");
				if (ImGui::Button("Confirm delete"))
					duplicateReview.resolve(review.id, DuplicateReviewDecision::Delete);
				ImGui::SameLine();
				if (ImGui::Button("Cancel delete"))
					duplicateReview.setConfirming(review.id, false);
			}
			else if (review.prompt == DuplicateReviewPrompt::Item)
			{
				if (ImGui::Button("Keep"))
					duplicateReview.resolve(review.id, DuplicateReviewDecision::Keep);
				ImGui::SameLine();
				if (ImGui::Button("Delete"))
					duplicateReview.setConfirming(review.id, true);
				ImGui::SameLine();
				if (ImGui::Button("Delete player duplicates"))
					duplicateReview.resolve(review.id, DuplicateReviewDecision::DeletePlayer);
				ImGui::SameLine();
				if (ImGui::Button("Stop review"))
					duplicateReview.resolve(review.id, DuplicateReviewDecision::Stop);
			}
			else if (review.prompt == DuplicateReviewPrompt::PlayerBatch)
			{
				if (ImGui::Button("Delete listed rows"))
					duplicateReview.setConfirming(review.id, true);
				ImGui::SameLine();
				if (ImGui::Button("Cancel batch"))
					duplicateReview.resolve(review.id, DuplicateReviewDecision::Keep);
				ImGui::SameLine();
				if (ImGui::Button("Stop review"))
					duplicateReview.resolve(review.id, DuplicateReviewDecision::Stop);
			}
			else
			{
				if (ImGui::Button(review.prompt == DuplicateReviewPrompt::Prerequisites ? "Start review" : "Continue"))
					duplicateReview.resolve(review.id, DuplicateReviewDecision::Proceed);
				ImGui::SameLine();
				if (ImGui::Button("Stop review"))
					duplicateReview.resolve(review.id, DuplicateReviewDecision::Stop);
			}
		}
		else
			ImGui::TextUnformatted("Preparing serial review...");
		ImGui::Separator();
		ImGui::TextUnformatted("Server Log");
		drawServerLog();
		ImGui::End();
		return;
	}
	ImGui::TextUnformatted("OTX Server Control Center");
	showTooltip(loginServerMode.load() ? "Central administration panel: monitor and start worlds configured in servers.xml."
		: "World administration panel: controls only this world process.");
	ImGui::NewLine();

	if (!loginServerMode.load())
	{
		if (ImGui::Button("Server Controls"))
			ImGui::OpenPopup("ServerControlsMenu");
		showTooltip("Open controls for saving, map maintenance, server state, world type, and player actions.");
		ImGui::SameLine();
		if (ImGui::Button("Reloads"))
			ImGui::OpenPopup("ReloadsMenu");
		showTooltip("Open the module reload tasks.");
		ImGui::SameLine();
		if (ImGui::Button("Players"))
			ImGui::OpenPopup("PlayersMenu");
		showTooltip("Open the list of online players.");
		ImGui::SameLine();
	}
	if (loginServerMode.load())
	{
		std::vector<WorldInfo> currentWorlds;
		{
			std::lock_guard<std::mutex> lock(dataLock);
			currentWorlds = worlds;
		}
		const size_t worldRows = (currentWorlds.size() + 3) / 4;
		const float panelHeight = 42.0f + static_cast<float>(worldRows) * 36.0f;
		ImGui::BeginChild("LoginWorldsPanel", ImVec2(0.0f, panelHeight), false);
		ImGui::TextUnformatted("World Servers");
		drawLoginWorlds();
		ImGui::EndChild();
	}
	if (ImGui::Button("GUI Help"))
		ImGui::OpenPopup("GuiHelpMenu");
	showTooltip("Open instructions for the current Login Server or World Server mode.");
	ImGui::SameLine();
	if (ImGui::Button("About..."))
		ImGui::OpenPopup("AboutMenu");
	showTooltip("Show application and administration GUI information.");
	ImGui::SameLine();
	const bool canSwitchToConsole = startupComplete.load();
	if (!canSwitchToConsole)
		ImGui::BeginDisabled();
	if (ImGui::Button("Console mode"))
		consoleModeConfirmation = true;
	if (!canSwitchToConsole)
		ImGui::EndDisabled();
	showTooltip("Switch this server to console mode after startup. Returning to the GUI requires restarting it.");
	if (consoleModeConfirmation)
		ImGui::OpenPopup("Switch to console mode");
	if (ImGui::BeginPopupModal("Switch to console mode", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::TextWrapped("The server will continue running, but GUI controls will close. Restart this server to restore the GUI.");
		if (ImGui::Button("Switch to console"))
		{
			requestConsoleMode();
			consoleModeConfirmation = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel"))
		{
			consoleModeConfirmation = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	if (ImGui::BeginPopup("ServerControlsMenu"))
	{
		ImGui::BeginChild("ServerControlsPopupArea", ImVec2(760.0f, 500.0f), true);
		drawActions();
		ImGui::EndChild();
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopup("ReloadsMenu"))
	{
		ImGui::BeginChild("ReloadsPopupArea", ImVec2(820.0f, 430.0f), true);
		drawReloads();
		ImGui::EndChild();
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopup("PlayersMenu"))
	{
		ImGui::BeginChild("PlayersPopupArea", ImVec2(420.0f, 420.0f), true);
		drawPlayers();
		ImGui::EndChild();
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopup("GuiHelpMenu"))
	{
		ImGui::BeginChild("GuiHelpPopupArea", ImVec2(620.0f, 430.0f), true);
		const bool isLoginServer = loginServerMode.load();
		ImGui::TextUnformatted(isLoginServer ? "OTX Login Server Administration - GUI Help" : "OTX World Server Administration - GUI Help");
		ImGui::Separator();
		if (isLoginServer)
		{
			ImGui::TextWrapped("The Login Server coordinates the configured worlds. Use this panel to monitor world processes and start "
				"worlds that are closed.");
			ImGui::Spacing();
			ImGui::TextUnformatted("Login Server controls");
			ImGui::Separator();
			ImGui::BulletText("World Servers: shows every world configured in data/XML/servers.xml.");
			ImGui::BulletText("Open: the world process is running and its ports are active.");
			ImGui::BulletText("Closed: click the world button to start that configured world.");
			ImGui::BulletText("Do not change loginOnlyWithLoginServer while this Login Server is running.");
			ImGui::BulletText("Shut down the Login Server only when the coordinated environment should stop.");
		}
		else
		{
			ImGui::TextWrapped("This is an independent world administration panel. It controls only the current world process and does not "
				"manage the Login Server or other worlds.");
			ImGui::Spacing();
			ImGui::TextUnformatted("World Server controls");
			ImGui::Separator();
			ImGui::BulletText("Server Controls: opens server, world, broadcast and player administration controls.");
			ImGui::BulletText("Reloads: opens the available server module reload controls.");
			ImGui::BulletText("Players: shows the current online player list.");
			ImGui::BulletText("Shutdown: saves and stops only this world process.");
			ImGui::BulletText("The world used is the worldId configured in config.lua when loginOnlyWithLoginServer is false.");
		}
		ImGui::Spacing();
		ImGui::BulletText("About...: shows information about this administration GUI.");
		ImGui::BulletText("Console mode: switch this running server to console control; restart to return to the GUI.");
		ImGui::Spacing();
		ImGui::TextUnformatted("Selection and copy");
		ImGui::Separator();
		ImGui::BulletText("Click a line to select it.");
		ImGui::BulletText("Ctrl + click selects or removes individual lines.");
		ImGui::BulletText("Shift + click selects a line range.");
		ImGui::BulletText("Ctrl + A selects all visible log entries.");
		ImGui::BulletText("Ctrl + C copies the selected entries.");
		ImGui::BulletText("Select All, Copy Selected and Clear Selection provide the same actions with buttons.");
		ImGui::Spacing();
		ImGui::TextWrapped("When new output arrives, the console automatically follows the newest entry.");
		ImGui::EndChild();
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopup("AboutMenu"))
	{
		ImGui::BeginChild("AboutPopupArea", ImVec2(480.0f, 250.0f), true);
		ImGui::TextUnformatted("The OTX Server - Administration GUI");
		ImGui::Separator();
		ImGui::TextUnformatted("OTX Server 2 / The Forgotten Server 0.3.7 based engine");
		ImGui::Spacing();
		ImGui::TextUnformatted("Administration GUI for Windows");
		ImGui::TextUnformatted("Author: Matt Gomez (Mattyx14)");
		ImGui::Spacing();
		ImGui::TextWrapped(
			"Provides a persistent Server Log together with popup administration controls for actions, reloads and online players.");
		ImGui::EndChild();
		ImGui::EndPopup();
	}

	ImGui::Separator();
	ImGui::TextUnformatted("Use this panel to monitor logs and send server responses.");
	bool responseRequired = false;
	{
		std::lock_guard<std::mutex> lock(dataLock);
		responseRequired = consoleResponseRequired;
	}
	drawServerLog();
	if (responseRequired)
	{
		ImGui::Separator();
		ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.25f, 1.0f), "MANUAL RESPONSE REQUIRED (Y/N)");
		ImGui::TextWrapped("The server is waiting for your confirmation. Enter Y to continue or N to stop startup. Nothing is sent until "
			"you press Enter or a response button.");
		ImGui::TextUnformatted("Response:");
		ImGui::SameLine();
		char responseBuffer[32] = {};
		std::strncpy(responseBuffer, consoleResponse.c_str(), sizeof(responseBuffer) - 1);
		ImGui::SetNextItemWidth(110.0f);
		const bool submitResponse =
			ImGui::InputText("##ServerResponse", responseBuffer, sizeof(responseBuffer), ImGuiInputTextFlags_EnterReturnsTrue);
		consoleResponse = responseBuffer;
		ImGui::SameLine();
		const auto sendResponse = [this](const std::string& response)
		{
			if (!submitConsoleResponse(response))
				return;
			consoleResponse.clear();
			std::lock_guard<std::mutex> lock(dataLock);
			consoleResponseRequired = false;
		};
		if (ImGui::Button("Send response") || submitResponse)
			sendResponse(consoleResponse);
		ImGui::SameLine();
		if (ImGui::Button("Y - Continue"))
			sendResponse("y");
		ImGui::SameLine();
		if (ImGui::Button("N - Stop"))
			sendResponse("n");
		showTooltip("The server is paused until you manually send Y or N. The response is sent to the server console only after pressing "
			"Enter or a button.");
		if (!consoleResponse.empty() && consoleResponse != "y" && consoleResponse != "Y" && consoleResponse != "n" &&
			consoleResponse != "N")
		{
			ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.35f, 1.0f), "Only Y or N is accepted.");
		}
	}

	if (shutdownConfirmation)
		ImGui::OpenPopup("Confirm shutdown");
	if (ImGui::BeginPopupModal("Confirm shutdown", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		const bool isLoginServer = loginServerMode.load();
		ImGui::TextUnformatted(isLoginServer ? "You are about to shut down the Login Server."
			: "You are about to save the server and shut it down.");
		ImGui::TextUnformatted(isLoginServer ? "Running worlds will save and shut down."
			: "Press Enter to save and shut down, or choose Cancel.");
		if (!startupComplete.load())
			ImGui::TextUnformatted("Waiting for startup to finish before shutting down.");
		ImGui::Spacing();
		if (ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			shutdownConfirmation = false;
			shutdownEnterPressed = false;
			shutdownCommandSent = false;
			ImGui::CloseCurrentPopup();
		}
		const bool ready = startupComplete.load();
		if (!ready)
			shutdownEnterPressed = false;
		if (!ready)
			ImGui::BeginDisabled();
		const bool confirmShutdown = ImGui::Button(isLoginServer ? "Shut down Login Server" : "Save and shut down", ImVec2(180.0f, 0.0f));
		if (!ready)
			ImGui::EndDisabled();
		if (ready && (confirmShutdown || shutdownEnterPressed || ImGui::IsKeyPressed(ImGuiKey_Enter)))
		{
			shutdownConfirmation = false;
			shutdownEnterPressed = false;
			shutdownCommandSent = true;
			ImGui::CloseCurrentPopup();
			std::function<void()> sink;
			{
				std::lock_guard<std::mutex> lock(dataLock);
				sink = shutdownSink;
			}
			if (sink)
				sink();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f)))
		{
			shutdownConfirmation = false;
			shutdownEnterPressed = false;
			shutdownCommandSent = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	ImGui::End();
}

WindowsGui::WindowsGui() = default;
WindowsGui::~WindowsGui()
{
	stop();
}

bool WindowsGui::start(bool loginServerModeValue)
{
	ensureNativeConsole();
	if (running.exchange(true))
		return false;
	auto result = startupResult.get_future();
	loginServerMode.store(loginServerModeValue);
	{
		std::lock_guard<std::mutex> lock(startupGuiLock);
		if (startupGui || !duplicateReview.start())
		{
			running.store(false);
			return false;
		}
		startupGui = this;
	}
	try
	{
		visible.store(true);
		activeGui = this;
		std::vector<std::pair<std::string, std::string>> startupLines;
		{
			std::lock_guard<std::mutex> lock(pendingLogLock);
			startupLines.swap(pendingLogLines);
		}
		for (const auto& line : startupLines)
			addLogLine(line.first, line.second);
		thread = std::thread(&WindowsGui::run, this);
	}
	catch (...)
	{
		std::lock_guard<std::mutex> lock(startupGuiLock);
		duplicateReview.shutdown();
		startupGui = nullptr;
		activeGui = nullptr;
		running.store(false);
		std::clog << "[GUI] Unable to create the administration thread.\n";
		return false;
	}
	if (!result.get())
	{
		stop();
		return false;
	}
	return true;
}

void WindowsGui::stop()
{
	bool wasRunning = false;
	{
		std::lock_guard<std::mutex> lock(startupGuiLock);
		wasRunning = running.exchange(false);
		if (startupGui == this)
			duplicateReview.shutdown();
	}
	if (wasRunning && threadId != 0)
		PostThreadMessage(threadId, WM_QUIT, 0, 0);
	if (thread.joinable())
		thread.join();
	{
		std::lock_guard<std::mutex> lock(startupGuiLock);
		if (startupGui == this)
			startupGui = nullptr;
		if (activeGui == this)
			activeGui = nullptr;
	}
}

void WindowsGui::run()
{
	struct StartupResult
	{
		std::promise<bool>& promise;
		bool reported = false;
		~StartupResult() { if (!reported) promise.set_value(false); }
	} startup{startupResult};
	struct ReviewShutdown
	{
		~ReviewShutdown() { duplicateReview.shutdown(); }
	} reviewShutdown;
	try
	{
		threadId = GetCurrentThreadId();
		WNDCLASSEXA windowClass = {};
		windowClass.cbSize = sizeof(windowClass);
		windowClass.lpfnWndProc = &WindowsGui::windowProc;
		windowClass.hInstance = GetModuleHandle(nullptr);
		windowClass.lpszClassName = windowClassName;
		windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
		windowClass.hIcon = LoadIconA(windowClass.hInstance, "MAINICON");
		windowClass.hIconSm = LoadIconA(windowClass.hInstance, "MAINICON");
		if (!RegisterClassExA(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
		{
			duplicateReview.shutdown();
			tclog() << "[GUI] RegisterClassExA failed: " << GetLastError() << "\n";
			running.store(false);
			threadId = 0;
			return;
		}
		window = CreateWindowExA(0, windowClassName, "The OTX Server - Administration", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
			1100, 700, nullptr, nullptr, windowClass.hInstance, this);
		if (!window)
		{
			duplicateReview.shutdown();
			tclog() << "[GUI] CreateWindowExA failed: " << GetLastError() << "\n";
			running.store(false);
			threadId = 0;
			return;
		}
		OpenGLContext context;
		if (!createOpenGLContext(window, context))
		{
			duplicateReview.shutdown();
			tclog() << "[GUI] OpenGL context creation failed: " << GetLastError() << "\n";
			DestroyWindow(window);
			window = nullptr;
			running.store(false);
			threadId = 0;
			return;
		}
		IMGUI_CHECKVERSION();
		ImGui::CreateContext();
		ImGuiIO& io = ImGui::GetIO();
		io.IniFilename = "server-runtime/gui/imgui.ini";
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
		ImGui::StyleColorsDark();
		ImGuiStyle& style = ImGui::GetStyle();
		style.WindowPadding = ImVec2(12.0f, 10.0f);
		style.FramePadding = ImVec2(10.0f, 4.0f);
		style.ItemSpacing = ImVec2(8.0f, 6.0f);
		style.ItemInnerSpacing = ImVec2(6.0f, 4.0f);
		style.FrameRounding = 4.0f;
		style.GrabRounding = 4.0f;
		style.Colors[ImGuiCol_Button] = ImVec4(0.20f, 0.34f, 0.52f, 1.0f);
		style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.26f, 0.45f, 0.68f, 1.0f);
		style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.12f, 0.28f, 0.45f, 1.0f);
		style.Colors[ImGuiCol_Header] = ImVec4(0.20f, 0.34f, 0.52f, 1.0f);
		style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.26f, 0.45f, 0.68f, 1.0f);
		style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.12f, 0.28f, 0.45f, 1.0f);
		if (!ImGui_ImplWin32_Init(window))
		{
			duplicateReview.shutdown();
			tclog() << "[GUI] ImGui Win32 initialization failed.\n";
			ImGui::DestroyContext();
			destroyOpenGLContext(window, context);
			DestroyWindow(window);
			UnregisterClassA(windowClassName, windowClass.hInstance);
			window = nullptr;
			activeGui = nullptr;
			threadId = 0;
			running.store(false);
			return;
		}
		if (!ImGui_ImplOpenGL3_Init("#version 130"))
		{
			duplicateReview.shutdown();
			tclog() << "[GUI] ImGui OpenGL initialization failed.\n";
			ImGui_ImplWin32_Shutdown();
			ImGui::DestroyContext();
			destroyOpenGLContext(window, context);
			DestroyWindow(window);
			UnregisterClassA(windowClassName, windowClass.hInstance);
			window = nullptr;
			activeGui = nullptr;
			threadId = 0;
			running.store(false);
			return;
		}
		if (!ImGui_ImplOpenGL3_CreateDeviceObjects())
		{
			duplicateReview.shutdown();
			tclog() << "[GUI] OpenGL device objects or shaders could not be initialized.\n";
			ImGui_ImplOpenGL3_Shutdown();
			ImGui_ImplWin32_Shutdown();
			ImGui::DestroyContext();
			destroyOpenGLContext(window, context);
			DestroyWindow(window);
			UnregisterClassA(windowClassName, windowClass.hInstance);
			window = nullptr;
			activeGui = nullptr;
			threadId = 0;
			running.store(false);
			return;
		}
		if (!showAndFocusWindow(window))
			tclog() << "[GUI] Windows did not grant foreground focus; select the administration window from the taskbar.\n";
		UpdateWindow(window);
		if (HWND consoleWindow = GetConsoleWindow())
			ShowWindow(consoleWindow, SW_HIDE);
		startup.promise.set_value(true);
		startup.reported = true;
		MSG message = {};
		bool reviewWindowSized = false;
		while (running.load())
		{
			if (serialReviewMode.load() && !reviewWindowSized)
			{
				if (!SetWindowPos(window, nullptr, 0, 0, 850, 560, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE))
					tclog() << "[GUI] Unable to resize the maintenance window: " << GetLastError() << "\n";
				reviewWindowSized = true;
			}
			while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE))
			{
				if (message.message == WM_QUIT)
				{
					duplicateReview.shutdown();
					running.store(false);
					break;
				}
				TranslateMessage(&message);
				DispatchMessage(&message);
			}
			if (!running.load())
				break;
			if (shutdownConfirmation)
				duplicateReview.cancelOnClose();
			static bool lastVisible = true;
			windows_gui_detail::DuplicateReviewChannel::Snapshot review;
			const bool currentVisible = visible.load() || duplicateReview.snapshot(review);
			if (currentVisible != lastVisible)
			{
				ShowWindow(window, currentVisible ? SW_SHOW : SW_HIDE);
				lastVisible = currentVisible;
			}
			ImGui_ImplOpenGL3_NewFrame();
			ImGui_ImplWin32_NewFrame();
			ImGui::NewFrame();
			ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
			ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);
			ImGui::SetNextWindowCollapsed(false, ImGuiCond_Always);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
			draw();
			ImGui::PopStyleVar(2);
			ImGui::Render();
			const int displayWidth = static_cast<int>(io.DisplaySize.x);
			const int displayHeight = static_cast<int>(io.DisplaySize.y);
			if (displayWidth > 0 && displayHeight > 0)
			{
				glViewport(0, 0, static_cast<GLsizei>(displayWidth), static_cast<GLsizei>(displayHeight));
				glClearColor(0.08f, 0.08f, 0.10f, 1.0f);
				glClear(GL_COLOR_BUFFER_BIT);
				ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
				if (!SwapBuffers(context.deviceContext))
				{
					tclog() << "[GUI] OpenGL buffer presentation failed: " << GetLastError() << "\n";
					running.store(false);
				}
			}
		}
		ImGui_ImplOpenGL3_Shutdown();
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
		destroyOpenGLContext(window, context);
		if (window)
			DestroyWindow(window);
		UnregisterClassA(windowClassName, windowClass.hInstance);
		window = nullptr;
		activeGui = nullptr;
		threadId = 0;
		if (nativeConsoleInput)
		{
			CloseHandle(nativeConsoleInput);
			nativeConsoleInput = nullptr;
		}
	}
	catch (const std::exception& error)
	{
		duplicateReview.shutdown();
		tclog() << "[GUI] Exception in administration thread: " << error.what() << "\n";
		running.store(false);
		window = nullptr;
		activeGui = nullptr;
		threadId = 0;
	}
}

LRESULT CALLBACK WindowsGui::windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_NCCREATE)
	{
		const CREATESTRUCTA* create = reinterpret_cast<const CREATESTRUCTA*>(lParam);
		SetWindowLongPtr(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
	}
	WindowsGui* gui = reinterpret_cast<WindowsGui*>(GetWindowLongPtr(window, GWLP_USERDATA));
	if (message == WM_CLOSE && gui && gui->startupFailed.load())
	{
		duplicateReview.shutdown();
		gui->running.store(false);
		PostQuitMessage(0);
		return 0;
	}
	switch (message)
	{
		case WM_KEYDOWN:
			if (wParam == VK_RETURN && gui && gui->shutdownConfirmation)
			{
				gui->shutdownEnterPressed = true;
				return 0;
			}
			if (wParam == VK_ESCAPE && gui && gui->shutdownConfirmation)
			{
				gui->shutdownConfirmation = false;
				gui->shutdownEnterPressed = false;
				gui->shutdownCommandSent = false;
				return 0;
			}
			break;
		case WM_CLOSE:
			if (gui)
			{
				if (gui->serialReviewMode.load())
				{
					duplicateReview.shutdown();
					gui->running.store(false);
					PostQuitMessage(0);
					return 0;
				}
				duplicateReview.cancelOnClose();
				gui->requestShutdown();
				return 0;
			}
			return DefWindowProc(window, message, wParam, lParam);
		case WM_DESTROY:
			duplicateReview.shutdown();
			PostQuitMessage(0);
			return 0;
		default:
			break;
	}
	if (ImGui::GetCurrentContext() != nullptr && ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam))
		return 1;
	return DefWindowProc(window, message, wParam, lParam);
}
#endif
