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

#include "Test.h"

#include <algorithm>
#include <chrono>
#include <tuple>
#include <utility>

#include "Utils/IO.h"
#include "Chess/BitBoard.h"
#include "Engine/Engine.h"
#include "Engine/Scores.h"
#include "Engine/Search.h"
#include "Engine/TranspositionTable.h"


///  UTILS FOR TESTS  ///

#define EXPECT_TRUE(expr)\
	if (!(expr)) { \
		io::g_out << io::Color::Red << "Expectation failed, not true: " #expr << " in test " \
		<< testName << std::endl; \
		return false; \
	}

#define EXPECT_EQ(expr1, expr2)\
	if (decltype(expr1) _e1 = (expr1), _e2 = (expr2); _e1 != _e2) { \
		io::g_out << io::Color::Red << "Expectation failed, not equals: " #expr1 " ( = " << _e1 \
		<< ") and " #expr2 " ( = " << _e2 << ") in test " << testName << std::endl; \
		return false; \
	}

template <u32 Id>
bool test();

template<class T>
u32 countValuesOfType() {
	u32 result = 0;
	for ([[maybe_unused]] T t : T::iter()) {
		++result;
	}

	return result;
}


///  CHESS TYPES TEST  ///

template<> bool test<0>() {
	constexpr auto testName = "ChessTypesTest(iterationsTest)";

	EXPECT_EQ(countValuesOfType<Square>(), u32(64));
	EXPECT_EQ(countValuesOfType<File>(), u32(8));
	EXPECT_EQ(countValuesOfType<Rank>(), u32(8));
	EXPECT_EQ(countValuesOfType<Color>(), u32(2));
	EXPECT_EQ(countValuesOfType<Direction>(), u32(8));
	EXPECT_EQ(countValuesOfType<PieceType>(), u32(7)); // none, pawn, knight, bishop, rook, queen, king
	EXPECT_EQ(countValuesOfType<Piece>(), u32(14)); // count of PieceTypes * 2
	EXPECT_EQ(countValuesOfType<Castle>(), u32(4)); // queen/king castles, both sides castle, castle done
	EXPECT_EQ(countValuesOfType<GameResult>(), u32(4)); // none, wins of 2 sides, draw

	return true;
}

template<> bool test<1>() {
	constexpr auto testName = "ChessTypesTest(squareTest)";

	Square sq = Square::fromChars('c', '2');

	EXPECT_EQ(sq.forward(8), Square::C3);
	EXPECT_EQ(sq.backward(8), Square::C1);
	EXPECT_EQ(sq.shift(Direction::UPLEFT), Square::B3);
	EXPECT_EQ(sq.shift(Direction::DOWNRIGHT), Square::D1);
	EXPECT_EQ(Square::makeRelativeSquare(Color::BLACK, sq), Square::C7);
	EXPECT_EQ(sq.toString(), "c2");

	for (File file : File::iter()) {
		for (Rank rank : Rank::iter()) {
			sq = Square(file, rank);

			EXPECT_EQ(sq.getFile(), file);
			EXPECT_EQ(sq.getRank(), rank);
		}
	}

	return true;
}

template<> bool test<2>() {
	constexpr auto testName = "ChessTypesTest(pieceTest)";

	for (PieceType pt : PieceType::iter()) {
		for (Color color : Color::iter()) {
			Piece piece = Piece(color, pt);

			EXPECT_EQ(piece.getColor(), color);
			EXPECT_EQ(piece.getType(), pt);
		}
	}

	return true;
}


///  BITBOARD TESTS  ///

template<> bool test<3>() {
	constexpr auto testName = "BitBoardTest(fromSquareTest)";

	for (Square sq : Square::iter()) {
		BitBoard b = BitBoard::fromSquare(sq);

		EXPECT_TRUE(b.test(sq));
		EXPECT_EQ(b.lsb(), sq);
		EXPECT_EQ(b.popcnt(), 1);
	}

	return true;
}

