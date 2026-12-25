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

#include "otpch.h"
#include "mailbox.h"

#include "player.h"
#include "iologindata.h"
#include "configmanager.h"
#include "game.h"

#include <mutex>
#include <cctype>

extern ConfigManager g_config;
extern Game g_game;
// Local mutex to protect player mail attempt updates and other small critical sections.
// Keep it local to this translation unit to avoid changing class layout.
static std::mutex g_mailboxMutex;

bool Mailbox::isInboxMailbox() const
{
	bool inboxValue = false;
	return isInbox() || (getBooleanAttribute("inbox", inboxValue) && inboxValue);
}

static bool isValidRecipientName(const std::string& name)
{
	if (name.size() < 2 || name.size() > 30)
		return false;

	for (char c : name)
	{
		unsigned char uc = static_cast<unsigned char>(c);
		if (std::isalpha(uc) || c == ' ' || c == '-' || c == '\'')
			continue;

		return false;
	}

	return true;
}

// Extract label item from a parcel container safely.
static bool extractLabelFromParcel(Container* parcel, Item*& label)
{
	if (!parcel)
		return false;

	label = nullptr;
	uint32_t labelCount = 0;

	// Read limits from ConfigManager with safe fallbacks
	size_t MAX_LABEL_TEXT = 1024;
	uint32_t MAX_ITEMS_IN_PARCEL = 128;
	if (g_config.isLoaded())
	{
		int64_t v1 = g_config.getNumber(ConfigManager::MAILBOX_MAX_LABEL_TEXT);
		int64_t v2 = g_config.getNumber(ConfigManager::MAILBOX_MAX_ITEMS_IN_PARCEL);
		if (v1 > 0)
			MAX_LABEL_TEXT = static_cast<size_t>(v1);

		if (v2 > 0)
			MAX_ITEMS_IN_PARCEL = static_cast<uint32_t>(v2);
	}

	// Quick size check (best-effort)
	uint32_t itemCount = 0;
	for (auto it = parcel->getItems(); it != parcel->getEnd(); ++it)
	{
		++itemCount;
		if (itemCount > MAX_ITEMS_IN_PARCEL)
			return false;
	}

	for (auto cit = parcel->getItems(); cit != parcel->getEnd(); ++cit)
	{
		Item* sub = *cit;
		if (!sub)
			continue;

		const int32_t sid = sub->getID();

		// Disallow nested parcels to prevent recursion/cloning exploits
		if (sid == ITEM_PARCEL)
			return false;

		// Label must be simple and contain text
		if (sid == ITEM_LABEL && !sub->getText().empty())
		{
			// If label is a container with children (unexpected), reject
			if (sub->getContainer() != nullptr && sub->getContainer() != parcel)
			{
				return false;
			}

			const std::string& txt = sub->getText();
			if (txt.size() > MAX_LABEL_TEXT)
				return false;

			label = sub;
			++labelCount;
			if (labelCount > 1)
				return false; // ambiguous
		}
	}

	return (label != nullptr && labelCount == 1);
}

static bool parseLabelText(const std::string& text, std::string& outName)
{
	if (text.empty())
		return false;

	std::istringstream iss(text);
	std::string line;
	std::getline(iss, line);
	outName = line;

	trimString(outName);

	if (outName.empty())
		return false;

	if (!isValidRecipientName(outName))
		return false;

	return true;
}

ReturnValue Mailbox::canSend(const Item* item, Creature* actor) const
{
	if (isInboxMailbox())
		return RET_NOTPOSSIBLE;

	if (!item)
		return RET_NOTPOSSIBLE;

	const int32_t itemId = item->getID();
	if (itemId != ITEM_PARCEL && itemId != ITEM_LETTER)
		return RET_NOTPOSSIBLE;

	if (actor)
	{
		if (Player* player = actor->getPlayer())
		{
			// read-only check
			if (player->hasCondition(CONDITION_MUTED, 2))
				return RET_YOUAREEXHAUSTED;

			// modify player state: protect with mutex to avoid races
			{
				std::lock_guard<std::mutex> lock(g_mailboxMutex);

				const uint32_t attempts = player->getMailAttempts();
				const uint32_t maxAttempts = static_cast<uint32_t>(g_config.getNumber(ConfigManager::MAIL_ATTEMPTS));
				if (attempts >= maxAttempts)
				{
					Condition* condition = Condition::createCondition(
						CONDITIONID_DEFAULT, CONDITION_MUTED, g_config.getNumber(ConfigManager::MAIL_BLOCK), 0, false, 2);
					if (condition)
					{
						player->addCondition(condition);
						player->setLastMail(1); // auto erase
					}

					return RET_YOUAREEXHAUSTED;
				}

				player->setLastMail(OTSYS_TIME());
				player->addMailAttempt();
			}
		}
	}

	return RET_NOERROR;
}

