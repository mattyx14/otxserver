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

#include "otpch.h"
#include <iomanip>
#include "iomap.h"
#include "map.h"
#include "tile.h"
#include "creature.h"
#include "player.h"
#include "combat.h"
#include "iomapserialize.h"
#include "items.h"
#include "game.h"

extern Game g_game;

Map::Map()
{
	mapWidth = 0;
	mapHeight = 0;
}

bool Map::loadMap(const std::string& identifier)
{
	int64_t start = OTSYS_TIME();
	IOMap* loader = new IOMap();
	if (!loader->loadMap(this, identifier))
	{
		std::clog << "> FATAL: OTBM Loader - " << loader->getLastErrorString() << std::endl;
		delete loader;
		return false;
	}

	std::clog << "[MAP] Loading time: " << (OTSYS_TIME() - start) / 1000.0 << " seconds.\n";
	start = OTSYS_TIME();

	if (!loader->loadSpawns(this))
		std::clog << "[WARN] Could not load spawn data.\n";

	if (!loader->loadHouses(this))
		std::clog << "[WARN] Could not load house data.\n";

	delete loader;

	std::clog << "[MAP] Parsing time: " << (OTSYS_TIME() - start) / 1000.0 << " seconds.\n";
	start = OTSYS_TIME();

	IOMapSerialize::getInstance()->updateHouses();
	IOMapSerialize::getInstance()->updateAuctions();
	std::clog << "[MAP] Synchronization time: " << (OTSYS_TIME() - start) / 1000.0 << " seconds.\n";

	start = OTSYS_TIME();
	IOMapSerialize::getInstance()->loadHouses();
	IOMapSerialize::getInstance()->loadMap(this);

	std::clog << "[MAP] Unserialization time: " << (OTSYS_TIME() - start) / 1000.0 << " seconds.\n";
	return true;
}

bool Map::saveMap()
{
	IOMapSerialize* IOLoader = IOMapSerialize::getInstance();
	bool saved = false;

	for (uint32_t tries = 0; tries < 3; ++tries)
	{
		if (!IOLoader->saveHouses())
			continue;

		saved = true;
		break;
	}

	if (!saved)
		return false;

	saved = false;
	for (uint32_t tries = 0; tries < 3; ++tries)
	{
		if (!IOLoader->saveMap(this))
			continue;

		saved = true;
		break;
	}

	return saved;
}

bool Map::updateAuctions()
{
	return IOMapSerialize::getInstance()->updateAuctions();
}

Tile* Map::getTile(int32_t x, int32_t y, int32_t z) const
{
	if (x < 0 || x > 0xFFFF || y < 0 || y > 0xFFFF || z < 0 || z >= MAP_MAX_LAYERS)
		return nullptr;

	const QTreeLeafNode* leaf =
		QTreeNode::getLeafStatic<const QTreeLeafNode*, const QTreeNode*>(&root, static_cast<uint32_t>(x), static_cast<uint32_t>(y));
	if (!leaf)
		return nullptr;

	const Floor* floor = leaf->getFloor(static_cast<uint16_t>(z));
	if (!floor)
		return nullptr;

	return floor->tiles[x & FLOOR_MASK][y & FLOOR_MASK];
}

void Map::setTile(uint16_t x, uint16_t y, uint16_t z, Tile* newTile)
{
	if (z >= MAP_MAX_LAYERS)
	{
		std::clog << "[Error - Map::setTile]: Attempt to set tile on invalid Z coordinate - " << z << std::endl;
		return;
	}

	QTreeLeafNode::newLeaf = false;
	QTreeLeafNode* leaf = root.createLeaf(x, y, 15);
	if (QTreeLeafNode::newLeaf)
	{
		if (QTreeLeafNode* northLeaf = root.getLeaf(x, static_cast<uint16_t>(y - FLOOR_SIZE)))
			northLeaf->m_leafS = leaf;

		if (QTreeLeafNode* westLeaf = root.getLeaf(static_cast<uint16_t>(x - FLOOR_SIZE), y))
			westLeaf->m_leafE = leaf;

		if (QTreeLeafNode* southLeaf = root.getLeaf(x, static_cast<uint16_t>(y + FLOOR_SIZE)))
			leaf->m_leafS = southLeaf;

		if (QTreeLeafNode* eastLeaf = root.getLeaf(static_cast<uint16_t>(x + FLOOR_SIZE), y))
			leaf->m_leafE = eastLeaf;
	}

	const uint32_t offsetX = x & FLOOR_MASK;
	const uint32_t offsetY = y & FLOOR_MASK;

	Floor* floor = leaf->createFloor(z);
	if (!floor->tiles[offsetX][offsetY])
	{
		floor->tiles[offsetX][offsetY] = newTile;
		newTile->qt_node = leaf;
	}
	else
	{
		std::clog << "[Error - Map::setTile] Tile already exists - pos " << offsetX << "/" << offsetY << "/" << z << std::endl;
	}

	if (newTile->hasFlag(TILESTATE_REFRESH))
	{
		RefreshBlock_t rb;
		if (TileItemVector* tileItems = newTile->getItemList())
		{
			for (ItemVector::iterator it = tileItems->getBeginDownItem(); it != tileItems->getEndDownItem(); ++it)
				rb.list.push_back((*it)->clone());
		}

		rb.lastRefresh = OTSYS_TIME();
		g_game.addRefreshTile(newTile, rb);
	}
}

