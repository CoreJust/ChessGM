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

#include "IO.h"
#include <cassert>
#include <ctype.h>
#include <charconv>
#include <stdio.h>
#include <queue>

#ifdef _WIN32
#include <Windows.h>
#include <conio.h>
#else
#include <term.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/ioctl.h>
#endif // _WIN32

#include "ChessGMInfo.h"
#include "Engine/TranspositionTable.h"

///  GLOBAL VARIABLES  ///

io::Output io::g_out;
std::ofstream io::Output::s_logFile;

io::IOMode g_mode;
std::string g_cmd; // For commands
std::string g_allArguments;
static constexpr std::string_view COMMAND_WHITESPACE = " \t\r\n\v\f";


#ifdef _WIN32
HANDLE g_handle = 0;
#endif

bool g_isPipe = false;

// The commands that were read but not processed right away
std::queue<std::pair<std::string, std::vector<std::string>>> g_queuedCommands;


///  FUNCTIONS   ///

void initForConsole() {
	io::g_out << io::Color::Green
		<< "Welcome to the "
		<< io::Color::Blue << ENGINE_NAME << " " << ENGINE_VERSION << io::Color::Green
		<< " chess engine by " << io::Color::Blue << AUTHOR_NAME << io::Color::Green << "!" <<
		"\nYou are currently in the console mode."\
		"\nThis engine supports UCI and Xboard/Winboard, so you can run it in GUI."\
		"\nIn the current console mode, there is a specific console interface."\
		"\nTo get the commands available now, type help or h"
		<< io::Color::White << std::endl;
}

void initForXboard() {
	// Require xboard version 2 or higher
	std::vector<std::string> args;
	std::string cmd = io::getCommand(args);

	if (cmd != "protover" || args.size() != 1) {
		exit(1);
	}

	u32 version;
	const auto* end = args[0].data() + args[0].size();
	const auto [ptr, error] = std::from_chars(args[0].data(), end, version);
	if (error != std::errc() || ptr != end || version < 2) {
		exit(1);
	}

	io::g_out << "feature ping=1 setboard=1 playother=0 san=0 usermove=1 time=1 draw=1 reuse=1 analyze=1 myname=\""
		<< ENGINE_NAME << " " << ENGINE_VERSION << " by " << AUTHOR_NAME << "\"" << std::endl
		<< "feature variants=\"normal\"" << std::endl
		<< "feature option=\"Hash -spin " << engine::TranspositionTable::sizeMB()
		<< " 1 " << engine::TranspositionTable::MAX_SIZE_MB << "\"" << std::endl
		<< "feature option=\"MoveOverhead -spin " << options::g_moveOverhead
		<< " 0 " << options::MAX_MOVE_OVERHEAD << "\"" << std::endl
		<< "feature ics=1 name=1 pause=0 colors=0 nps=0 smp=1 memory=1 done=1" << std::endl;
}

void initForUCI() {
	io::g_out << "id name " << ENGINE_NAME << " " << ENGINE_VERSION << std::endl
		<< "id author " << AUTHOR_NAME << std::endl
		<< "option name Hash type spin default " << engine::TranspositionTable::sizeMB()
		<< " min 1 max " << engine::TranspositionTable::MAX_SIZE_MB << std::endl
		<< "option name Clear Hash type button" << std::endl
		<< "option name Move Overhead type spin default " << options::g_moveOverhead
		<< " min 0 max " << options::MAX_MOVE_OVERHEAD << std::endl
		<< "option name Threads type spin default " << options::g_threads
		<< " min 1 max " << options::MAX_THREADS << std::endl
		<< "option name SyzygyPath type string default "
		<< (options::g_syzygyPath.empty() ? "<empty>" : options::g_syzygyPath) << std::endl
		<< "option name OwnBook type check default " << (options::g_ownBook ? "true" : "false") << std::endl
		<< "option name BookFile type string default "
		<< (options::g_bookFile.empty() ? "<empty>" : options::g_bookFile) << std::endl;
	io::g_out << "uciok" << std::endl;
}

io::IOMode requestIOMode() {
	auto cmd = io::getLine();
	const size_t first = cmd.find_first_not_of(COMMAND_WHITESPACE);
	if (first == std::string_view::npos) {
		return io::IOMode::CONSOLE;
	}
	cmd = cmd.substr(first, cmd.find_last_not_of(COMMAND_WHITESPACE) - first + 1);

	if (cmd == "uci") {
		return io::IOMode::UCI;
	} else if (cmd == "xboard") {
		return io::IOMode::XBOARD;
	} else {
		return io::IOMode::CONSOLE;
	}
}

void io::Output::init() {
	s_logFile.open("log.txt");
	s_logFile << std::unitbuf;

	assert(s_logFile.is_open() && s_logFile.good());
}

void io::Output::destroy() {
	s_logFile.close();
}

