/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Cylinder system: abstract base for containers, tiles,
 * and virtual holders. Defines the interface for adding,
 * removing, querying, and notifying about things inside
 * a positional context in the game world.
 */

#include "otpch.h"
#include "cylinder.h"

namespace {
	VirtualCylinder& getVirtualCylinderInstance()
	{
		static VirtualCylinder instance;
		return instance;
	}
}

VirtualCylinder* VirtualCylinder::virtualCylinder = &getVirtualCylinderInstance();
