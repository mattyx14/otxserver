/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * FileLoader: binary file reader for OTBM, DAT, SPR and related formats.
 */

#include "otpch.h"
#include "fileloader.h"
#include <algorithm>
#include <cstring>
#include <limits>

constexpr char FILE_WILDCARD[4] = {0, 0, 0, 0};

FileLoader::FileLoader()
{
	m_file = nullptr;
	m_root = nullptr;
	m_buffer = new uint8_t[1024];
	m_buffer_size = 1024;
	m_lastError = ERROR_NONE;
	m_use_cache = false;
	m_cache_size = 0;
	m_cache_index = m_cache_offset = NO_VALID_CACHE;

	for (uint32_t i = 0; i < CACHE_BLOCKS; ++i)
	{
		m_cached_data[i].data = nullptr;
		m_cached_data[i].size = 0;
		m_cached_data[i].base = 0;
		m_cached_data[i].loaded = 0;
	}
}

FileLoader::~FileLoader()
{
	if (m_file)
	{
		fclose(m_file);
		m_file = nullptr;
	}

	NodeStruct::clearNet(m_root);
	delete[] m_buffer;

	for (uint32_t i = 0; i < CACHE_BLOCKS; ++i)
	{
		delete[] m_cached_data[i].data;
		m_cached_data[i].data = nullptr;
		m_cached_data[i].loaded = 0;
		m_cached_data[i].size = 0;
		m_cached_data[i].base = 0;
	}
}

bool FileLoader::openFile(const char* name, const char* accept_identifier, bool write, bool caching)
{
	if (write)
	{
		m_file = fopen(name, "wb");
		if (!m_file)
		{
			m_lastError = ERROR_CAN_NOT_CREATE;
			return false;
		}

		uint32_t version = 0;
		writeData(&version, sizeof(version), false);
		return true;
	}

	m_file = fopen(name, "rb");
	if (!m_file)
	{
		m_lastError = ERROR_CAN_NOT_OPEN;
		return false;
	}

	char identifier[4];
	if (fread(identifier, 1, 4, m_file) < 4)
	{
		fclose(m_file);
		m_file = nullptr;
		m_lastError = ERROR_EOF;
		return false;
	}

	if (std::memcmp(identifier, accept_identifier, 4) != 0 && std::memcmp(identifier, FILE_WILDCARD, 4) != 0)
	{
		fclose(m_file);
		m_file = nullptr;
		m_lastError = ERROR_INVALID_FILE_VERSION;
		return false;
	}

	if (caching)
	{
		m_use_cache = true;
		if (fseek(m_file, 0, SEEK_END) != 0)
		{
			m_lastError = ERROR_SEEK_ERROR;
			return false;
		}

		long file_size = ftell(m_file);
		if (file_size < 0)
			file_size = 0;

		m_cache_size = static_cast<uint32_t>(std::min<long>(32768, std::max<long>(file_size / 20, 8192))) & ~0x1FFF;
		if (m_cache_size == 0)
			m_cache_size = 8192;
	}

	if (!safeSeek(4))
	{
		m_lastError = ERROR_INVALID_FORMAT;
		return false;
	}

	NodeStruct::clearNet(m_root);
	m_root = new NodeStruct();
	m_root->start = 4;

	int32_t byte = 0;
	if (safeSeek(4) && readByte(byte) && byte == NODE_START)
		return parseNode(m_root);

	return false;
}

bool FileLoader::parseNode(NODE node)
{
	int32_t byte, pos;
	NODE currentNode = node;

	while (true)
	{
		if (!readByte(byte))
			return false;

		currentNode->type = static_cast<uint32_t>(byte);
		bool setPropsSize = false;

		while (true)
		{
			if (!readByte(byte))
				return false;

			bool skipNode = false;
			switch (byte)
			{
				case NODE_START:
				{
					if (!safeTell(pos))
						return false;

					NODE childNode = new NodeStruct();
					childNode->start = static_cast<uint32_t>(pos);
					currentNode->propsSize = static_cast<uint32_t>(pos - static_cast<int32_t>(currentNode->start) - 2);
					currentNode->child = childNode;
					setPropsSize = true;

					if (!parseNode(childNode))
						return false;

					break;
				}
				case NODE_END:
				{
					if (!setPropsSize)
					{
						if (!safeTell(pos))
							return false;

						currentNode->propsSize = static_cast<uint32_t>(pos - static_cast<int32_t>(currentNode->start) - 2);
					}

					if (!readByte(byte))
						return true;

					switch (byte)
					{
						case NODE_START:
						{
							if (!safeTell(pos))
								return false;

							skipNode = true;
							NODE nextNode = new NodeStruct();
							nextNode->start = static_cast<uint32_t>(pos);
							currentNode->next = nextNode;
							currentNode = nextNode;
							break;
						}
						case NODE_END:
							return safeTell(pos) && safeSeek(static_cast<uint32_t>(pos));
						default:
							m_lastError = ERROR_INVALID_FORMAT;
							return false;
					}

					break;
				}
				case ESCAPE_CHAR:
				{
					if (!readByte(byte))
						return false;

					break;
				}
				default:
					break;
			}

			if (skipNode)
				break;
		}
	}

	return false;
}

