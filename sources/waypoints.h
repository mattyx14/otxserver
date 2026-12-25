/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Waypoints: Named map positions used by NPCs, scripts, and pathfinding.
 */

#ifndef OTX_WAYPOINTS_H
#define OTX_WAYPOINTS_H

#include "otsystem.h"
#include "position.h"
#include <map>
#include <memory>
#include <string>

class Waypoint
{
	public:
		Waypoint(const std::string& name, const Position& pos) : name_(name), pos_(pos) {}

		const std::string& getName() const { return name_; }
		const Position& getPosition() const { return pos_; }

	private:
		std::string name_;
		Position pos_;
};

using WaypointPtr = std::shared_ptr<Waypoint>;
using WaypointMap = std::map<std::string, WaypointPtr>;

class Waypoints
{
	public:
		// Add waypoint (does not overwrite silently)
		inline bool addWaypoint(const WaypointPtr& waypoint);

		WaypointPtr getWaypointByName(const std::string& name) const;

		const WaypointMap& getWaypointsMap() const { return waypoints_; }

	private:
		WaypointMap waypoints_;
};

inline bool Waypoints::addWaypoint(const WaypointPtr& waypoint)
{
	const std::string& name = waypoint->getName();

	// Avoid silent overwrite
	auto it = waypoints_.find(name);
	if (it != waypoints_.end())
		return false;

	waypoints_[name] = waypoint;
	return true;
}

inline WaypointPtr Waypoints::getWaypointByName(const std::string& name) const
{
	auto it = waypoints_.find(name);
	return (it != waypoints_.end()) ? it->second : nullptr;
}

#endif // OTX_WAYPOINTS_H
