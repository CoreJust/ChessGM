cmake_minimum_required(VERSION 3.26)
project(ChessGM LANGUAGES CXX)

add_executable(ChessGM
    ChessGM/main.cpp
    ChessGM/Chess/BitBoard.cpp
    ChessGM/Chess/Board.cpp
    ChessGM/Chess/Zobrist.cpp
    ChessGM/Engine/Engine.cpp
    ChessGM/Engine/EngineConsole.cpp
    ChessGM/Engine/EngineUCI.cpp
    ChessGM/Engine/EngineXboard.cpp
    ChessGM/Engine/Eval.cpp
    ChessGM/Engine/Limits.cpp
    ChessGM/Engine/MovePicker.cpp
    ChessGM/Engine/Options.cpp
    ChessGM/Engine/PawnHashTable.cpp
    ChessGM/Engine/Scores.cpp
    ChessGM/Engine/Search.cpp
    ChessGM/Engine/Test.cpp
    ChessGM/Engine/TranspositionTable.cpp
    ChessGM/Engine/Tuning.cpp
    ChessGM/Utils/CommandHandlingUtils.cpp
    ChessGM/Utils/ConsoleColor.cpp
    ChessGM/Utils/IO.cpp
    ChessGM/Utils/StringUtils.cpp
)
target_include_directories(ChessGM PRIVATE ChessGM)
set_target_properties(ChessGM PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO
)

if(MSVC)
    target_compile_options(ChessGM PRIVATE /W3 /permissive- /sdl /GF)
    set_property(TARGET ChessGM PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    set_property(TARGET ChessGM PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
