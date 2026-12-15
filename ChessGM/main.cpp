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

#include <iostream>
#include <string_view>

#include "Utils/IO.h"
#include "Chess/BitBoard.h"
#include "Engine/Engine.h"
#include "Engine/Eval.h"
#include "Engine/Options.h"
#include "Engine/TranspositionTable.h"

int main(int argc, char** argv) {
	if (argc != 1 && (argc != 3 || std::string_view(argv[1]) != "--config")) {
		std::cerr << "Usage: ChessGM [--config FILE]\n";
		return 1;
	}
	if (!engine::loadBoardNet(argv[0])) {
		std::cerr << "Cannot read BoardNet.bin next to the executable\n";
		return 1;
	}
	if (argc == 3 && !options::loadConfig(argv[2])) {
		engine::TranspositionTable::destroy();
		return 1;
	}
	if (!engine::TranspositionTable::init()) {
		std::cerr << "Cannot allocate the transposition table\n";
		return 1;
	}

	BitBoard::init();
	io::Output::init();
	io::init();

	engine::run(io::getMode());
	
	io::Output::destroy();
	engine::TranspositionTable::destroy();
	return 0;
}