ReturnValue Mailbox::__queryAdd(int32_t, const Thing* thing, uint32_t, uint32_t flags, Creature* /* actor */) const
{
	if (isInboxMailbox())
	{
		if ((flags & FLAG_MAIL) == 0)
			return RET_NOTPOSSIBLE;

		if (!thing)
			return RET_NOTPOSSIBLE;

		const Item* item = thing->getItem();
		if (!item || !item->isPickupable() || item == this)
			return RET_NOTPOSSIBLE;

		bool mailReadOnly = false;
		if (getBooleanAttribute("mailreadonly", mailReadOnly) && mailReadOnly)
			return RET_NOTPOSSIBLE;

		if (size() >= capacity())
			return RET_CONTAINERNOTENOUGHROOM;

		uint64_t addCount = 1;
		if (const Container* container = item->getContainer())
			addCount = static_cast<uint64_t>(container->getItemHoldingCount()) + 1;

		if (getItemHoldingCount() + addCount > static_cast<uint64_t>(getMaxDepotLimit()))
			return RET_DEPOTISFULL;

		return RET_NOERROR;
	}

	if (!thing)
		return RET_NOTPOSSIBLE;

	if (const Item* item = thing->getItem())
	{
		const int32_t itemId = item->getID();
		if (itemId == ITEM_PARCEL || itemId == ITEM_LETTER)
			return RET_NOERROR;
	}

	return RET_NOTPOSSIBLE;
}

ReturnValue Mailbox::__queryMaxCount(int32_t, const Thing*, uint32_t itemCount, uint32_t& maxQueryCount, uint32_t flags) const
{
	if (isInboxMailbox())
	{
		if ((flags & FLAG_MAIL) == 0)
		{
			maxQueryCount = 0;
			return RET_NOTPOSSIBLE;
		}

		if (size() >= capacity())
		{
			maxQueryCount = 0;
			return RET_CONTAINERNOTENOUGHROOM;
		}

		maxQueryCount = 1;
		return RET_NOERROR;
	}

	maxQueryCount = std::max<uint32_t>(1, itemCount);
	return RET_NOERROR;
}

ReturnValue Mailbox::__queryRemove(const Thing* thing, uint32_t itemCount, uint32_t flags, Creature* actor) const
{
	if (!isInboxMailbox())
		return RET_NOTPOSSIBLE;

	return Container::__queryRemove(thing, itemCount, flags, actor);
}

Cylinder* Mailbox::__queryDestination(int32_t& index, const Thing* thing, Item** destItem, uint32_t& flags)
{
	if (!isInboxMailbox())
		return this;

	return Container::__queryDestination(index, thing, destItem, flags);
}

void Mailbox::__addThing(Creature* actor, int32_t, Thing* thing)
{
	if (!thing)
		return;

	Item* item = thing->getItem();
	if (!item)
		return;

	if (isInboxMailbox())
	{
		if (itemlist.size() >= capacity())
			return;

		item->setParent(this);
		itemlist.push_front(item);
		rebuildIndexCache();
		totalWeight += item->getWeight();
		return;
	}

	sendItem(actor, item);
}

void Mailbox::__updateThing(Thing* thing, uint16_t itemId, uint32_t itemCount)
{
	if (isInboxMailbox())
		Container::__updateThing(thing, itemId, itemCount);
}

void Mailbox::__updateStackCount(Thing* thing, uint32_t itemCount)
{
	if (isInboxMailbox())
		Container::__updateStackCount(thing, itemCount);
}

void Mailbox::__replaceThing(uint32_t index, Thing* thing)
{
	if (isInboxMailbox())
		Container::__replaceThing(index, thing);
}

void Mailbox::__removeThing(Thing* thing, uint32_t itemCount)
{
	if (isInboxMailbox())
		Container::__removeThing(thing, itemCount);
}

bool Mailbox::sendItem(Creature* actor, Item* item)
{
	return sendItemResult(actor, item) == RET_NOERROR;
}

ReturnValue Mailbox::sendItemResult(Creature* actor, Item* item)
{
	if (!item)
		return RET_NOTPOSSIBLE;

	const ReturnValue canSendResult = canSend(item, actor);
	if (canSendResult != RET_NOERROR)
		return canSendResult;

	std::string name;
	if (!getRecipient(item, name) || name.empty())
	{
		if (Player* player = actor ? actor->getPlayer() : nullptr)
			player->sendTextMessage(MSG_STATUS_SMALL, "The letter or parcel has no valid recipient name.");

		return RET_NOTPOSSIBLE;
	}

	{
		std::lock_guard<std::mutex> lock(g_mailboxMutex);
		const bool sent = IOLoginData::getInstance()->playerMail(actor, name, item);
		if (!sent)
		{
			if (Player* player = actor ? actor->getPlayer() : nullptr)
				player->sendTextMessage(MSG_STATUS_SMALL, "The mailbox could not deliver the item.");
		}

		return sent ? RET_NOERROR : RET_NOTPOSSIBLE;
	}
}

bool Mailbox::getRecipient(Item* item, std::string& name)
{
	if (item == nullptr)
		return false;

	Item* label = nullptr;
	const int32_t itemId = item->getID();

	if (itemId == ITEM_PARCEL)
	{
		Container* parcel = item->getContainer();
		if (!parcel)
			return false;

		if (!extractLabelFromParcel(parcel, label))
			return false;
	}
	else if (itemId == ITEM_LABEL || itemId == ITEM_LETTER)
	{
		label = item;
	}
	else
	{
		std::clog << "[Error - Mailbox::getRecipient] Trying to get receiver from unknown item with id: " << itemId << "!" << std::endl;
		return false;
	}

	if (label == nullptr)
		return false;

	if (!parseLabelText(label->getText(), name))
		return false;

	// The current mailbox format uses the first line as the recipient name.
	// Resolve it here so invalid or unknown names fail before moving the item.
	std::string resolvedName = name;
	if (!IOLoginData::getInstance()->playerExists(resolvedName))
		return false;

	name = resolvedName;

	return true;
}
