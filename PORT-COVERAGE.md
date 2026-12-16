# Java-to-C++ port coverage

This file maps every production Java source class in `Serendipity/src/main/java` to its native C++ counterpart. The original Java source and its three JUnit test files remain in the repository unchanged. Native C++ is an idiomatic adaptation: it preserves chess/search/evaluation behavior, but does not reproduce Java bytecode class names, inheritance, or object ABI.

## Chess model and move API

| Original Java type | Native C++ implementation | Port treatment |
|---|---|---|
| `Chess.AccumulatorDiff` | `chess_api.hpp/.cpp` | Added/removed piece-square diffs; bounded to the same two additions/removals. |
| `Chess.Attacks` | `chess_api.hpp/.cpp` | Direction shifts, pawn/knight/slider/king attacks, en-passant capture contract. |
| `Chess.Bitboard` | `chess_api.hpp/.cpp` | Scans, intervals, bit conversion, rank/file masks and display. |
| `Chess.Board` | `engine.hpp`, `chess.cpp` | Board state, FEN, history, hash, make/unmake, legal/pseudo-legal moves, attacks, draws, SEE, perft and display. |
| `Chess.BoardContext` | `engine.hpp`, `chess.cpp` | Configurable king/rook castling moves, transit squares, empty masks and start FEN. |
| `Chess.CastleRight` | `engine.hpp` | Native enum with equivalent four states. |
| `Chess.Constants` | `engine.hpp` | Start FEN, piece encodings, bounds and engine constants. |
| `Chess.File`, `Chess.Rank`, `Chess.Square` | `engine.hpp`, `chess.cpp`, `chess_api.cpp` | C++ uses integer square indices (`a1 == 0`) and conversion/bitboard helpers instead of wrapper enum objects. `Square.NONE` is represented by an invalid index. |
| `Chess.MoveBackup` | `chess_api.hpp/.cpp` | Full board snapshot/restore plus Java-style backup metadata. |
| `Chess.Piece`, `Chess.PieceType`, `Chess.Side` | `engine.hpp` | Native enums and compact piece encoding. |
| `Chess.move.Move` | `engine.hpp` | Move value type, promotion, score, text/hash and packed-byte conversion. |
| `Chess.move.MoveConversionException` | `move_list.hpp` | `MoveConversionError` exception type. |
| `Chess.move.MoveException` | `engine.hpp`, `move_list.hpp` | Standard C++ exceptions are used for invalid move/API operations. |
| `Chess.move.MoveGenerator` | `chess_api.hpp/.cpp`, `chess.cpp` | Piece-specific, castle, pseudo-legal, capture-only and legal generation. |
| `Chess.move.MoveGeneratorException` | `chess_api.cpp` | Standard C++ exception propagation replaces the Java wrapper exception. |
| `Chess.move.MoveList` | `move_list.hpp/.cpp` | Vector-backed C++ collection with add/insert/get/set/remove/addAll, parent/index, SAN/FAN, coordinate parsing, FEN, equality and hash. It does not inherit from `std::list` or reproduce Java's `LinkedList` ABI. |
| `Chess.util.StringUtil` | `compat.hpp/.cpp` | String helpers, including Java-compatible `afterSequence` edge behavior. |
| `Chess.util.XorShiftRandom` | `compat.hpp/.cpp` | Same 64-bit xorshift recurrence and multiplier. |

## NNUE and evaluation

| Original Java type | Native C++ implementation | Port treatment |
|---|---|---|
| `NNUE.AccumulatorCache` | `engine.hpp`, `nnue.cpp` | Seven king-input-bucket caches per perspective with incremental piece-square deltas. |
| `NNUE.AccumulatorStack` | `engine.hpp`, `nnue.cpp` | Per-ply accumulator stack and cache lifecycle. |
| `NNUE.Inference` | `nnue.cpp` | Inference contract implemented by native scalar/NEON kernels. |
| `NNUE.InferenceChooser` | `nnue.cpp` | Compile-time architecture selection: AArch64 NEON, otherwise scalar fallback. |
| `NNUE.NNUE` | `engine.hpp`, `nnue.cpp` | Network serialization, loading, feature indexing, refresh/update and evaluation. |
| `NNUE.SIMDInference` | `nnue.cpp` | AArch64 NEON implementation; vector width is adapted to the target ISA. |
| `NNUE.ScalarInference` | `nnue.cpp` | Portable scalar fallback with matching integer arithmetic. |
| `NNUE.module-info` | `CMakeLists.txt` | Java module metadata is replaced by native CMake target/include/link configuration. |
| `PeSTO.PeSTO` | `pesto.hpp/.cpp` | Midgame/endgame PeSTO tables and material/evaluation blending. |

## Search and threading

