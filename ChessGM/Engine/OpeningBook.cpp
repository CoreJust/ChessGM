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

#include "OpeningBook.h"
#include <array>
#include <fstream>
#include <iterator>

#include "Chess/Board.h"
#include "Engine.h"
#include "Limits.h"

namespace engine {
	namespace {
		constexpr u64 POLYGLOT_KEYS[] = {
#include "PolyglotKeys.inc"
		};
		static_assert(std::size(POLYGLOT_KEYS) == 781);

		u64 polyglotKey(const Board& board) {
			u64 key = board.side() == Color::WHITE ? POLYGLOT_KEYS[780] : 0;
			for (Square square : Square::iter()) {
				const Piece piece = board[square];
				if (piece != Piece::NONE) {
					const auto pieceIndex = u8(piece) - Piece::PAWN_BLACK;
					key ^= POLYGLOT_KEYS[64 * pieceIndex + u8(square)];
				}
			}

			const u8 rights = board.castleRight();
			if (Castle::hasCastleRight(rights, Castle::KING_CASTLE, Color::WHITE)) {
				key ^= POLYGLOT_KEYS[768];
			}
			if (Castle::hasCastleRight(rights, Castle::QUEEN_CASTLE, Color::WHITE)) {
				key ^= POLYGLOT_KEYS[769];
			}
			if (Castle::hasCastleRight(rights, Castle::KING_CASTLE, Color::BLACK)) {
				key ^= POLYGLOT_KEYS[770];
			}
			if (Castle::hasCastleRight(rights, Castle::QUEEN_CASTLE, Color::BLACK)) {
				key ^= POLYGLOT_KEYS[771];
			}

			const Square ep = board.ep();
			if (ep != Square::NO_POS) {
				// Polyglot requires an adjacent pawn, even when a pin prevents the capture.
				const auto target = BitBoard::fromSquare(ep);
				const auto origins = board.side() == Color::WHITE
					? target.pawnAttackedSquares<Color::BLACK>()
					: target.pawnAttackedSquares<Color::WHITE>();
				if (origins.b_and(board.pawns(board.side())) != BitBoard::EMPTY) {
					key ^= POLYGLOT_KEYS[772 + u8(ep.getFile())];
				}
			}
			return key;
		}

		u16 polyglotMove(Move move) {
			Square to = move.getTo();
			u16 promotion = 0;
			if (move.getMoveType() == MoveType::CASTLE) {
				// A book encodes castling as a king move to its rook's square.
				to = Square(to.getFile() == File::G ? File::H : File::A, to.getRank());
			} else if (move.getMoveType() == MoveType::PROMOTION) {
				promotion = u8(move.getPromotedPiece()) - PieceType::PAWN;
			}
			return u16((promotion << 12) | (u16(move.getFrom()) << 6) | u16(to));
		}

		u64 readBigEndian(const u8* bytes, size_t count) {
			u64 value = 0;
			for (size_t i = 0; i < count; ++i) {
				value = (value << 8) | bytes[i];
			}
			return value;
		}
	}

	Move probeOpeningBook(const Board& board, const std::string& filename, const Limits& limits) {
		std::ifstream book(filename, std::ios::binary | std::ios::ate);
		constexpr std::streamoff RECORD_SIZE = 16;
		const auto size = static_cast<std::streamoff>(book.tellg());
		if (size <= 0 || size % RECORD_SIZE != 0) {
			return Move::makeNullMove();
		}

		const u64 key = polyglotKey(board);
		std::streamoff first = 0, last = size / RECORD_SIZE;
		std::array<u8, RECORD_SIZE> record;
		while (first < last && !limits.isHardLimitBroken()) {
			const auto mid = first + (last - first) / 2;
			book.seekg(mid * RECORD_SIZE);
			if (!book.read(reinterpret_cast<char*>(record.data()), record.size())) {
				return Move::makeNullMove();
			}
			if (readBigEndian(record.data(), 8) < key) {
				first = mid + 1;
			} else {
				last = mid;
			}
		}

		if (limits.isHardLimitBroken()) {
			return Move::makeNullMove();
		}

		book.seekg(first * RECORD_SIZE);
		Move best;
		u16 bestWeight = 0;
		MoveList moves;
		size_t recordsRead = 0;
		while (!limits.isHardLimitBroken()
			&& book.read(reinterpret_cast<char*>(record.data()), record.size())
			&& readBigEndian(record.data(), 8) == key) {
			if ((recordsRead++ & 0x1ff) == 0) {
				checkInput();
				if (limits.isHardLimitBroken()) {
					break;
				}
			}
			const u16 weight = u16(readBigEndian(record.data() + 10, 2));
			if (weight <= bestWeight) {
				continue;
			}
			if (moves.size() == 0) {
				board.generateMoves(moves);
				if (moves.size() == 0) {
					return Move::makeNullMove();
				}
			}
			const u16 encoded = u16(readBigEndian(record.data() + 8, 2));
			for (Move move : moves) {
				if (polyglotMove(move) == encoded && board.isLegal(move)) {
					best = move;
					bestWeight = weight;
					break;
				}
			}
		}
		return best;
	}
}
