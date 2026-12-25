/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Thing: Base class for all map entities (items, creatures, tiles).
 * Provides parent traversal, tile lookup, throw range, pushability,
 * and removal state checks.
 */

#include "otpch.h"
#include "thing.h"

#include "cylinder.h"
#include "tile.h"
#include "item.h"
#include "creature.h"
#include "player.h"

Cylinder* Thing::getTopParent()
{
	Cylinder* aux = getParent();
	if (!aux)
		return dynamic_cast<Cylinder*>(this);

	while (aux->getParent())
		aux = aux->getParent();

	return aux;
}

const Cylinder* Thing::getTopParent() const
{
	const Cylinder* aux = getParent();
	if (!aux)
		return dynamic_cast<const Cylinder*>(this);

	while (aux->getParent())
		aux = aux->getParent();

	return aux;
}

Tile* Thing::getTile()
{
	Cylinder* cylinder = getTopParent();

	if (cylinder->getParent())
		cylinder = cylinder->getParent();

	return dynamic_cast<Tile*>(cylinder);
}

const Tile* Thing::getTile() const
{
	const Cylinder* cylinder = getTopParent();

	if (cylinder->getParent())
		cylinder = cylinder->getParent();

	return dynamic_cast<const Tile*>(cylinder);
}

Position Thing::getPosition() const
{
	if (const Tile* tile = getTile())
		return tile->getPosition();

	return Tile::nullTile.getPosition();
}

bool Thing::isRemoved() const
{
	const Cylinder* aux = getParent();
	return (!aux || aux->isRemoved());
}
