/**
 * OTX Server 2 - OpenTibia Engine
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Position utilities: coordinate formatting and direction printing.
 */

#include "otpch.h"
#include "position.h"

std::ostream& operator<<(std::ostream& os, const Position& pos)
{
	os << "( " << std::setw(5) << std::setfill('0') << pos.x << " / " << std::setw(5) << std::setfill('0') << pos.y << " / " << std::setw(3)
		<< std::setfill('0') << pos.z << " )";
	return os;
}

std::ostream& operator<<(std::ostream& os, const Direction& dir)
{
	switch (dir)
	{
		case NORTH:
			os << "North";
			break;
		case EAST:
			os << "East";
			break;
		case SOUTH:
			os << "South";
			break;
		case WEST:
			os << "West";
			break;
		case SOUTHWEST:
			os << "South-West";
			break;
		case SOUTHEAST:
			os << "South-East";
			break;
		case NORTHWEST:
			os << "North-West";
			break;
		case NORTHEAST:
			os << "North-East";
			break;
		default:
			os << "No Direction";
			break;
	}

	return os;
}