template<> bool test<4>() {
	constexpr auto testName = "BitBoardTest(fromRankTest)";

	for (Rank rank : Rank::iter()) {
		BitBoard b = BitBoard::fromRank(rank);

		for (File file : File::iter()) {
			EXPECT_TRUE(b.test(Square(file, rank)));
		}

		EXPECT_EQ(b.lsb().getFile(), File::A);
		EXPECT_EQ(b.popcnt(), 8);
	}

	return true;
}

template<> bool test<5>() {
	constexpr auto testName = "BitBoardTest(fromFileTest)";

	for (File file : File::iter()) {
		BitBoard b = BitBoard::fromFile(file);

		for (Rank rank : Rank::iter()) {
			EXPECT_TRUE(b.test(Square(file, rank)));
		}

		EXPECT_EQ(b.lsb().getRank(), Rank::R1);
		EXPECT_EQ(b.popcnt(), 8);
	}

	return true;
}


///  BOARD TESTS  ///


const std::string TEST_FENS[] = {
	"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
	"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
	"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
	"r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
	"r2q1rk1/pP1p2pp/Q4n2/bbp1p3/Np6/1B3NBn/pPPP1PPP/R3K2R b KQ - 0 1",
	"rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
	"r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10"
};


template<> bool test<6>() {
	constexpr auto testName = "BoardTest(creationFromTest)";

	for (const auto& fen : TEST_FENS) {
		bool success;
		Board board = Board::fromFEN(fen, success);

		EXPECT_EQ(board.toFEN(), fen);
		EXPECT_TRUE(success);

		for (Square sq : Square::iter()) {
			Piece piece = board[sq];

			if (piece != Piece::NONE) {
				EXPECT_TRUE(board.byPiece(piece).test(sq));
				EXPECT_TRUE(board.byPieceType(piece.getType()).test(sq));
				EXPECT_TRUE(board.byColor(piece.getColor()).test(sq));
				EXPECT_EQ(board.byColor(Color::BLACK).b_and(board.byColor(Color::WHITE)), BitBoard::EMPTY);
			}
		}
	}

	return true;
}

template<> bool test<7>() {
	constexpr auto testName = "BoardTest(SEE)";

	const std::tuple<std::string, std::string, Value> SEE_TESTS[] = {
		{ "8/8/5R2/8/8/1kb5/8/2K5 b - - 0 1", "c3f6", scores::SIMPLIFIED_PIECE_VALUES[Piece::ROOK_WHITE] },
		{ "8/2k5/3b4/4n3/6N1/8/5K2/8 w - - 0 1", "g4e5", 0 },
		{ "k7/3q4/8/8/3Q4/4K3/8/8 b - - 0 1", "d7d4", 0 },
		{ "k7/3q4/4n3/8/3Q4/4K3/8/8 b - - 0 1", "d7d4", scores::SIMPLIFIED_PIECE_VALUES[Piece::QUEEN_WHITE] },
		{ "1k6/5n2/8/4p3/3P4/8/1B6/2K5 w - - 0 1", "d4e5", scores::SIMPLIFIED_PIECE_VALUES[Piece::PAWN_BLACK] },
		{ "2r3k1/2r5/2r5/8/8/2R5/2R5/2R3K1 w - - 0 1", "c3c6", scores::SIMPLIFIED_PIECE_VALUES[Piece::ROOK_BLACK] },
		{ "6k1/7p/8/8/8/8/2Q5/6K1 w - - 0 1", "c2h7",
			scores::SIMPLIFIED_PIECE_VALUES[Piece::PAWN_BLACK] - scores::SIMPLIFIED_PIECE_VALUES[Piece::QUEEN_WHITE] },
		{ "8/3P4/8/8/8/k7/8/1K6 w - - 0 1", "d7d8r",
			scores::SIMPLIFIED_PIECE_VALUES[Piece::ROOK_WHITE] - scores::SIMPLIFIED_PIECE_VALUES[Piece::PAWN_WHITE] },
		{ "2n5/3P4/8/8/8/k7/8/1K6 w - - 0 1", "d7c8n",
			scores::SIMPLIFIED_PIECE_VALUES[Piece::KNIGHT_WHITE] * 2 - scores::SIMPLIFIED_PIECE_VALUES[Piece::PAWN_WHITE] },
		{ "rnbqkbnr/pp1ppppp/8/8/2pPP3/5P2/PPP3PP/RNBQKBNR b KQkq d3 0 1", "c4d3", 0 },
	};

	for (const auto& [fen, moveStr, expectedValue] : SEE_TESTS) {
		bool success;
		Board board = Board::fromFEN(fen, success);
		Move m = board.makeMoveFromString(moveStr);
		Value see = board.SEE(m);

		EXPECT_EQ(see, expectedValue);
	}

	return true;
}

