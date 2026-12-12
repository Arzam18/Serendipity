# Native port changelog

Original Java source files were not modified. The follow-up CMake repair uses the actual uploaded repository layout: the native C++ files are in the existing uppercase `Serendipity/` project folder, not lowercase `serendipity/`. The Android workflow now verifies that exact source layout and runs the official-network accumulator check after download.

Native files and build metadata:

| File | Change |
|---|---|
| `CMakeLists.txt` | C++17 host/Android build; detects the repository’s actual uppercase `Serendipity/` native source folder (also accepts lowercase and flat layouts); optional embedded NNUE blob; CTest registration. |
| `.github/workflows/build-android.yml` | Manual Android ARM64 NEON build using NDK r27c/API 24; downloads and validates the official `net2.nnue` with the native accumulator test, embeds it; validates ELF, static libc++, and NEON output. |
| `Serendipity/engine.hpp` | Shared native engine, board, NNUE, UCI, TT, and search declarations. |
| `Serendipity/chess.cpp` | Board/FEN state, Zobrist hashing, legal move generation, make/unmake, draw checks, UCI moves, perft. |
| `Serendipity/nnue.cpp` | Java-layout NNUE loading, feature mapping, accumulator refresh/incremental updates, NEON inference. |
| `Serendipity/search.cpp` | Transposition table, iterative deepening, alpha-beta/PVS, quiescence and move-ordering heuristics. |
| `Serendipity/main.cpp` | UCI loop, options, time/node/depth parsing, perft and NNUE structural tests. |
| `Serendipity/network_blob.S.in` | Assembler template to embed the downloaded network into the executable. |
| `README-NATIVE.md` | Native build instructions, supported UCI commands, and explicit porting limitations. |
| `NATIVE-PORT-CHANGELOG.md` | Per-file change record. |
