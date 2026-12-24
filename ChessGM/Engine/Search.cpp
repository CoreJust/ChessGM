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

#include "Search.h"
#include <utility>
#include <atomic>
#include <algorithm>
#include <array>
#include <optional>
#include <system_error>
#include <thread>
#include <vector>
#include <math.h>

#include "Utils/IO.h"
#include "Eval.h"
#include "Engine.h"
#include "MovePicker.h"
#include "Syzygy.h"
#include "Scores.h"
#include "TranspositionTable.h"

namespace engine {
	// Constants

	constexpr Value DELTA_PRUNING_MARGIN = 200;

	constexpr Depth MAX_QPLY_FOR_CHECKS = 2;
	constexpr Depth MIN_NULLMOVE_DEPTH = 2;
	constexpr Depth MAX_LONE_MINOR_NULLMOVE_GUARD_DEPTH = 4;
	constexpr Depth NULLMOVE_DEPTH_REDUCTION_BASE = 3;
	constexpr Depth MIN_NULLMOVE_VERIFICATION_DEPTH = 5;
	constexpr Depth NULLMOVE_FULL_VERIFICATION_DEPTH = 8;
	constexpr Value NULLMOVE_VERIFICATION_MARGIN = 130;
	constexpr Depth MIN_LMR_DEPTH = 3;
	constexpr Depth MAX_LOW_DEPTH_SEE_PRUNING_DEPTH = 4;
	constexpr Depth MIN_PROBCUT_DEPTH = 6;
	constexpr Depth PROBCUT_DEPTH_REDUCTION = 4;
	constexpr Value PROBCUT_MARGIN = 130;
	constexpr u8 PROBCUT_MAX_CAPTURES = 3;

	constexpr Depth NULLMOVE_HIGH_DEPTH_DENOMINATOR = 5;
	constexpr Value NULLMOVE_BETA_DIFFERENCE_DENOMINATOR = 105;
	constexpr Value LMR_MAX_HISTORY_SUCCESS_RATE = 68;
	constexpr u8 LMR_MIN_QUIETS_COUNT = 2;
	constexpr i32 QUIET_HISTORY_BONUS_SCALE = 64;
	constexpr i32 MAX_QUIET_HISTORY_BONUS = 1024;
	constexpr Hash FIFTY_RULE_HASH_FACTOR = 0x9e3779b97f4a7c15ull;
	constexpr Hash TABLEBASE_SEARCH_HASH_KEY = 0xb69bc629a52626f5ull;
	// Order proven outcomes above heuristic evaluations and below actual mates.
	constexpr Value TABLEBASE_WIN = 27000;
	static_assert(TABLEBASE_WIN > SURE_WIN && TABLEBASE_WIN < MATE - 2 * MAX_DEPTH);
	static const auto s_lmrReductions = [] {
		std::array<std::array<u8, 256>, MAX_DEPTH + 1> reductions {};
		for (Depth depth = MIN_LMR_DEPTH; depth <= MAX_DEPTH; ++depth) {
			const double depthScale = log(double(depth)) / 3.3;
			for (size_t count = LMR_MIN_QUIETS_COUNT + 1; count < reductions[depth].size(); ++count) {
				reductions[depth][count] = u8(0.75 + depthScale * log(double(count)));
			}
		}

		return reductions;
	}();


	// Global variables
	std::atomic_bool g_mustStop = false; // Must the search stop?

	thread_local NodesCount g_nodesCount = 0;
	thread_local Depth g_rootDepth = 0;
	thread_local SearchStack g_searchStacks[2 * MAX_DEPTH + 2];
	thread_local MoveList g_moveLists[2 * MAX_DEPTH];
	thread_local MoveList g_PVs[2 * MAX_DEPTH];
	static thread_local NodesCount s_publishedNodes = 0;
	static thread_local const Limits* s_helperLimits = nullptr;
	static thread_local syzygy::ProbeStats* s_tablebaseStats = nullptr;

	Limits g_limits;
	static bool s_parallelSearch = false;
	static NodesCount s_nodeBudget = UINT64_MAX;
	static std::atomic<NodesCount> s_parallelNodes { 0 };
	static constexpr NodesCount NODE_REPORT_BATCH = 64;

	static const Limits& searchLimits() {
		return s_helperLimits ? *s_helperLimits : g_limits;
	}

	static NodesCount reportedNodes() {
		return s_parallelSearch ? s_parallelNodes.load(std::memory_order_relaxed) : g_nodesCount;
	}

	static NodesCount nodesPerSecond(NodesCount nodes, time_t milliseconds) {
		return milliseconds > 0 ? nodes * 1000 / NodesCount(milliseconds) : 0;
	}

