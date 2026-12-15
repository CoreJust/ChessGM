/*
*	ChessGM, a free UCI / Xboard chess engine
*	Copyright (C) 2023 Ilyin Yegor
*
*	ChessGM is free software : you can redistribute it and /or modify
*	it under the terms of the GNU General Public License as published by
*	the Free Software Foundation, either version 3 of the License, or
*	(at your option) any later version.
*
*	ChessGM is distributed in the hope that it will be useful,
*	but WITHOUT ANY WARRANTY; without even the implied warranty of
*	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.See the
*	GNU General Public License for more details.
*
*	You should have received a copy of the GNU General Public License
*	along with ChessGM. If not, see <https://www.gnu.org/licenses/>.
*/

#include "Options.h"
#include <algorithm>
#include <charconv>
#include <fstream>
#include <iostream>
#include <optional>

#include "Syzygy.h"
#include "TranspositionTable.h"

namespace options {
	u32 g_moveOverhead = 0;
	u32 g_threads = 4;
	bool g_ownBook = false;
	std::string g_bookFile;
	std::string g_syzygyPath;

	bool g_forceMode = false;
	bool g_analyzeMode = false;
	bool g_postMode = true;
	bool g_debugMode = false;

	bool g_isThinking = false;
	bool g_isIllegalPosition = false;
	bool g_isPlayingAgainstSelf = false;
	bool g_isComputerOpponent = false;

	static constexpr u32 ENGINE_MEMORY_MB = 12;
	static constexpr u32 SEARCH_THREAD_MEMORY_MB = 3;
	static u32 s_memoryLimitMB = 0;
	static u32 s_requestedThreads = g_threads;
	static std::optional<u32> s_requestedHashMB;

	static bool parseUnsigned(std::string_view value, u32& result) {
		if (value.empty()) {
			return false;
		}

		const char* end = value.data() + value.size();
		auto [ptr, error] = std::from_chars(value.data(), end, result);
		return error == std::errc() && ptr == end;
	}

	static u32 hashBudgetMB(u32 memoryMB, u32 threads) {
		// Reserve space for weights, attack tables and runtime overhead, plus
		// the search stack, history tables and evaluation cache for each thread.
		const u32 reserveMB = ENGINE_MEMORY_MB + SEARCH_THREAD_MEMORY_MB * threads;
		return memoryMB > reserveMB
			? std::min(memoryMB - reserveMB, engine::TranspositionTable::MAX_SIZE_MB)
			: 0;
	}

	bool setHashSize(std::string_view value) {
		u32 sizeMB;
		if (!parseUnsigned(value, sizeMB) || !sizeMB || sizeMB > engine::TranspositionTable::MAX_SIZE_MB) {
			return false;
		}
		const u32 effectiveMB = s_memoryLimitMB
			? std::min(sizeMB, hashBudgetMB(s_memoryLimitMB, g_threads))
			: sizeMB;
		if (!engine::TranspositionTable::setSize(effectiveMB)) {
			return false;
		}
		s_requestedHashMB = sizeMB;
		return true;
	}

	static u32 threadsWithinMemory(u32 memoryMB) {
		return memoryMB > ENGINE_MEMORY_MB
			? (memoryMB - ENGINE_MEMORY_MB - 1) / SEARCH_THREAD_MEMORY_MB
			: 0;
	}

	bool setMemoryLimit(std::string_view value) {
		u32 memoryMB;
		if (!parseUnsigned(value, memoryMB)) {
			return false;
		}
		const u32 threads = std::min(s_requestedThreads, threadsWithinMemory(memoryMB));
		if (!threads) {
			return false;
		}
		const u32 hashMB = hashBudgetMB(memoryMB, threads);
		if (!engine::TranspositionTable::setSize(std::min(hashMB, s_requestedHashMB.value_or(hashMB)))) {
			return false;
		}

		g_threads = threads;
		s_memoryLimitMB = memoryMB;
		return true;
	}

	bool setMoveOverhead(std::string_view value) {
		u32 overhead;
		if (!parseUnsigned(value, overhead) || overhead > MAX_MOVE_OVERHEAD) {
			return false;
		}

		g_moveOverhead = overhead;
		return true;
	}