bool Map::placeCreature(const Position& centerPos, Creature* creature, bool extendedPos, bool forceLogin)
{
	if (!creature)
		return false;

	bool foundTile = false;
	bool placeInPz = false;

	Tile* tile = getTile(centerPos);
	if (tile && !extendedPos)
	{
		placeInPz = tile->hasFlag(TILESTATE_PROTECTIONZONE);
		uint32_t flags = FLAG_IGNOREBLOCKITEM;
		if (creature->isAccountManager())
			flags |= FLAG_IGNOREBLOCKCREATURE;

		const ReturnValue ret = tile->__queryAdd(0, creature, 1, flags);
		if (forceLogin || ret == RET_NOERROR || ret == RET_PLAYERISNOTINVITED)
			foundTile = true;
	}

	size_t shufflePos = 0;
	PairVector relList;

	if (extendedPos)
	{
		shufflePos = 8;
		relList.push_back(PositionPair(-2, 0));
		relList.push_back(PositionPair(0, -2));
		relList.push_back(PositionPair(0, 2));
		relList.push_back(PositionPair(2, 0));
		std::shuffle(relList.begin(), relList.end(), global_rng());
	}

	relList.push_back(PositionPair(-1, -1));
	relList.push_back(PositionPair(-1, 0));
	relList.push_back(PositionPair(-1, 1));
	relList.push_back(PositionPair(0, -1));
	relList.push_back(PositionPair(0, 1));
	relList.push_back(PositionPair(1, -1));
	relList.push_back(PositionPair(1, 0));
	relList.push_back(PositionPair(1, 1));
	std::shuffle(relList.begin() + shufflePos, relList.end(), global_rng());

	const uint32_t radius = 1;
	Position tryPos;

	for (uint32_t n = 1; n <= radius && !foundTile; ++n)
	{
		for (PairVector::iterator it = relList.begin(); it != relList.end() && !foundTile; ++it)
		{
			const int32_t dx = it->first * static_cast<int32_t>(n);
			const int32_t dy = it->second * static_cast<int32_t>(n);

			tryPos = centerPos;
			tryPos.x += dx;
			tryPos.y += dy;

			tile = getTile(tryPos);
			if (!tile || (placeInPz && !tile->hasFlag(TILESTATE_PROTECTIONZONE)))
				continue;

			if (tile->__queryAdd(0, creature, 1, 0) == RET_NOERROR)
			{
				if (!extendedPos)
				{
					foundTile = true;
					break;
				}

				if (isSightClear(centerPos, tryPos, false))
				{
					foundTile = true;
					break;
				}
			}
		}
	}

	if (!foundTile)
		return false;

	int32_t index = 0;
	uint32_t flags = 0;
	Item* toItem = nullptr;

	if (Cylinder* toCylinder = tile->__queryDestination(index, creature, &toItem, flags))
	{
		toCylinder->__internalAddThing(creature);
		if (Tile* toTile = toCylinder->getTile())
			toTile->qt_node->addCreature(creature);

		return true;
	}

	return false;
}

bool Map::removeCreature(Creature* creature)
{
	if (!creature)
		return false;

	Tile* tile = creature->getTile();
	if (!tile)
		return false;

	if (tile->qt_node)
		tile->qt_node->removeCreature(creature);

	tile->__removeThing(creature, 0);
	return true;
}