void io::Output::logInput(std::string_view str) {
	if (options::g_debugMode) {
		s_logFile << "Input: " << str << std::endl;
	}
}

io::Output& io::Output::operator<<(std::ostream& (__cdecl* func)(std::ostream&)) {
	if (options::g_debugMode) {
		s_logFile << func;
	}

	if (getMode() == IOMode::CONSOLE) {
		std::cout << Color::White;
	}

	std::cout << func;
	return *this;
}

void io::init() {
	// OS-specific initialization
#ifdef _WIN32
	DWORD _;
	g_handle = GetStdHandle(STD_INPUT_HANDLE);
	g_isPipe = !GetConsoleMode(g_handle, &_);
#else
	g_isPipe = !isatty(0);
	if (g_isPipe) {
		signal(SIGINT, SIG_IGN);
	}
#endif

	// General initialization
	std::cout.setf(std::ios::unitbuf);
	if (g_isPipe) {
		setvbuf(stdin, nullptr, _IONBF, 0);
	} else {
		std::ios_base::sync_with_stdio(false);
	}

	g_mode = requestIOMode();
	switch (g_mode) {
		case io::CONSOLE: initForConsole(); break;
		case io::XBOARD: initForXboard(); break;
		case io::UCI: initForUCI(); break;
	default: break;
	}
}

void io::pushCommand(std::string cmd, std::vector<std::string> args) {
	g_queuedCommands.push(std::make_pair<std::string, std::vector<std::string>>(std::move(cmd), std::move(args)));
}

bool io::hasCommandsInQueue() {
	return !g_queuedCommands.empty();
}

std::string_view io::getLine() {
	std::getline(std::cin, g_cmd);
	Output::logInput(g_cmd);

	return g_cmd;
}

std::string io::getCommand(std::vector<std::string>& args, const bool lookInQueue) {
	if (lookInQueue && !g_queuedCommands.empty()) { // We have some unhandled commands
		auto [cmd, _args] = std::move(g_queuedCommands.front());
		g_queuedCommands.pop();

		args = std::move(_args);
		return cmd;
	}

	if (g_mode == IOMode::CONSOLE) {
		std::cout << ">>> ";
	}

	getLine();
	args.clear();
	g_allArguments.clear();

	const size_t start = g_cmd.find_first_not_of(COMMAND_WHITESPACE);
	if (start == std::string::npos) {
		return {};
	}

	// Command
	size_t i = start;
	while (i < g_cmd.size() && !isspace(u8(g_cmd[i]))) i++;
	std::string cmd = g_cmd.substr(start, i - start);

	const size_t argumentsBegin = g_cmd.find_first_not_of(COMMAND_WHITESPACE, i);
	if (argumentsBegin == std::string::npos) {
		return cmd;
	}

	// Arguments
	i = argumentsBegin;
	size_t from = i; // The character after the previous whitespace
	while (i < g_cmd.size()) {
		// Skipping whitespaces
		while (i < g_cmd.size() && isspace(static_cast<unsigned char>(g_cmd[i]))) from = ++i;
		while (i < g_cmd.size() && !isspace(static_cast<unsigned char>(g_cmd[i]))) ++i;

		if (i != from) {
			args.emplace_back(g_cmd.substr(from, i - from));
			if (g_mode == IOMode::UCI && cmd == "setoption" && args.size() >= 3
				&& args.front() == "name" && args.back() == "value") {
				// Preserve whitespace inside string option values, including queued commands.
				const size_t first = g_cmd.find_first_not_of(" \t\r\n\v\f", i);
				const size_t last = g_cmd.find_last_not_of(" \t\r\n\v\f");
				args.emplace_back(first == std::string::npos ? std::string() : g_cmd.substr(first, last - first + 1));
				break;
			}
		}
	}

	g_allArguments = g_cmd.substr(argumentsBegin);
	return cmd;
}

std::string_view io::getAllArguments() noexcept {
	return g_allArguments;
}

io::IOMode io::getMode() {
	return g_mode;
}

bool io::hasInput() {
#ifdef _WIN32
	if (g_isPipe) {
		DWORD charsNumber = 0;
		return PeekNamedPipe(g_handle, nullptr, 0, nullptr, &charsNumber, nullptr) ? bool(charsNumber) : true;
	} else {
		return bool(_kbhit());
	}
#else // Found it somewhere once since I am not familiar with linux system functions
	static fd_set input_fd_set;
	static fd_set except_fd_set;

	FD_ZERO(&input_fd_set);
	FD_ZERO(&except_fd_set);
	FD_SET(0, &input_fd_set);
	FD_SET(1, &except_fd_set);

	static timeval timeout;
	static int max_fd = 2;

	timeout.tv_sec = timeout.tv_usec = 0;
	if (select(max_fd, &input_fd_set, NULL, &except_fd_set, &timeout) <= 0) {
		return false;
	}

	return FD_ISSET(0, &input_fd_set);
#endif
}