	bool setThreads(std::string_view value) {
		u32 threads;
		if (!parseUnsigned(value, threads) || threads == 0 || threads > MAX_THREADS) {
			return false;
		}

		s_requestedThreads = threads;
		g_threads = threads;
		return true;
	}

	bool setThreadLimit(std::string_view value) {
		u32 limit;
		if (!parseUnsigned(value, limit) || limit == 0) {
			return false;
		}

		const u32 requested = std::min(limit, MAX_THREADS);
		u32 threads = requested;
		if (s_memoryLimitMB) {
			threads = std::min(threads, threadsWithinMemory(s_memoryLimitMB));
			const u32 hashMB = hashBudgetMB(s_memoryLimitMB, threads);
			if (!engine::TranspositionTable::setSize(std::min(hashMB, s_requestedHashMB.value_or(hashMB)))) {
				return false;
			}
		}

		s_requestedThreads = requested;
		g_threads = threads;
		return true;
	}

	bool setOwnBook(std::string_view value) {
		if (value != "true" && value != "false") {
			return false;
		}

		g_ownBook = value == "true";
		return true;
	}

	bool setBookFile(std::string_view value) {
		if (value.find('\0') != std::string_view::npos) {
			return false;
		}

		g_bookFile = value == "<empty>" ? std::string_view() : value;
		return true;
	}

	bool setSyzygyPath(std::string_view value) {
		if (value.find('\0') != std::string_view::npos) {
			return false;
		}

		g_syzygyPath = value == "<empty>" ? std::string_view() : value;
		syzygy::setPath(g_syzygyPath);
		return true;
	}

	static std::string_view trim(std::string_view value) {
		constexpr std::string_view whitespace = " \t\r";
		size_t start = value.find_first_not_of(whitespace);
		return start == std::string_view::npos
			? std::string_view()
			: value.substr(start, value.find_last_not_of(whitespace) - start + 1);
	}

	static std::optional<std::string_view> parseConfigPath(std::string_view value) {
		value = trim(value);
		if (value.starts_with('"')) {
			const auto closingQuote = value.find('"', 1);
			if (closingQuote == std::string_view::npos) {
				return std::nullopt;
			}

			const auto tail = trim(value.substr(closingQuote + 1));
			if (!tail.empty() && !tail.starts_with('#')) {
				return std::nullopt;
			}
			return value.substr(1, closingQuote - 1);
		}

		value = trim(value.substr(0, value.find('#')));
		if (value.find('"') != std::string_view::npos) {
			return std::nullopt;
		}
		return value;
	}

	bool loadConfig(const char* filename) {
		std::ifstream config(filename);
		if (!config) {
			std::cerr << "Cannot open config file " << filename << '\n';
			return false;
		}

		std::string line;
		for (u32 lineNumber = 1; std::getline(config, line); ++lineNumber) {
			std::string_view setting = trim(std::string_view(line).substr(0, line.find('#')));
			if (setting.empty()) {
				continue;
			}

			size_t equals = setting.find('=');
			if (equals != std::string_view::npos) {
				auto name = trim(setting.substr(0, equals));
				auto value = trim(setting.substr(equals + 1));
				if ((name == "Hash" && setHashSize(value))
					|| (name == "MoveOverhead" && setMoveOverhead(value))
					|| (name == "Threads" && setThreads(value))
					|| (name == "OwnBook" && setOwnBook(value))) {
					continue;
				}
				// Parse paths from the original line so a quoted path can contain '#'.
				if (name == "BookFile" || name == "SyzygyPath") {
					auto path = parseConfigPath(std::string_view(line).substr(line.find('=') + 1));
					if (path && (name == "BookFile" ? setBookFile(*path) : setSyzygyPath(*path))) {
						continue;
					}
				}
			}

			std::cerr << filename << ':' << lineNumber << ": Cannot apply setting " << setting << '\n';
			return false;
		}

		if (config.bad()) {
			std::cerr << "Cannot read config file " << filename << '\n';
			return false;
		}
		return true;
	}
}