template<> bool test<8>() {
	constexpr auto testName = "BoardTest(perftTest)";

	// Results of the perft function for depth 5
	const u64 PERFT_RESULTS[] = {
		4865609,
		193690690,
		674624,
		15833292,
		15833292,
		89941194,
		164075551
	};

	for (u32 i = 0; i < std::size(TEST_FENS); ++i) {
		bool success;
		Board board = Board::fromFEN(TEST_FENS[i], success);

		EXPECT_EQ(engine::perft(board, 5), PERFT_RESULTS[i]);
	}

	return true;
}


template<> bool test<9>() {
	constexpr auto testName = "BoardTest(stagedMoveGeneration)";
	const std::string phaseFens[] = {
		TEST_FENS[0], TEST_FENS[1], TEST_FENS[2], TEST_FENS[5], TEST_FENS[6],
		"1r2k3/P7/8/8/8/8/7p/4K1R1 w - - 0 1",
		"1r2k3/P7/8/8/8/8/7p/4K1R1 b - - 0 1",
		"rnbqkbnr/pp1ppppp/8/8/2pPP3/5P2/PPP3PP/RNBQKBNR b KQkq d3 0 1",
		"7k/8/8/3pP3/8/8/8/K7 w - d6 0 1"
	};

	for (const auto& fen : phaseFens) {
		bool success;
		Board board = Board::fromFEN(fen, success);
		EXPECT_TRUE(success);
		EXPECT_TRUE(!board.isInCheck());

		MoveList all, tactical, quiet;
		board.generateMoves(all);
		board.generateMoves<movegen::TACTICAL>(tactical);
		board.generateMoves<movegen::QUIETS>(quiet);
		EXPECT_EQ(tactical.size() + quiet.size(), all.size());
		for (Move move : all) {
			const auto& phase = board.isQuiet(move) ? quiet : tactical;
			EXPECT_EQ(std::count(phase.begin(), phase.end(), move), 1);
			if (move.getMoveType() != MoveType::SIMPLE) {
				EXPECT_TRUE(!board.isPseudoLegalSimpleMove(move));
			}
		}
		for (Square from : Square::iter()) {
			for (Square to : Square::iter()) {
				const Move move(from, to);
				const bool generated = std::find(all.begin(), all.end(), move) != all.end();
				EXPECT_EQ(board.isPseudoLegalSimpleMove(move), generated);
			}
		}
	}

	const Move kingCastle(Square::E1, Square::G1, MoveType::CASTLE);
	const Move queenCastle(Square::E1, Square::C1, MoveType::CASTLE);
	const Move malformedCastle(Square::E1, Square::G1, MoveType::CASTLE, PieceType::QUEEN);
	const struct {
		const char* fen;
		bool kingCastleGenerated;
		bool kingCastleLegal;
		bool queenCastleGenerated;
	} castleCases[] = {
		{ "4k3/8/8/8/8/8/8/R3K2R w KQ - 0 1", true, true, true },
		{ "4k3/8/8/8/8/8/8/R3K2R w Q - 0 1", false, false, true },
		{ "4k3/8/8/8/8/8/8/R3KN1R w KQ - 0 1", false, false, true },
		{ "4kr2/8/8/8/8/8/8/R3K2R w KQ - 0 1", true, false, true },
		{ "k3r3/8/8/8/8/8/8/R3K2R w KQ - 0 1", false, false, false }
	};
	for (const auto& fixture : castleCases) {
		bool success;
		Board board = Board::fromFEN(fixture.fen, success);
		EXPECT_TRUE(success);
		MoveList all;
		board.generateMoves(all);
		EXPECT_EQ(std::find(all.begin(), all.end(), kingCastle) != all.end(), fixture.kingCastleGenerated);
		EXPECT_EQ(std::find(all.begin(), all.end(), queenCastle) != all.end(), fixture.queenCastleGenerated);
		EXPECT_EQ(board.isPseudoLegalCastle(kingCastle), fixture.kingCastleGenerated);
		EXPECT_EQ(board.isPseudoLegalCastle(queenCastle), fixture.queenCastleGenerated);
		EXPECT_EQ(board.isPseudoLegalCastle(kingCastle) && board.isLegal(kingCastle), fixture.kingCastleLegal);
		EXPECT_TRUE(!board.isPseudoLegalCastle(malformedCastle));
	}

	const i32 pawnValue = scores::SIMPLIFIED_PIECE_VALUES[Piece::PAWN_WHITE];
	const Move capture(Square::C3, Square::D5);
	bool success;
	Board safe = Board::fromFEN("7k/8/8/3p4/8/2N5/8/7K w - - 0 1", success);
	EXPECT_TRUE(success && safe.isPseudoLegalSimpleMove(capture) && safe.isLegal(capture));
	EXPECT_TRUE(safe.SEEAtLeast(capture, 0));
	for (Depth depth = 1; depth <= 4; ++depth) {
		EXPECT_TRUE(safe.SEEAtLeast(capture, 1 - pawnValue * depth));
	}

	Board losing = Board::fromFEN("7k/8/4p3/3p4/8/2N5/8/7K w - - 0 1", success);
	EXPECT_TRUE(success && losing.isPseudoLegalSimpleMove(capture) && losing.isLegal(capture));
	EXPECT_TRUE(!losing.SEEAtLeast(capture, 0));
	EXPECT_TRUE(!losing.SEEAtLeast(capture, 1 - pawnValue));
	EXPECT_TRUE(losing.SEEAtLeast(capture, 1 - 4 * pawnValue));

	Board checked = Board::fromFEN("4k3/8/8/8/8/8/4r3/4K3 w - - 0 1", success);
	EXPECT_TRUE(success && checked.isInCheck());
	MoveList evasions;
	checked.generateMoves(evasions);
	EXPECT_TRUE(evasions.size() > 0);
	for (Move move : evasions) {
		EXPECT_TRUE(!checked.isPseudoLegalSimpleMove(move));
	}

	return true;
}

