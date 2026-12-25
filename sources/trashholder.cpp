/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * TrashHolder: Special cylinder that destroys items or applies effects
 * when items or creatures interact with swimming pools or trash tiles.
 */

#include "otpch.h"
#include "trashholder.h"

#include "game.h"
#include "spells.h"
#include "const.h"

extern Game g_game;

void TrashHolder::__addThing(Creature* actor, int32_t /* index */, Thing* thing)
{
	Tile* tile = getTile();

	if (!tile)
		return;

	if (Item* item = thing->getItem())
	{
		if (item == this || !item->isMovable())
			return;

		if (g_game.isSwimmingPool(this, tile, true))
		{
			switch (item->getID())
			{
				case ITEM_WATERBALL_SPLASH:
					return;

				case ITEM_WATERBALL:
					g_game.transformItem(item, ITEM_WATERBALL_SPLASH);
					return;
			}
		}

		g_game.internalRemoveItem(actor, item);

		if (effect != MAGIC_EFFECT_NONE)
			g_game.addMagicEffect(getPosition(), effect);
	}
	else
	{
		Creature* creature = thing->getCreature();

		if (!creature)
			return;

		if (g_game.isSwimmingPool(this, tile, false))
		{
			Player* player = creature->getPlayer();

			if (player && player->getPosition() == player->getLastPosition())
			{
				Outfit_t outfit(SWIMMING_OUTFIT);
				Spell::CreateIllusion(player, outfit, -1);
			}
		}
	}
}
