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
#include <vector>

#include "Defs.h"
#include "BitBoard.h"
#include "MoveGenerationUtils.h"
#include "Zobrist.h"

/*
*	Board(.h/.cpp) contains the class that handles the state of chessboard
*	and game overall.
*
*	To create an initial position, Forsyth-Edwards Notation (FEN) is used.
*/

class Board final {
private:
	// StateInfo contains some information that allows to undo a move and stores the information about the board state
	struct StateInfo final {
		BitBoard checkBlockers[Color::VALUES_COUNT] { BitBoard::EMPTY, BitBoard::EMPTY };
		BitBoard pinners[Color::VALUES_COUNT] { BitBoard::EMPTY, BitBoard::EMPTY };
		BitBoard checkGivers = BitBoard::EMPTY;
		Hash hash = 0;

		// Contains how much moves ago was the last repetition of the position
		// 0 dy default - which means no repetitions of the position occured yet
		Depth lastRepetition = 0;

		u32 movesFromNull = 0; // Number of moves since the last null move

		Square ep = Square::NO_POS;
		Piece captured = Piece::NONE;
		u8 fiftyRule = 0;
		u8 castleRight = 0;
	};

private:
	// Pieces info
	Piece m_board[64];
	BitBoard m_pieces[Piece::VALUES_COUNT];
	BitBoard m_piecesByColor[Color::VALUES_COUNT];

	// Info not related to the board by itself
	std::vector<StateInfo> m_states;

	i32 m_material[Color::VALUES_COUNT];
	u64 m_moveCount;

	// Game state info
	Color m_side; // The side to do a move

	bool canGenerateCastle(Color side, Castle castle, BitBoard occupied) const noexcept;
	bool isLegalKingOrSpecialPawnMove(const Move m) const noexcept;
	void unmakeCastleOrSpecialPawnMove(const Move m) noexcept;
	template<Color::Value Side>
	void unmakeCastleOrSpecialPawnMove(const Move m) noexcept;

public:

	///  CONSTRUCTORS  ///

	Board() noexcept;
	Board(const Board& other) = default;
	Board(Board&& other) noexcept;

	void operator=(Board&& other) noexcept;


	///  FEN  ///

	static Board makeInitialPosition() noexcept;

	// Creates a board from the Forsyth-Edwards Notation
	static Board fromFEN(std::string_view fen, bool& success);
	std::string toFEN() const noexcept;


	///  AUXILIARY OUTER METHODS  ///

	// Returns null move if the move is illegal
	Move makeMoveFromString(std::string_view str) const noexcept;


	///  OPERATORS  ///

	CM_PURE constexpr Piece& operator[](const Square sq) noexcept {
		high_assert(sq != Square::NO_POS);

		return m_board[sq];
	};

	CM_PURE constexpr Piece operator[](const Square sq) const noexcept {
		high_assert(sq != Square::NO_POS);

		return m_board[sq];
	};

	friend std::ostream& operator<<(std::ostream& out, const Board& board) noexcept;


	///  MOVE RELATED METHODS  ///

	// Checks if a pseudo-legal move is legal
	INLINE bool isLegal(const Move m) const noexcept {
		if (m.getMoveType() != MoveType::SIMPLE) {
			return isLegalKingOrSpecialPawnMove(m);
		}
		const Square from = m.getFrom();
		if (m_board[from].getType() == PieceType::KING) {
			return isLegalKingOrSpecialPawnMove(m);
		}
		return !checkBlockers(m_side).test(from) || BitBoard::areAligned(from, m.getTo(), king(m_side));
	}
	bool isPseudoLegalSimpleMove(Move move) const noexcept;
	bool isPseudoLegalCastle(Move move) const noexcept;
	void makeMove(const Move m) noexcept;

	template<Color::Value Side>
	void makeMove(const Move m) noexcept;

