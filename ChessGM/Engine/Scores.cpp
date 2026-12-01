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

#include "Scores.h"

#define Z Score()
#define S(mg, eg) Score(mg, eg)

namespace scores {
	Score TEMPO_SCORE = S(15, 3);
	const Score KING_SHELTER_NEAR = S(10, 0);
	const Score KING_SHELTER_FAR = S(5, 0);


	///  PAWNS  ///

	// [number of pawn islands]
	// A pawn island is a series of pawns each on the next file to the previous
	Score PAWN_ISLANDS[5] = { Z, Z, S(-3, -3), S(-21, -16), S(-34, -32) };

	// A pawn that is defended by another pawn.
	//Score DEFENDED_PAWN = S(12, 12);
	Score DEFENDED_PAWN[Rank::VALUES_COUNT] = { Z, Z, S(3, 5), S(7, 8), S(13, 15), S(19, 23), S(28, 36), Z };

	// Duo pawns are neigbbouring pawns on the same rank
	Score ISOLATED_PAWN = S(-7, -5);

	// Pawn that cannot be protected by own pawns and cannot safely advance
	Score BACKWARD_PAWN = S(-9, -9);

	// Several pawns on the same file
	Score DOUBLE_PAWN = S(-10, -23);

	// Pawn distortion is how far are the pawns on the adjacent files from each other
	Score PAWN_DISTORTION = S(-1, -2);

	// Bonus for a passed pawn depending on its advancement
	Score PASSED_PAWN[Rank::VALUES_COUNT] = {
		Z, S(15, 25), S(22, 30), S(30, 35), S(42, 48), S(55, 65), S(75, 95), Z
	};

	// A rook that supports the passed from behind
	Score ROOK_BEHIND_PASSED_PAWN = S(12, 28);

	// A passed is blocked with a minor piece
	Score MINOR_PASSED_BLOCKED = S(-14, -27);


	///  MINOR PIECES  ///

	// Bonus for outpost for any minor piece, with multiplicator for knight
	Score OUTPOST = S(18, 10);


	///  KNIGHT  ///

	Score KNIGHT_REACHABLE_OUTPOST = S(12, 6);

	// Bonus depending on number of possible moves
	Score KNIGHT_MOBILITY[9] = {
		S(-86, -118), S(-30, -58), S(-10, -23), S(-2, -9), S(5, 3), S(16, 13), S(25, 20), S(29, 23), S(31, 26)
	};


	///  BISHOP  ///

	// Bonus depending on number of possible moves
	Score BISHOP_MOBILITY[14] = {
		S(-58, -90), S(-34, -50), S(-20, -25), S(-11, -14), S(-5, -8), S(0, -3), S(6, 4), S(12, 11), S(18, 19), S(25, 26),
		S(30, 31), S(35, 35), S(40, 40), S(45, 45)
	};

	// Bonus for a pair of different-colored bishops
	Score BISHOP_PAIR = S(35, 20);

	
	///  ROOK  ///

	// Bonus depending on number of possible moves
	Score ROOK_MOBILITY[15] = {
		S(-41, -70), S(-28, -46), S(-17, -25), S(-10, -15), S(-5, -8), S(0, -2), S(6, 5), S(12, 12), S(18, 20), S(25, 27),
		S(30, 34), S(36, 40), S(41, 47), S(46, 54), S(51, 60)
	};

	// Bonus for a rook positioned on a file with no pawns
	Score ROOK_ON_OPEN_FILE = S(26, 10);

	// Bonus for a rook positioned on a file without own pawns, but with enemy pawn
	Score ROOK_ON_SEMIOPEN_FILE = S(14, 6);


	///  QUEEN  ///

	// Bonus depending on number of possible moves
	Score QUEEN_MOBILITY[28] = {
		S(-35, -55), S(-28, -37), S(-22, -26), S(-17, -19), S(-12, -13), S(-8, -8), S(-4, -4), S(0, 1), S(4, 5), S(8, 10),
		S(12, 15), S(16, 20), S(20, 24), S(24, 29), S(27, 33), S(31, 38), S(35, 42), S(39, 47), S(43, 51), S(46, 55),
		S(49, 58), S(53, 62), S(56, 64), S(59, 67), S(62, 71), S(65, 74), S(67, 76), S(70, 80)
	};