template<> bool test<10>() {
	constexpr auto testName = "BoardTest(moveAssignment)";
	Board source = Board::makeInitialPosition();
	const std::string initial = source.toFEN();
	bool success;
	Board full = Board::fromFEN(engine::INITIAL_FEN, success);
	EXPECT_TRUE(success && full.toFEN() == initial && full.computeHash() == source.computeHash());
	Board::fromFEN("7k/8/8/8/8/8/8/K7 w", success);
	EXPECT_TRUE(!success);
	Board::fromFEN("7k/8/8/8/8/8/8/K7 w  - 0 1", success);
	EXPECT_TRUE(!success);
	Board::fromFEN("8k/8/8/8/8/8/8/K7 w - - 0 1", success);
	EXPECT_TRUE(!success);
	Board::fromFEN("7k/8/8/8/8/8/8/K7 w X - 0 1", success);
	EXPECT_TRUE(!success);
	Board::fromFEN("7k/8/8/8/8/8/8/K7 w - z3 0 1", success);
	EXPECT_TRUE(!success);
	Board::fromFEN("k7/8/8/8/8/8/8/4K3 w K - 0 1", success);
	EXPECT_TRUE(!success);
	Board::fromFEN("k7/8/8/8/8/8/8/4K2R w K - 0 1", success);
	EXPECT_TRUE(success);
	Board::fromFEN("7k/8/8/4P3/8/8/8/K7 w - d6", success);
	EXPECT_TRUE(!success);
	Board::fromFEN("7k/8/8/3p4/8/8/8/K7 w - d6", success);
	EXPECT_TRUE(success);
	Board::fromFEN("7k/8/8/8/3P4/8/8/K7 b - d3", success);
	EXPECT_TRUE(success);
	const struct {
		const char* fen;
		const char* move;
	} enPassantCases[] = {
		{ "7k/8/8/3pP3/8/8/8/K7 w - d6", "e5d6" },
		{ "7k/8/8/8/3Pp3/8/8/K7 b - d3", "e4d3" }
	};
	for (const auto& fixture : enPassantCases) {
		Board ep = Board::fromFEN(fixture.fen, success);
		EXPECT_TRUE(success);
		const std::string before = ep.toFEN();
		const Move capture = ep.makeMoveFromString(fixture.move);
		EXPECT_TRUE(capture.getMoveType() == MoveType::ENPASSANT);
		ep.makeMove(capture);
		ep.unmakeMove(capture);
		EXPECT_TRUE(ep.toFEN() == before);
	}

	const std::string highClock = "7k/8/8/8/8/8/8/K7 w - - 94 42";
	const Board clocked = Board::fromFEN(highClock, success);
	EXPECT_TRUE(success && clocked.toFEN() == highClock);
	Board saturated = Board::fromFEN("7k/8/8/8/8/8/p7/KR6 w - - 256 1", success);
	EXPECT_TRUE(success && saturated.fiftyRuleDraw());
	const Move quiet = saturated.makeMoveFromString("b1b2");
	EXPECT_TRUE(!quiet.isNullMove());
	saturated.makeMove(quiet);
	EXPECT_TRUE(saturated.fiftyRuleDraw());
	saturated.unmakeMove(quiet);
	const Move capture = saturated.makeMoveFromString("a1a2");
	EXPECT_TRUE(!capture.isNullMove());
	saturated.makeMove(capture);
	EXPECT_TRUE(saturated.fiftyRule() == 0);
	saturated.unmakeMove(capture);
	EXPECT_TRUE(saturated.fiftyRuleDraw());
	const Move move = source.makeMoveFromString("e2e4");
	EXPECT_TRUE(!move.isNullMove());
	source.makeMove(move);
	const std::string position = source.toFEN();
	const Hash hash = source.computeHash();

	Board destination = Board::makeInitialPosition();
	destination = std::move(source);
	EXPECT_TRUE(destination.toFEN() == position);
	EXPECT_EQ(destination.computeHash(), hash);
	EXPECT_TRUE(destination.side() == Color::BLACK);

	Board& alias = destination;
	destination = std::move(alias);
	EXPECT_TRUE(destination.toFEN() == position);
	destination.unmakeMove(move);
	EXPECT_TRUE(destination.toFEN() == initial);

	source = Board::makeInitialPosition();
	EXPECT_TRUE(source.toFEN() == initial);
	return true;
}

