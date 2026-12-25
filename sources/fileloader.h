/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * FileLoader: binary file reader for OTBM, DAT, SPR and related formats.
 */

#ifndef OTX_FILELOADER_H
#define OTX_FILELOADER_H

#include "otsystem.h"
#include <cstdint>
#include <cstring>
#include <string>
#include <algorithm>
#include <stdexcept>

struct NodeStruct;
using NODE = NodeStruct*;

struct NodeStruct
{
	NodeStruct() : start(0), propsSize(0), type(0), next(nullptr), child(nullptr) {}
	~NodeStruct() = default;

	uint32_t start;
	uint32_t propsSize;
	uint32_t type;
	NodeStruct* next;
	NodeStruct* child;

	static void clearNet(NodeStruct* root)
	{
		if (root)
			clearChild(root);
	}

	private:
		static void clearNext(NodeStruct* node)
		{
			NodeStruct* deleteNode = node;

			while (deleteNode)
			{
				if (deleteNode->child)
					clearChild(deleteNode->child);

				NodeStruct* nextNode = deleteNode->next;
				delete deleteNode;
				deleteNode = nextNode;
			}
		}

		static void clearChild(NodeStruct* node)
		{
			if (node->child)
				clearChild(node->child);

			if (node->next)
				clearNext(node->next);

			delete node;
		}
};

constexpr NODE NO_NODE = nullptr;

enum FileLoaderError
{
	ERROR_NONE,
	ERROR_INVALID_FILE_VERSION,
	ERROR_CAN_NOT_OPEN,
	ERROR_CAN_NOT_CREATE,
	ERROR_EOF,
	ERROR_SEEK_ERROR,
	ERROR_NOT_OPEN,
	ERROR_INVALID_NODE,
	ERROR_INVALID_FORMAT,
	ERROR_TELL_ERROR,
	ERROR_COULDNOTWRITE,
	ERROR_CACHE_ERROR
};

enum SpecialByte : uint8_t
{
	NODE_START = 0xFE,
	NODE_END = 0xFF,
	ESCAPE_CHAR = 0xFD
};

class PropStream;

class FileLoader
{
	public:
		FileLoader();
		~FileLoader();

		bool openFile(const char* name, const char* identifier, bool write, bool caching = false);
		const uint8_t* getProps(const NODE, uint32_t& size);
		bool getProps(const NODE, PropStream& props);
		NODE getChildNode(const NODE& parent, uint32_t& type) const;
		NODE getNextNode(const NODE& prev, uint32_t& type) const;

		void startNode(uint8_t type);
		void endNode();
		int32_t setProps(void* data, uint16_t size);

		FileLoaderError getError() const { return m_lastError; }
		void clearError() { m_lastError = ERROR_NONE; }

	protected:
		bool parseNode(NODE node);

		inline bool readByte(int32_t& value);
		inline bool readBytes(uint8_t* buffer, int32_t size, int32_t pos);
		inline bool checks(const NODE& node);
		inline bool safeSeek(uint32_t pos);
		inline bool safeTell(int32_t& pos);

	public:
		inline bool writeData(const void* data, int32_t size, bool unescape)
		{
			const uint8_t* ptr = static_cast<const uint8_t*>(data);

			for (int32_t i = 0; i < size; ++i)
			{
				uint8_t c = ptr[i];
				if (unescape && (c == NODE_START || c == NODE_END || c == ESCAPE_CHAR))
				{
					uint8_t tmp = ESCAPE_CHAR;
					if (fwrite(&tmp, 1, 1, m_file) != 1)
					{
						m_lastError = ERROR_COULDNOTWRITE;
						return false;
					}
				}

				if (fwrite(&c, 1, 1, m_file) != 1)
				{
					m_lastError = ERROR_COULDNOTWRITE;
					return false;
				}
			}

			return true;
		}

	protected:
		FileLoaderError m_lastError{ERROR_NONE};
		FILE* m_file{nullptr};
		NODE m_root{nullptr};
		uint32_t m_buffer_size{0};
		uint8_t* m_buffer{nullptr};
		bool m_use_cache{false};

		struct CacheBlock
		{
			uint32_t loaded{0};
			uint32_t base{0};
			uint8_t* data{nullptr};
			size_t size{0};
		};

		static constexpr uint32_t CACHE_BLOCKS = 3;
		uint32_t m_cache_size{0};
		CacheBlock m_cached_data[CACHE_BLOCKS];

