function onMailReceive(cid, target, item, openBox)
	if openBox then
		doPlayerSendTextMessage(cid, MESSAGE_INFO_DESCR, "New mail has arrived.")
	end
	if isPlayerOnDepotSwitch(cid) then
		sendDepotItemCount(cid, true)
	end

	return true
end
