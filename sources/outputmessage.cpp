/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Handles outgoing network messages, buffering, autosend scheduling,
 * and optional custom memory allocation for high‑performance dispatch.
 */

#include "otpch.h"
#include "outputmessage.h"
#include "protocol.h"
#include "scheduler.h"

// pool capacity
const uint16_t OUTPUTMESSAGE_FREE_LIST_CAPACITY = 24768;
// autosend delay
static constexpr std::chrono::milliseconds OUTPUTMESSAGE_AUTOSEND_DELAY{3};

// send all buffered messages
void OutputMessagePool::sendAll()
{
	for (auto& protocol : bufferedProtocols)
	{
		auto& msg = protocol->getCurrentBuffer();
		if (msg)
		{
			protocol->send(std::move(msg));
		}
	}

	if (!bufferedProtocols.empty())
	{
		scheduleSendAll();
	}
}

// add protocol to autosend
void OutputMessagePool::addProtocolToAutosend(Protocol_ptr protocol)
{
	if (bufferedProtocols.empty())
	{
		scheduleSendAll();
	}

	bufferedProtocols.emplace_back(protocol);
}

// remove protocol from autosend
void OutputMessagePool::removeProtocolFromAutosend(const Protocol_ptr& protocol)
{
	auto it = std::find(bufferedProtocols.begin(), bufferedProtocols.end(), protocol);
	if (it != bufferedProtocols.end())
	{
		std::swap(*it, bufferedProtocols.back());
		bufferedProtocols.pop_back();
	}
}

// get new output message
OutputMessage_ptr OutputMessagePool::getOutputMessage()
{
	return std::make_shared<OutputMessage>();
}

// schedule autosend
void OutputMessagePool::scheduleSendAll()
{
	auto sendPendingMessages = [this]()
	{
		sendAll();
	};
	g_scheduler.addEvent(createSchedulerTask(static_cast<uint32_t>(OUTPUTMESSAGE_AUTOSEND_DELAY.count()), std::move(sendPendingMessages)));
}