	///  KPsKPs  ///

	// Square rule is when a passed cannot be reached by the enemy king
	Value SQUARE_RULE_PASSED = 200;

	// Bonus factor for king being near a passed in pawn endgame
	Value KING_PASSED_TROPISM = 5;

	// Bonus factor for king being close to pawns in pawn endgame
	Value KING_PAWN_TROPISM = 2;


	///  TABLES  ///

	// Table for evaluation in endagames with a sole king on one side
	Value KING_PUSH_TO_CORNER[Square::VALUES_COUNT] = {
		100,90,	80,	70,	70,	80,	90,	100,
		90,	60,	50,	40,	40,	50,	60,	90,
		80,	50,	30,	20,	20,	30,	50,	80,
		70,	40,	20,	10,	10,	20,	40,	70,
		70,	40,	20,	10,	10,	20,	40,	70,
		80,	50,	30,	20,	20,	30,	50,	80,
		90,	60,	50,	40,	40,	50,	60,	90,
		100,90,	80,	70,	70,	80,	90,	100
	};

	// Pieces' cost
	Score PIECE_VALUE[PieceType::VALUES_COUNT] = {
		Z,	// None
		S(100, 130), // Pawn
		S(320, 360), // Knight
		S(350, 390), // Bishop
		S(550, 650), // Rook
		S(1050, 1150), // Queen
		Z  // King
	};

