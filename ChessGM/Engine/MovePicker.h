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
#include <algorithm>
#include <cstring>
#if defined(__AVX2__)
#include <immintrin.h>
#endif
#include "Chess/Board.h"
#include "Scores.h"
#include "Search.h"

/*
*	MovePicker(.h/.cpp) contains the MovePicker class that is used 
*	to score the moves and to get them in order of expected best to 
*	expected worst.
*/

namespace engine {
	// Used in history heuristic
	// s_historyTries is the number of times the move was made during the search
	extern thread_local uint32_t s_historyTries[Piece::VALUES_COUNT][Square::VALUES_COUNT];

	// s_historySuccesses is the number of times the move triggered a successful cut
	extern thread_local uint32_t s_historySuccesses[Piece::VALUES_COUNT][Square::VALUES_COUNT];

	// Does not generate the moves, only sorts them and picks the best ones.
	class MovePicker final {
	public:
		using ContinuationHistory = Value[Piece::VALUES_COUNT][Square::VALUES_COUNT];

	private:
		// Score constants
		constexpr inline static Value SECOND_KILLER = 110;
		constexpr inline static Value FIRST_KILLER = 120;
		constexpr inline static Value CAPTURE = 1000;
		constexpr inline static Value TRANSPOSITION_TABLE = 30000;

		// Other constants
		constexpr inline static i32 MAX_QUIET_HISTORY = 4096;
		constexpr inline static i32 MAX_QUIET_SCORE = 100;
		constexpr inline static Value MAX_CONTINUATION_SCORE = 25;
		constexpr inline static u8 HISTORY_RENEWAL_SHIFT = 3;
		constexpr inline static u32 HISTORY_SUCCESS_ADD = 1;
		constexpr inline static u32 HISTORY_TRY_ADD = 2;

	private:
		static const SearchStack s_noSS;
		static thread_local Value s_quietHistory[Color::VALUES_COUNT][Square::VALUES_COUNT][Square::VALUES_COUNT];
		static thread_local ContinuationHistory s_continuationHistory[PieceType::VALUES_COUNT][Square::VALUES_COUNT];

	private:
		Move* m_first;
		Move* m_end;

		INLINE static void updateHistory(Value& history, const i32 bonus) noexcept {
			const i32 magnitude = bonus > 0 ? bonus : -bonus;
			history += bonus - history * magnitude / MAX_QUIET_HISTORY;
		}

	public:
		// Initializes the move picker and scores the moves
		INLINE MovePicker(
			Board& board,
			MoveList& moves, 
			const Depth ply,
			const Move tableMove = Move::makeNullMove(),
			const SearchStack* ss = &s_noSS,
			const ContinuationHistory* continuation = nullptr
		) noexcept : m_first(moves.begin()), m_end(moves.end()) {
			for (Move* move = m_first; move < m_end; ++move) {
				const u16 data = move->getData();

				// Transposition table's move
				if (data == tableMove.getData()) {
					move->setValue(TRANSPOSITION_TABLE);
					continue;
				}

				// Other moves
				if (board.isQuiet(*move)) {
					if (data == ss->firstKiller.getData()) {
						move->setValue(FIRST_KILLER);
					} else if (data == ss->secondKiller.getData()) {
						move->setValue(SECOND_KILLER);
					} else {
						const Square from = move->getFrom();
						const Square to = move->getTo();
						if (ss == &s_noSS) {
							move->setValue(getHistoryValue(board[from], to));
						} else {
							constexpr i32 midpoint = MAX_QUIET_SCORE / 2;
							i32 score = midpoint + s_quietHistory[board.side()][from][to] * midpoint / MAX_QUIET_HISTORY;
							if (continuation) {
								score += (*continuation)[board[from]][to] * MAX_CONTINUATION_SCORE / MAX_QUIET_HISTORY;
								score = std::clamp<i32>(score, 0, MAX_QUIET_SCORE);
							}
							move->setValue(static_cast<Value>(score));
						}
					}
				} else { // Capture/promotion
					const Piece piece = board[move->getFrom()];
					const Piece captured = move->getMoveType() == MoveType::ENPASSANT 
						? Piece::PAWN_WHITE 
						: board[move->getTo()];

					const Piece promoted = move->getMoveType() == MoveType::PROMOTION 
						? Piece(Color::WHITE, move->getPromotedPiece()) 
						: Piece::NONE;

					const Value pieceValue = scores::SIMPLIFIED_PIECE_VALUES[piece];
					const Value capturedValue = scores::SIMPLIFIED_PIECE_VALUES[captured];
					const Value promotedValue = scores::SIMPLIFIED_PIECE_VALUES[promoted];

					const Value balance = (capturedValue + promotedValue) * 2 - pieceValue;
					move->setValue(CAPTURE + balance);
				}
			}
		}

