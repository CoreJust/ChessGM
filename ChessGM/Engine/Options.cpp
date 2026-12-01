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
#include <charconv>
#include <fstream>
#include <iostream>

#include "TranspositionTable.h"

namespace options {
	u32 g_moveOverhead = 0;

	bool g_randomMode = false; 
	bool g_forceMode = false;
	bool g_analyzeMode = false;
	bool g_postMode = true;
	bool g_debugMode = false;

	bool g_isThinking = false;
	bool g_isIllegalPosition = false;
	bool g_isPlayingAgainstSelf = false; 
	bool g_isComputerOpponent = false;

	static bool parseUnsigned(std::string_view value, u32& result) {
		if (value.empty()) {
			return false;
		}

		const char* end = value.data() + value.size();
		auto [ptr, error] = std::from_chars(value.data(), end, result);
		return error == std::errc() && ptr == end;
	}

	bool setHashSize(std::string_view value) {
		u32 sizeMB;
		return parseUnsigned(value, sizeMB) && engine::TranspositionTable::setSize(sizeMB);
	}

	bool setMoveOverhead(std::string_view value) {
		u32 overhead;
		if (!parseUnsigned(value, overhead) || overhead > MAX_MOVE_OVERHEAD) {
			return false;
		}

		g_moveOverhead = overhead;
		return true;
	}

	static std::string_view trim(std::string_view value) {
		constexpr std::string_view whitespace = " \t\r";
		size_t start = value.find_first_not_of(whitespace);
		return start == std::string_view::npos
			? std::string_view()
			: value.substr(start, value.find_last_not_of(whitespace) - start + 1);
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
					|| (name == "MoveOverhead" && setMoveOverhead(value))) {
					continue;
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
