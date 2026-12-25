/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Teleport: Handles teleport destination storage, serialization, creature/item
 * movement through teleports, and magic effect dispatching.
 */

#include "otpch.h"
#include "teleport.h"

#include "game.h"

extern Game g_game;

Attr_ReadValue Teleport::readAttr(AttrTypes_t attr, PropStream& propStream)
{
	if (attr != ATTR_TELE_DEST)
		return Item::readAttr(attr, propStream);

	TeleportDest* dest = nullptr;
	if (!propStream.getStruct(dest))
		return ATTR_READ_ERROR;

	setDestination(Position(dest->_x, dest->_y, dest->_z));
	return ATTR_READ_CONTINUE;
}

bool Teleport::serializeAttr(PropWriteStream& propWriteStream) const
{
	const bool ret = Item::serializeAttr(propWriteStream);
	propWriteStream.addByte(ATTR_TELE_DEST);

	TeleportDest dest;
	dest._x = destination.x;
	dest._y = destination.y;
	dest._z = destination.z;

	propWriteStream.addType(dest);
	return ret;
}

void Teleport::__addThing(Creature* actor, int32_t, Thing* thing)
{
	if (!thing || thing == this || thing->isRemoved())
		return;

	Tile* destTile = g_game.getTile(destination);
	if (!destTile)
		return;

	if (destTile->hasFlag(TILESTATE_TELEPORT))
	{
		std::clog << "[Warning - Teleport] The teleport at " << getPosition() << " leads to another teleport, this could cause a crash!"
			<< std::endl;
		return;
	}

	if (Creature* creature = thing->getCreature())
	{
		g_game.addMagicEffect(creature->getPosition(), MAGIC_EFFECT_TELEPORT, creature->isGhost());
		creature->getTile()->moveCreature(actor, creature, destTile);
		g_game.addMagicEffect(destTile->getPosition(), MAGIC_EFFECT_TELEPORT, creature->isGhost());
		return;
	}

	if (Item* item = thing->getItem())
	{
		g_game.addMagicEffect(item->getPosition(), MAGIC_EFFECT_TELEPORT);
		g_game.internalMoveItem(actor, item->getTile(), destTile, INDEX_WHEREEVER, item, item->getItemCount(), nullptr);
		g_game.addMagicEffect(destTile->getPosition(), MAGIC_EFFECT_TELEPORT);
	}
}
