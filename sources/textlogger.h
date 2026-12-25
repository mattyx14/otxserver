/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * TextLogger: Handles admin/output/assertion logging, stream redirection,
 * timestamp formatting, and safe file writing for server diagnostics.
 */

#ifndef OTX_TEXTLOGGER_H
#define OTX_TEXTLOGGER_H

#include "otsystem.h"
#include <cstdio>
#include <string>
#include <sstream>
#include <streambuf>

enum LogFile_t
{
	LOGFILE_FIRST = 0,
	LOGFILE_ADMIN = LOGFILE_FIRST,
	LOGFILE_OUTPUT = 1,
	LOGFILE_ASSERTIONS = 2,
	LOGFILE_LAST = LOGFILE_ASSERTIONS
};

enum LogType_t
{
	LOGTYPE_EVENT,
	LOGTYPE_NOTICE,
	LOGTYPE_WARNING,
	LOGTYPE_ERROR,
};

class Logger
{
	public:
		virtual ~Logger() { close(); }

		static Logger* getInstance()
		{
			static Logger instance;
			return &instance;
		}

		void open();
		void close();

		bool isLoaded() const { return m_loaded; }

		void iFile(LogFile_t file, const std::string& output, bool newLine);
		void eFile(const std::string& file, const std::string& output, bool newLine);

		void log(const char* func, LogType_t type, const std::string& message, const std::string& channel = "", bool newLine = true);

	private:
		Logger();

		void internal(FILE* file, const std::string& output, bool newLine);

		FILE* m_files[LOGFILE_LAST + 1];
		bool m_loaded;
};

#define LOG_MESSAGE(type, message, channel) Logger::getInstance()->log(__PRETTY_FUNCTION__, type, message, channel);

class OutputHandler : public std::streambuf
{
	public:
		virtual ~OutputHandler();
		static OutputHandler* getInstance()
		{
			static OutputHandler instance;
			return &instance;
		}
		void writePlain(const std::string& text);

	protected:
		OutputHandler();
		std::streambuf::int_type overflow(std::streambuf::int_type c = traits_type::eof());

		std::streambuf* log;
		std::streambuf* err;
		std::string m_cache;
};

#endif // OTX_TEXTLOGGER_H
