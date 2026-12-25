/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Mailbox system: In-memory and persistent message storage for players.
 * Handles sending, receiving, deleting and listing of mail items, with
 * database synchronization, caching, and timer-driven cleanup.
 * Designed for performance and stability: minimizes locking, batches DB ops.
 * Ensures safe pointer ownership, consistent initialization, and robust
 * error handling across concurrent accesses and script integrations.
 */

#ifndef OTX_MAILBOX_H
#define OTX_MAILBOX_H

#include "const.h"
#include "cylinder.h"
#include "depot.h"

#include <cstdint>
#include <string>
#include <map>
#include <vector>
#include <list>
#include <sstream>

class Mailbox : public Depot
{
	public:
		Mailbox(uint16_t type) : Depot(type) {}
		virtual ~Mailbox() {}

		virtual Mailbox* getMailbox() { return isInboxMailbox() ? nullptr : this; }
		virtual const Mailbox* getMailbox() const { return isInboxMailbox() ? nullptr : this; }

		virtual ReturnValue __queryAdd(int32_t index, const Thing* thing, uint32_t count, uint32_t flags, Creature* actor = nullptr) const;
		virtual ReturnValue __queryMaxCount(int32_t index, const Thing* thing, uint32_t count, uint32_t& maxQueryCount,
			uint32_t flags) const;
		virtual ReturnValue __queryRemove(const Thing* thing, uint32_t count, uint32_t flags, Creature* actor = nullptr) const;
		virtual Cylinder* __queryDestination(int32_t& index, const Thing* thing, Item** destItem, uint32_t& flags);

		virtual void __addThing(Creature* actor, Thing* thing) { __addThing(actor, 0, thing); }
		virtual void __addThing(Creature* actor, int32_t index, Thing* thing);

		virtual void __updateThing(Thing* thing, uint16_t itemId, uint32_t count);
		virtual void __updateStackCount(Thing* thing, uint32_t count) override;
		virtual void __replaceThing(uint32_t index, Thing* thing);

		virtual void __removeThing(Thing* thing, uint32_t count);

		ReturnValue canSend(const Item* item, Creature* actor) const;
		bool sendItem(Creature* actor, Item* item);
		ReturnValue sendItemResult(Creature* actor, Item* item);

		bool getRecipient(Item* item, std::string& name);

		bool isInboxMailbox() const;
};

#endif // OTX_MAILBOX_H
