# Native port changelog

Original Java source files were not modified. New files added:

| File | Change |
|---|---|
| `CMakeLists.txt` | C++17 host/Android build; optional embedded NNUE blob; CTest registration. |
| `.github/workflows/build-android.yml` | Manual Android ARM64 NEON build using NDK r27c/API 24; downloads and validates the official `net2.nnue` with the native accumulator test, embeds it; validates ELF, static libc++, and NEON output. |
| `serendipity/engine.hpp` | Shared native engine, board, NNUE, UCI, TT, and search declarations. |
| `serendipity/chess.cpp` | Board/FEN state, Zobrist hashing, legal move generation, make/unmake, draw checks, UCI moves, perft. |
| `serendipity/nnue.cpp` | Java-layout NNUE loading, feature mapping, accumulator refresh/incremental updates, NEON inference. |
| `serendipity/search.cpp` | Transposition table, iterative deepening, alpha-beta/PVS, quiescence and move-ordering heuristics. |
| `serendipity/main.cpp` | UCI loop, options, time/node/depth parsing, perft and NNUE structural tests. |
| `serendipity/network_blob.S.in` | Assembler template to embed the downloaded network into the executable. |
| `README-NATIVE.md` | Native build instructions, supported UCI commands, and explicit porting limitations. |
| `NATIVE-PORT-CHANGELOG.md` | Per-file change record. |
