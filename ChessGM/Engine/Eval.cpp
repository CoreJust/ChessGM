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

#include "Eval.h"
#include "BoardNet.h"
#include <bit>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#endif

namespace engine {
	bool loadBoardNet(const char* executable) {
		static_assert(std::endian::native == std::endian::little);
#ifdef _WIN32
		// argv[0] can lose characters outside the Windows code page.
		wchar_t module[32768];
		const auto length = GetModuleFileNameW(nullptr, module, std::size(module));
		if (!length || length == std::size(module)) return false;
		std::filesystem::path path(module);
#else
		std::error_code error;
		auto path = std::filesystem::canonical(executable, error);
		if (error) return false;
#endif
		std::ifstream file(path.replace_filename("model.bin"), std::ios::binary);
		auto& weights = boardnet::weights;
		return file.read(reinterpret_cast<char*>(&weights), sizeof(weights)) && file.peek() == EOF && !file.bad();
	}

	template<PieceType::Value Type>
	static BitBoard attacksByType(BitBoard pieces, BitBoard occupied) noexcept {
		BitBoard attacks = BitBoard::EMPTY;
		while (pieces) {
			attacks |= BitBoard::attacksOf(Type, pieces.pop(), occupied);
		}
		return attacks;
	}

	static BitBoard neuralNonPawnAttacks(const Board& board, Color side, BitBoard occupied) noexcept {
		return attacksByType<PieceType::KING>(board.byPiece(Piece(side, PieceType::KING)), occupied)
			| attacksByType<PieceType::KNIGHT>(board.knights(side), occupied)
			| attacksByType<PieceType::BISHOP>(board.bishopsAndQueens(side), occupied)
			| attacksByType<PieceType::ROOK>(board.rooksAndQueens(side), occupied);
	}

	namespace {
		constexpr u32 EvalCacheIndexBits = 13;
		constexpr u32 EvalCacheSize = 1u << EvalCacheIndexBits;

		struct EvalPosition {
			BitBoard white;
			BitBoard typeLow;
			BitBoard typeMiddle;
			BitBoard typeHigh;

			bool operator==(const EvalPosition&) const noexcept = default;
		};

		EvalPosition evalPosition(const Board& board) noexcept {
			const auto pawns = board.byPieceType(PieceType::PAWN);
			const auto knights = board.byPieceType(PieceType::KNIGHT);
			const auto bishops = board.byPieceType(PieceType::BISHOP);
			const auto rooks = board.byPieceType(PieceType::ROOK);
			const auto queens = board.byPieceType(PieceType::QUEEN);
			const auto kings = board.byPieceType(PieceType::KING);

			// Three planes encode distinct nonzero types and zero for empty.
			return {board.byColor(Color::WHITE), pawns | bishops | queens,
				knights | bishops | kings, rooks | queens | kings};
		}

		struct EvalAttacks {
			BitBoard whitePawns;
			BitBoard whiteOthers;
			BitBoard blackPawns;
			BitBoard blackOthers;
		};

		constexpr i32 AttackStates = 3; // None, non-pawn, pawn
		constexpr i32 PieceSquareRows = (Piece::VALUES_COUNT - Piece::PAWN_BLACK) * Square::VALUES_COUNT;
		constexpr i32 RowsPerKingRegion = AttackStates * AttackStates * PieceSquareRows;
		constexpr i32 CenterRegion = 2;
		constexpr i32 AdvancedRegion = 3;
		constexpr i32 KingRegions = AdvancedRegion + 1;
		constexpr i32 Orientations = 2;
		constexpr i32 KingBuckets = KingRegions * Orientations;
		constexpr i32 FileMask = File::VALUES_COUNT - 1;
		constexpr i32 SquareMask = Square::VALUES_COUNT - 1;
		constexpr i32 BlackFlip = Square::A8 | Square::VALUES_COUNT; // Reverse ranks and swap piece colors
		static_assert(KingRegions * RowsPerKingRegion == std::size(boardnet::weights.input));

		struct KingFeatures {
			i32 flip;
			i32 region;

			CM_PURE constexpr i32 index() const noexcept {
				return region * Orientations + i32((flip & FileMask) != 0);
			}
		};

		CM_PURE constexpr KingFeatures kingFeatures(const Square king, const i32 sideFlip) noexcept {
			const i32 flip = sideFlip ^ (king.getFile() >= File::E ? FileMask : 0);
			const i32 square = king.value() ^ (flip & SquareMask);
			const i32 region = square >= Square::A3 ? AdvancedRegion : (std::min)(square & FileMask, CenterRegion);
			return {flip, region};
		}

		struct FeatureRows {
			u16 white;
			u16 black;
		};

		struct EvalAccumulator {
			EvalPosition position;
			EvalAttacks attacks;
			BitBoard occupied;
			boardnet::Accumulator white;
			boardnet::Accumulator black;
			FeatureRows rows[Square::VALUES_COUNT];
			bool valid;
		};

		constexpr size_t MaxAccumulatorBytes = 768;
		static_assert(sizeof(EvalAccumulator) <= MaxAccumulatorBytes);
		thread_local EvalAccumulator evalAccumulators[KingBuckets][KingBuckets]{};