	static void publishTimedNodes() {
		if (s_nodeBudget == UINT64_MAX) {
			s_parallelNodes.fetch_add(g_nodesCount - s_publishedNodes, std::memory_order_relaxed);
			s_publishedNodes = g_nodesCount;
		}
	}

	// Count the same searched moves as the sequential search. For a finite SMP
	// budget, reserve a node before making its move so workers cannot overshoot.
	static bool countNode() {
		if (s_parallelSearch && s_nodeBudget != UINT64_MAX) {
			NodesCount used = s_parallelNodes.load(std::memory_order_relaxed);
			do {
				if (used >= s_nodeBudget) {
					g_mustStop = true;
					return false;
				}
			} while (!s_parallelNodes.compare_exchange_weak(used, used + 1, std::memory_order_relaxed));
		}

		++g_nodesCount;
		if (s_parallelSearch && s_nodeBudget == UINT64_MAX && g_nodesCount - s_publishedNodes == NODE_REPORT_BATCH) {
			publishTimedNodes();
		}
		return true;
	}

	static bool shouldStop() {
		if (g_mustStop) {
			return true;
		}
		if ((g_nodesCount & 0x1ff) == 0) {
			if (searchLimits().isHardLimitBroken() || (!s_parallelSearch && g_limits.isNodesLimitBroken(g_nodesCount))) {
				g_mustStop = true;
				return true;
			}
			if (!s_helperLimits && (g_nodesCount & 0x1fff) == 0) {
				checkInput();
				return g_mustStop;
			}
		}
		return false;
	}


	///  SEARCH FUNCTIONS  ///

	CM_PURE static Hash transpositionHash(const Board& board) noexcept {
		return board.computeHash() ^ (board.fiftyRule() * FIFTY_RULE_HASH_FACTOR)
			^ (s_tablebaseStats ? TABLEBASE_SEARCH_HASH_KEY : 0);
	}

	NodesCount perft(Board& board, const Depth depth) {
		NodesCount result = 0;
		MoveList& moves = g_moveLists[depth];

		board.generateMoves(moves);
		if (depth <= 1) {
			for (const Move move : moves) {
				result += board.isLegal(move);
			}
			return result;
		}

		for (Move m : moves) {
			if (!board.isLegal(m)) {
				continue;
			}

			board.makeMove(m);
			result += perft(board, depth - 1);
			board.unmakeMove(m);
		}

		return result;
	}

	static bool hasLegalMove(const Board& board) {
		MoveList moves;
		board.generateMoves(moves);
		for (Move move : moves) {
			if (board.isLegal(move)) {
				return true;
			}
		}
		return false;
	}

	static bool isSearchDraw(const Board& board, Depth ply) {
		if (!board.isDraw(ply)) {
			return false;
		}
		if (!s_tablebaseStats || board.fiftyRuleDraw() || board.repetitionDraw(ply)
			|| board.movesFromNull() < unsigned(ply) || board.allPieces().popcnt() < 4) {
			return true;
		}

		// A known root result still needs a move. A decisive result at clock zero
		// disproves the material draw without establishing the actual-clock score.
		const auto wdl = syzygy::probeWdlAtZeroClock(board, *s_tablebaseStats);
		return wdl == syzygy::Wdl::UNKNOWN || (ply && wdl == syzygy::Wdl::DRAW);
	}

	static Value drawScore(const Board& board, Depth ply) {
		// Checkmate takes priority if the last reversible move reached the draw clock.
		return board.isInCheck() && !hasLegalMove(board) ? -MATE + ply : 0;
	}

	struct TablebaseBounds {
		Value minimum = -INF;
		Value maximum = INF;

		bool contains(Value value) const noexcept {
			return value >= minimum && value <= maximum;
		}
	};

	static std::optional<Value> tablebaseCutoff(const Board& board, Depth ply, Value& alpha, Value beta,
		TablebaseBounds& bounds) {
		// A null move is not a legal predecessor, even if a later move resets the clock.
		if (!s_tablebaseStats || !ply || board.movesFromNull() < unsigned(ply)) {
			return std::nullopt;
		}

		switch (syzygy::probeWdl(board, *s_tablebaseStats)) {
			case syzygy::Wdl::WIN:
				if (TABLEBASE_WIN >= beta) {
					return TABLEBASE_WIN;
				}
				bounds.minimum = TABLEBASE_WIN;
				alpha = std::max(alpha, bounds.minimum);
				break;
			case syzygy::Wdl::LOSS:
				if (board.isInCheck() && !hasLegalMove(board)) {
					return -MATE + ply;
				}
				if (-TABLEBASE_WIN <= alpha) {
					return -TABLEBASE_WIN;
				}
				bounds.maximum = -TABLEBASE_WIN;
				break;
			case syzygy::Wdl::DRAW:
				return 0;
			case syzygy::Wdl::UNKNOWN:
				break;
		}
		return std::nullopt;
	}

