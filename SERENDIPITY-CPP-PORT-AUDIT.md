# Serendipity native C++ port audit

## Scope

Audited the uploaded `Serendipity-master` archive by comparing the original Java production sources, especially `Search/AlphaBeta.java`, `Search/TimeManager.java`, `Search/ThreadManager.java`, `UCI/UCI.java`, and the chess/NNUE classes, against the native C++ implementation under `Serendipity/`.

The archive contains 61 production Java source files. The existing `PORT-COVERAGE.md` maps all 61 to native equivalents. This is broad source coverage, not proof of identical runtime behavior or playing strength.

## Porting issue found and fixed

### Missing UCI option: `Move_Overhead`

The Java `TimeManager` creates `new IntegerOption(100, 0, 30000, "Move_Overhead")`. `IntegerOption` registers itself with `UCI.addOption()`. The main Java `ThreadManager` constructs the main `AlphaBeta`, which constructs `TimeManager`, before the UCI loop prints registered options. Therefore `Move_Overhead` is part of the original engine's advertised UCI options.

The C++ version previously hardcoded `100` in `parseGo()` and did not advertise or accept the option. The native implementation now:

- advertises `Move_Overhead` in `uci` and `option` output;
- accepts `setoption name Move_Overhead value N`;
- clamps values to the original 0–30000 range;
- passes the selected value into `SearchLimits` for timed searches;
- reports the configured value in `showvalues`.

Default remains 100 ms, matching Java.

## Documentation/source mismatch in original Java project

The original top-level `README.md` lists “Multi-cut Pruning” as a search feature. However, the supplied original Java `AlphaBeta.java` contains no multi-cut pruning implementation, and the native `search.cpp` does not either. The relevant search pruning in both sources includes reverse futility pruning, null-move pruning with verification at high depth, razoring, move-loop futility/SEE pruning, and reductions/extensions. This is a pre-existing README-versus-source discrepancy, not a feature lost during the C++ port. No new multi-cut heuristic was invented because there is no original Java implementation to port.

## Other observations

- Lazy SMP and multiple search workers are implemented in C++. The native runtime deliberately caps actual workers to the smaller of available hardware concurrency and 256, even though the UCI option retains the original Java upper bound of 1,048,576. The cap avoids uncontrolled thread creation on constrained devices.
- The original Java source does not implement a complete `ponder`/`ponderhit` flow or `searchmoves` handling. These are not missing C++ port features relative to this Java source.
- Java `Board` contains an enable-events flag, but the archive has no `BoardEvent`, `BoardEventType`, or `BoardEventListener` implementation. There is no event-observer feature to port.
- No opening-book or tablebase feature was found in the supplied Java implementation; these are not port omissions.
- The native search and evaluation pipeline is present: iterative deepening, aspiration windows, alpha-beta/PVS, quiescence, 10-byte logical transposition entries, SEE, move ordering, history heuristics, pruning/reductions/extensions, Lazy SMP, NNUE accumulators/cache, WDL/score reporting, and the original 46-position bench suite.

## Validation performed for this audit

- Fresh native CMake Release build: passed.
- CTest native perft/self-test: passed.
- `--selftest`: passed all six included reference perft positions and native API checks.
- UCI handshake: passed.
- `Move_Overhead` UCI option round-trip: setting 250 reports 250; setting 50000 clamps to 30000.
- Synthetic 16,567,312-byte NNUE fixture: native loader and incremental accumulator/king-bucket cache checks passed.
- Synthetic-network UCI depth-3 search: emitted iterative-deepening info/PV and returned `bestmove a2a3` from the start position.

The synthetic NNUE fixture is only a pipeline test; it is not the official trained network and cannot be used to measure playing strength. The uploaded archive does not contain the official `net2.nnue`. The Android NDK workflow was not run during this audit, and no Android device runtime or real-game tournament was performed here.

## Conclusion

After restoring `Move_Overhead`, no other clear core chess, evaluation, search, multithreading, or original UCI feature omission was found in the supplied source. The source-level port is broadly complete against the Java implementation, but Java/C++ behavioral equivalence and playing strength remain unproven until the official network is used for matched testing and real games are played on the target Android engine.
