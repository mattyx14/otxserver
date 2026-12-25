/**
 * OTX Server 2 - OpenTibia Engine
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Position utilities: coordinates, direction handling, range checks,
 * and basic math operations for map navigation.
 */

#ifndef OTX_POSITION_H
#define OTX_POSITION_H

#include <cstdlib>
#include <cmath>
#include <iostream>
#include <vector>
#include <list>

enum Direction
{
	NORTH = 0,
	EAST = 1,
	SOUTH = 2,
	WEST = 3,
	SOUTHWEST = 4,
	SOUTHEAST = 5,
	NORTHWEST = 6,
	NORTHEAST = 7,
	NODIR = 8
};

typedef std::pair<int32_t, int32_t> PositionPair;
typedef std::vector<PositionPair> PairVector;
typedef std::vector<Direction> DirVector;
typedef std::list<Direction> DirList;

class Position
{
	public:
		Position() : x(0), y(0), z(0) {}
		Position(uint16_t _x, uint16_t _y, uint16_t _z) : x(_x), y(_y), z(_z) {}
		~Position() {}

		uint16_t x, y, z;

		template <uint16_t deltax, uint16_t deltay, uint16_t deltaz> inline static bool areInRange(const Position& p1, const Position& p2)
		{
			return !(std::abs(static_cast<int32_t>(p1.x - p2.x)) > deltax || std::abs(static_cast<int32_t>(p1.y - p2.y)) > deltay ||
				std::abs(static_cast<int32_t>(p1.z - p2.z)) > deltaz);
		}

		template <uint16_t deltax, uint16_t deltay> inline static bool areInRange(const Position& p1, const Position& p2)
		{
			return !(std::abs(static_cast<int32_t>(p1.x - p2.x)) > deltax || std::abs(static_cast<int32_t>(p1.y - p2.y)) > deltay);
		}

		static bool areInRange(const Position& r, const Position& p1, const Position& p2)
		{
			return !(std::abs(static_cast<int32_t>(p1.x - p2.x)) > r.x || std::abs(static_cast<int32_t>(p1.y - p2.y)) > r.y ||
				std::abs(static_cast<int32_t>(p1.z - p2.z)) > r.z);
		}

		// TFS 1.X Methods
		static int_fast32_t getOffsetX(const Position& p1, const Position& p2) { return p1.x - p2.x; }
		static int_fast32_t getOffsetY(const Position& p1, const Position& p2) { return p1.y - p2.y; }
		static int_fast16_t getOffsetZ(const Position& p1, const Position& p2) { return p1.z - p2.z; }

		static int32_t getDistanceX(const Position& p1, const Position& p2) { return std::abs(getOffsetX(p1, p2)); }
		static int32_t getDistanceY(const Position& p1, const Position& p2) { return std::abs(getOffsetY(p1, p2)); }
		static int16_t getDistanceZ(const Position& p1, const Position& p2) { return std::abs(getOffsetZ(p1, p2)); }

		bool operator<(const Position& p) const
		{
			if (z != p.z)
				return z < p.z;

			if (y != p.y)
				return y < p.y;

			return x < p.x;
		}

		bool operator>(const Position& p) const { return p < *this; }
		bool operator==(const Position& p) const { return x == p.x && y == p.y && z == p.z; }
		bool operator!=(const Position& p) const { return !(*this == p); }

		Position operator+(const Position& p1) const { return Position(x + p1.x, y + p1.y, z + p1.z); }
		Position operator-(const Position& p1) const { return Position(x - p1.x, y - p1.y, z - p1.z); }
};

std::ostream& operator<<(std::ostream&, const Position&);
std::ostream& operator<<(std::ostream&, const Direction&);

class PositionEx : public Position
{
	public:
		PositionEx() : Position(), stackpos(0) {}
		PositionEx(uint16_t _x, uint16_t _y, uint16_t _z, int16_t _stackpos) : Position(_x, _y, _z), stackpos(_stackpos) {}
		PositionEx(uint16_t _x, uint16_t _y, uint16_t _z) : Position(_x, _y, _z), stackpos(0) {}
		PositionEx(Position p) : Position(p.x, p.y, p.z), stackpos(0) {}
		PositionEx(Position p, int16_t _stackpos) : Position(p.x, p.y, p.z), stackpos(_stackpos) {}

		int16_t stackpos;

		bool operator==(const PositionEx& p) const { return x == p.x && y == p.y && z == p.z && stackpos == p.stackpos; }

		bool operator!=(const PositionEx& p) const { return !(*this == p); }
};

#endif // OTX_POSITION_H