	static void wakeHelpers(std::atomic_bool& ready) {
		ready.store(true, std::memory_order_release);
		ready.notify_all();
	}

	static SearchResult iterativeSearch(Board& board, Depth helperIndex, std::atomic_bool* helpersReady = nullptr) {
		Move lastBest;
		Value lastResult = 0;
		Depth stableDepths = 0;
		Value alpha = -INF;
		Value beta = INF;
		Value result = 0;

		// Initializing the search
		g_nodesCount = 0;
		s_publishedNodes = 0;
		g_rootDepth = helperIndex;

		MovePicker::resetHistoryTables();

		memset(g_searchStacks, 0, sizeof(g_searchStacks));

		// Looking for the best move
		while (!searchLimits().isDepthLimitBroken(++g_rootDepth)) {
			// Periodic skips keep helpers from simply repeating the main depth sequence.
			if (helperIndex && g_rootDepth % (helperIndex + 2) == 0) {
				continue;
			}

			///  ASPIRATION WINDOW  ///

			const static i32 WINDOW_WIDTH[] = { 35, 110, 450, 2 * INF };
			u8 failedLowCnt = g_rootDepth < 2 ? std::size(WINDOW_WIDTH) - 1 : 0;
			u8 failedHighCnt = failedLowCnt;

			alpha = Value(std::max(i32(-INF), i32(result) - WINDOW_WIDTH[failedLowCnt]));
			beta = Value(std::min(i32(INF), i32(result) + WINDOW_WIDTH[failedHighCnt]));

			while (true) {
				result = search<NodeType::PV>(board, alpha, beta, g_rootDepth, 0);

				if (g_mustStop) {
					return SearchResult { .best = lastBest, .value = lastResult };
				}

				if (result <= alpha && failedLowCnt < std::size(WINDOW_WIDTH) - 1) { // Failed low
					alpha = Value(std::max(i32(-INF), i32(result) - WINDOW_WIDTH[++failedLowCnt]));
					beta = Value(std::min(i32(INF), i32(result) + WINDOW_WIDTH[failedHighCnt]));
				} else if (result >= beta && failedHighCnt < std::size(WINDOW_WIDTH) - 1) { // Failed low
					alpha = Value(std::max(i32(-INF), i32(result) - WINDOW_WIDTH[failedLowCnt]));
					beta = Value(std::min(i32(INF), i32(result) + WINDOW_WIDTH[++failedHighCnt]));
				} else {
					break;
				}
			}

			// Printing the current search state
			if (!s_helperLimits && options::g_postMode) {
				if (s_parallelSearch) {
					publishTimedNodes();
				}
				if (io::getMode() == io::IOMode::UCI) {
					const NodesCount nodes = reportedNodes();
					const time_t milliseconds = g_limits.elapsedMilliseconds();
					io::g_out << "info nps " << nodesPerSecond(nodes, milliseconds) << std::endl;
					io::g_out
						<< "info depth " << g_rootDepth
						<< " nodes " << nodes
						<< " time " << milliseconds;

					if (isMateValue(result)) {
						io::g_out << " score mate " << (result < 0 ? -gettingMatedIn(result) : givingMateIn(result));
					} else {
						io::g_out << " score cp " << result;
					}

					io::g_out << " pv " << g_PVs[0].toString() << std::endl;
				} else { // Xboard/Console
					io::g_out << g_rootDepth << ' '
						<< result << ' '
						<< g_limits.elapsedCentiseconds() << ' '
						<< reportedNodes() << ' '
						<< g_PVs[0].toString() << std::endl;
				}
			}

			if (!g_PVs[0].size()) {
				lastResult = result;
				break;
			}
			stableDepths = (lastBest == g_PVs[0][0] ? stableDepths + 1 : 0);
			const bool stable = (stableDepths >= 4 && std::abs(result - lastResult) <= 20);
			lastResult = result;
			lastBest = g_PVs[0][0];

			if (searchLimits().isSoftLimitBroken(stable)) {
				break;
			}

			// Reserve the first completed move for the main thread before sharing its budget.
			if (helpersReady && !searchLimits().isDepthLimitBroken(g_rootDepth + 1)) {
				wakeHelpers(*helpersReady);
				helpersReady = nullptr;
			}
		}

		return SearchResult { .best = lastBest, .value = lastResult };
	}

