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

#include "Engine.h"
#include <algorithm>
#include <cctype>
#include <optional>

#include "Utils/CommandHandlingUtils.h"
#include "Utils/StringUtils.h"
#include "OpeningBook.h"
#include "Eval.h"
#include "Search.h"
#include "Syzygy.h"
#include "Scores.h"
#include "TranspositionTable.h"

namespace engine {
	static void uciGo(bool useTablebase, bool useBook) {
		syzygy::ProbeStats tablebaseStats;
		Move best = useTablebase && !g_limits.isHardLimitBroken()
			? syzygy::probeRoot(g_board, tablebaseStats)
			: Move::makeNullMove();
		if (!best.isNullMove()) {
			io::g_out << "info string Syzygy root hit" << std::endl;
		} else if (useBook && options::g_ownBook && !options::g_bookFile.empty()
			&& !g_limits.isHardLimitBroken() && !g_board.isDraw()) {
			best = probeOpeningBook(g_board, options::g_bookFile, g_limits);
			if (g_limits.isHardLimitBroken()) {
				best = Move::makeNullMove();
			} else if (!best.isNullMove()) {
				io::g_out << "info string Opening book hit" << std::endl;
			}
		}
		if (best.isNullMove()) {
			best = rootSearch(g_board, useTablebase ? &tablebaseStats : nullptr).best;
		}
		if (useTablebase) {
			io::g_out << "info string Syzygy root probes " << tablebaseStats.rootProbes
				<< " root hits " << tablebaseStats.rootHits
				<< " search probes " << tablebaseStats.searchProbes
				<< " search hits " << tablebaseStats.searchHits << std::endl;
		}
		if (best.isNullMove()) {
			MoveList moves;
			g_board.generateMoves(moves);
			for (Move move : moves) {
				if (g_board.isLegal(move)) {
					best = move;
					break;
				}
			}
		}

		if (best.isNullMove()) {
			io::g_out << "bestmove 0000" << std::endl;
			return;
		}

		io::g_out << "bestmove " << best << std::endl;
		g_board.makeMove(best);
		g_moveHistory.push_back(best);
	}

	void handleIncorrectCommandUCI(std::string_view cmd, const std::vector<std::string>& args, CommandError err) {
		// Nothing here
	}

	static bool isOptionName(std::string_view name, std::string_view expected) {
		return std::equal(name.begin(), name.end(), expected.begin(), expected.end(),
			[](unsigned char a, unsigned char b) { return tolower(a) == tolower(b); });
	}

