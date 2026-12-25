/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Map system: Core world representation and spatial management.
 * Responsible for loading and validating map data, tile and house management,
 * pathfinding helpers, line-of-sight checks, item/creature placement, and
 * persistence hooks for dynamic map changes.
 * Designed for performance and stability: efficient memory layout for tiles,
 * safe concurrency for runtime queries and updates, and defensive checks to
 * prevent corrupt map states.
 * Expectations while providing clear extension points for server-side features (spawns, scripts, events).
 */

#ifndef OTX_MAP_H
#define OTX_MAP_H

#include "tools.h"
#include <unordered_map>
#include "fileloader.h"
#include "position.h"
#include "waypoints.h"
#include "tile.h"

class Creature;
class Player;
class Game;
class Tile;
class Map;

struct FindPathParams;

struct AStarNode
{
	AStarNode* parent;
	int_fast32_t f;
	uint16_t x;
	uint16_t y;
};

using std::shared_ptr;

#define MAP_MAX_LAYERS 16
#define MAX_NODES 512
#define GET_NODE_INDEX(a) (a - &nodes[0])
#define MAP_NORMALWALKCOST 10
#define MAP_DIAGONALWALKCOST 25

class AStarNodes
{
	public:
		AStarNodes(uint32_t x, uint32_t y);

		AStarNode* createOpenNode(AStarNode* parent, uint32_t x, uint32_t y, int_fast32_t f);
		AStarNode* getBestNode();
		void closeNode(AStarNode* node);
		void openNode(AStarNode* node);
		int_fast32_t getClosedNodes() const;
		AStarNode* getNodeByPosition(uint32_t x, uint32_t y);

		static int_fast32_t getMapWalkCost(AStarNode* node, const Position& neighborPos);
		static int_fast32_t getTileWalkCost(const Creature* creature, const Tile* tile);

	private:
		AStarNode nodes[MAX_NODES];
		bool openNodes[MAX_NODES];
		std::unordered_map<uint32_t, AStarNode*> nodeTable;
		size_t curNode;
		int_fast32_t closedNodes;
};

template <class T> class lessPointer
{
	public:
		bool operator()(T*& t1, T*& t2) const { return *t1 < *t2; }
};

#define FLOOR_BITS 3
#define FLOOR_SIZE (1 << FLOOR_BITS)
#define FLOOR_MASK (FLOOR_SIZE - 1)

struct Floor
{
	Floor();
	Tile* tiles[FLOOR_SIZE][FLOOR_SIZE];
};

class FrozenPathingConditionCall;
class QTreeLeafNode;

class QTreeNode
{
	public:
		QTreeNode();
		virtual ~QTreeNode();

		bool isLeaf() const { return m_isLeaf; }
		QTreeLeafNode* getLeaf(uint16_t x, uint16_t y);

		template <typename Leaf, typename Node> inline static Leaf getLeafStatic(Node node, uint32_t x, uint32_t y)
		{
			do
			{
				node = node->m_child[((x & 0x8000) >> 15) | ((y & 0x8000) >> 14)];
				if (!node)
				{
					return nullptr;
				}

				x <<= 1;
				y <<= 1;
			} while (!node->m_isLeaf);
			return reinterpret_cast<Leaf>(node);
		}

		QTreeLeafNode* createLeaf(uint16_t x, uint16_t y, uint16_t level);

	protected:
		bool m_isLeaf;
		QTreeNode* m_child[4];

		friend class Map;
};

class QTreeLeafNode : public QTreeNode
{
	public:
		QTreeLeafNode();
		virtual ~QTreeLeafNode();

		Floor* createFloor(uint16_t z);
		Floor* getFloor(uint16_t z) const { return m_array[z]; }

		QTreeLeafNode* stepSouth() { return m_leafS; }
		QTreeLeafNode* stepEast() { return m_leafE; }

		void addCreature(Creature* c);
		void removeCreature(Creature* c);

	protected:
		static bool newLeaf;

		QTreeLeafNode* m_leafS;
		QTreeLeafNode* m_leafE;

		Floor* m_array[MAP_MAX_LAYERS];
		CreatureVector creatureList;
		CreatureVector playerList;

		friend class Map;
		friend class QTreeNode;
};

class Map
{
	public:
		Map();
		virtual ~Map() {}

		static const int32_t maxViewportX = 11;
		static const int32_t maxViewportY = 11;
		static const int32_t maxClientViewportX = 8;
		static const int32_t maxClientViewportY = 6;

		bool loadMap(const std::string& identifier);
		bool saveMap();
		bool updateAuctions();

		Tile* getTile(int32_t x, int32_t y, int32_t z) const;
		Tile* getTile(const Position& pos) const { return getTile(pos.x, pos.y, pos.z); }

		void setTile(uint16_t x, uint16_t y, uint16_t z, Tile* newTile);
		void setTile(const Position& pos, Tile* newTile) { setTile(pos.x, pos.y, pos.z, newTile); }

		bool placeCreature(const Position& centerPos, Creature* creature, bool extendedPos = false, bool forceLogin = false);
		bool removeCreature(Creature* c);

		bool canThrowObjectTo(const Position& fromPos, const Position& toPos, bool checkLineOfSight = true,
			int32_t rangex = Map::maxClientViewportX, int32_t rangey = Map::maxClientViewportY,
			const Creature* creature = nullptr);

		bool isSightClear(const Position& fromPos, const Position& toPos, bool floorCheck, const Creature* creature = nullptr) const;
		bool checkSightLine(const Position& fromPos, const Position& toPos, const Creature* creature = nullptr) const;

		bool getPathTo(const Creature* creature, const Position& destPos, std::list<Direction>& listDir, int32_t maxDist = -1);
		bool getPathMatching(const Creature* creature, std::list<Direction>& dirList, const FrozenPathingConditionCall& pathCondition,
			const FindPathParams& fpp);

		QTreeLeafNode* getLeaf(uint16_t x, uint16_t y) { return root.getLeaf(x, y); }
		const Tile* canWalkTo(const Creature* creature, const Position& pos);
		Waypoints waypoints;

	protected:
		QTreeNode root;

		uint32_t mapWidth;
		uint32_t mapHeight;
		std::string spawnfile;
		std::string housefile;
		StringVec descriptions;

		SpectatorCache spectatorCache;
		SpectatorCache playersSpectatorCache;

		void clearSpectatorCache()
		{
			spectatorCache.clear();
			playersSpectatorCache.clear();
		}

		void getSpectatorsInternal(SpectatorVec& list, const Position& centerPos, int32_t minRangeX, int32_t maxRangeX, int32_t minRangeY,
			int32_t maxRangeY, int32_t minRangeZ, int32_t maxRangeZ, bool onlyPlayers) const;

		void getSpectators(SpectatorVec& list, const Position& centerPos, bool multifloor = false, bool onlyPlayers = false,
			int32_t minRangeX = 0, int32_t maxRangeX = 0, int32_t minRangeY = 0, int32_t maxRangeY = 0);

		friend class Game;
		friend class IOMap;
};

#endif // OTX_MAP_H