		static constexpr uint32_t NO_VALID_CACHE = 0xFFFFFFFF;
		uint32_t m_cache_index{NO_VALID_CACHE};
		uint32_t m_cache_offset{0};

		inline uint32_t getCacheBlock(uint32_t pos);
		int32_t loadCacheBlock(uint32_t pos);
};

class PropStream
{
	public:
		PropStream() : p(nullptr), end(nullptr) {}
		~PropStream() = default;

		void init(const char* a, uint32_t size)
		{
			p = a;
			end = a + size;
		}

		int32_t size() const { return static_cast<int32_t>(end - p); }

		template <typename T> inline bool getType(T& ret)
		{
			if (size() < static_cast<int32_t>(sizeof(T)))
				return false;

			std::memcpy(&ret, p, sizeof(T));
			p += sizeof(T);
			return true;
		}

		template <typename T> inline bool getStruct(T*& ret)
		{
			if (size() < static_cast<int32_t>(sizeof(T)))
			{
				ret = nullptr;
				return false;
			}

			ret = reinterpret_cast<T*>(const_cast<char*>(p));
			p += sizeof(T);
			return true;
		}

		inline bool getByte(uint8_t& ret) { return getType(ret); }
		inline bool getShort(uint16_t& ret) { return getType(ret); }
		inline bool getTime(time_t& ret) { return getType(ret); }
		inline bool getLong(uint32_t& ret) { return getType(ret); }

		inline bool getFloat(float& ret)
		{
			if (size() < static_cast<int32_t>(sizeof(uint32_t)))
				return false;

			std::memcpy(&ret, p, sizeof(uint32_t));
			p += sizeof(uint32_t);
			return true;
		}

		inline bool getString(std::string& ret)
		{
			uint16_t strLen;
			return getShort(strLen) && getString(ret, strLen);
		}

		inline bool getString(std::string& ret, uint16_t strLen)
		{
			if (size() < static_cast<int32_t>(strLen))
				return false;

			ret.assign(p, p + strLen);
			p += strLen;
			return true;
		}

		inline bool getLongString(std::string& ret)
		{
			uint32_t strLen;
			if (!getLong(strLen))
				return false;

			if (size() < static_cast<int32_t>(strLen))
				return false;

			ret.assign(p, p + strLen);
			p += strLen;
			return true;
		}

		inline bool skip(int16_t n)
		{
			if (size() < n)
				return false;

			p += n;
			return true;
		}

	protected:
		const char* p;
		const char* end;
};

class PropWriteStream
{
	public:
		PropWriteStream()
		{
			bufferSize = 32;
			buffer = reinterpret_cast<char*>(std::malloc(bufferSize));
			if (!buffer)
			{
				throw std::bad_alloc();
			}

			size = 0;
		}

		~PropWriteStream() { std::free(buffer); }

		inline void clear() { size = 0; }

		const char* getStream(uint32_t& _size) const
		{
			_size = size;
			return buffer;
		}

		template <typename T> inline void addType(T add)
		{
			reserve(sizeof(T));
			std::memcpy(buffer + size, &add, sizeof(T));
			size += sizeof(T);
		}

		inline void addByte(uint8_t ret) { addType(ret); }
		inline void addShort(uint16_t ret) { addType(ret); }
		inline void addTime(time_t ret) { addType(ret); }
		inline void addLong(uint32_t ret) { addType(ret); }

		inline void addString(const std::string& add)
		{
			uint16_t strLen = static_cast<uint16_t>(add.size());
			addShort(strLen);
			reserve(strLen);
			std::memcpy(buffer + size, add.c_str(), strLen);
			size += strLen;
		}

		inline void addLongString(const std::string& add)
		{
			uint32_t strLen = static_cast<uint32_t>(add.size());
			addLong(strLen);
			reserve(strLen);
			std::memcpy(buffer + size, add.c_str(), strLen);
			size += strLen;
		}

	protected:
		void reserve(size_t length)
		{
			if ((bufferSize - size) >= length)
			{
				return;
			}

			do
			{
				bufferSize <<= 1;
			} while ((bufferSize - size) < length);

			void* newBuffer = std::realloc(buffer, bufferSize);
			if (!newBuffer)
			{
				throw std::bad_alloc();
			}

			buffer = reinterpret_cast<char*>(newBuffer);
		}

		char* buffer;
		uint32_t bufferSize;
		uint32_t size;
};

#endif // OTX_FILELOADER_H