	INLINE void unmakeMove(const Move m) noexcept {
		if (m.getMoveType() != MoveType::SIMPLE) {
			unmakeCastleOrSpecialPawnMove(m);
			return;
		}

		assert(m_states.size());
		const Piece captured = state().captured;
		m_states.pop_back();
		--m_moveCount;
		m_side = m_side.getOpposite();
		const Square from = m.getFrom();
		const Square to = m.getTo();
		const Piece piece = m_board[to];
		if (m_side == Color::WHITE) {
			unmovePieceWithCapture<Color::WHITE>(piece, captured, from, to);
		} else {
			unmovePieceWithCapture<Color::BLACK>(piece, captured, from, to);
		}
	}

	// Null move is just skipping side's move
	// It is not legal in the actual game
	// Only used in the search engine
	INLINE void makeNullMove() noexcept {
		m_side = m_side.getOpposite();
		StateInfo& st = pushNextState();
		st.hash ^= zobrist::NULL_MOVE_KEY;
		st.movesFromNull = 0;

		const StateInfo& previous = m_states[m_states.size() - 2];
		for (const Color side : Color::iter()) {
			st.checkBlockers[side] = previous.checkBlockers[side];
			st.pinners[side] = previous.pinners[side];
		}
		st.checkGivers = computeAttackersOf(m_side.getOpposite(), king(m_side));
	}

	INLINE void unmakeNullMove() noexcept {
		assert(m_states.size());

		m_side = m_side.getOpposite();
		m_states.pop_back();
	}

	template<movegen::GenerationMode Mode = movegen::ALL_MOVES>
	void generateMoves(MoveList& moves) const noexcept;

	template<Color::Value Side, movegen::GenerationMode Mode>
	void generateMoves(MoveList& moves) const noexcept;


	template<Color::Value Side, movegen::GenerationMode Mode, PieceType::Value PT>
	INLINE constexpr void generatePieceMoves(MoveList& moves, const BitBoard allPieces, const BitBoard trg) const noexcept {
		static_assert(PT != PieceType::NONE && PT != PieceType::PAWN && PT != PieceType::KING);
		constexpr Color OpponentSide = Color(Side).getOpposite();

		const BitBoard opponentKingAttacks = Mode == movegen::QUIET_CHECKS
			? computeAttacksOf(Piece(Side, PT), king(OpponentSide), allPieces)
			: BitBoard(BitBoard::EMPTY);

		BitBoard pieces = byPiece(Piece(Side, PT));
		BB_FOR_EACH(sq, pieces) {
			BitBoard attacks = BitBoard::attacksOf(PT, sq, allPieces).b_and(trg);
			if constexpr (Mode == movegen::QUIET_CHECKS) {
				if (!checkBlockers(OpponentSide).test(sq)) {
					attacks = attacks.b_and(opponentKingAttacks);
				}
			}

			while (attacks) {
				moves.emplace(sq, attacks.pop());
			}
		}
	}


	///  GAME RESULT RELATED METHODS  ///

	// Checks if there is not enough material
	CM_PURE bool lowMaterialDraw() const noexcept {
		if (byPieceType(PieceType::PAWN) != BitBoard::EMPTY) {
			return false; // It cannot be a draw if there are any pawns left
		}

		const BitBoard nonKings = allPieces().b_xor(byPieceType(PieceType::KING));
		const BitBoard bishops = byPieceType(PieceType::BISHOP);
		const BitBoard knights = byPieceType(PieceType::KNIGHT);
		if (nonKings != bishops.b_or(knights)) {
			return false;
		}
		if (!nonKings.hasMoreThanOne()) {
			return true;
		}

		// With bishops alone, mate is impossible when they all stay on the same square color.
		constexpr BitBoard DARK_SQUARES(0xAA55AA55AA55AA55ull);
		return !knights && (!bishops.b_and(DARK_SQUARES) || !bishops.b_and(DARK_SQUARES.b_not()));
	}

	// If there are 50 moves since the last irreversible move - it is a draw
	// Irreversible moves are: captures, castlings, pawn pushes and promotions
	CM_PURE bool fiftyRuleDraw() const noexcept {
		return state().fiftyRule >= 100;
	}

	// If some position was repeated 3 times - it is a draw
	// While in search, for simplification, we consider repetition
	// for 2 times as a draw
	// Ply is the search ply, 0 by default makes it look for triple repetition
	CM_PURE bool repetitionDraw(const Depth ply = 0) const noexcept {
		if (Depth lastRep = state().lastRepetition; lastRep) {
			return ply
				? true // True if the position repeated itself during the search
				: m_states[m_states.size() - lastRep].lastRepetition != 0;
		}

		return false;
	}