	SearchResult rootSearch(Board& board, syzygy::ProbeStats* tablebaseStats) {
		const u32 threads = options::g_threads;
		s_tablebaseStats = tablebaseStats;
		g_mustStop = false;
		TranspositionTable::setRootAge(u16(board.moveCount()));
		if (threads == 1) {
			const SearchResult result = iterativeSearch(board, 0);
			if (io::getMode() == io::IOMode::UCI) {
				io::g_out << "info nps " << nodesPerSecond(g_nodesCount, g_limits.elapsedMilliseconds()) << std::endl;
			}
			s_tablebaseStats = nullptr;
			return result;
		}

		struct Helpers {
			std::atomic_bool ready { false };
			std::vector<std::jthread> workers;

			~Helpers() {
				g_mustStop = true;
				wakeHelpers(ready);
				workers.clear();
				g_mustStop = false;
				TranspositionTable::setConcurrent(false);
				s_parallelSearch = false;
			}
		};

		SearchResult result;
		const Limits helperLimits = g_limits;
		std::array<syzygy::ProbeStats, options::MAX_THREADS - 1> helperStats {};
		{
			Helpers helpers;
			s_nodeBudget = g_limits.nodesLimit();
			s_parallelNodes.store(0, std::memory_order_relaxed);
			s_parallelSearch = true;
			TranspositionTable::setConcurrent(true);
			helpers.workers.reserve(threads - 1);

			for (u32 index = 1; index < threads; ++index) {
				try {
					helpers.workers.emplace_back([position = Board(board), index, &ready = helpers.ready, &helperLimits, &helperStats, tablebaseStats]() mutable {
						ready.wait(false, std::memory_order_acquire);
						if (g_mustStop) {
							return;
						}
						s_helperLimits = &helperLimits;
						s_tablebaseStats = tablebaseStats ? &helperStats[index - 1] : nullptr;
						iterativeSearch(position, Depth(index));
						publishTimedNodes();
					});
				} catch (const std::system_error&) {
					if (io::getMode() == io::IOMode::UCI) {
						io::g_out << "info string Search started with " << helpers.workers.size() + 1
							<< " threads" << std::endl;
					}
					break;
				}
			}

			result = iterativeSearch(board, 0, &helpers.ready);
			publishTimedNodes();
		}
		s_tablebaseStats = nullptr;
		if (tablebaseStats) {
			for (const auto& stats : helperStats) {
				tablebaseStats->searchProbes += stats.searchProbes;
				tablebaseStats->searchHits += stats.searchHits;
			}
		}
		const NodesCount nodes = s_parallelNodes.load(std::memory_order_relaxed);
		// A small aggregate budget can expire before the first completed depth.
		if (result.best.isNullMove() && nodes == s_nodeBudget && !board.isDraw()) {
			MoveList moves;
			board.generateMoves(moves);
			for (Move move : moves) {
				if (board.isLegal(move)) {
					result.best = move;
					break;
				}
			}
		}
		if (io::getMode() == io::IOMode::UCI) {
			const time_t milliseconds = g_limits.elapsedMilliseconds();
			io::g_out << "info nps " << nodesPerSecond(nodes, milliseconds) << std::endl;
			io::g_out << "info nodes " << nodes
				<< " time " << milliseconds << std::endl;
		}
		return result;
	}