void Map::getSpectatorsInternal(SpectatorVec& list, const Position& centerPos, int32_t minRangeX, int32_t maxRangeX, int32_t minRangeY,
	int32_t maxRangeY, int32_t minRangeZ, int32_t maxRangeZ, bool onlyPlayers) const
{
	int_fast16_t min_y = centerPos.y + minRangeY;
	int_fast16_t min_x = centerPos.x + minRangeX;
	int_fast16_t max_y = centerPos.y + maxRangeY;
	int_fast16_t max_x = centerPos.x + maxRangeX;

	int32_t minoffset = static_cast<int32_t>(centerPos.z) - maxRangeZ;
	uint16_t x1 = std::min<uint32_t>(0xFFFF, std::max<int32_t>(0, min_x + minoffset));
	uint16_t y1 = std::min<uint32_t>(0xFFFF, std::max<int32_t>(0, min_y + minoffset));

	int32_t maxoffset = static_cast<int32_t>(centerPos.z) - minRangeZ;
	uint16_t x2 = std::min<uint32_t>(0xFFFF, std::max<int32_t>(0, max_x + maxoffset));
	uint16_t y2 = std::min<uint32_t>(0xFFFF, std::max<int32_t>(0, max_y + maxoffset));

	int32_t startx1 = x1 - (x1 % FLOOR_SIZE);
	int32_t starty1 = y1 - (y1 % FLOOR_SIZE);
	int32_t endx2 = x2 - (x2 % FLOOR_SIZE);
	int32_t endy2 = y2 - (y2 % FLOOR_SIZE);

	const QTreeLeafNode* leafS = QTreeNode::getLeafStatic<const QTreeLeafNode*, const QTreeNode*>(&root, startx1, starty1);
	const QTreeLeafNode* leafE;

	for (int_fast32_t ny = starty1; ny <= endy2; ny += FLOOR_SIZE)
	{
		leafE = leafS;
		for (int_fast32_t nx = startx1; nx <= endx2; nx += FLOOR_SIZE)
		{
			if (leafE)
			{
				const CreatureVector& node_list = onlyPlayers ? leafE->playerList : leafE->creatureList;
				for (Creature* creature : node_list)
				{
					const Position& cpos = creature->getPosition();
					if (cpos.z < minRangeZ || cpos.z > maxRangeZ)
						continue;

					int_fast16_t offsetZ = Position::getOffsetZ(centerPos, cpos);
					if (cpos.y < min_y + offsetZ || cpos.y > max_y + offsetZ)
						continue;

					if (cpos.x < min_x + offsetZ || cpos.x > max_x + offsetZ)
						continue;

					list.insert(creature);
				}

				leafE = leafE->m_leafE;
			}
			else
			{
				leafE = QTreeNode::getLeafStatic<const QTreeLeafNode*, const QTreeNode*>(&root, nx + FLOOR_SIZE, ny);
			}
		}

		if (leafS)
			leafS = leafS->m_leafS;
		else
			leafS = QTreeNode::getLeafStatic<const QTreeLeafNode*, const QTreeNode*>(&root, startx1, ny + FLOOR_SIZE);
	}
}

