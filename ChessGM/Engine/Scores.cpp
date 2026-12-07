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
	Score TEMPO_SCORE = S(3, -5);
	const Score KING_SHELTER_NEAR = S(16, -11);
	const Score KING_SHELTER_FAR = S(17, -8);


	///  PAWNS  ///

	// [number of pawn islands]
	// A pawn island is a series of pawns each on the next file to the previous
	Score PAWN_ISLANDS[5] = { Z, Z, S(-8, -6), S(-30, -11), S(-58, -15) };

	// A pawn that is defended by another pawn.
	//Score DEFENDED_PAWN = S(12, 12);
	Score DEFENDED_PAWN[Rank::VALUES_COUNT] = { Z, Z, S(3, -2), S(1, -18), S(8, -16), S(23, 4), S(32, 26), Z };

	// Duo pawns are neigbbouring pawns on the same rank
	Score ISOLATED_PAWN = S(12, -13);

	// Pawn that cannot be protected by own pawns and cannot safely advance
	Score BACKWARD_PAWN = S(-10, -2);

	// Several pawns on the same file
	Score DOUBLE_PAWN = S(-16, -28);

	// Pawn distortion is how far are the pawns on the adjacent files from each other
	Score PAWN_DISTORTION = S(-10, -8);

	// Bonus for a passed pawn depending on its advancement
	Score PASSED_PAWN[Rank::VALUES_COUNT] = {
		Z, S(-12, 6), S(-20, 9), S(-5, 24), S(18, 45), S(72, 76), S(94, 102), Z
	};

	// A rook that supports the passed from behind
	Score ROOK_BEHIND_PASSED_PAWN = S(12, 28);

	// A passed is blocked with a minor piece
	Score MINOR_PASSED_BLOCKED = S(-35, -53);


	///  MINOR PIECES  ///

	// Bonus for outpost for any minor piece, with multiplicator for knight
	Score OUTPOST = S(17, 19);


	///  KNIGHT  ///

	Score KNIGHT_REACHABLE_OUTPOST = S(26, 21);

	// Bonus depending on number of possible moves
	Score KNIGHT_MOBILITY[9] = {
		S(-64, -119), S(-14, -52), S(0, -12), S(4, 0), S(6, 3), S(11, 19), S(15, 26), S(22, 21), S(27, 11)
	};


	///  BISHOP  ///

	// Bonus depending on number of possible moves
	Score BISHOP_MOBILITY[14] = {
		S(-50, -97), S(-31, -54), S(-20, -24), S(-12, -8), S(-1, -1), S(7, 17), S(13, 29), S(18, 33), S(23, 37), S(29, 38),
		S(33, 36), S(38, 33), S(42, 36), S(46, 38)
	};

	// Bonus for a pair of different-colored bishops
	Score BISHOP_PAIR = S(31, 63);

	
	///  ROOK  ///

	// Bonus depending on number of possible moves
	Score ROOK_MOBILITY[15] = {
		S(-23, -77), S(-16, -59), S(-11, -42), S(-11, -26), S(-10, -9), S(-6, -4), S(2, 1), S(7, 3), S(9, 10), S(14, 17),
		S(16, 23), S(24, 26), S(32, 30), S(41, 28), S(51, 21)
	};

	// Bonus for a rook positioned on a file with no pawns
	Score ROOK_ON_OPEN_FILE = S(38, -2);

	// Bonus for a rook positioned on a file without own pawns, but with enemy pawn
	Score ROOK_ON_SEMIOPEN_FILE = S(16, 3);


	///  QUEEN  ///

	// Bonus depending on number of possible moves
	Score QUEEN_MOBILITY[28] = {
		S(-36, -55), S(-28, -38), S(-20, -28), S(-15, -22), S(-10, -17), S(-7, -11), S(-3, -5), S(-1, 2), S(6, 8), S(7, 16),
		S(7, 23), S(12, 30), S(18, 38), S(23, 47), S(28, 52), S(34, 55), S(38, 57), S(42, 59), S(46, 61), S(49, 63),
		S(52, 64), S(56, 66), S(58, 66), S(60, 67), S(62, 70), S(65, 73), S(67, 75), S(70, 80)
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
		S(334, 346), // Knight
		S(367, 373), // Bishop
		S(516, 684), // Rook
		S(1018, 1182), // Queen
		Z  // King
	};

	// Piece-square tables
	Score PST[Piece::VALUES_COUNT][Square::VALUES_COUNT] = {
		{ Z }, { Z }, // None
		{ }, { // Pawn
			 Z,				Z,				Z,				Z,
			 S(23, 42),	S(31, 54),		S(24, 53),		S(33, 46),
			 S(20, 31),	S(25, 34),		S(22, 31),		S(31, 22),
			 S(8, 14),		S(12, 16),		S(11, 12),		S(21, 1),
			 S(-6, 1),	S(1, 3),		S(-2, -2),		S(2, -10),
			 S(-13, -5),	S(-6, 2),		S(-18, 0),	S(-21, -5),
			 S(-20, -1),	S(1, 9),		S(-11, 11),		S(-30, 7),
			 Z,				Z,				Z,				Z,
		}, { }, { // Knight
			 S(-68, -42),	S(-41, -21),	S(-29, -20),	S(-15,	-15),
			 S(-44, -30),	S(-13,	 -9),	S(2, 4),	S(11, 6),
			 S(-17, -13),	S(7, 3),	S(11, 12),	S(29, 18),
			 S(-4, -5),	S(15, 7),	S(21, 18),	S(41, 25),
			 S(-6, -8),	S(11, 6),	S(16, 16),	S(35, 22),
			 S(-29, -20),	S(-3, 1),	S(2,	 11),	S(17, 14),
			 S(-42,	 -31),	S(-14, -10),	S(-5, 0),	S(7, 0),
			 S(-59, -42),	S(-24, -21),	S(-25, -21),	S(-20, -16),
		}, { }, { // Bishop
			 S(-20, -24),	S(-20, -17),	S(-12, -9),	S(-15, -9),
			 S(-13, -17),	S(0, 9),	S(0, 5),	S(0, 2),
			 S(-7, -12),	S(3, 5),	S(5, 11),	S(11, 6),
			 S(-2, -10),	S(-6, 1),	S(12, 7),	S(19, 12),
			 S(-3, -11),	S(-7, 1),	S(10, 7),	S(21, 11),
			 S(10, -12),	S(6,	 5),	S(11, 11),	S(17, 8),
			 S(5, -18),	S(19,	 9),	S(7, 4),	S(4, 1),
			 S(-6,	 -23),	S(-12, -16),	S(2,	 -10),	S(-11, -10),
		}, { }, { // Rook
			 S(-11, 2),	S(-4, 3),	S(2, 5),	S(-7, 0),
			 S(-4, 9),	S(14, 8),	S(17, 11),	S(5, 7),
			 S(-10, 7),	S(10, 7),	S(9, 10),	S(-3, 5),
			 S(-18, 6),	S(4, 6),	S(2, 9),	S(-20, 5),
			 S(-21,	 2),	S(1, 3),	S(-3, 5),	S(-24, 0),
			 S(-21, -3),	S(-1, -4),	S(-4, -2),	S(-16, -8),
			 S(-20, -8),	S(-5, -10),	S(-6, -10),	S(-9, -14),
			 S(-22, -13),	S(-4, -14),	S(4, -17),	S(-5, -10),
		}, { }, { // Queen
			 S(-9, -19),	S(-10,	 -15),	S(-8,	 -10),	S(2, -4),
			 S(-1, -14),	S(-1, -7),	S(3, 1),	S(11, 2),
			 S(0, -9),	S(1, 3),	S(4, 8),	S(9, 8),
			 S(1, -4),	S(2, 6),	S(8, 12),	S(5, 14),
			 S(-2, -4),	S(-2, 5),	S(4, 11),	S(1, 13),
			 S(-2, -10),	S(-2, -1),	S(-1, 4),	S(-5, 5),
			 S(-1, -17),	S(-3, -11),	S(-2, -5),	S(1,	-2),
			 S(-6, -21),	S(-9, -18),	S(-5, -15),	S(0, -12),
		}, { }, { // King
			 S(-73, -61),	S(-69, -43),	S(-79, -39),	S(-81, -35),
			 S(-83, -46),	S(-79, -23),	S(-88, -18),	S(-85, -15),
			 S(-82, -39),	S(-78, -17),	S(-88, -4),	S(-85, -1),
			 S(-72, -33),	S(-68, -12),	S(-73, 1),	S(-70, 9),
			 S(-55, -33),	S(-52, -11),	S(-63, 1),	S(-65, 10),
			 S(-36, -37),	S(-40, -17),	S(-47,	 -4),	S(-50, 0),
			 S(1, -44),	S(4, -23),	S(-25, -20),	S(-29, -17),
			 S(18, -70),	S(36,	 -49),	S(7, -44),	S(-5, -44),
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