	// Conservative tablebase guard. The first stored position may have a nominal en passant square.
	CM_PURE bool hasRepetitionSinceZeroingMove() const noexcept {
		const size_t last = m_states.size() - 1;
		const size_t historyLength = std::min({ last, size_t(state().movesFromNull), size_t(state().fiftyRule) });
		const size_t first = last - historyLength;
		for (size_t i = first; i < last; ++i) {
			const auto& earlier = m_states[i];
			for (size_t j = i + 2; j <= last; j += 2) {
				const auto& later = m_states[j];
				if (earlier.hash == later.hash && earlier.castleRight == later.castleRight) {
					return true;
				}
			}
		}
		return false;
	}

	CM_PURE bool isDraw(const Depth ply = 0) const noexcept {
		return lowMaterialDraw() || fiftyRuleDraw() || repetitionDraw(ply);
	}

	// Checks if the game has reached an end
	// Returns NONE if there is no result yet
	// Note: this function is not supposed to be used in search
	// It is slow, since it uses movegen and checks all the moves
	CM_PURE GameResult computeGameResult() const noexcept {
		const bool draw = isDraw();
		if (draw && !isInCheck()) {
			return GameResult::DRAW;
		}

		MoveList ml;
		generateMoves(ml);
		for (Move m : ml) {
			if (isLegal(m)) {
				return draw ? GameResult::DRAW : GameResult::NONE; // There is a legal move
			}
		}

		// If the side has no legal moves, it is a game end
		return isInCheck()
			? (m_side == Color::WHITE ? GameResult::BLACK_WON : GameResult::WHITE_WON) // Mate
			: GameResult::DRAW; // Stalemate
	}


	///  DIVERSE METHODS  ///

	// Static Exchange Evaluation
	Value SEE(const Move m) const noexcept;
	bool SEEAtLeast(const Move m, const i32 threshold) const noexcept;

	// Returns true if the move is quiet, that is, does not change the material on the board
	CM_PURE constexpr bool isQuiet(const Move m) const noexcept {
		switch (m.getMoveType()) {
			case MoveType::SIMPLE: return m_board[m.getTo()] == Piece::NONE;
			case MoveType::PROMOTION: return false;
			case MoveType::ENPASSANT: return false;
			case MoveType::CASTLE: return true;
		default: return true;
		}
	}

	CM_PURE bool givesCheck(const Move m) const noexcept {
		const Square from = m.getFrom();
		const Square to = m.getTo();
		const Color side = m_board[from].getColor();
		const Color oppositeSide = side.getOpposite();
		const Square kingSq = king(oppositeSide);

		const Piece piece = m.getMoveType() != MoveType::PROMOTION
			? m_board[m.getFrom()]
			: Piece(side, m.getPromotedPiece());

		// A direct check
		BitBoard occ = allPieces().b_xor(BitBoard::fromSquare(from));
		if (computeAttacksOf(piece, to, occ).test(kingSq)) {
			return true;
		}

		// A discovered check
		if (checkBlockers(oppositeSide).test(from)) {
			return !BitBoard::areAligned(from, to, kingSq) // Moving a piece that blocked a check aside
				|| m.getMoveType() == MoveType::CASTLE; // If it is a castling and king was blocking the check, than castling would check with a rook
		}

		// Special cases
		switch (m.getMoveType()) {
			case MoveType::SIMPLE: [[fallthrough]];
			case MoveType::PROMOTION: return false; // No special cases left for these types of move
			case MoveType::ENPASSANT: {
				// A check can be discovered with the removed opponent's pawn
				const Square capturedSq = Square(to.getFile(), from.getRank());
				if (BitBoard::pseudoAttacks<PieceType::BISHOP>(kingSq).test(capturedSq)) { // Discovered check on a diagonal
					occ.move(capturedSq, to);
					return BitBoard::attacksOf(PieceType::BISHOP, kingSq, occ).b_and(bishopsAndQueens(side)) != BitBoard::EMPTY;
				} else if (kingSq.getRank() == capturedSq.getRank()) { // A horizontal discovered check
					occ.move(capturedSq, to);
					return BitBoard::attacksOf(PieceType::ROOK, kingSq, occ).b_and(rooksAndQueens(side)) != BitBoard::EMPTY;
				}

				return false;
			} case MoveType::CASTLE: {
				// While doing a castling, we can give a vertical check with the rook
				const Square rookTo = Square::makeRelativeSquare(side, to == Square::G1 ? Square::F1 : Square::D1);
				return rookTo.getFile() == kingSq.getFile() && BitBoard::attacksOf(PieceType::ROOK, kingSq, occ).test(rookTo);
		} default: return false;
		}
	}