void Map::getSpectators(SpectatorVec& list, const Position& centerPos, bool multifloor, bool onlyPlayers, int32_t minRangeX,
	int32_t maxRangeX, int32_t minRangeY, int32_t maxRangeY)
{
	if (centerPos.z >= MAP_MAX_LAYERS)
		return;

	bool foundCache = false;
	bool cacheResult = false;

	minRangeX = (minRangeX == 0 ? -maxViewportX : -minRangeX);
	maxRangeX = (maxRangeX == 0 ? maxViewportX : maxRangeX);
	minRangeY = (minRangeY == 0 ? -maxViewportY : -minRangeY);
	maxRangeY = (maxRangeY == 0 ? maxViewportY : maxRangeY);

	bool fullView =
		(minRangeX == -maxViewportX && maxRangeX == maxViewportX && minRangeY == -maxViewportY && maxRangeY == maxViewportY && multifloor);

	if (fullView)
	{
		if (onlyPlayers)
		{
			auto it = playersSpectatorCache.find(centerPos);
			if (it != playersSpectatorCache.end())
			{
				list.insert(it->second.begin(), it->second.end());
				foundCache = true;
			}
		}

		if (!foundCache)
		{
			auto it = spectatorCache.find(centerPos);
			if (it != spectatorCache.end())
			{
				if (!onlyPlayers)
				{
					list.insert(it->second.begin(), it->second.end());
				}
				else
				{
					for (Creature* spectator : it->second)
						if (spectator->getPlayer())
							list.insert(spectator);
				}

				foundCache = true;
			}
			else
			{
				cacheResult = true;
			}
		}
	}

	if (!foundCache)
	{
		int32_t minRangeZ;
		int32_t maxRangeZ;

		if (multifloor)
		{
			if (centerPos.z > 7)
			{
				minRangeZ = std::max<int32_t>(centerPos.z - 2, 0);
				maxRangeZ = std::min<int32_t>(centerPos.z + 2, MAP_MAX_LAYERS - 1);
			}
			else if (centerPos.z == 6)
			{
				minRangeZ = 0;
				maxRangeZ = 8;
			}
			else if (centerPos.z == 7)
			{
				minRangeZ = 0;
				maxRangeZ = 9;
			}
			else
			{
				minRangeZ = 0;
				maxRangeZ = 7;
			}
		}
		else
		{
			minRangeZ = centerPos.z;
			maxRangeZ = centerPos.z;
		}

		getSpectatorsInternal(list, centerPos, minRangeX, maxRangeX, minRangeY, maxRangeY, minRangeZ, maxRangeZ, onlyPlayers);

		if (cacheResult)
		{
			if (onlyPlayers)
				playersSpectatorCache[centerPos] = list;
			else
				spectatorCache[centerPos] = list;
		}
	}
}

bool Map::canThrowObjectTo(
	const Position& fromPos, const Position& toPos, bool checkLineOfSight, int32_t rangex, int32_t rangey, const Creature* creature)
{
	if ((fromPos.z >= 8 && toPos.z < 8) || (toPos.z >= 8 && fromPos.z < 8))
		return false;

	int32_t deltaz = std::abs(fromPos.z - toPos.z);
	if (deltaz > 2)
		return false;

	int32_t deltax = std::abs(fromPos.x - toPos.x);
	int32_t deltay = std::abs(fromPos.y - toPos.y);

	if (deltax - deltaz > rangex || deltay - deltaz > rangey)
		return false;

	if (!checkLineOfSight)
		return true;

	return isSightClear(fromPos, toPos, false, creature);
}

bool Map::checkSightLine(const Position& fromPos, const Position& toPos, const Creature* creature) const
{
	if (fromPos == toPos)
		return true;

	Position start(fromPos.z > toPos.z ? toPos : fromPos);
	Position dest(fromPos.z > toPos.z ? fromPos : toPos);

	int8_t mx = (start.x < dest.x ? 1 : (start.x == dest.x ? 0 : -1));
	int8_t my = (start.y < dest.y ? 1 : (start.y == dest.y ? 0 : -1));

	int32_t A = dest.y - start.y;
	int32_t B = start.x - dest.x;
	int32_t C = -(A * dest.x + B * dest.y);

	while (!Position::areInRange<0, 0, 15>(start, dest))
	{
		int32_t move_hor = std::abs(A * (start.x + mx) + B * start.y + C);
		int32_t move_ver = std::abs(A * start.x + B * (start.y + my) + C);
		int32_t move_cross = std::abs(A * (start.x + mx) + B * (start.y + my) + C);

		if (start.y != dest.y && (start.x == dest.x || move_hor > move_ver || move_hor > move_cross))
			start.y += my;

		if (start.x != dest.x && (start.y == dest.y || move_ver > move_hor || move_ver > move_cross))
			start.x += mx;

		const Tile* tile = const_cast<Map*>(this)->getTile(start.x, start.y, start.z);
		if (tile && tile->hasBlockingPropertyForCreature(BLOCKPROJECTILE, creature))
			return false;
	}

	while (start.z != dest.z)
	{
		const Tile* tile = const_cast<Map*>(this)->getTile(start.x, start.y, start.z);
		if (tile && tile->getThingCount() > 0)
			return false;

		start.z++;
	}

	return true;
}

bool Map::isSightClear(const Position& fromPos, const Position& toPos, bool floorCheck, const Creature* creature) const
{
	if (floorCheck && fromPos.z != toPos.z)
		return false;

	return checkSightLine(fromPos, toPos, creature) || checkSightLine(toPos, fromPos, creature);
}

