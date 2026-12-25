/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Reason184
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Crash save system: Saves the server state once after a fatal error before
 * the process terminates.
 */

#ifndef OTX_CRASHSAVE_H
#define OTX_CRASHSAVE_H

namespace CrashSave {
	void install();
	void save(const char* reason, bool freshStack = false);
}

#endif // OTX_CRASHSAVE_H
