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
    ChessGM/Engine/OpeningBook.cpp
    ChessGM/Engine/Options.cpp
    ChessGM/Engine/PawnHashTable.cpp
    ChessGM/Engine/Scores.cpp
    ChessGM/Engine/Search.cpp
    ChessGM/Engine/Syzygy.cpp
    ChessGM/Engine/Test.cpp
    ChessGM/Engine/TranspositionTable.cpp
    ChessGM/Engine/Tuning.cpp
    ChessGM/Utils/CommandHandlingUtils.cpp
    ChessGM/Utils/ConsoleColor.cpp
    ChessGM/Utils/IO.cpp
    ChessGM/Utils/StringUtils.cpp
    third_party/fathom/src/tbprobe.c
)
# Fathom supports C++20 as well as C11. Use C++ atomics on MSVC.
set_source_files_properties(third_party/fathom/src/tbprobe.c PROPERTIES LANGUAGE CXX)
target_include_directories(ChessGM PRIVATE ChessGM third_party/fathom/src)
set_target_properties(ChessGM PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO
)

if(MSVC)
    set_property(SOURCE third_party/fathom/src/tbprobe.c APPEND PROPERTY COMPILE_OPTIONS /Zc:__cplusplus)
    set_property(SOURCE third_party/fathom/src/tbprobe.c APPEND PROPERTY COMPILE_DEFINITIONS
        _CRT_SECURE_NO_WARNINGS
        _SILENCE_CXX20_ATOMIC_INIT_DEPRECATION_WARNING
    )
    target_compile_options(ChessGM PRIVATE /W3 /permissive- /sdl /GF)
    set_property(TARGET ChessGM PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    set_property(TARGET ChessGM PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