	// The general search function
	template<NodeType NT>
	Value search(Board& board, Value alpha, Value beta, Depth depth, Depth ply) {
		// Reached the leaf node (all the checks would be done within qsearch)
		if (depth <= 0) {
			return quiescence<NT>(board, alpha, beta, ply, 0);
		}

		if (shouldStop()) {
			return alpha;
		}

		//if constexpr (NT == NodeType::PV) {
			g_PVs[ply].clear();
		//}

		// Check if the game ended in a draw
		if (isSearchDraw(board, ply)) {
			return drawScore(board, ply);
		}

		// Check if we have reached the maximal possible ply
		if (ply > MAX_DEPTH) {
			return alpha;
		}


		///  MATE DISTANCE PRUNING  ///

		if constexpr (NT != NodeType::PV) {
			alpha = std::max(alpha, Value(-MATE + ply));
			beta = std::min(beta, Value(MATE - ply));

			if (alpha >= beta) {
				return alpha;
			}
		}


		TablebaseBounds bounds;
		if (const auto tb = tablebaseCutoff(board, ply, alpha, beta, bounds)) {
			return *tb;
		}


		///  TRANSPOSITION TABLE  ///

		const Hash hash = transpositionHash(board);
		TableEntry snapshot;
		const TableEntry* entry = TranspositionTable::probe(hash, snapshot);
		Move tableMove = Move::makeNullMove();
		if (entry != nullptr) { // Current position was found
			// Check if it is possible to just return the value from the table
			if (entry->depth >= depth && ply && (entry->isPvNode() || NT != NodeType::PV)) {
				Value value = entry->value;
				if (isMateValue(value)) { // Fix the mate distance
					if (value > MATE - 2 * MAX_DEPTH) {
						value -= ply;
					} else if (value < -MATE + 2 * MAX_DEPTH) {
						value += ply;
					}
				}

				// A cached heuristic score can come from an earlier root search without WDL.
				if (bounds.contains(value)) {
					switch (entry->getBoundType()) {
						case EntryType::EXACT: return value;
						case EntryType::ALPHA:
							if (value <= alpha) {
								return alpha;
							} break;
						case EntryType::BETA:
							if (value >= beta) {
								return beta;
							} break;
						default: break;
					}
				}
			}

			tableMove = Move::fromData(entry->move);
		}


		///  PRUNINGS AND REDUCTIONS  ///

		const bool isInCheck = board.isInCheck();
		if (NT != NodeType::PV && !isInCheck) {
			const static Value FUTILITY_MARGIN[] = { 0, 33, 130, 260, 455 };

			Value staticEval = eval(board);


			///  RAZORING AND REVERSE FUTILITY PRUNING  ///

			if (depth <= 4) {
				const Value margin = FUTILITY_MARGIN[depth];

				if (staticEval <= alpha - margin) {
					return quiescence(board, alpha, beta, ply, 0);
				} if (staticEval >= beta + margin) {
					return beta;
				}
			}


			/// NULL MOVE  ///

			const Color side = board.side();
			if (staticEval >= beta
				&& depth >= MIN_NULLMOVE_DEPTH
				&& board.hasNonPawns(side)
				&& (depth > MAX_LONE_MINOR_NULLMOVE_GUARD_DEPTH
					|| board.byPiece(Piece(side, PieceType::ROOK)) != BitBoard::EMPTY
					|| board.byPiece(Piece(side, PieceType::QUEEN)) != BitBoard::EMPTY
					|| board.byPiece(Piece(side, PieceType::KNIGHT))
						.b_or(board.byPiece(Piece(side, PieceType::BISHOP))).popcnt() > 1)) {
				Depth R = NULLMOVE_DEPTH_REDUCTION_BASE
					+ (depth - MIN_NULLMOVE_DEPTH) / NULLMOVE_HIGH_DEPTH_DENOMINATOR
					+ std::max((staticEval - beta) / NULLMOVE_BETA_DIFFERENCE_DENOMINATOR, 0);

				if (R < 0) {
					R = 0;
				}

				board.makeNullMove();
				Value tmp = -search<NodeType::NON_PV>(board, -beta, -beta + 1, depth - R, ply + 1);
				board.unmakeNullMove();

				if (g_mustStop) {
					return alpha;
				}

				if (tmp >= beta) {
					if (isMateValue(tmp)) {
						tmp = beta;
					}

					const bool verify = depth >= MIN_NULLMOVE_VERIFICATION_DEPTH
						&& (depth >= NULLMOVE_FULL_VERIFICATION_DEPTH || staticEval < beta + NULLMOVE_VERIFICATION_MARGIN
							|| beta <= -SURE_WIN || beta >= SURE_WIN || !board.hasNonPawns(board.side().getOpposite()));
					if (verify) {
						Value verification = search<NodeType::NON_PV>(board, beta - 1, beta, depth - R, ply);

						if (verification >= beta) {
							return tmp;
						}
					} else {
						return tmp;
					}
				}
			}


			///  CAPTURE PROBCUT  ///

			if (depth >= MIN_PROBCUT_DEPTH && beta == alpha + 1
				&& beta > -SURE_WIN && beta + PROBCUT_MARGIN < SURE_WIN) {
				if (g_mustStop) {
					return alpha;
				}

				const Value probBeta = beta + PROBCUT_MARGIN;
				const i32 minSee = std::max<i32>(0, i32(probBeta) - staticEval);
				MoveList& captures = g_moveLists[ply];
				board.generateMoves<movegen::CAPTURES>(captures);
				MovePicker picker(board, captures, ply, tableMove);
				u8 tried = 0;
				while (picker.hasMore() && tried < PROBCUT_MAX_CAPTURES) {
					const Move m = picker.pick();
					if ((m.getMoveType() != MoveType::ENPASSANT && board[m.getTo()] == Piece::NONE)
						|| !board.isLegal(m) || !board.SEEAtLeast(m, minSee)) {
						continue;
					}

					++tried;
					g_searchStacks[ply + 1].previousTo = m.getTo();
					if (!countNode()) {
						return alpha;
					}
					board.makeMove(m);
					TranspositionTable::prefetch(transpositionHash(board));
					Value value = -quiescence<NodeType::NON_PV>(board, -probBeta, -probBeta + 1, ply + 1, 0);
					if (!g_mustStop && value >= probBeta && !isMateValue(value)) {
						value = -search<NodeType::NON_PV>(
							board, -probBeta, -probBeta + 1, depth - PROBCUT_DEPTH_REDUCTION, ply + 1);
					}
					board.unmakeMove(m);

					if (g_mustStop) {
						return alpha;
					}
					if (value >= probBeta && !isMateValue(value)) {
						return beta;
					}
				}
			}
		}


		/// INTERNAL ITERATIVE DEEPENING  ///

		if (tableMove.isNullMove() && depth > 6) {
			search<NT>(board, alpha, beta, depth - 6, ply);
			if (g_PVs[ply].size()) {
				tableMove = g_PVs[ply][0];
			}
		}


		///  RECURSIVE SEARCH  ///

		u8 legalMovesCount = 0;
		u8 quietMovesCount = 0;
		u8 reducibleQuietsCount = 0;
		EntryType entryType = EntryType::ALPHA;
		Move bestMove = Move::makeNullMove();
		u16 searchedQuiets[MoveList::MAX_MOVES];
		u32 searchedQuietsCount = 0;

		SearchStack* ss = &g_searchStacks[ply];
		ss[2].firstKiller = ss[2].secondKiller = Move::makeNullMove();

		enum class MovePhase : u8 { TableMove, Tactical, Killers, Quiet, LosingCaptures, All };
		const bool tryTableMove = NT == NodeType::NON_PV && !isInCheck && !tableMove.isNullMove()
			&& board.isPseudoLegalSimpleMove(tableMove);
		MovePhase phase = MovePhase::All;
		Move triedKillers[2] {};
		u16 losingCaptures[MoveList::MAX_MOVES];
		u32 losingCaptureCount = 0;
		MoveList& moves = g_moveLists[ply];
		if (tryTableMove) {
			phase = MovePhase::TableMove;
			moves.clear();
			moves.push(tableMove);
		} else if (!isInCheck && (tableMove.isNullMove() || !board.isQuiet(tableMove))) {
			phase = MovePhase::Tactical;
			board.generateMoves<movegen::TACTICAL>(moves);
		} else {
			board.generateMoves(moves);
		}

		auto* continuation = ply > 0 && board.movesFromNull() > 0 && !isInCheck
			? &MovePicker::continuationHistory(board[ss->previousTo].getType(), ss->previousTo)
			: nullptr;
		MovePicker picker(board, moves, ply, tableMove, ss, continuation);
		while (true) {
			if (!picker.hasMore()) {
				if (phase == MovePhase::TableMove) {
					phase = MovePhase::Tactical;
					board.generateMoves<movegen::TACTICAL>(moves);
				} else if (phase == MovePhase::Tactical) {
					phase = MovePhase::Killers;
					moves.clear();
					if constexpr (NT == NodeType::NON_PV) {
						const Move killers[] = { ss->firstKiller, ss->secondKiller };
						for (u32 i = 0; i < std::size(killers); ++i) {
							const Move killer = killers[i];
							if (killer.isNullMove() || killer == tableMove || killer == triedKillers[0]) {
								continue;
							}
							const bool valid = killer.getMoveType() == MoveType::CASTLE
								? board.isPseudoLegalCastle(killer)
								: board.isQuiet(killer) && board.isPseudoLegalSimpleMove(killer);
							if (valid) {
								triedKillers[i] = killer;
								moves.push(killer);
							}
						}
					}
				} else if (phase == MovePhase::Killers) {
					phase = MovePhase::Quiet;
					board.generateMoves<movegen::QUIETS>(moves);
				} else if (phase == MovePhase::Quiet && losingCaptureCount) {
					phase = MovePhase::LosingCaptures;
					moves.clear();
					for (u32 i = 0; i < losingCaptureCount; ++i) {
						moves.push(Move::fromData(losingCaptures[i]));
					}
				} else {
					break;
				}
				picker = MovePicker(board, moves, ply, tableMove, ss, continuation);
				continue;
			}
			const Move m = picker.pick();
			if ((tryTableMove && phase != MovePhase::TableMove && m == tableMove)
				|| (phase == MovePhase::Quiet && (m == triedKillers[0] || m == triedKillers[1]))
				|| !board.isLegal(m)) {
				continue;
			}
			bool nonnegativeSee = false;
			if (NT == NodeType::NON_PV && phase == MovePhase::Tactical && m != tableMove
				&& m.getMoveType() == MoveType::SIMPLE
				&& scores::SIMPLIFIED_PIECE_VALUES[board[m.getFrom()]] > scores::SIMPLIFIED_PIECE_VALUES[board[m.getTo()]]) {
				nonnegativeSee = board.SEEAtLeast(m, 0);
				if (!nonnegativeSee) {
					losingCaptures[losingCaptureCount++] = m.getData();
					continue;
				}
			}

			++legalMovesCount;

			const bool isQuiet = board.isQuiet(m);
			if (NT != NodeType::PV && depth <= MAX_LOW_DEPTH_SEE_PRUNING_DEPTH && !isInCheck && board.hasNonPawns(board.side())) {


				///  LOW DEPTH SEE PRUNING  ///

				const i32 threshold = 1 - scores::SIMPLIFIED_PIECE_VALUES[Piece::PAWN_WHITE] * depth;
				if ((!nonnegativeSee || threshold > 0) && !board.SEEAtLeast(m, threshold)) {
					continue; // Skip losing moves at low depth
				}


				///  HISTORY LEAF PRUNING  ///

				if (isQuiet && ++quietMovesCount > LMR_MIN_QUIETS_COUNT) {
					const static Value MAX_SUCCESS_RATE[] = { 0, 16, 10, 6, 2 };

					const Value historySuccessRate = MovePicker::getHistoryValue(board[m.getFrom()], m.getTo());
					if (historySuccessRate < MAX_SUCCESS_RATE[depth] && !board.givesCheck(m)) {
						continue;
					}
				}
			}

			if (isQuiet && !isInCheck) { // Updating the history
				MovePicker::addHistoryTry(board, m, depth);
			}

			// Making the move
			ss[1].previousTo = m.getTo();
			if (!countNode()) {
				return alpha;
			}
			board.makeMove(m);
			TranspositionTable::prefetch(transpositionHash(board));


			///  LATE MOVE REDUCTIONS  ///

			Depth reduction = 0;
			if (depth >= MIN_LMR_DEPTH
				&& !isInCheck
				&& !board.isInCheck() // does not gives check
				&& isQuiet) {
				const Value historySuccessRate = MovePicker::getHistoryValue(board[m.getTo()], m.getTo());

				if (historySuccessRate < LMR_MAX_HISTORY_SUCCESS_RATE && ++reducibleQuietsCount > LMR_MIN_QUIETS_COUNT) {
					reduction = s_lmrReductions[std::min(depth, MAX_DEPTH)][reducibleQuietsCount];

					if (historySuccessRate > 50) {
						--reduction;
					} else if (historySuccessRate < 10) {
						++reduction;

						if (historySuccessRate < 2) {
							++reduction;
						}
					}

					if (reduction >= depth) {
						reduction = depth - 1;
					}
				}
			}


			///  PRINCIPAL VARIATION SEARCH  ///

			Value tmp;
			if (legalMovesCount == 1) {
				tmp = -search<NT>(board, -beta, -alpha, depth - 1, ply + 1);
			} else {
				tmp = -search<NodeType::NON_PV>(board, -alpha - 1, -alpha, depth - 1 - reduction, ply + 1);
				if (tmp > alpha && reduction) { // LMR failed
					tmp = -search<NodeType::NON_PV>(board, -alpha - 1, -alpha, depth - 1, ply + 1);
				} if (NT == NodeType::PV && tmp > alpha && tmp < beta) { // Full window search
					tmp = -search<NodeType::PV>(board, -beta, -alpha, depth - 1, ply + 1);
				}
			}

			board.unmakeMove(m);
			if (g_mustStop) {
				return alpha;
			}


			///  ALPHA-BETA PRUNING  ///

			tmp = std::min(tmp, bounds.maximum);
			if (tmp > alpha) {
				alpha = tmp;
				entryType = EntryType::EXACT;
				bestMove = m;

				// Updating the PV
				//if constexpr (NT == NodeType::PV) {
					g_PVs[ply].clear();
					g_PVs[ply].push(m);
					g_PVs[ply].mergeWith(g_PVs[ply + 1], 1);
				//}
			} else /*if constexpr (NT == NodeType::PV)*/ {
				if (!ply && legalMovesCount == 1) {
					g_PVs[ply].clear();
					g_PVs[ply].push(m);
					g_PVs[ply].mergeWith(g_PVs[ply + 1], 1);
				}
			}

			if (alpha >= beta) { // The actual pruning
				if (isQuiet && !isInCheck) { // Updating the history
					MovePicker::addHistorySuccess(board, m, depth);
					if (ss->firstKiller.getData() != m.getData()) { // Uodating killers
						ss->secondKiller = std::exchange(ss->firstKiller, m);
					}

					const i32 bonus = std::min(QUIET_HISTORY_BONUS_SCALE * depth * depth, MAX_QUIET_HISTORY_BONUS);
					MovePicker::updateQuietHistory(board, m, bonus, continuation);
					for (u32 i = 0; i < searchedQuietsCount; ++i) {
						MovePicker::updateQuietHistory(board, Move::fromData(searchedQuiets[i]), -bonus / 2, continuation);
					}
				}

				entryType = EntryType::BETA;
				break;
			}
			if (isQuiet && !isInCheck) {
				searchedQuiets[searchedQuietsCount++] = m.getData();
			}
		}

		if (legalMovesCount == 0) {
			alpha = board.isInCheck()
				? -MATE + ply // Mate
				: 0; // Stalemate
		}

		// Saving the results in the transposition table
		TranspositionTable::tryRecord(
			EntryType(u8(entryType) | u8(NT)),
			hash,
			bestMove.isNullMove() ? tableMove.getData() : bestMove.getData(),
			alpha,
			u16(board.moveCount()),
			depth,
			ply
		);

		return alpha;
	}

