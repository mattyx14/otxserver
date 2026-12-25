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

#ifndef OTX_WINDOWS_WINDOW_FOCUS_H
#define OTX_WINDOWS_WINDOW_FOCUS_H

#include <windows.h>

inline bool showAndFocusWindow(HWND window)
{
	if (!window)
		return false;

	ShowWindow(window, IsIconic(window) ? SW_RESTORE : SW_SHOW);
	if (GetForegroundWindow() == window || SetForegroundWindow(window))
		return true;

	FLASHWINFO notification = {};
	notification.cbSize = sizeof(notification);
	notification.hwnd = window;
	notification.dwFlags = FLASHW_TRAY;
	notification.uCount = 3;
	FlashWindowEx(&notification);
	return false;
}

#endif // OTX_WINDOWS_WINDOW_FOCUS_H
