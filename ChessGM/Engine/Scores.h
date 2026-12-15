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
#include "Chess/Defs.h"

namespace scores {
	// Exchange values indexed by Piece, with black and white adjacent.
	inline constexpr Value SIMPLIFIED_PIECE_VALUES[Piece::VALUES_COUNT] = {
		0, 0, 115, 115, 340, 340, 370, 370, 600, 600, 1100, 1100, 0, 0
	};
}

namespace engine {
	// Some common constants
	constexpr Depth MAX_DEPTH = 99;

	constexpr Value INF = 31000;
	constexpr Value MATE = 30000;
	constexpr Value SURE_WIN = 20000; // A value that cannot be reached with normal evaluation


	///  AUXILIARY FUNCTIONS  ///

	CM_PURE constexpr bool isMateValue(const Value value) noexcept {
		return (value > MATE - MAX_DEPTH * 2 && value <= MATE) || (value < MAX_DEPTH * 2 - MATE && value >= -MATE);
	}

	// Moves before the mate
	CM_PURE constexpr Depth givingMateIn(const Value value) noexcept {
		return (MATE + 2 - value) / 2;
	}

	// Moves before the mate
	CM_PURE constexpr Depth gettingMatedIn(const Value value) noexcept {
		return (value + MATE + 1) / 2;
	}
}