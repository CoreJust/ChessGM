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

#pragma once

#include <string_view>

#include "Chess/Move.h"

class Board;

namespace syzygy {
	void setPath(std::string_view path);
	bool isEnabled();
	enum class Wdl { UNKNOWN, LOSS, DRAW, WIN };

	struct ProbeStats {
		NodesCount rootProbes = 0;
		NodesCount rootHits = 0;
		NodesCount searchProbes = 0;
		NodesCount searchHits = 0;
	};

	Move probeRoot(Board& board, ProbeStats& stats);
	Wdl probeWdl(const Board& board, ProbeStats& stats);
	Wdl probeWdlAtZeroClock(const Board& board, ProbeStats& stats);
}