	CM_PURE constexpr BitBoard computeAttackersOf(const Color side, const Square sq) const noexcept {
		return computeAttackersOf(side, sq, allPieces());
	}

	CM_PURE constexpr BitBoard computeAttackersOf(const Color side, const Square sq, const BitBoard occ) const noexcept {
		return side == Color::WHITE
			? computeAttackersOf<Color::WHITE>(sq, occ)
			: computeAttackersOf<Color::BLACK>(sq, occ);
	}

	// Side is the color of the attacking side
	template<Color::Value Side>
	CM_PURE constexpr BitBoard computeAttackersOf(const Square sq, const BitBoard occ) const noexcept {
		constexpr Color::Value OppositeSide = Color(Side).getOpposite().value();

		return BitBoard::pawnAttacks(OppositeSide, sq).b_and(byPiece(Piece(Side, PieceType::PAWN)))
			.b_or(BitBoard::attacksOf(PieceType::KNIGHT, sq, occ).b_and(byPiece(Piece(Side, PieceType::KNIGHT))))
			.b_or(BitBoard::attacksOf(PieceType::BISHOP, sq, occ).b_and(bishopsAndQueens(Side)))
			.b_or(BitBoard::attacksOf(PieceType::ROOK,   sq, occ).b_and(rooksAndQueens(Side)))
			.b_or(BitBoard::attacksOf(PieceType::KING,   sq, occ).b_and(byPiece(Piece(Side, PieceType::KING))));
	}

	// Finds attackers from both sides
	CM_PURE constexpr BitBoard computeAllAttackersOf(const Square sq, const BitBoard occ) const noexcept {
		const BitBoard queens = byPieceType(PieceType::QUEEN);
		return BitBoard::pawnAttacks(Color::BLACK, sq).b_and(pawns(Color::WHITE))
			.b_or(BitBoard::pawnAttacks(Color::WHITE, sq).b_and(pawns(Color::BLACK)))
			.b_or(BitBoard::attacksOf(PieceType::KNIGHT, sq, occ).b_and(byPieceType(PieceType::KNIGHT)))
			.b_or(BitBoard::attacksOf(PieceType::BISHOP, sq, occ).b_and(byPieceType(PieceType::BISHOP).b_or(queens)))
			.b_or(BitBoard::attacksOf(PieceType::ROOK,   sq, occ).b_and(byPieceType(PieceType::ROOK).b_or(queens)))
			.b_or(BitBoard::attacksOf(PieceType::KING,   sq, occ).b_and(byPieceType(PieceType::KING)));
	}

	// Finds the squares attacked by the given piece
	CM_PURE constexpr BitBoard computeAttacksOf(const Piece piece, const Square sq, const BitBoard occ) const noexcept {
		switch (piece.getType()) {
			case PieceType::NONE: return BitBoard::EMPTY;
			case PieceType::PAWN: return BitBoard::pawnAttacks(piece.getColor(), sq);
			case PieceType::KNIGHT: [[fallthrough]];
			case PieceType::BISHOP: [[fallthrough]];
			case PieceType::ROOK:	[[fallthrough]];
			case PieceType::QUEEN:	[[fallthrough]];
			case PieceType::KING: return BitBoard::attacksOf(piece.getType(), sq, occ);
		default: return BitBoard::EMPTY;
		}
	}

	CM_PURE constexpr BitBoard allPieces() const noexcept {
		return m_piecesByColor[Color::WHITE].b_or(m_piecesByColor[Color::BLACK]);
	}