| Original Java type | Native C++ implementation | Port treatment |
|---|---|---|
| `Search.AlphaBeta` | `search.cpp`, `engine.hpp` | Iterative deepening, aspiration, alpha-beta/PVS, quiescence, TT, draw handling and root result. |
| `Search.Debug.AveragedEntry`, `FrequencyEntry`, `DebugEntry`, `Debugger` | `compat.hpp/.cpp` | Aggregated averages/hit-frequency diagnostics behind a thread-safe native debugger. |
| `Search.History.CaptureHistory` | `search.cpp`, `engine.hpp` | Capture history table and gravity updates. |
| `Search.History.ContinuationHistories` | `search.cpp`, `engine.hpp` | Continuation history at 1/2/4/6 plies. |
| `Search.History.FromToHistory` | `search.cpp`, `engine.hpp` | From-to quiet history. |
| `Search.History.History` | `search.cpp`, `engine.hpp` | Butterfly/quiet history updates. |
| `Search.History.PieceToHistory` | `search.cpp`, `engine.hpp` | Piece-to history table. |
| `Search.Limits` | `engine.hpp`, `main.cpp` | Native `SearchLimits` and UCI `go` parsing. |
| `Search.Listener.FinalReport`, `SearchReport`, `ISearchListener` | `engine.hpp`, `search.cpp`, `main.cpp` | Iteration/final search information is exposed through `SearchInfo` callback and returned best move rather than separate Java report objects. |
| `Search.MovePicker` | `search.cpp` | Staged TT/capture/killer/quiet selection, Java tie-selection and TT-skip behavior. |
| `Search.SearchStack` | `engine.hpp`, `search.cpp` | Per-ply `SearchState` stack. |
| `Search.SharedThreadData` | `engine.hpp`, `search.cpp` | Shared transposition table and atomic node/stop state. |
| `Search.ThreadData` | `engine.hpp`, `search.cpp` | Persistent per-worker `Searcher` and history tables. |
| `Search.ThreadManager` | `main.cpp`, `search.cpp` | Native worker creation, coordination, joining and reinitialization. |
| `Search.TimeManager` | `search.cpp`, `main.cpp` | Original soft/hard time allocation and configurable `Move_Overhead` option (default 100 ms, range 0–30000). |
| `Search.TimeOutException` | `engine.hpp`, `search.cpp` | Atomic stop/abort state and periodic stop polling replace exception unwinding. |
| `Search.TranspositionTable` | `engine.hpp`, `search.cpp` | 10-byte logical entry layout, score/depth/bound encoding, probe/store and replacement behavior. Atomic storage fragments prevent native data races in Lazy SMP. |

## UCI and benchmark

| Original Java type | Native C++ implementation | Port treatment |
|---|---|---|
| `UCI.Bench` | `main.cpp`, embedded benchmark positions | Original 46-position suite. |
| `UCI.IntegerOption`, `StringOption`, `UCIOption` | `uci_compat.hpp/.cpp`, `main.cpp` | Generic option classes and registry are available; production UCI loop exposes all four original options directly (`nnuefile`, `Threads`, `Hash`, `Move_Overhead`). |
| `UCI.Tunable` | `uci_compat.hpp/.cpp` | Developer SPSA parameter declaration/print helper retained. |
| `UCI.UCI` | `main.cpp` | UCI loop, commands, options, position/go parsing and output. |
| `UCI.UCIListener` | `main.cpp` | Native `SearchInfo` reporting and final `bestmove` output. |
| `UCI.WDLModel` | `main.cpp`, `search.cpp` | WDL and normalized-centipawn conversion. |

## Tests retained and native validation

The original Java test sources remain untouched: `AccumulatorTest`, `SEETest`, and `TranspositionTableTest`. C++ validation is provided by `--selftest`, `--api-selftest`, CTest, network/accumulator checks through `--nnue-test`, and the 46-position benchmark. These are replacement native tests; they are not claimed to be a byte-for-byte port of the JUnit runtime.

## Deliberate language/ABI differences

- The C++ project is not Java-source, bytecode, or public ABI compatible. Enum wrappers such as `Square`, `File`, and `Rank` are represented by integers and helpers.
- `Board` keeps its native `Undo` history; the Java `LinkedList<MoveBackup>` view is represented by this undo stack plus the standalone `MoveBackup` snapshot adapter.
- `MoveList` is backed by `std::vector<Move>`, not Java `LinkedList`, while providing the move-list operations used by Serendipity and common collection operations.
- Search listeners and timeout exceptions are represented by a callback and atomic cancellation instead of Java report objects and stack unwinding.
- The Java Vector API's chosen SIMD width is not copied literally. AArch64 uses NEON; other targets have a scalar fallback. Arithmetic and model layout are intended to remain identical.
- Lazy SMP synchronization uses native atomics and thread primitives. As with Java, thread scheduling can change multi-thread search order and node counts.
- The Java Board documentation mentions board-event observers, but this archive contains no `BoardEvent`, `BoardEventType`, or `BoardEventListener` implementation. The existing enable-events flag is retained; there is no observer feature in the supplied source to port.

These are documented language adaptations, not omissions from the production chess/search/evaluation feature set. They can still produce API-shape or scheduling differences and must be considered during differential testing.
