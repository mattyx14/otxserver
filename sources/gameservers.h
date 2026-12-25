/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * GameServers: XML-driven server registry,
 * version checks, address/port parsing,
 * and runtime reload support.
 */

#ifndef OTX_GAMESERVERS_H
#define OTX_GAMESERVERS_H

#include "otsystem.h"
#include "const.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

using IntegerVec = std::vector<int32_t>;

extern bool g_loginServerMode;

class GameServer
{
	public:
		GameServer() : name_("TheOTXServer"), versionMin_(CLIENT_VERSION_MIN), versionMax_(CLIENT_VERSION_MAX), ip_(LOCALHOST) {}

		GameServer(std::string name, uint32_t versionMin, uint32_t versionMax, uint32_t ip, IntegerVec ports, std::string worldType,
			uint32_t loginPort, uint32_t statusPort)
			: name_(std::move(name)), versionMin_(versionMin), versionMax_(versionMax), ip_(ip), ports_(std::move(ports)),
				worldType_(std::move(worldType)), loginPort_(loginPort), statusPort_(statusPort)
		{
		}

		const std::string& getName() const { return name_; }
		uint32_t getVersionMin() const { return versionMin_; }
		uint32_t getVersionMax() const { return versionMax_; }
		uint32_t getAddress() const { return ip_; }
		const IntegerVec& getPorts() const { return ports_; }
		const std::string& getWorldType() const { return worldType_; }
		uint32_t getLoginPort() const { return loginPort_; }
		uint32_t getStatusPort() const { return statusPort_; }

	private:
		std::string name_;
		uint32_t versionMin_{};
		uint32_t versionMax_{};
		uint32_t ip_{};
		IntegerVec ports_;
		std::string worldType_;
		uint32_t loginPort_{};
		uint32_t statusPort_{};
};

using GameServersMap = std::map<uint32_t, std::unique_ptr<GameServer>>;

class GameServers
{
	public:
		static GameServers* getInstance()
		{
			static GameServers instance;
			return &instance;
		}

		void clear();
		bool reload();
		bool loadFromXml(bool result);
		bool applyWorldConfig(uint32_t id) const;
		bool applyLoginConfig() const;
		GameServer* getServerById(uint32_t id) const;
		uint32_t getLoginPort() const { return loginPort_; }
		uint32_t getStatusPort() const { return statusPort_; }

		GameServersMap::const_iterator getFirstServer() const { return serverList.begin(); }
		GameServersMap::const_iterator getLastServer() const { return serverList.end(); }

	private:
		GameServers() = default;
		~GameServers() = default;

		GameServers(const GameServers&) = delete;
		GameServers& operator=(const GameServers&) = delete;

		GameServersMap serverList;
		uint32_t loginPort_ = 7171;
		uint32_t statusPort_ = 7170;
};

#endif // OTX_GAMESERVERS_H