const Tile* Map::canWalkTo(const Creature* creature, const Position& pos)
{
	Tile* tile = getTile(pos);
	if (creature->getTile() != tile && (!tile || tile->__queryAdd(0, creature, 1, FLAG_PATHFINDING) != RET_NOERROR))
		return nullptr;

	return tile;
}

bool Map::getPathTo(const Creature* creature, const Position& destPos, std::list<Direction>& listDir, int32_t maxSearchDist)
{
	FindPathParams fpp;
	fpp.maxSearchDist = maxSearchDist;
	getPathMatching(creature, listDir, FrozenPathingConditionCall(destPos, creature), fpp);
	return !listDir.empty();
}

bool Map::getPathMatching(
	const Creature* creature, std::list<Direction>& dirList, const FrozenPathingConditionCall& pathCondition, const FindPathParams& fpp)
{
	dirList.clear();

	Position pos = creature->getPosition();
	Position endPos;

	AStarNodes nodes(pos.x, pos.y);
	int32_t bestMatch = 0;

	static int_fast32_t dirNeighbors[8][5][2] = {
		{{-1, 0}, {0, 1}, {1, 0}, {1, 1}, {-1, 1}},
		{{-1, 0}, {0, 1}, {0, -1}, {-1, -1}, {-1, 1}},
		{{-1, 0}, {1, 0}, {0, -1}, {-1, -1}, {1, -1}},
		{{0, 1}, {1, 0}, {0, -1}, {1, -1}, {1, 1}},
		{{1, 0}, {0, -1}, {-1, -1}, {1, -1}, {1, 1}},
		{{-1, 0}, {0, -1}, {-1, -1}, {1, -1}, {-1, 1}},
		{{0, 1}, {1, 0}, {1, -1}, {1, 1}, {-1, 1}},
		{{-1, 0}, {0, 1}, {-1, -1}, {1, 1}, {-1, 1}}
	};

	static int_fast32_t allNeighbors[8][2] = {{-1, 0}, {0, 1}, {1, 0}, {0, -1}, {-1, -1}, {1, -1}, {1, 1}, {-1, 1}};

	const Position startPos = pos;
	AStarNode* found = nullptr;

	while (fpp.maxSearchDist != -1 || nodes.getClosedNodes() < fpp.maxClosedNodes)
	{
		AStarNode* n = nodes.getBestNode();
		if (!n)
		{
			if (found)
				break;

			return false;
		}

		const int_fast32_t x = n->x;
		const int_fast32_t y = n->y;

		pos.x = x;
		pos.y = y;

		if (pathCondition(startPos, pos, fpp, bestMatch))
		{
			found = n;
			endPos = pos;
			if (bestMatch == 0)
				break;
		}

		uint_fast32_t dirCount;
		int_fast32_t* neighbors;

		if (creature->getMonster())
		{
			dirCount = fpp.allowDiagonal ? 8u : 4u;
			neighbors = *allNeighbors;
		}
		else if (n->parent)
		{
			const int_fast32_t offset_x = n->parent->x - x;
			const int_fast32_t offset_y = n->parent->y - y;

			if (offset_y == 0)
			{
				neighbors = (offset_x == -1 ? *dirNeighbors[WEST] : *dirNeighbors[EAST]);
			}
			else if (!fpp.allowDiagonal || offset_x == 0)
			{
				neighbors = (offset_y == -1 ? *dirNeighbors[NORTH] : *dirNeighbors[SOUTH]);
			}
			else if (offset_y == -1)
			{
				neighbors = (offset_x == -1 ? *dirNeighbors[NORTHWEST] : *dirNeighbors[NORTHEAST]);
			}
			else
			{
				neighbors = (offset_x == -1 ? *dirNeighbors[SOUTHWEST] : *dirNeighbors[SOUTHEAST]);
			}

			dirCount = fpp.allowDiagonal ? 5u : 3u;
		}
		else
		{
			dirCount = 8u;
			neighbors = *allNeighbors;
		}

		const int_fast32_t f = n->f;

		for (uint_fast32_t i = 0; i < dirCount; ++i)
		{
			pos.x = x + *neighbors++;
			pos.y = y + *neighbors++;

			if (fpp.maxSearchDist != -1 &&
				(std::abs(startPos.x - pos.x) > fpp.maxSearchDist || std::abs(startPos.y - pos.y) > fpp.maxSearchDist))
				continue;

			if (fpp.keepDistance && !pathCondition.isInRange(startPos, pos, fpp))
				continue;

			const Tile* tile;
			AStarNode* neighborNode = nodes.getNodeByPosition(pos.x, pos.y);

			if (neighborNode)
			{
				tile = getTile(pos.x, pos.y, pos.z);
			}
			else
			{
				tile = canWalkTo(creature, pos);
				if (!tile)
					continue;
			}

			const int_fast32_t cost = AStarNodes::getMapWalkCost(n, pos);
			const int_fast32_t extraCost = AStarNodes::getTileWalkCost(creature, tile);
			const int_fast32_t newf = f + cost + extraCost;

			if (neighborNode)
			{
				if (neighborNode->f <= newf)
					continue;

				neighborNode->f = newf;
				neighborNode->parent = n;
				nodes.openNode(neighborNode);
			}
			else
			{
				neighborNode = nodes.createOpenNode(n, pos.x, pos.y, newf);
				if (!neighborNode)
				{
					if (found)
						break;

					return false;
				}
			}
		}

		nodes.closeNode(n);
	}

	if (!found)
		return false;

	int_fast32_t prevx = endPos.x;
	int_fast32_t prevy = endPos.y;

	found = found->parent;

	while (found)
	{
		pos.x = found->x;
		pos.y = found->y;

		int_fast32_t dx = pos.x - prevx;
		int_fast32_t dy = pos.y - prevy;

		prevx = pos.x;
		prevy = pos.y;

		if (dx == 1 && dy == 1)
			dirList.push_front(NORTHWEST);
		else if (dx == -1 && dy == 1)
			dirList.push_front(NORTHEAST);
		else if (dx == 1 && dy == -1)
			dirList.push_front(SOUTHWEST);
		else if (dx == -1 && dy == -1)
			dirList.push_front(SOUTHEAST);
		else if (dx == 1)
			dirList.push_front(WEST);
		else if (dx == -1)
			dirList.push_front(EAST);
		else if (dy == 1)
			dirList.push_front(NORTH);
		else if (dy == -1)
			dirList.push_front(SOUTH);

		found = found->parent;
	}

	return true;
}

