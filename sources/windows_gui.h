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

#ifndef OTX_WINDOWS_GUI_H
#define OTX_WINDOWS_GUI_H

#include <condition_variable>
#include <cstdint>
#include <future>
#include <mutex>
#include <string>

enum class DuplicateReviewDecision { Proceed, Keep, Delete, DeletePlayer, Stop };
enum class DuplicateReviewPrompt { Prerequisites, Item, PlayerBatch, Notice };

namespace windows_gui_detail
{
class DuplicateReviewChannel final
{
	public:
		struct Snapshot
		{
			uint64_t id = 0;
			std::string message;
			DuplicateReviewPrompt prompt = DuplicateReviewPrompt::Item;
			bool confirming = false;
		};

		bool start()
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (pending)
				return false;
			available = true;
			return true;
		}

		uint64_t begin(const std::string& value, DuplicateReviewPrompt type = DuplicateReviewPrompt::Item)
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (!available || pending)
				return 0;
			message = value;
			prompt = type;
			if (++nextId == 0)
				++nextId;
			id = nextId;
			pending = true;
			answered = false;
			confirming = false;
			decision = DuplicateReviewDecision::Stop;
			return id;
		}

		DuplicateReviewDecision wait(uint64_t request)
		{
			if (!request)
				return DuplicateReviewDecision::Stop;
			std::unique_lock<std::mutex> lock(mutex);
			changed.wait(lock, [this, request] { return id != request || answered; });
			if (id != request)
				return DuplicateReviewDecision::Stop;
			const DuplicateReviewDecision result = decision;
			pending = false;
			message.clear();
			return result;
		}

		bool snapshot(Snapshot& result)
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (!pending || answered)
				return false;
			result.id = id;
			result.message = message;
			result.prompt = prompt;
			result.confirming = confirming;
			return true;
		}

		void setConfirming(uint64_t request, bool value)
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (pending && !answered && id == request && (prompt == DuplicateReviewPrompt::Item || prompt == DuplicateReviewPrompt::PlayerBatch))
				confirming = value;
		}

		void resolve(uint64_t request, DuplicateReviewDecision value)
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (!pending || answered || id != request ||
				(value == DuplicateReviewDecision::Delete && ((prompt != DuplicateReviewPrompt::Item && prompt != DuplicateReviewPrompt::PlayerBatch) || !confirming)) ||
				(value == DuplicateReviewDecision::DeletePlayer && (prompt != DuplicateReviewPrompt::Item || confirming)) ||
				(value == DuplicateReviewDecision::Keep && prompt != DuplicateReviewPrompt::Item && prompt != DuplicateReviewPrompt::PlayerBatch) ||
				(value == DuplicateReviewDecision::Proceed && (prompt == DuplicateReviewPrompt::Item || prompt == DuplicateReviewPrompt::PlayerBatch)))
				return;
			decision = value;
			answered = true;
			changed.notify_all();
		}

		bool cancelOnClose()
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (!pending || answered)
				return false;
			available = false;
			decision = DuplicateReviewDecision::Stop;
			answered = true;
			changed.notify_all();
			return true;
		}

		void shutdown()
		{
			std::lock_guard<std::mutex> lock(mutex);
			available = false;
			if (pending && !answered)
			{
				decision = DuplicateReviewDecision::Stop;
				answered = true;
				changed.notify_all();
			}
		}

	private:
		std::mutex mutex;
		std::condition_variable changed;
		std::string message;
		DuplicateReviewPrompt prompt = DuplicateReviewPrompt::Item;
		uint64_t nextId = 0;
		uint64_t id = 0;
		bool available = false;
		bool pending = false;
		bool answered = false;
		bool confirming = false;
		DuplicateReviewDecision decision = DuplicateReviewDecision::Stop;
};
}

#ifdef _WIN32
#include <atomic>
#include <functional>
#include <thread>
#include <vector>
#include <windows.h>
#include "windows_interface_mode.h"

class WindowsGui final
{
	public:
		using Command = std::function<void()>;
		struct WorldInfo
		{
			uint32_t id;
			std::string name;
			bool open;
		};

		WindowsGui();
		~WindowsGui();
		WindowsGui(const WindowsGui&) = delete;
		WindowsGui& operator=(const WindowsGui&) = delete;
		bool start(bool loginServerMode = false);
		void stop();
		bool isRunning() const { return running.load(); }
		bool isGuiThread() const { return threadId.load() == GetCurrentThreadId(); }
		bool requestConsoleMode()
		{
			if (!running.load() || !startupComplete.load() || serialReviewMode.load())
				return false;
			consoleModeRequested.store(true);
			return true;
		}
		bool takeConsoleModeRequest() { return consoleModeRequested.exchange(false); }
		void setStartupFailed() { startupFailed.store(true); }
		void setStartupComplete(bool complete) { startupComplete.store(complete); }
		void setSerialReviewMode() { serialReviewMode.store(true); }
		void allowShutdownRetry() { shutdownCommandSent.store(false); }
		void setPlayers(const std::vector<std::string>& players);
		void addLogLine(const std::string& line, const std::string& prefix);
		void setCommandSink(const std::function<void(Command)>& sink);
		void setShutdownSink(const std::function<void()>& sink);
		void setWorlds(const std::vector<WorldInfo>& worlds);
		void setWorldStates(const std::vector<WorldInfo>& worlds);
		void setWorldLaunchSink(const std::function<void(uint32_t)>& sink);
		void setVisible(bool visible);
		void setLoginServerMode(bool loginServerMode);

	private:
		void run();
		static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
		void draw();
		void drawServerLog();
		void drawActions();
		void drawReloads();
		void drawPlayers();
		void drawLoginWorlds();
		void execute(Command command);
		void requestShutdown();
		std::atomic<bool> running{false};
		std::atomic<bool> consoleModeRequested{false};
		bool consoleModeConfirmation = false;
		std::promise<bool> startupResult;
		std::atomic<bool> startupFailed{false};
		std::atomic<bool> startupComplete{false};
		std::atomic<bool> serialReviewMode{false};
		uint64_t lastReviewRequest = 0;
		std::mutex dataLock;
		std::vector<std::string> players;
		std::vector<std::string> logLines;
		bool logUpdated = false;
		bool consoleResponseRequired = false;
		std::string startupErrorDescription;
		std::string startupErrorBlock;
		std::string startupBlockInProgress;
		std::vector<bool> logSelection;
		int logSelectionAnchor = -1;
		bool shutdownConfirmation = false;
		bool shutdownEnterPressed = false;
		std::atomic<bool> shutdownCommandSent{false};
		std::function<void(Command)> commandSink;
		std::function<void()> shutdownSink;
		std::function<void(uint32_t)> worldLaunchSink;
		std::vector<WorldInfo> worlds;
		std::string broadcastText;
		std::string actionPlayerName;
		std::string consoleResponse;
		std::thread thread;
		HWND window = nullptr;
		std::atomic<unsigned long> threadId{0};
		std::atomic<bool> loginServerMode{false};
		std::atomic<bool> visible{true};
};
void windowsGuiRefreshPlayers();
void windowsGuiAddLogLine(const std::string& line, const std::string& prefix);
void windowsGuiSetVisible(bool visible);
void windowsGuiSetStartupMode(bool loginServerMode);
void windowsGuiSetSerialReviewMode();
DuplicateReviewDecision windowsGuiReviewPrompt(DuplicateReviewPrompt prompt, const std::string& message);
#endif

#endif // OTX_WINDOWS_GUI_H
