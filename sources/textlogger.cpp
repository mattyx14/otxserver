/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * TextLogger: Handles admin/output/assertion logging, stream redirection,
 * timestamp formatting, and safe file writing for server diagnostics.
 */
#include "otpch.h"
#include "textlogger.h"
#include "dispatcher.h"
#include "configmanager.h"
#include "game.h"
#include "tools.h"

#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
#include "windows_gui.h"
#endif

extern ConfigManager g_config;
extern Game g_game;

Logger::Logger() : m_loaded(false)
{
	for (uint8_t i = 0; i <= LOGFILE_LAST; ++i)
	{
		m_files[i] = nullptr;
	}
}

void Logger::open()
{
	if (!g_config.getBool(ConfigManager::USE_SERVER_LOGS))
	{
		m_loaded = true;
		return;
	}

	std::string path = g_config.getString(ConfigManager::OUTPUT_LOG);
	if (path.length() < 3)
	{
		path.clear();
	}
	else if (path[0] != '/' && path[1] != ':')
	{
		path = getFilePath(FILE_TYPE_LOG, path);
	}

	m_files[LOGFILE_ADMIN] = fopen(getFilePath(FILE_TYPE_LOG, "admin.log").c_str(), "a");
	if (!path.empty())
	{
		m_files[LOGFILE_OUTPUT] = fopen(path.c_str(), g_config.getBool(ConfigManager::TRUNCATE_LOG) ? "w" : "a");
	}

	m_files[LOGFILE_ASSERTIONS] = fopen(getFilePath(FILE_TYPE_LOG, "client_assertions.log").c_str(), "a");
	m_loaded = true;
}

void Logger::close()
{
	m_loaded = false;
	for (uint8_t i = 0; i <= LOGFILE_LAST; ++i)
	{
		if (m_files[i])
		{
			fclose(m_files[i]);
			m_files[i] = nullptr;
		}
	}
}

void Logger::iFile(LogFile_t file, const std::string& output, bool newLine)
{
	if (!m_loaded || !m_files[file])
		return;

	internal(m_files[file], output, newLine);
	fflush(m_files[file]);
}

void Logger::eFile(const std::string& file, const std::string& output, bool newLine)
{
	FILE* f = fopen(getFilePath(FILE_TYPE_LOG, file).c_str(), "a");
	if (!f)
		return;

	internal(f, "[" + formatDate() + "] " + output, newLine);
	fclose(f);
}

void Logger::internal(FILE* file, const std::string& output, bool newLine)
{
	if (!file)
		return;

	std::string out = output;
	if (newLine)
		out.push_back('\n');

	fprintf(file, "%s", out.c_str());
}

void Logger::log(const char* func, LogType_t type, const std::string& message, const std::string& channel, bool newLine)
{
	if (!m_loaded)
		return;

	std::ostringstream ss;
	ss << "[" << formatDate() << "] (";
	switch (type)
	{
		case LOGTYPE_EVENT:
			ss << "Event";
			break;
		case LOGTYPE_NOTICE:
			ss << "Notice";
			break;
		case LOGTYPE_WARNING:
			ss << "Warning";
			break;
		case LOGTYPE_ERROR:
			ss << "Error";
			break;
		default:
			break;
	}

	ss << " - " << func << ") ";
	if (!channel.empty())
		ss << channel << ": ";

	ss << message;
	iFile(LOGFILE_ADMIN, ss.str(), newLine);
}

OutputHandler::OutputHandler()
{
	// Redirect clog and cerr to this handler
	log = std::clog.rdbuf(this);
	err = std::cerr.rdbuf(this);
}

OutputHandler::~OutputHandler()
{
	// Restore original buffers
	std::clog.rdbuf(log);
	std::cerr.rdbuf(err);
}

void OutputHandler::writePlain(const std::string& text)
{
	overflow(traits_type::eof());
	for (std::size_t start = 0; start < text.size();)
	{
		const std::size_t end = text.find('\n', start);
		const std::size_t length = end == std::string::npos ? text.size() - start : end - start + 1;
		const std::string line = text.substr(start, length);
		std::cout.write(line.data(), line.size());
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
		windowsGuiAddLogLine(line, std::string());
#endif
		if (Logger::getInstance()->isLoaded())
		{
			std::ostringstream s;
			if (line.size() > 1)
				s << "[" << formatDate() << "] ";
			s << line;
			Logger::getInstance()->iFile(LOGFILE_OUTPUT, s.str(), false);
		}
		start += length;
	}
}

std::streambuf::int_type OutputHandler::overflow(std::streambuf::int_type c)
{
	if (traits_type::eq_int_type(c, traits_type::eof()))
	{
		if (!m_cache.empty())
		{
			const std::string prefix = "[" + formatTime(0, false) + "] ";
			std::cout << prefix;
			std::cout.write(m_cache.c_str(), m_cache.size());
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
			windowsGuiAddLogLine(m_cache, prefix);
#endif
			if (Logger::getInstance()->isLoaded())
			{
				std::ostringstream s;
				if (m_cache.size() > 1)
					s << "[" << formatDate() << "] ";

				s.write(m_cache.c_str(), m_cache.size());
				Logger::getInstance()->iFile(LOGFILE_OUTPUT, s.str(), false);
			}

			m_cache.clear();
		}

		return traits_type::not_eof(c);
	}

	m_cache += static_cast<char>(c);
	if (c != '\n' && c != '\r')
		return c;

	const std::string prefix = m_cache.size() > 1 ? "[" + formatTime(0, false) + "] " : std::string();
	std::cout << prefix;

	std::cout.write(m_cache.c_str(), m_cache.size());
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
	windowsGuiAddLogLine(m_cache, prefix);
#endif
	if (Logger::getInstance()->isLoaded())
	{
		std::ostringstream s;
		if (m_cache.size() > 1)
			s << "[" << formatDate() << "] ";

		s.write(m_cache.c_str(), m_cache.size());
		Logger::getInstance()->iFile(LOGFILE_OUTPUT, s.str(), false);
	}

	m_cache.clear();
	return c;
}