		CM_PURE Move pick() noexcept {
			Move* best = m_first;
			Move* move = m_first + 1;
#if defined(__AVX2__)
			if (m_end - m_first >= 16) {
				static_assert(sizeof(Move) == sizeof(u32) && sizeof(Value) == sizeof(i16));
				static_assert(MoveList::MAX_MOVES <= 256);
				// The high half is the signed score. Invert the ordinal to keep the first tie.
				const auto scoreMask = _mm256_set1_epi32(-65536);
				const auto step = _mm256_set1_epi32(8);
				auto ordinal = _mm256_setr_epi32(255, 254, 253, 252, 251, 250, 249, 248);
				auto maximum = _mm256_set1_epi32(-2147483647 - 1);
				for (move = m_first; m_end - move >= 8; move += 8) {
					const auto words = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(move));
					const auto keys = _mm256_or_si256(_mm256_and_si256(words, scoreMask), ordinal);
					maximum = _mm256_max_epi32(maximum, keys);
					ordinal = _mm256_sub_epi32(ordinal, step);
				}
				auto bestKeys = _mm_max_epi32(_mm256_castsi256_si128(maximum), _mm256_extracti128_si256(maximum, 1));
				bestKeys = _mm_max_epi32(bestKeys, _mm_shuffle_epi32(bestKeys, _MM_SHUFFLE(1, 0, 3, 2)));
				bestKeys = _mm_max_epi32(bestKeys, _mm_shuffle_epi32(bestKeys, _MM_SHUFFLE(2, 3, 0, 1)));
				best = m_first + (255 - (_mm_cvtsi128_si32(bestKeys) & 255));
			}
#endif
			Value bestValue = best->getValue();
			for (; move < m_end; ++move) {
				if (move->getValue() > bestValue) {
					best = move;
					bestValue = move->getValue();
				}
			}

			if (best != m_first) {
				std::swap(*m_first, *best);
			}

			return *(m_first++);
		}

		// Returns true if there are still any moves to be picked
		CM_PURE constexpr bool hasMore() const noexcept {
			return m_first < m_end;
		}

	public:
		static void init() noexcept {
			memset(s_historyTries, 0, sizeof(s_historyTries));
			memset(s_historySuccesses, 0, sizeof(s_historySuccesses));
			memset(s_quietHistory, 0, sizeof(s_quietHistory));
			memset(s_continuationHistory, 0, sizeof(s_continuationHistory));
		}

		// Radically decreases the history tables' values
		// Does not clear it completely because history from the last several
		// moves can be partially reused
		static void resetHistoryTables() noexcept {
			for (Piece piece : Piece::iter()) {
				if (piece.getType() == PieceType::NONE) {
					continue;
				}

				for (Square to : Square::iter()) {
					s_historyTries[piece][to] >>= HISTORY_RENEWAL_SHIFT;
					s_historySuccesses[piece][to] >>= HISTORY_RENEWAL_SHIFT;
				}
			}
			for (auto& side : s_quietHistory) {
				for (auto& from : side) {
					for (Value& history : from) {
						history /= 1 << HISTORY_RENEWAL_SHIFT;
					}
				}
			}
		}

		INLINE static ContinuationHistory& continuationHistory(
			const PieceType previousPiece, const Square previousTo
		) noexcept {
			return s_continuationHistory[previousPiece][previousTo];
		}

		INLINE static void updateQuietHistory(
			const Board& board, const Move move, const i32 bonus, ContinuationHistory* continuation
		) noexcept {
			const Square from = move.getFrom();
			const Square to = move.getTo();
			updateHistory(s_quietHistory[board.side()][from][to], bonus);
			if (continuation) {
				updateHistory((*continuation)[board[from]][to], bonus);
			}
		}


		INLINE static void addHistoryTry(Board& board, const Move m, const Depth depth) noexcept {
			s_historyTries[board[m.getFrom()]][m.getTo()] += depth * depth;
		}

		INLINE static void addHistorySuccess(Board& board, const Move m, const Depth depth) noexcept {
			s_historySuccesses[board[m.getFrom()]][m.getTo()] += depth * depth;
		}

		// It is used for most quiets
		// The idea is that if move is commonly successful, than it must be good in current position too
		// ADDs are used to differentiate between, for example, 1 try - 1 success and 10 tries - 10 successes
		// It is obvious the second is better, and with the ADDs we would be able to take it into account
		// Also, like this, move that were never tried would initially have a score of 50,
		// which is only natural - an unknown move is likely to be better than those with high failure rate
		CM_PURE static Value getHistoryValue(const Piece piece, const Square to) noexcept {
			return static_cast<Value>(uint64_t(s_historySuccesses[piece][to] + HISTORY_SUCCESS_ADD) * 100 / (s_historyTries[piece][to] + HISTORY_TRY_ADD));
		}
	};
}