	CM_PURE constexpr BitBoard byPieceType(const PieceType pt) const noexcept {
		return m_pieces[Piece(Color::WHITE, pt)].b_or(m_pieces[Piece(Color::BLACK, pt)]);
	}

	CM_PURE constexpr BitBoard pawns(const Color color) const noexcept {
		return m_pieces[Piece(color, PieceType::PAWN)];
	}

	CM_PURE constexpr BitBoard knights(const Color color) const noexcept {
		return m_pieces[Piece(color, PieceType::KNIGHT)];
	}

	CM_PURE constexpr BitBoard bishops(const Color color) const noexcept {
		return m_pieces[Piece(color, PieceType::BISHOP)];
	}

	CM_PURE constexpr BitBoard rooks(const Color color) const noexcept {
		return m_pieces[Piece(color, PieceType::ROOK)];
	}

	CM_PURE constexpr BitBoard queens(const Color color) const noexcept {
		return m_pieces[Piece(color, PieceType::QUEEN)];
	}

	CM_PURE constexpr BitBoard rooksAndQueens(const Color color) const noexcept {
		return rooks(color).b_or(queens(color));
	}

	CM_PURE constexpr BitBoard bishopsAndQueens(const Color color) const noexcept {
		return bishops(color).b_or(queens(color));
	}

	// Returns the king's square
	CM_PURE constexpr Square king(const Color color) const noexcept {
		return m_pieces[Piece(color, PieceType::KING)].lsb();
	}

	CM_PURE bool isInCheck() const noexcept {
		return state().checkGivers != BitBoard::EMPTY;
	}


	///  GETTERS  ///

	CM_PURE StateInfo& state() noexcept {
		return m_states.back();
	}

	CM_PURE const StateInfo& state() const noexcept {
		return m_states.back();
	}

	CM_PURE BitBoard checkBlockers(const Color side) const noexcept {
		return state().checkBlockers[side];
	}

	CM_PURE BitBoard checkGivers() const noexcept {
		return state().checkGivers;
	}

	// Returns the bitboard for the given piece
	CM_PURE constexpr BitBoard& byPiece(const Piece pt) noexcept {
		return m_pieces[pt];
	}

	// Returns the bitboard for the given piece
	CM_PURE constexpr BitBoard byPiece(const Piece pt) const noexcept {
		return m_pieces[pt];
	}

	// Returns the bitboard for the given color
	CM_PURE constexpr BitBoard& byColor(const Color color) noexcept {
		return m_piecesByColor[color];
	}

	// Returns the bitboard for the given color
	CM_PURE constexpr BitBoard byColor(const Color color) const noexcept {
		return m_piecesByColor[color];
	}

	// Returns whether there are any pieces apart from pawns and the king for the given side
	CM_PURE constexpr bool hasNonPawns(const Color color) const noexcept {
		return m_piecesByColor[color]
			.b_xor(m_pieces[Piece(color, PieceType::PAWN)])
			.b_xor(m_pieces[Piece(color, PieceType::KING)])
			!= BitBoard::EMPTY;
	}

	CM_PURE constexpr i32& materialByColor(const Color color) noexcept {
		return m_material[color];
	}

	CM_PURE constexpr i32 materialByColor(const Color color) const noexcept {
		return m_material[color];
	}

	CM_PURE Hash computeHash() const noexcept {
		return hash()
			^ zobrist::SIDE[m_side]
			^ (state().ep != Square::NO_POS ? zobrist::EP[state().ep.getFile()] : 0ull)
			^ zobrist::CASTLING[state().castleRight];
	}

	// The position hash key
	CM_PURE Hash& hash() noexcept {
		return state().hash;
	}

	// The position hash key
	CM_PURE Hash hash() const noexcept {
		return state().hash;
	}

	// The number of moves made from the initial position
	CM_PURE constexpr u64& moveCount() noexcept {
		return m_moveCount;
	}

	// The number of moves made from the initial position
	CM_PURE constexpr u64 moveCount() const noexcept {
		return m_moveCount;
	}

	// Side to do move
	CM_PURE constexpr Color& side() noexcept {
		return m_side;
	}