const uint8_t* FileLoader::getProps(const NODE node, uint32_t& size)
{
	if (!node)
		return nullptr;

	if (node->propsSize >= m_buffer_size)
	{
		delete[] m_buffer;

		while (node->propsSize >= m_buffer_size)
		{
			if (m_buffer_size > (std::numeric_limits<uint32_t>::max() >> 1))
			{
				m_lastError = ERROR_INVALID_FORMAT;
				return nullptr;
			}

			m_buffer_size <<= 1;
		}

		m_buffer = new uint8_t[m_buffer_size];
	}

	if (!readBytes(m_buffer, static_cast<int32_t>(node->propsSize), static_cast<int32_t>(node->start + 2)))
		return nullptr;

	uint32_t j = 0;
	bool escaped = false;

	for (uint32_t i = 0; i < node->propsSize; ++i, ++j)
	{
		if (m_buffer[i] == ESCAPE_CHAR)
		{
			++i;
			if (i >= node->propsSize)
			{
				m_lastError = ERROR_INVALID_FORMAT;
				return nullptr;
			}

			m_buffer[j] = m_buffer[i];
			escaped = true;
		}
		else if (escaped)
		{
			m_buffer[j] = m_buffer[i];
		}
	}

	size = j;
	return m_buffer;
}

bool FileLoader::getProps(const NODE node, PropStream& props)
{
	uint32_t size;
	if (const uint8_t* a = getProps(node, size))
	{
		props.init(reinterpret_cast<const char*>(a), size);
		return true;
	}

	props.init(nullptr, 0);
	return false;
}

int32_t FileLoader::setProps(void* data, uint16_t size)
{
	if (!writeData(data, size, true))
		return m_lastError;

	return ERROR_NONE;
}

void FileLoader::startNode(uint8_t type)
{
	uint8_t nodeBegin = NODE_START;
	writeData(&nodeBegin, sizeof(nodeBegin), false);
	writeData(&type, sizeof(type), true);
}

void FileLoader::endNode()
{
	uint8_t nodeEnd = NODE_END;
	writeData(&nodeEnd, sizeof(nodeEnd), false);
}

NODE FileLoader::getChildNode(const NODE& parent, uint32_t& type) const
{
	if (!parent)
	{
		type = m_root->type;
		return m_root;
	}

	NODE child = parent->child;
	if (child)
		type = child->type;

	return child;
}

NODE FileLoader::getNextNode(const NODE& prev, uint32_t& type) const
{
	if (!prev)
		return NO_NODE;

	NODE next = prev->next;
	if (next)
		type = next->type;

	return next;
}

inline bool FileLoader::readByte(int32_t& value)
{
	if (m_use_cache)
	{
		if (m_cache_index == NO_VALID_CACHE)
		{
			m_lastError = ERROR_CACHE_ERROR;
			return false;
		}

		if (m_cache_offset >= m_cached_data[m_cache_index].size)
		{
			int32_t pos = static_cast<int32_t>(m_cache_offset + m_cached_data[m_cache_index].base);
			int32_t tmp = static_cast<int32_t>(getCacheBlock(static_cast<uint32_t>(pos)));
			if (tmp < 0)
				return false;

			m_cache_index = static_cast<uint32_t>(tmp);
			m_cache_offset = static_cast<uint32_t>(pos - static_cast<int32_t>(m_cached_data[m_cache_index].base));
			if (m_cache_offset >= m_cached_data[m_cache_index].size)
				return false;
		}

		value = m_cached_data[m_cache_index].data[m_cache_offset];
		m_cache_offset++;
		return true;
	}

	value = fgetc(m_file);
	if (value != EOF)
		return true;

	m_lastError = ERROR_EOF;
	return false;
}