AStarNodes::AStarNodes(uint32_t x, uint32_t y) : openNodes()
{
	curNode = 1;
	closedNodes = 0;

	for (size_t i = 0; i < MAX_NODES; ++i)
		openNodes[i] = false;

	openNodes[0] = true;

	AStarNode& startNode = nodes[0];
	startNode.parent = nullptr;
	startNode.x = static_cast<uint16_t>(x);
	startNode.y = static_cast<uint16_t>(y);
	startNode.f = 0;

	const uint32_t key = (startNode.x << 16) | startNode.y;
	nodeTable[key] = &startNode;
}

AStarNode* AStarNodes::createOpenNode(AStarNode* parent, uint32_t x, uint32_t y, int_fast32_t f)
{
	if (curNode >= MAX_NODES)
		return nullptr;

	const size_t idx = curNode++;
	openNodes[idx] = true;

	AStarNode* node = &nodes[idx];
	node->parent = parent;
	node->x = static_cast<uint16_t>(x);
	node->y = static_cast<uint16_t>(y);
	node->f = f;

	const uint32_t key = (node->x << 16) | node->y;
	nodeTable[key] = node;

	return node;
}

AStarNode* AStarNodes::getBestNode()
{
	int32_t best_f = std::numeric_limits<int32_t>::max();
	int32_t best_idx = -1;

	for (size_t i = 0; i < curNode; ++i)
	{
		if (openNodes[i] && nodes[i].f < best_f)
		{
			best_f = nodes[i].f;
			best_idx = static_cast<int32_t>(i);
		}
	}

	return (best_idx >= 0 ? &nodes[best_idx] : nullptr);
}

void AStarNodes::closeNode(AStarNode* node)
{
	const size_t idx = GET_NODE_INDEX(node);
	if (idx >= MAX_NODES)
		return;

	if (openNodes[idx])
	{
		openNodes[idx] = false;
		++closedNodes;
	}
}

void AStarNodes::openNode(AStarNode* node)
{
	const size_t idx = GET_NODE_INDEX(node);
	if (idx >= MAX_NODES)
		return;

	if (!openNodes[idx])
	{
		openNodes[idx] = true;
		--closedNodes;
	}
}

int_fast32_t AStarNodes::getClosedNodes() const
{
	return closedNodes;
}