	// Side to do move
	CM_PURE constexpr Color side() const noexcept {
		return m_side;
	}

	// En passant square
	CM_PURE Square& ep() noexcept {
		return state().ep;
	}

	// En passant square
	CM_PURE Square ep() const noexcept {
		return state().ep;
	}

	// Returns the number of moves counted by the fifty rule (moves since last capture/pawn advance)
	CM_PURE u8& fiftyRule() noexcept {
		return state().fiftyRule;
	}

	// Returns the number of moves counted by the fifty rule (moves since last capture/pawn advance)
	CM_PURE u8 fiftyRule() const noexcept {
		return state().fiftyRule;
	}

	CM_PURE u32 movesFromNull() const noexcept {
		return state().movesFromNull;
	}

	CM_PURE u8& castleRight() noexcept {
		return state().castleRight;
	}

	CM_PURE u8 castleRight() const noexcept {
		return state().castleRight;
	}

private:
	template<bool CompareThreshold>
	i32 seeImpl(const Move m, const i32 threshold) const noexcept;



	///  INTERNAL STATE UPDATE  ///

	INLINE void updateInternalState() noexcept {
		state().checkGivers = computeAttackersOf(m_side.getOpposite(), king(m_side));

		updateInternalState(Color::WHITE);
		updateInternalState(Color::BLACK);
	}

	// Updates the internal state for the given side
	INLINE void updateInternalState(const Color side) noexcept {
		const Square kingSq = king(side);
		StateInfo& st = state();
		st.checkBlockers[side] = 0;

		BitBoard snipers = BitBoard::pseudoAttacks<PieceType::BISHOP>(kingSq).b_and(bishopsAndQueens(side.getOpposite()))
			.b_or(BitBoard::pseudoAttacks<PieceType::ROOK>(kingSq).b_and(rooksAndQueens(side.getOpposite())));
		BitBoard occupancy = allPieces() ^ snipers;

		BB_FOR_EACH(sq, snipers) {
			BitBoard b = BitBoard::betweenBits(kingSq, sq).b_and(occupancy);

			if (b && !b.hasMoreThanOne()) {
				st.checkBlockers[side] |= b;

				if (b.b_and(byColor(side))) {
					st.pinners[side.getOpposite()].set(sq);
				}
			}
		}
	}

	// Creates and pushes a new state copying some of the previous one and updating some trivial fields
	INLINE StateInfo& pushNextState() noexcept {
		StateInfo& result = m_states.emplace_back();
		StateInfo& prev = m_states[m_states.size() - 2];

		result.castleRight = prev.castleRight;
		result.fiftyRule = u8(prev.fiftyRule + (prev.fiftyRule < UINT8_MAX));
		result.movesFromNull = prev.movesFromNull + 1;
		result.hash = prev.hash;

		return result;
	}


	///  CHANGING BOARD  ///

	// Moves a piece on the board and returns the captured piece if there were such
	// ! DOES NOT MODIFY THE HASH AND CASTLING RIGHTS
	template<Color::Value Side>
	INLINE constexpr Piece movePieceWithCapture(const Piece piece, const Square from, const Square to) noexcept {
		constexpr Color OppositeSide = Color(Side).getOpposite();

		const BitBoard change = BitBoard::fromSquare(from).b_or(BitBoard::fromSquare(to));
		const Piece captured = m_board[to];

		m_board[from] = Piece::NONE;
		m_board[to] = piece;
		m_pieces[piece] = m_pieces[piece].b_xor(change);
		m_piecesByColor[Side] = m_piecesByColor[Side].b_xor(change);

		if (captured != Piece::NONE) {
			m_pieces[captured].clear(to);
			m_piecesByColor[OppositeSide].clear(to);
			m_material[OppositeSide] -= captured.getType().material();
		}

		return captured;
	}