inline bool FileLoader::readBytes(uint8_t* buffer, int32_t size, int32_t pos)
{
	if (m_use_cache)
	{
		uint32_t reading, remain = static_cast<uint32_t>(size), bufferPos = 0;
		do
		{
			uint32_t i = getCacheBlock(static_cast<uint32_t>(pos));
			if (i == NO_VALID_CACHE)
				return false;

			m_cache_index = i;
			m_cache_offset = static_cast<uint32_t>(pos - static_cast<int32_t>(m_cached_data[i].base));
			if (m_cache_offset > m_cached_data[i].size)
				return false;

			reading = std::min(remain, static_cast<uint32_t>(m_cached_data[i].size - m_cache_offset));
			remain -= reading;
			std::memcpy(buffer + bufferPos, m_cached_data[m_cache_index].data + m_cache_offset, reading);
			m_cache_offset += reading;
			bufferPos += reading;
			pos += static_cast<int32_t>(reading);
		} while (remain > 0);

		return true;
	}

	if (fseek(m_file, static_cast<long>(pos), SEEK_SET))
	{
		m_lastError = ERROR_SEEK_ERROR;
		return false;
	}

	if (fread(buffer, 1, static_cast<size_t>(size), m_file) == static_cast<size_t>(size))
		return true;

	m_lastError = ERROR_EOF;
	return false;
}

inline bool FileLoader::checks(const NODE& node)
{
	if (!m_file)
	{
		m_lastError = ERROR_NOT_OPEN;
		return false;
	}

	if (!node)
	{
		m_lastError = ERROR_INVALID_NODE;
		return false;
	}

	return true;
}

inline bool FileLoader::safeSeek(uint32_t pos)
{
	if (m_use_cache)
	{
		uint32_t i = getCacheBlock(pos);
		if (i == NO_VALID_CACHE)
			return false;

		m_cache_index = i;
		m_cache_offset = pos - m_cached_data[i].base;
		if (m_cache_offset > m_cached_data[i].size)
			return false;
	}
	else if (fseek(m_file, static_cast<long>(pos), SEEK_SET))
	{
		m_lastError = ERROR_SEEK_ERROR;
		return false;
	}

	return true;
}

inline bool FileLoader::safeTell(int32_t& pos)
{
	if (m_use_cache)
	{
		if (m_cache_index == NO_VALID_CACHE)
		{
			m_lastError = ERROR_CACHE_ERROR;
			return false;
		}

		pos = static_cast<int32_t>(m_cached_data[m_cache_index].base + m_cache_offset) - 1;
		return true;
	}

	long tellPos = ftell(m_file);
	if (tellPos == -1)
	{
		m_lastError = ERROR_TELL_ERROR;
		return false;
	}

	pos = static_cast<int32_t>(tellPos - 1);
	return true;
}

inline uint32_t FileLoader::getCacheBlock(uint32_t pos)
{
	uint32_t base_pos = pos & ~(m_cache_size - 1);

	for (uint32_t i = 0; i < CACHE_BLOCKS; ++i)
	{
		if (m_cached_data[i].loaded && m_cached_data[i].base == base_pos)
			return i;
	}

	return static_cast<uint32_t>(loadCacheBlock(pos));
}

int32_t FileLoader::loadCacheBlock(uint32_t pos)
{
	int32_t loading_cache = -1;
	uint32_t base_pos = pos & ~(m_cache_size - 1);

	for (uint32_t i = 0; i < CACHE_BLOCKS; ++i)
	{
		if (!m_cached_data[i].loaded)
		{
			loading_cache = i;
			break;
		}
	}

	if (loading_cache == -1)
	{
		for (uint32_t i = 0; i < CACHE_BLOCKS; ++i)
		{
			long delta = std::abs(static_cast<long>(m_cached_data[i].base) - static_cast<long>(base_pos));
			if (delta > static_cast<long>(2 * m_cache_size))
			{
				loading_cache = i;
				break;
			}
		}

		if (loading_cache == -1)
			loading_cache = 0;
	}

	if (m_cached_data[loading_cache].data == nullptr)
		m_cached_data[loading_cache].data = new uint8_t[m_cache_size];

	m_cached_data[loading_cache].base = base_pos;

	if (fseek(m_file, static_cast<long>(m_cached_data[loading_cache].base), SEEK_SET))
	{
		m_lastError = ERROR_SEEK_ERROR;
		m_cached_data[loading_cache].loaded = 0;
		m_cached_data[loading_cache].size = 0;
		return -1;
	}

	uint32_t size = static_cast<uint32_t>(fread(m_cached_data[loading_cache].data, 1, m_cache_size, m_file));
	m_cached_data[loading_cache].size = size;

	if (size < (pos - m_cached_data[loading_cache].base))
	{
		m_lastError = ERROR_SEEK_ERROR;
		m_cached_data[loading_cache].loaded = 0;
		m_cached_data[loading_cache].size = 0;
		return -1;
	}

	m_cached_data[loading_cache].loaded = 1;
	return loading_cache;
}
