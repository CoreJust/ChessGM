# Overview
ChessGM is a chess engine written in C++. It supports both Winboard and UCI and has its own console interface.

The engine is based on my old project (that I have never published), some of the auxiliary functions (mostly move generation, the magic bitboards) are based on [Stockfish](https://github.com/official-stockfish/Stockfish/tree/master).

The engine is developed as a hobby.

## Features
* Search:
1) NegaMax with Alpha-Beta
2) MVV/LVA move ordering
3) History heuristic with continuation history
4) Killer moves
5) 2-tier transposition table
6) Principal Variation Search
7) Futility Pruning
8) Razoring
9) Null Move Pruning
10) Late Move Reduction
11) Shallow Depth SEE Pruning
12) History Leaf Pruning
13) Mate Distance Pruning
14) Aspiration Window
15) Internal Iterative Deepening
16) Capture ProbCut
17) Lazy SMP

* Quiescence search:
1) Captures, promotions, checks and check evasions
2) SEE pruning
3) Delta pruning

* Static evaluation:
1) Material (Separate pieces, Bishop Pair)
2) Piece-Square Tables
3) Tempo
4) Pawns (backward, isolated, double, defended pawns, pawn islands)
5) Passed pawns (their rank, tarrasch rule, minor blocking a passed)
6) Pawn hash table
7) Separate evaluation functions for some endgames (KXK, KPsKPs, KBNK, drawish endgames)
8) Occupied and reachable knight outposts

## Engine strength
Estimated elo: 2 927.

## Contents
* ChessGM/ - the source files
* CMakeLists.txt - build configuration
* ChessGM.cfg - engine configuration
* ChessGM.exe - executable for Windows
* changelog.txt - the history of versions
* LICENSE - the license (GNU GPL)


# Building
There is a windows binary provided. For building use CMake 3.26 or newer. MSVC is preferred.

## Configuration

Edit `ChessGM.cfg` and pass its path when starting the engine:

```powershell
.\ChessGM.exe --config .\ChessGM.cfg
```

Protocol settings override the startup values for the current process. The configuration file is optional.


### Search threads

`Threads` in `ChessGM.cfg` defaults to 4 and accepts 1–16. UCI uses `setoption name Threads value N`. XBoard/WinBoard uses `cores N` and caps the count at 16.

### Opening book

In `ChessGM.cfg`, enable `OwnBook` and set `BookFile` to a Polyglot `.bin` file.

### Syzygy endgame tablebases

In `ChessGM.cfg`, set `SyzygyPath` to the folder containing your `.rtbw` and `.rtbz` files. Leave it empty to disable tablebases.

```text
setoption name SyzygyPath value C:\Chess Tables\3-4-5
```


# License
ChessGM is distributed under [GNU General Public License](https://www.gnu.org/licenses/).