	// Moves a piece on the board and places the captured piece back
	// ! DOES NOT MODIFY THE HASH AND CASTLING RIGHTS
	template<Color::Value Side>
	INLINE constexpr void unmovePieceWithCapture(const Piece piece, const Piece captured, const Square from, const Square to) noexcept {
		constexpr Color OppositeSide = Color(Side).getOpposite();

		const BitBoard change = BitBoard::fromSquare(from).b_or(BitBoard::fromSquare(to));

		m_board[to] = captured;
		m_board[from] = piece;
		m_pieces[piece] = m_pieces[piece].b_xor(change);
		m_piecesByColor[Side] = m_piecesByColor[Side].b_xor(change);

		if (captured != Piece::NONE) {
			m_pieces[captured].set(to);
			m_piecesByColor[OppositeSide].set(to);
			m_material[OppositeSide] += captured.getType().material();
		}
	}

	// Does enpassant capture
	// ! DOES NOT MODIFY THE HASH AND CASTLING RIGHTS
	template<Color::Value Side, bool IsDoing>
	INLINE constexpr void doEnpassant(const Square from, const Square to) noexcept {
		constexpr Color OppositeSide = Color(Side).getOpposite();
		constexpr Piece OurPawn = Piece(Side, PieceType::PAWN);
		constexpr Piece OppositePawn = Piece(OppositeSide, PieceType::PAWN);

		const BitBoard change = BitBoard::fromSquare(from).b_or(BitBoard::fromSquare(to));
		const Square capturedSq = Side == Color::WHITE
			? to.backward(8)
			: to.forward(8);

		if constexpr (IsDoing) {
			m_board[to] = OurPawn;
			m_board[from] = Piece::NONE;
			m_board[capturedSq] = Piece::NONE;
			m_pieces[OurPawn] = m_pieces[OurPawn].b_xor(change);
			m_piecesByColor[Side] = m_piecesByColor[Side].b_xor(change);

			m_pieces[OppositePawn].clear(capturedSq);
			m_piecesByColor[OppositeSide].clear(capturedSq);
			m_material[OppositeSide] -= OurPawn.getType().material();
		} else {
			m_board[from] = OurPawn;
			m_board[to] = Piece::NONE;
			m_board[capturedSq] = OppositePawn;
			m_pieces[OurPawn] = m_pieces[OurPawn].b_xor(change);
			m_piecesByColor[Side] = m_piecesByColor[Side].b_xor(change);

			m_pieces[OppositePawn].set(capturedSq);
			m_piecesByColor[OppositeSide].set(capturedSq);
			m_material[OppositeSide] += OurPawn.getType().material();
		}
	}

	// Promotes the pawn without a capture
	// ! DOES NOT MODIFY THE HASH AND CASTLING RIGHTS
	template<Color::Value Side, bool IsDoing> // Or undoing
	INLINE constexpr void promotePawn(const Piece promoted, const Square from, const Square to) noexcept {
		constexpr Piece OurPawn = Piece(Side, PieceType::PAWN);

		const BitBoard change = BitBoard::fromSquare(from).b_or(BitBoard::fromSquare(to));
		if constexpr (IsDoing) {
			m_board[from] = Piece::NONE;
			m_board[to] = promoted;
			m_pieces[OurPawn].clear(from);
			m_pieces[promoted].set(to);
			m_piecesByColor[Side] = m_piecesByColor[Side].b_xor(change);
			m_material[Side] += promoted.getType().material() - OurPawn.getType().material();
		} else {
			m_board[to] = Piece::NONE;
			m_board[from] = OurPawn;
			m_pieces[OurPawn].set(from);
			m_pieces[promoted].clear(to);
			m_piecesByColor[Side] = m_piecesByColor[Side].b_xor(change);
			m_material[Side] -= promoted.getType().material() - OurPawn.getType().material();
		}
	}

	// Promotes a pawn with a capture
	// ! DOES NOT MODIFY THE HASH AND CASTLING RIGHTS
	template<Color::Value Side> // Or undoing
	INLINE constexpr Piece promotePawnWithCapture(const Piece promoted, const Square from, const Square to) noexcept {
		constexpr Color OppositeSide = Color(Side).getOpposite();
		constexpr Piece OurPawn = Piece(Side, PieceType::PAWN);

		const BitBoard change = BitBoard::fromSquare(from).b_or(BitBoard::fromSquare(to));
		const Piece captured = m_board[to];

		m_board[from] = Piece::NONE;
		m_board[to] = promoted;
		m_pieces[OurPawn].clear(from);
		m_pieces[promoted].set(to);
		m_piecesByColor[Side] = m_piecesByColor[Side].b_xor(change);
		m_material[Side] += promoted.getType().material() - OurPawn.getType().material();

		if (captured != Piece::NONE) {
			m_pieces[captured].clear(to);
			m_piecesByColor[OppositeSide].clear(to);
			m_material[OppositeSide] -= captured.getType().material();
		}

		return captured;
	}