template<> bool test<11>() {
	constexpr auto testName = "BoardTest(deadMaterial)";
	constexpr auto mateFen = "k7/n1K5/8/8/2N5/8/8/8 w - - 0 1";
	const struct {
		const char* fen;
		bool dead;
	} cases[] = {
		{ "7k/8/8/8/8/8/8/K7 w - - 0 1", true },
		{ "7k/8/8/8/8/8/8/KN6 w - - 0 1", true },
		{ "7k/8/8/8/8/8/8/KB6 w - - 0 1", true },
		{ "7k/8/2b5/8/8/8/8/KB6 w - - 0 1", true },
		{ "7k/8/8/8/8/8/8/KB1B4 w - - 0 1", true },
		{ "7k/8/3b4/8/8/8/8/KB6 w - - 0 1", false },
		{ "7k/8/2b5/8/8/8/8/KN6 w - - 0 1", false },
		{ "7k/8/8/8/8/8/8/KBN5 w - - 0 1", false },
		{ "7k/8/8/8/8/8/8/KNN5 w - - 0 1", false },
		{ "7k/8/8/8/8/8/1P6/K7 w - - 0 1", false },
		{ mateFen, false }
	};
	for (const auto& fixture : cases) {
		bool success;
		const Board board = Board::fromFEN(fixture.fen, success);
		if (!success || board.lowMaterialDraw() != fixture.dead) {
			io::g_out << "Unexpected dead-material result for " << fixture.fen << std::endl;
			return false;
		}
	}

	bool success;
	Board mate = Board::fromFEN(mateFen, success);
	const Move move = mate.makeMoveFromString("c4b6");
	EXPECT_TRUE(success && !move.isNullMove());
	mate.makeMove(move);
	EXPECT_TRUE(mate.computeGameResult() == GameResult::WHITE_WON);

	Board clockedMate = Board::fromFEN("k7/n1K5/8/8/2N5/8/8/8 w - - 99 1", success);
	EXPECT_TRUE(success);
	clockedMate.makeMove(move);
	EXPECT_TRUE(clockedMate.fiftyRuleDraw() && clockedMate.computeGameResult() == GameResult::WHITE_WON);
	return true;
}