	template<NodeType NT>
	Value quiescence(Board& board, Value alpha, Value beta, Depth ply, Depth qply) {
		if (shouldStop()) {
			return alpha;
		}

		if constexpr (NT == NodeType::PV) {
			g_PVs[ply].clear();
		}

		// Check if the game ended in a draw
		if (isSearchDraw(board, ply)) {
			return drawScore(board, ply);
		}

		// Check if we have reached the maximal possible ply
		if (ply > MAX_DEPTH) {
			return alpha;
		}

		TablebaseBounds bounds;
		if (const auto tb = tablebaseCutoff(board, ply, alpha, beta, bounds)) {
			return *tb;
		}


		if constexpr (NT != NodeType::PV) {
			TableEntry snapshot;
			const TableEntry* entry = TranspositionTable::probe<true>(transpositionHash(board), snapshot);
			if (entry != nullptr && entry->depth > 0) {
				Value value = entry->value;
				if (isMateValue(value)) {
					value += value > 0 ? -ply : ply;
				}

				if (bounds.contains(value)) {
					const EntryType bound = entry->getBoundType();
					if (bound == EntryType::EXACT) {
						return value;
					}
					if (bound == EntryType::ALPHA && value <= alpha) {
						return alpha;
					}
					if (bound == EntryType::BETA && value >= beta) {
						return beta;
					}
				}
			}
		}


		const bool isInCheck = board.isInCheck();
		const Value staticEval = isInCheck ? 0 : std::min(eval(board), bounds.maximum);
		if (!isInCheck) {


			///  STANDING PAT  ///

			if (staticEval >= beta) {
				return staticEval;
			}

			if (staticEval > alpha) {
				alpha = staticEval;
			}
		}

		u8 legalMovesCount = 0;

		// Move generation
		MoveList& moves = g_moveLists[ply];
		board.generateMoves<movegen::CAPTURES>(moves);
		if (!isInCheck && qply < MAX_QPLY_FOR_CHECKS) {
			board.generateMoves<movegen::QUIET_CHECKS>(moves);
		}

		MovePicker picker(board, moves, ply);

		// Iterative search
		while (picker.hasMore()) {
			const Move m = picker.pick();
			if (!board.isLegal(m)) {
				continue;
			}

			++legalMovesCount;

			if (!isInCheck && board.hasNonPawns(board.side())) { // So as not to prune in endgame


				///  DELTA PRUNING  ///

				// Idea: if with the value of the captured piece, even with a surplus margin
				//		 cannot improve the value, than the move is unlikely to improve the alpha as well.
				// Promotions are not considered here
				if (m.getMoveType() != MoveType::PROMOTION) {
					Value capturedValue = scores::SIMPLIFIED_PIECE_VALUES[
						m.getMoveType() == MoveType::ENPASSANT ? Piece::PAWN_WHITE : board[m.getTo()]
					];

					if (staticEval + capturedValue + DELTA_PRUNING_MARGIN <= alpha && !board.givesCheck(m)) {
						continue;
					}
				}


				///  SEE PRUNING  ///

				// Checks if the move can lead to any benefit
				// If not, than we can likely safely skip it
				if (!board.SEEAtLeast(m, 0)) {
					continue;
				}
			}

			if (!countNode()) {
				return alpha;
			}
			board.makeMove(m);
			TranspositionTable::prefetch(transpositionHash(board));
			Value tmp = -quiescence<NT>(board, -beta, -alpha, ply + 1, qply + 1);
			board.unmakeMove(m);

			if (g_mustStop) {
				return alpha;
			}

			// Alpha-Beta Pruning
			tmp = std::min(tmp, bounds.maximum);
			if (tmp > alpha) {
				alpha = tmp;

				// Updating the PV
				if constexpr (NT == NodeType::PV) {
					g_PVs[ply].clear();
					g_PVs[ply].push(m);
					g_PVs[ply].mergeWith(g_PVs[ply + 1], 1);
				}
			}

			if (alpha >= beta) { // The actual pruning
				break;
			}
		}

		if (legalMovesCount == 0 && board.isInCheck()) {
			return -MATE + ply;
		}

		return alpha;
	}

	void initSearch() {
		MovePicker::init();
	}

	void stopSearching() {
		g_mustStop = true;
	}
}