	// Piece-square tables
	Score PST[Piece::VALUES_COUNT][Square::VALUES_COUNT] = {
		{ Z }, { Z }, // None
		{ }, { // Pawn
			 Z,				Z,				Z,				Z,
			 S(21,  41),	S(28,  54),		S(20,  53),		S(29,  47),
			 S(14,  29),	S(20,  34),		S(16,  33),		S(24,  26),
			 S(0,  11),		S(6,  16),		S(5,  15),		S(13,   8),
			 S(-13,  -2),	S(-5,   2),		S(-6,   1),		S(2,  -5),
			 S(-7,  -4),	S(2,   2),		S(-11,   0),	S(-8,  -7),
			 S(-5,   1),	S(1,   7),		S(4,   5),		S(-12,  -1),
			 Z,				Z,				Z,				Z,
		}, { }, { // Knight
			 S(-65,	 -41),	S(-39,	 -20),	S(-28,	 -20),	S(-15,	-15),
			 S(-43,	 -30),	S(-13,	 -9),	S(2,	 3),	S(11,	5),
			 S(-18,	 -14),	S(6,	 2),	S(10,	 11),	S(28,	17),
			 S(-9,	 -7),	S(13,	 6),	S(20,	 17),	S(42,	24),
			 S(-13,	 -10),	S(8,	 5),	S(15,	 15),	S(37,	23),
			 S(-33,	 -21),	S(-3,	 2),	S(2,	 11),	S(19,	16),
			 S(-42,	 -31),	S(-12,	 -9),	S(-2,	 2),	S(10,	3),
			 S(-56,	 -41),	S(-20,	 -20),	S(-24,	 -20),	S(-21,	-15),
		}, { }, { // Bishop
			 S(-18,	 -24),	S(-18,	 -17),	S(-10,	 -10),	S(-13,	-10),
			 S(-12,	 -17),	S(1,	 9),	S(1,	 5),	S(0,	1),
			 S(-7,	 -13),	S(3,	 4),	S(4,	 11),	S(10,	6),
			 S(-2,	 -11),	S(-8,	 0),	S(10,	 7),	S(17,	13),
			 S(-2,	 -11),	S(-8,	 1),	S(9,	 7),	S(18,	12),
			 S(12,	 -11),	S(6,	 5),	S(9,	 12),	S(16,	8),
			 S(6,	 -17),	S(19,	 9),	S(5,	 5),	S(5,	1),
			 S(-6,	 -23),	S(-14,	 -16),	S(2,	 -10),	S(-7,	-9),
		}, { }, { // Rook
			 S(-12,	 0),	S(-5,	 1),	S(2,	 3),	S(-8,	-3),
			 S(-6,	 6),	S(12,	 5),	S(14,	 7),	S(1,	2),
			 S(-13,	 4),	S(6,	 3),	S(4,	 5),	S(-10,	-1),
			 S(-20,	 4),	S(1,	 3),	S(-2,	 5),	S(-26,	0),
			 S(-21,	 2),	S(0,	 2),	S(-4,	 3),	S(-27,	-3),
			 S(-18,	 -1),	S(1,	 -2),	S(-1,	 0),	S(-14,	-6),
			 S(-15,	 -3),	S(-1,	 -4),	S(1,	 -3),	S(-2,	-8),
			 S(-14,	 -5),	S(-6,	 -5),	S(4,	 -4),	S(9,	-10),
		}, { }, { // Queen
			 S(-10,	 -20),	S(-10,	 -15),	S(-8,	 -10),	S(1,	-5),
			 S(-2,	 -15),	S(-1,	 -8),	S(2,	 0),	S(10,	0),
			 S(-2,	 -10),	S(0,	 1),	S(3,	 6),	S(7,	6),
			 S(-2,	 -5),	S(0,	 4),	S(6,	 10),	S(4,	12),
			 S(-5,	 -5),	S(-4,	 4),	S(3,	 10),	S(1,	12),
			 S(-4,	 -10),	S(-2,	 0),	S(0,	 5),	S(-2,	6),
			 S(-1,	 -16),	S(0,	 -9),	S(4,	 -1),	S(1,	-2),
			 S(-6,	 -20),	S(-5,	 -15),	S(1,	 -10),	S(4,	-6),
		}, { }, { // King
			 S(-71,	 -60),	S(-67,	 -43),	S(-77,	 -39),	S(-79,	-35),
			 S(-81,	 -46),	S(-77,	 -23),	S(-87,	 -18),	S(-84,	-14),
			 S(-81,	 -39),	S(-77,	 -17),	S(-87,	 -3),	S(-84,	1),
			 S(-71,	 -34),	S(-67,	 -12),	S(-72,	 2),	S(-69,	11),
			 S(-56,	 -35),	S(-52,	 -12),	S(-62,	 2),	S(-64,	11),
			 S(-41,	 -41),	S(-42,	 -19),	S(-47,	 -4),	S(-49,	0),
			 S(-6,	 -47),	S(-2,	 -25),	S(-27,	 -21),	S(-28,	-17),
			 S(21,	 -66),	S(36,	 -49),	S(3,	 -45),	S(-7,	-41),
		}
	};

	Value SIMPLIFIED_PIECE_VALUES[Piece::VALUES_COUNT];

	void initScores() {
		// Simplified piece values
		for (Piece piece : Piece::iter()) {
			const Score score = PIECE_VALUE[piece.getType()];
			SIMPLIFIED_PIECE_VALUES[piece] = (score.middlegame() + score.endgame()) / 2;
		}

		// PST
		Score tmp[32];
		for (auto pt : PieceType::iter()) {
			memcpy(tmp, PST[Piece(Color::WHITE, pt)], 32 * sizeof(Score));
			for (u8 i = 0; i < 32; ++i) {
				const Rank rank = Rank(i >> 2);
				const File file = File(i & 3);
				const Square sqB = Square(file, rank); // For black
				const Square sqW = sqB.getOpposite(); // For white

				const Score score = tmp[i] + PIECE_VALUE[pt];

				PST[Piece(Color::WHITE, pt)][sqW] = PST[Piece(Color::WHITE, pt)][sqW.mirrorByFile()] = score;
				PST[Piece(Color::BLACK, pt)][sqB] = PST[Piece(Color::BLACK, pt)][sqB.mirrorByFile()] = score;
			}
		}
	}
}