	bool handleUCI(std::string cmd, const std::vector<std::string>& args) {
		static bool hasNewGame = false;
		setIncorrectCommandCallback(handleIncorrectCommandUCI);
		SWITCH_CMD {
			CASE_CMD_WITH_VARIANT("quit", "q", 0, 0) return false;
			CASE_CMD("debug", 1, 1) options::g_debugMode = (args[0] == "on"); break;
			CASE_CMD("isready", 0, 0) io::g_out << "readyok" << std::endl; break;
			CASE_CMD("setoption", 3, 5) {
				if (args[0] != "name") {
					break;
				}
				if (args.size() == 3) {
					if (isOptionName(args[1], "Clear") && isOptionName(args[2], "Hash")) {
						TranspositionTable::clear();
					}
					break;
				}
				if (args[args.size() - 2] != "value") {
					break;
				}

				if (args.size() == 4 && isOptionName(args[1], "Hash")) {
					if (!options::setHashSize(args.back())) {
						io::g_out << "info string Cannot set Hash to " << args.back() << std::endl;
					}
				} else if (args.size() == 5 && isOptionName(args[1], "Move") && isOptionName(args[2], "Overhead")) {
					if (!options::setMoveOverhead(args.back())) {
						io::g_out << "info string Cannot set Move Overhead to " << args.back() << std::endl;
					}
				} else if (args.size() == 4 && isOptionName(args[1], "Threads")) {
					if (!options::setThreads(args.back())) {
						io::g_out << "info string Cannot set Threads to " << args.back() << std::endl;
					}
				} else if (args.size() == 4 && isOptionName(args[1], "SyzygyPath")) {
					if (options::setSyzygyPath(args.back())) {
						TranspositionTable::clear();
					} else {
						io::g_out << "info string Cannot set SyzygyPath" << std::endl;
					}
				} else if (args.size() == 4 && isOptionName(args[1], "OwnBook")) {
					if (!options::setOwnBook(args.back())) {
						io::g_out << "info string Cannot set OwnBook to " << args.back() << std::endl;
					}
				} else if (args.size() == 4 && isOptionName(args[1], "BookFile")) {
					if (!options::setBookFile(args.back())) {
						io::g_out << "info string Cannot set BookFile" << std::endl;
					}
				}
			} break;
			IGNORE_CMD("register")
			CASE_CMD("ucinewgame", 0, 0) {
				hasNewGame = true;
				newGame();
				TranspositionTable::clear();
				resetEvalCache();
			} break;
			CASE_CMD("position", 1, 9999) {
				auto movesFrom = std::find(args.begin() + 1, args.end(), "moves");
				if (args[0] == "startpos") {
					setPosition();
				} else if (args[0] == "fen" && movesFrom != args.begin() + 1) {
					std::string fen = args[1];
					for (auto it = args.begin() + 2; it != movesFrom; ++it) {
						fen += ' ';
						fen += *it;
					}
					if (!setPosition(fen)) {
						break;
					}
				} else {
					break;
				}

				if (!hasNewGame) {
					initSearch();
				}

				if (movesFrom != args.end()) {
					while (++movesFrom != args.end()) {
						makeMove(*movesFrom);
					}
				}
			} break;
			CASE_CMD("go", 0, 9999) {
				if (!g_board.byPiece(Piece::KING_WHITE) || !g_board.byPiece(Piece::KING_BLACK)) {
					io::g_out << "bestmove 0000" << std::endl;
					break;
				}
				g_limits.makeInfinite();

				bool infinite = false;
				u32 movesTillControl = 0;
				u32 incTime = 0;
				std::optional<time_t> timeLeft;
				std::optional<time_t> moveTime;
				const bool white = g_board.side() == Color::WHITE;

				for (auto it = args.begin(); it != args.end(); ++it) {
					if (*it == "infinite") {
						infinite = true;
					} else if (it + 1 == args.end()) {
						break;
					} else if (*it == "movetime") {
						moveTime = time_t(std::min(u64(INT64_MAX), str_utils::fromString<u64>(*(++it))));
					} else if (*it == "nodes") {
						g_limits.setNodesLimit(str_utils::fromString<u64>(*(++it)));
					} else if (*it == "depth") {
						g_limits.setDepthLimit(Depth(std::min(u32(MAX_DEPTH), str_utils::fromString<u32>(*(++it)))));
					} else if (*it == "movestogo") {
						movesTillControl = str_utils::fromString<u32>(*(++it));
					} else if (*it == (white ? "winc" : "binc")) {
						incTime = str_utils::fromString<u32>(*(++it));
					} else if (*it == (white ? "wtime" : "btime")) {
						timeLeft = str_utils::fromString<u32>(*(++it));
					} // TODO: implement searchmoves, ponder, mate
				}

				const auto searchTime = moveTime ? moveTime : timeLeft;
				if (!infinite && searchTime) {
					if (!*searchTime) {
						g_limits.expireNow();
					} else if (moveTime) {
						g_limits.setTimeLimitsInMs(0, 0, *moveTime);
						g_limits.reset(*moveTime);
					} else {
						g_limits.setTimeLimitsInMs(movesTillControl, *timeLeft, incTime);
						g_limits.reset(*timeLeft);
					}
				}

				const auto hasArgument = [&](std::string_view argument) {
					return std::find(args.begin(), args.end(), argument) != args.end();
				};
				const bool playing = !infinite && !hasArgument("ponder")
					&& !hasArgument("mate") && !hasArgument("searchmoves");
				const bool useBook = playing && searchTime.has_value()
					&& !hasArgument("depth") && !hasArgument("nodes");
				uciGo(playing && syzygy::isEnabled(), useBook);
			} break;
			IGNORE_CMD("stop")
			IGNORE_CMD("ponderhit")
			CMD_DEFAULT
		}

		return true;
	}

	void checkUCI(std::string cmd, const std::vector<std::string>& args) {
		if (cmd == "isready" && args.empty()) {
			io::g_out << "readyok" << std::endl;
			return;
		}

		const static Hash s_acceptedCommands[] = { // Commands that are handled right away
			HASH_OF("stop"), HASH_OF("quit")
		};

		if (!isOneOf(cmd, s_acceptedCommands)) {
			io::pushCommand(std::move(cmd), args);
			return;
		}

		if (cmd == "quit") {
			quitFromSearch();
		} else { // stop
			g_limits.expireNow();
			engine::stopSearching();
		}
	}
}