	// Undoes a promotion of a pawn with capture
	// ! DOES NOT MODIFY THE HASH AND CASTLING RIGHTS
	template<Color::Value Side> // Or undoing
	INLINE constexpr void unpromotePawnWithCapture(const Piece promoted, const Piece captured, const Square from, const Square to) noexcept {
		constexpr Color OppositeSide = Color(Side).getOpposite();
		constexpr Piece OurPawn = Piece(Side, PieceType::PAWN);

		const BitBoard change = BitBoard::fromSquare(from).b_or(BitBoard::fromSquare(to));

		m_board[to] = captured;
		m_board[from] = OurPawn;
		m_pieces[OurPawn].set(from);
		m_pieces[promoted].clear(to);
		m_piecesByColor[Side] = m_piecesByColor[Side].b_xor(change);
		m_material[Side] -= promoted.getType().material() - OurPawn.getType().material();

		if (captured != Piece::NONE) {
			m_pieces[captured].set(to);
			m_piecesByColor[OppositeSide].set(to);
			m_material[OppositeSide] += captured.getType().material();
		}
	}

	// Does the castling
	// ! DOES NOT MODIFY THE HASH AND CASTLING RIGHTS
	template<Color::Value Side, bool IsDoing> // Or undoing
	INLINE constexpr void doCastling(const Square from, const Square to) noexcept {
		constexpr Piece OurRook = Piece(Side, PieceType::ROOK);
		constexpr Piece OurKing = Piece(Side, PieceType::KING);

		const Square kingFrom = IsDoing ? from : to;
		const Square kingTo = IsDoing ? to : from;

		const BitBoard changeKing = BitBoard::fromSquare(from).b_or(BitBoard::fromSquare(to));
		if (to.getFile() == File::G) { // King side castling
			constexpr Square ROOK_FROM = Square::makeRelativeSquare(Side, IsDoing ? Square::H1 : Square::F1);
			constexpr Square ROOK_TO = Square::makeRelativeSquare(Side, IsDoing ? Square::F1 : Square::H1);
			constexpr BitBoard changeRook = BitBoard::fromSquares({ ROOK_FROM, ROOK_TO });

			const BitBoard ourChange = changeKing.b_or(changeRook);

			m_board[kingFrom] = Piece::NONE;
			m_board[kingTo] = OurKing;
			m_board[ROOK_FROM] = Piece::NONE;
			m_board[ROOK_TO] = OurRook;
			m_pieces[OurKing] = m_pieces[OurKing].b_xor(changeKing);
			m_pieces[OurRook] = m_pieces[OurRook].b_xor(changeRook);
			m_piecesByColor[Side] = m_piecesByColor[Side].b_xor(ourChange);
		} else { // Queen side castling
			constexpr Square ROOK_FROM = Square::makeRelativeSquare(Side, IsDoing ? Square::A1 : Square::D1);
			constexpr Square ROOK_TO = Square::makeRelativeSquare(Side, IsDoing ? Square::D1 : Square::A1);
			constexpr BitBoard changeRook = BitBoard::fromSquares({ ROOK_FROM, ROOK_TO });

			const BitBoard ourChange = changeKing.b_or(changeRook);

			m_board[kingFrom] = Piece::NONE;
			m_board[kingTo] = OurKing;
			m_board[ROOK_FROM] = Piece::NONE;
			m_board[ROOK_TO] = OurRook;
			m_pieces[OurKing] = m_pieces[OurKing].b_xor(changeKing);
			m_pieces[OurRook] = m_pieces[OurRook].b_xor(changeRook);
			m_piecesByColor[Side] = m_piecesByColor[Side].b_xor(ourChange);
		}
	}
};