AStarNode* AStarNodes::getNodeByPosition(uint32_t x, uint32_t y)
{
	const uint32_t key = ((x & 0xFFFF) << 16) | (y & 0xFFFF);
	auto it = nodeTable.find(key);
	return (it != nodeTable.end() ? it->second : nullptr);
}

int_fast32_t AStarNodes::getMapWalkCost(AStarNode* node, const Position& neighborPos)
{
	if (std::abs(static_cast<int32_t>(node->x) - neighborPos.x) == std::abs(static_cast<int32_t>(node->y) - neighborPos.y))
		return MAP_DIAGONALWALKCOST;

	return MAP_NORMALWALKCOST;
}

int_fast32_t AStarNodes::getTileWalkCost(const Creature* creature, const Tile* tile)
{
	int_fast32_t cost = 0;

	if (tile->getTopVisibleCreature(creature))
		cost += MAP_NORMALWALKCOST * 3;

	auto isHarmful = [&](const MagicField* field)
	{
		const ConditionDamage* condition = dynamic_cast<const ConditionDamage*>(Item::items[field->getID()].condition);
		return condition && condition->getTotalDamage() > 0 && !creature->isImmune(field->getCombatType());
	};
	if (tile->hasFieldMatching(std::move(isHarmful)))
		cost += MAP_NORMALWALKCOST * 3;

	return cost;
}

QTreeNode::QTreeNode()
{
	m_isLeaf = false;
	for (int32_t i = 0; i < 4; ++i)
		m_child[i] = nullptr;
}

QTreeNode::~QTreeNode()
{
	for (int32_t i = 0; i < 4; ++i)
		delete m_child[i];
}

QTreeLeafNode* QTreeNode::getLeaf(uint16_t x, uint16_t y)
{
	if (m_isLeaf)
		return static_cast<QTreeLeafNode*>(this);

	uint32_t index = ((x & 0x8000) >> 15) | ((y & 0x8000) >> 14);
	QTreeNode* child = m_child[index];

	if (child)
		return child->getLeaf(static_cast<uint16_t>(x << 1), static_cast<uint16_t>(y << 1));

	return nullptr;
}

QTreeLeafNode* QTreeNode::createLeaf(uint16_t x, uint16_t y, uint16_t level)
{
	if (!m_isLeaf)
	{
		uint32_t index = ((x & 0x8000) >> 15) | ((y & 0x8000) >> 14);

		if (!m_child[index])
		{
			if (level != FLOOR_BITS)
			{
				m_child[index] = new QTreeNode();
			}
			else
			{
				m_child[index] = new QTreeLeafNode();
				QTreeLeafNode::newLeaf = true;
			}
		}

		return m_child[index]->createLeaf(static_cast<uint16_t>(x << 1), static_cast<uint16_t>(y << 1), static_cast<uint16_t>(level - 1));
	}

	return static_cast<QTreeLeafNode*>(this);
}

bool QTreeLeafNode::newLeaf = false;

QTreeLeafNode::QTreeLeafNode()
{
	for (int32_t i = 0; i < MAP_MAX_LAYERS; ++i)
		m_array[i] = nullptr;

	m_isLeaf = true;
	m_leafS = nullptr;
	m_leafE = nullptr;
}

QTreeLeafNode::~QTreeLeafNode()
{
	for (int32_t i = 0; i < MAP_MAX_LAYERS; ++i)
		delete m_array[i];
}

Floor* QTreeLeafNode::createFloor(uint16_t z)
{
	if (!m_array[z])
		m_array[z] = new Floor();

	return m_array[z];
}

void QTreeLeafNode::addCreature(Creature* c)
{
	creatureList.push_back(c);
	if (c->getPlayer())
		playerList.push_back(c);
}

void QTreeLeafNode::removeCreature(Creature* c)
{
	auto it = std::find(creatureList.begin(), creatureList.end(), c);
	if (it != creatureList.end())
		creatureList.erase(it);

	if (c->getPlayer())
	{
		auto pit = std::find(playerList.begin(), playerList.end(), c);
		if (pit != playerList.end())
			playerList.erase(pit);
	}
}

Floor::Floor()
{
	for (int32_t i = 0; i < FLOOR_SIZE; ++i)
		for (int32_t j = 0; j < FLOOR_SIZE; ++j)
			tiles[i][j] = nullptr;
}
