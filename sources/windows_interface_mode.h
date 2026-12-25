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

#ifndef OTX_WINDOWS_INTERFACE_MODE_H
#define OTX_WINDOWS_INTERFACE_MODE_H

#include <cstring>

enum class WindowsInterfacePreference { Gui, Console, Conflict };

inline WindowsInterfacePreference parseWindowsInterfacePreference(int argc, const char* const* argv)
{
	bool gui = false;
	bool console = false;
	for (int i = 1; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--gui") == 0)
			gui = true;
		else if (std::strcmp(argv[i], "--console") == 0)
			console = true;
	}
	if (gui && console)
		return WindowsInterfacePreference::Conflict;
	if (gui)
		return WindowsInterfacePreference::Gui;
	if (console)
		return WindowsInterfacePreference::Console;
	return WindowsInterfacePreference::Gui;
}

#endif // OTX_WINDOWS_INTERFACE_MODE_H
