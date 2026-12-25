/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Reason184
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Crash save system: Saves the server state once after a fatal error before
 * the process terminates.
 */

#include "otpch.h"
#include "crashsave.h"

#include <atomic>
#include <csignal>
#include <exception>
#include <iostream>
#include <cstdlib>
#include <cstring>

#include "game.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <signal.h>
#endif

extern Game g_game;
extern bool g_serverFullyLoaded;
extern std::atomic<bool> g_shuttingDown;
extern std::atomic<uint64_t> g_lastSchedulerTick;

namespace {
	std::atomic<bool> saving(false);
	std::atomic<bool> installed(false);
	const uint8_t SAVE_ALL = static_cast<uint8_t>(SAVE_PLAYERS) | static_cast<uint8_t>(SAVE_MAP) | static_cast<uint8_t>(SAVE_STATE);

	void doSave()
	{
		try
		{
			if (!g_serverFullyLoaded || g_lastSchedulerTick.load() == 0 || g_shuttingDown.load())
			{
				return;
			}

			const bool saved = g_game.saveGameState(SAVE_ALL);
			std::clog << (saved ? "[CrashSave] Server state saved." : "[CrashSave] Saving server state failed.") << std::endl;
		}
		catch (...)
		{
			std::clog << "[CrashSave] Saving server state failed." << std::endl;
		}
	}
}

namespace CrashSave {
	void save(const char* reason, bool freshStack)
	{
		bool expected = false;
		if (!saving.compare_exchange_strong(expected, true))
		{
			return;
		}

		std::clog << "\n[CrashSave] Fatal error: " << reason << ". Saving server state before exit..." << std::endl;

	#ifdef _WIN32
		if (freshStack)
		{
			auto saveOnFreshStack = [](LPVOID) -> DWORD
			{
				doSave();
				return 0;
			};
			HANDLE thread = CreateThread(nullptr, 8 * 1024 * 1024, saveOnFreshStack, nullptr, 0, nullptr);

			if (thread)
			{
				if (WaitForSingleObject(thread, 120000) == WAIT_TIMEOUT)
				{
					std::clog << "[CrashSave] Save timed out after 2 minutes." << std::endl;
				}

				CloseHandle(thread);
			}

			std::clog.flush();
			return;
		}
	#else
		(void)freshStack;
	#endif

		doSave();
		std::clog.flush();
	}

	#ifdef _WIN32
	static void invalidParameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
	{
		save("CRT invalid parameter");
		std::abort();
	}

	static void pureCall()
	{
		save("pure virtual function call");
		std::abort();
	}

	static void abortSignal(int)
	{
		save("abort", false);
		std::signal(SIGABRT, SIG_DFL);
		std::raise(SIGABRT);
	}
	#else
	static char* alternateStack = nullptr;

	static const char* signalName(int signalNumber)
	{
		switch (signalNumber)
		{
			case SIGSEGV:
				return "segmentation fault (SIGSEGV)";
			case SIGBUS:
				return "bus error (SIGBUS)";
			case SIGFPE:
				return "floating point exception (SIGFPE)";
			case SIGILL:
				return "illegal instruction (SIGILL)";
			case SIGABRT:
				return "abort (SIGABRT)";
			default:
				return "fatal signal";
		}
	}

	static void fatalSignal(int signalNumber)
	{
		std::signal(signalNumber, SIG_DFL);
		save(signalName(signalNumber));
		std::raise(signalNumber);
	}
	#endif

	static void terminateHandler()
	{
		save("std::terminate (uncaught C++ exception)");
		std::abort();
	}

	void install()
	{
		bool expected = false;
		if (!installed.compare_exchange_strong(expected, true))
		{
			return;
		}

	#ifdef _WIN32
		_set_invalid_parameter_handler(invalidParameter);
		_set_purecall_handler(pureCall);
		std::signal(SIGABRT, abortSignal);
	#else
		const size_t stackSize = 8 * 1024 * 1024;
		alternateStack = static_cast<char*>(std::malloc(stackSize));
		if (alternateStack)
		{
			stack_t stack;
			std::memset(&stack, 0, sizeof(stack));
			stack.ss_sp = alternateStack;
			stack.ss_size = stackSize;
			sigaltstack(&stack, nullptr);
		}

		struct sigaction action;
		std::memset(&action, 0, sizeof(action));
		action.sa_handler = fatalSignal;
		action.sa_flags = SA_ONSTACK;
		sigemptyset(&action.sa_mask);
		const int signals[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT};
		for (int signal : signals)
		{
			sigaction(signal, &action, nullptr);
		}
	#endif
		std::set_terminate(terminateHandler);
	}
}
