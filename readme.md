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
7) Reverse Futility Pruning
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
18) Iterative Deepening
19) TT Move Ordering
20) SEE Move Ordering
21) Adaptive time management

* Quiescence search:
1) Captures, promotions, checks and check evasions
2) SEE pruning
3) Delta pruning
4) Stand Pat
5) TT Cutoffs

* [Static evaluation](#static-evaluation) combines material and a neural network.

## Engine strength
Estimated Elo: 3 392.

## Contents
* ChessGM/ - the source files
* CMakeLists.txt - build configuration
* ChessGM.cfg - engine configuration
* ChessGM.exe - Windows x64 executable (AVX2)
* model.bin - neural weights
* changelog.txt - the history of versions
* LICENSE - the license (GNU GPL)


# Building

Build the current source with CMake 3.26 or newer. MSVC is preferred. CMake copies the neural weights to the executable's output directory. Keep `ChessGM.exe` and `model.bin` together when moving or packaging the build.

## Configuration

Edit `ChessGM.cfg` and pass its path when starting the engine:

```powershell
.\ChessGM.exe --config .\ChessGM.cfg
```

Protocol settings override the startup values for the current process. The configuration file is optional.


### Search threads

`Threads` in `ChessGM.cfg` defaults to 4 and accepts 1-16. UCI uses `setoption name Threads value N`. XBoard/WinBoard uses `cores N` and caps the count at 16.

### Protocol controls

- **UCI** accepts `setoption name Clear Hash` while idle, answers `isready` during search, and reports search speed through `info nps`.
- **XBoard** uses `post` and `nopost` to show or hide search output. `memory N` budgets `N` MiB, with 12 MiB reserved for fixed allocations and 3 MiB per search thread. ChessGM reduces the thread count or hash size as needed and restores the requested settings when the budget permits.

### Opening book

In `ChessGM.cfg`, enable `OwnBook` and set `BookFile` to a Polyglot `.bin` file.

### Syzygy endgame tablebases

In `ChessGM.cfg`, set `SyzygyPath` to the folder containing your `.rtbw` and `.rtbz` files. Leave it empty to disable tablebases.

```text
setoption name SyzygyPath value C:\Chess Tables\3-4-5
```


# Static evaluation

ChessGM adds a neural score to the material balance. The network has **2,657,456 parameters**, **2,654,208** of which are baked into the embedding matrix.

## Inputs

ChessGM looks at the board from both sides. For Black, it flips the ranks and swaps colors. If the friendly king is on files e-h, it mirrors the board left to right.

Each occupied square selects one row of a table using five inputs.

| Input | Possible values |
|---|---|
| King region | 0-3, based on the friendly king's square (see below) |
| Piece | 6 piece types x 2 colors |
| Square | a1-h8 in the current view |
| Friendly attacks | Which friendly pieces attack this square |
| Enemy attacks | Which enemy pieces attack this square |

```text
   King regions             Attack codes for each side
8  3 3 3 3 3 3 3 3
7  3 3 3 3 3 3 3 3          0  No attackers
6  3 3 3 3 3 3 3 3          1  Only non-pawn attackers
5  3 3 3 3 3 3 3 3          2  At least one pawn attacks
4  3 3 3 3 3 3 3 3
3  3 3 3 3 3 3 3 3
2  0 1 2 2 2 2 1 0
1  0 1 2 2 2 2 1 0
   a b c d e f g h
```

## Network

For each perspective (White and Black), every piece is encoded as an integer index using the five features described above. This index addresses a row in the shared embedding matrix (27,648 x 96).

The resulting 96-dimensional vectors are summed, a learned bias is added, and each value is clamped to [0, 127]. Thus we get 2 vectors: `{ we: [96 x uint7], opponent: [96 x uint7] }`, and the 2 vectors are joined, giving the input: `[192 x uint7]`.

```mermaid
flowchart TD
    I["Board"]
    I --> E["Embedding matrix<br/>27,648 x 96<br/>2,654,208 params"]
    E -->|Vectors V, one per piece| A["Our view<br/> sum(Vi)"]
    E -->|Vectors V, one per piece| B["Opponent's view<br/>sum(Vi)"]
    A -->|"V1: [96 x int16]"| C["clamp(V1 + bias)<br/>join<br/>clamp(V2 + bias)<br/>96 params for bias"]
    B -->|"V2: [96 x int16]"| C
    C -->|"[192 x uint7]"| D["Join vectors"]
    C -->|"[192 x uint7]"| H["Dense layer<br/>192 -> 8<br/>1,544 params<br/>Clamps outputs to uint7"]
    H -->|"[8 x uint7]"| D
    D -->|"[200 x uint7]"| J["Square each element"]
    J -->|"[200 x uint14]"| O["1 of 8 dense heads<br/>200 -> 1<br/>201 params each<br/>1,608 total"]
    P["Piece count"] -.->|Defines which head to choose| O
    O -->|"Neural score (int32)"| S(("+"))
    M["90 * material<br/>balance"] --> S
    S --> V["Resulting score (cp)<br/>-3000 to +3000"]
```

### How the score is calculated

An output head combines all 200 values into one score using a weighted sum and a bias. Eight heads let the same signal carry different weights in the opening and endgame. Piece count, including both kings, selects one head for each group of four pieces (1-4, 5-8, …, 29-32).

The network learns a correction to material. Count a pawn as 1, a knight or bishop as 3, a rook as 5 and a queen as 10.

```text
Raw score (cp) = 90 * (our material - their material) + neural score
Score (cp) = clamp raw score to [-3000, 3000]
```

# License
ChessGM is distributed under [GNU General Public License](https://www.gnu.org/licenses/).