		Value evalUncached(const Board& board, const EvalPosition& position) noexcept {
			const BitBoard occupied = board.allPieces();
			const auto pieceCount = occupied.popcnt();
			const BitBoard whitePawns = board.pawns(Color::WHITE).pawnAttackedSquares<Color::WHITE>();
			const BitBoard blackPawns = board.pawns(Color::BLACK).pawnAttackedSquares<Color::BLACK>();
			const EvalAttacks attacks{
				whitePawns, neuralNonPawnAttacks(board, Color::WHITE, occupied) & ~whitePawns,
				blackPawns, neuralNonPawnAttacks(board, Color::BLACK, occupied) & ~blackPawns};
			const auto whiteSquare = board.king(Color::WHITE);
			const auto blackSquare = board.king(Color::BLACK);
			const auto whiteKing = kingFeatures(whiteSquare, 0);
			const auto blackKing = kingFeatures(blackSquare, BlackFlip);
			auto& previous = evalAccumulators[whiteKing.index()][blackKing.index()];

			BitBoard remove = BitBoard::EMPTY;
			BitBoard add = occupied;
			bool rebuild = !previous.valid;
			if (!rebuild) {
				const BitBoard dirty = (occupied | previous.occupied) & (
					(position.white ^ previous.position.white)
					| (position.typeLow ^ previous.position.typeLow)
					| (position.typeMiddle ^ previous.position.typeMiddle)
					| (position.typeHigh ^ previous.position.typeHigh)
					| (attacks.whitePawns ^ previous.attacks.whitePawns)
					| (attacks.whiteOthers ^ previous.attacks.whiteOthers)
					| (attacks.blackPawns ^ previous.attacks.blackPawns)
					| (attacks.blackOthers ^ previous.attacks.blackOthers));
				remove = previous.occupied & dirty;
				add = occupied & dirty;
				rebuild = remove.popcnt() + add.popcnt() >= pieceCount;
			}
			if (rebuild) {
				previous.white = boardnet::Accumulator{};
				previous.black = boardnet::Accumulator{};
				remove = BitBoard::EMPTY;
				add = occupied;
			}

			while (remove) {
				const auto rows = previous.rows[remove.pop().value()];
				previous.white.subtract(boardnet::weights.input[rows.white]);
				previous.black.subtract(boardnet::weights.input[rows.black]);
			}
			const i32 whiteOffset = whiteKing.region * RowsPerKingRegion;
			const i32 blackOffset = blackKing.region * RowsPerKingRegion;
			while (add) {
				const Square sq = add.pop();
				const i32 token = (i32(board[sq].value()) - Piece::PAWN_BLACK) * Square::VALUES_COUNT + i32(sq.value());
				const i32 wa = attacks.whitePawns.test(sq) ? 2 : i32(attacks.whiteOthers.test(sq));
				const i32 ba = attacks.blackPawns.test(sq) ? 2 : i32(attacks.blackOthers.test(sq));
				const auto whiteRow = static_cast<u16>(whiteOffset + (token ^ whiteKing.flip) + (AttackStates * wa + ba) * PieceSquareRows);
				const auto blackRow = static_cast<u16>(blackOffset + (token ^ blackKing.flip) + (AttackStates * ba + wa) * PieceSquareRows);
				previous.rows[sq.value()] = {whiteRow, blackRow};
				previous.white.add(boardnet::weights.input[whiteRow]);
				previous.black.add(boardnet::weights.input[blackRow]);
			}
			previous.position = position;
			previous.attacks = attacks;
			previous.occupied = occupied;
			previous.valid = true;

			// Projection clips its copies. The thread-local sums stay in the packed i16 domain.
			const i32 phase = std::min<i32>(7, (pieceCount - 1) / 4);
			const i32 score = boardnet::score(board, phase, previous.white, previous.black);
			return static_cast<Value>(score);
		}

		struct EvalCacheEntry {
			EvalPosition position;
			Hash hash;
			u32 state;
			Value value;
			bool valid;
		};

		thread_local EvalCacheEntry evalCache[EvalCacheSize]{};
	}

	void resetEvalCache() noexcept {
		for (auto& byWhiteKing : evalAccumulators) {
			for (auto& entry : byWhiteKing) {
				entry.valid = false;
			}
		}
		for (auto& entry : evalCache) {
			entry.valid = false;
		}
	}

	Value eval(Board& board) {
		const Hash hash = board.hash();
		const u32 state = u32(board.side().value()) | (u32(board.castleRight()) << 8)
			| (u32(board.ep().value()) << 16);
		const Hash indexHash = (hash ^ state) * 0x9e3779b97f4a7c15ull;
		auto& entry = evalCache[indexHash >> (64 - EvalCacheIndexBits)];
		const auto position = evalPosition(board);
		if (entry.valid && entry.hash == hash && entry.state == state && entry.position == position) {
			return entry.value;
		}

		const auto value = evalUncached(board, position);
		entry = {position, hash, state, value, true};
		return value;
	}
}