template<> bool test<12>() {
	using namespace engine;
	constexpr auto testName = "TranspositionTableTest(mateDistance)";
	const Hash clusterCount = Hash(TranspositionTable::sizeMB()) * 1024 * 1024 / sizeof(TableEntryCluster);
	EXPECT_TRUE(clusterCount > 2);

	TranspositionTable::clear();
	bool matched = true;
	for (bool concurrent : {false, true}) {
		TranspositionTable::setConcurrent(concurrent);
		for (Value sign : {Value(1), Value(-1)}) {
			const Hash mainHash = sign > 0 ? 1 : 2;
			const Hash auxiliaryHash = mainHash + clusterCount;
			constexpr Depth storePly = 5;
			const Value score = Value(sign * (MATE - 10));
			const Value expected = Value(score + sign * storePly);
			// A deeper exact entry protects the main slot from the incoming collision.
			TranspositionTable::tryRecord(EXACT, mainHash, 1, score, 1, 15, storePly);
			TranspositionTable::tryRecord(EXACT, auxiliaryHash, 2, score, 1, 12, storePly);
			TableEntry mainSnapshot, auxiliarySnapshot;
			const auto* main = TranspositionTable::probe<true>(mainHash, mainSnapshot);
			const auto* auxiliary = TranspositionTable::probe(auxiliaryHash, auxiliarySnapshot);
			matched &= main && auxiliary && main->value == expected
				&& auxiliary->value == expected
				&& !TranspositionTable::probe<true>(auxiliaryHash, auxiliarySnapshot);
		}
	}
	TranspositionTable::setConcurrent(false);
	TranspositionTable::clear();
	EXPECT_TRUE(matched);
	return true;
}

template<u32 Id>
void runTestsSequence() {
	using namespace std::chrono;

	if constexpr (Id) {
		runTestsSequence<Id - 1>();
	}

	auto start = high_resolution_clock::now();
	bool result = test<Id>();
	auto testTime = duration_cast<nanoseconds>(high_resolution_clock::now() - start).count();

	if (result) {
		io::g_out << io::Color::Green << "Test " << Id << " passed in " << testTime << " ns\n" << io::Color::White;
	} else {
		io::g_out << io::Color::Red << "Test " << Id << " failed\n" << io::Color::White;
	}
}

void runTests() {
	runTestsSequence<12>();
}
