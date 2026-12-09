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

#include "Syzygy.h"
#include <string>

#include "Chess/Board.h"
#include "tbprobe.h"

namespace syzygy {
	static bool s_enabled = false;

	void setPath(std::string_view path) {
#ifdef _WIN32
		constexpr char separator = ';';
#else
		constexpr char separator = ':';
#endif
		std::string directories;
		if (path != "<empty>") {
			while (!path.empty()) {
				const auto delimiter = path.find(separator);
				const auto directory = path.substr(0, delimiter);
				if (!directory.empty()) {
					if (!directories.empty()) {
						directories += separator;
					}
					directories += directory;
				}
				if (delimiter == std::string_view::npos) {
					break;
				}
				path.remove_prefix(delimiter + 1);
			}
		}

		if (directories.empty()) {
			if (s_enabled) {
				tb_free();
				s_enabled = false;
			}
			return;
		}

		s_enabled = tb_init(directories.c_str()) && TB_LARGEST != 0;
		if (!s_enabled) {
			tb_free();
		}
	}

	bool isEnabled() {
		return s_enabled;
	}

	static Move probeDrawingMove(Board& board, ProbeStats& stats) {
		if (probeWdlAtZeroClock(board, stats) != Wdl::DRAW) {
			return Move::makeNullMove();
		}

		MoveList moves;
		board.generateMoves(moves);
		for (Move move : moves) {
			if (!board.isLegal(move)) {
				continue;
			}
			board.makeMove(move);
			const Wdl result = probeWdlAtZeroClock(board, stats);
			board.unmakeMove(move);
			if (result == Wdl::DRAW) {
				++stats.rootHits;
				return move;
			}
		}
		return Move::makeNullMove();
	}

	Move probeRoot(Board& board, ProbeStats& stats) {
		if (!s_enabled || board.allPieces().popcnt() > TB_LARGEST
			|| Castle::hasAnyCastleRight(board.castleRight()) || board.fiftyRuleDraw()
			|| board.repetitionDraw() || board.hasRepetitionSinceZeroingMove()) {
			return Move::makeNullMove();
		}

		const bool materialDraw = board.lowMaterialDraw();
		if (materialDraw && board.allPieces().popcnt() < 4) {
			return Move::makeNullMove();
		}

		const unsigned ep = board.ep() == Square::NO_POS ? 0u : unsigned(board.ep());
		++stats.rootProbes;
		const unsigned result = tb_probe_root(
			board.byColor(Color::WHITE), board.byColor(Color::BLACK),
			board.byPieceType(PieceType::KING), board.byPieceType(PieceType::QUEEN),
			board.byPieceType(PieceType::ROOK), board.byPieceType(PieceType::BISHOP),
			board.byPieceType(PieceType::KNIGHT), board.byPieceType(PieceType::PAWN),
			board.fiftyRule(), 0, ep, board.side() == Color::WHITE, nullptr);

		if (result == TB_RESULT_FAILED && materialDraw) {
			return probeDrawingMove(board, stats);
		}
		if (result == TB_RESULT_FAILED || result == TB_RESULT_CHECKMATE || result == TB_RESULT_STALEMATE) {
			return Move::makeNullMove();
		}

		constexpr PieceType promotedPieces[] = {
			PieceType::NONE, PieceType::QUEEN, PieceType::ROOK, PieceType::BISHOP, PieceType::KNIGHT
		};
		const unsigned promotion = TB_GET_PROMOTES(result);
		if (promotion > TB_PROMOTES_KNIGHT) {
			return Move::makeNullMove();
		}

		MoveList moves;
		board.generateMoves(moves);
		for (Move move : moves) {
			const PieceType piece = move.getMoveType() == MoveType::PROMOTION
				? move.getPromotedPiece() : PieceType(PieceType::NONE);
			if (unsigned(move.getFrom()) == TB_GET_FROM(result) && unsigned(move.getTo()) == TB_GET_TO(result)
				&& piece == promotedPieces[promotion]
				&& (move.getMoveType() == MoveType::ENPASSANT) == (TB_GET_EP(result) != 0)
				&& board.isLegal(move)) {
				++stats.rootHits;
				return move;
			}
		}

		return Move::makeNullMove();
	}

	Wdl probeWdlAtZeroClock(const Board& board, ProbeStats& stats) {
		if (Castle::hasAnyCastleRight(board.castleRight())
			|| board.allPieces().popcnt() > TB_LARGEST) {
			return Wdl::UNKNOWN;
		}

		const unsigned ep = board.ep() == Square::NO_POS ? 0u : unsigned(board.ep());
		++stats.searchProbes;
		const unsigned result = tb_probe_wdl(
			board.byColor(Color::WHITE), board.byColor(Color::BLACK),
			board.byPieceType(PieceType::KING), board.byPieceType(PieceType::QUEEN),
			board.byPieceType(PieceType::ROOK), board.byPieceType(PieceType::BISHOP),
			board.byPieceType(PieceType::KNIGHT), board.byPieceType(PieceType::PAWN),
			0, 0, ep, board.side() == Color::WHITE);
		if (result == TB_RESULT_FAILED) {
			return Wdl::UNKNOWN;
		}

		++stats.searchHits;
		switch (result) {
			case TB_LOSS: return Wdl::LOSS;
			case TB_WIN: return Wdl::WIN;
			// A blessed loss or cursed win is a draw under the 50-move rule.
			default: return Wdl::DRAW;
		}
	}

	Wdl probeWdl(const Board& board, ProbeStats& stats) {
		// Fathom's WDL tables describe the position immediately after a zeroing move.
		return board.fiftyRule() == 0 ? probeWdlAtZeroClock(board, stats) : Wdl::UNKNOWN;
	}
}
