#include "engine.hpp"
#include <cmath>
#include <thread>
#include <numeric>
#include <cstdlib>

namespace serendipity {
namespace {
constexpr int BOUND_NONE = 0;
constexpr int BOUND_UPPER = 2;
constexpr int BOUND_LOWER = 1;
constexpr int BOUND_EXACT = 3;
constexpr int VALUE_NONE = 30002;
constexpr int MAX_EVAL = 32767;
constexpr int MIN_EVAL = -32767;
constexpr int MATE_IN_MAX_PLY = MATE - MAX_PLY;
constexpr int STAT_MAX = 16384;
constexpr int SEE_VALUE[6] = {103, 422, 437, 694, 1313, 0};

// Java's narrowing conversion from double to int saturates at INT_MIN/INT_MAX;
// a direct C++ cast outside the range is undefined. Match Java TimeManager.
int javaSaturatingDoubleToInt(double value) {
    if (std::isnan(value)) return 0;
    if (value >= double(std::numeric_limits<int>::max())) return std::numeric_limits<int>::max();
    if (value <= double(std::numeric_limits<int>::min())) return std::numeric_limits<int>::min();
    return static_cast<int>(value);
}

Move decodeMove(uint32_t c) {
    return Move{uint8_t(c & 63), uint8_t((c >> 6) & 63), uint8_t((c >> 12) & 7)};
}
inline bool sameMove(Move a, Move b) { return a.valid() && b.valid() && a == b; }
inline int pieceIndex(Piece p) { return int(p); }
inline int victimType(const Board& b, Move m) {
    if (m.from < 64 && m.to < 64 && typeOf(b.squares[m.from]) == PAWN && m.to == b.ep)
        return PAWN;
    if (m.to < 64 && b.squares[m.to] != EMPTY) return int(typeOf(b.squares[m.to]));
    return 6; // PieceType.NONE in the Java history tables.
}
}

namespace {
uint16_t encodeJavaMove(Move move) {
    if (!move.valid()) return 0;
    const uint16_t promotion = move.promo ? uint16_t(8 + move.promo - 1) : 0;
    return uint16_t((uint16_t(move.from) << 6) | uint16_t(move.to) | (promotion << 12));
}
Move decodeJavaMove(uint16_t code) {
    const uint16_t promotionBits = uint16_t((code >> 12) & 0x0f);
    const uint8_t promotion = promotionBits ? uint8_t((promotionBits & 0x07) + 1) : 0;
    return Move{uint8_t((code >> 6) & 0x3f), uint8_t(code & 0x3f), promotion};
}
}

void TranspositionTable::resize(int mb) {
    mb = std::clamp(mb, 1, 32768);
    const size_t desired = (size_t(mb) * 1024 * 1024) / 10; // Java ENTRY_SIZE = 10.
    size_t count = 1;
    while ((count << 1) <= desired) count <<= 1;
    auto newData1 = std::make_unique<std::atomic<uint16_t>[]>(count);
    auto newData2 = std::make_unique<std::atomic<uint64_t>[]>(count);
    for (size_t i = 0; i < count; ++i) {
        newData1[i].store(0, std::memory_order_relaxed);
        newData2[i].store(0, std::memory_order_relaxed);
    }
    data1_ = std::move(newData1);
    data2_ = std::move(newData2);
    size_ = count;
}

void TranspositionTable::clear() {
    for (size_t i = 0; i < size_; ++i) {
        data1_[i].store(0, std::memory_order_relaxed);
        data2_[i].store(0, std::memory_order_relaxed);
    }
}

TranspositionTable::Entry TranspositionTable::probe(uint64_t key) const {
    if (size_ == 0) return {};
    const size_t index = size_t(key) & (size_ - 1);
    // Match the Java two-array TT's independently written fragments. Relaxed
    // ordering is sufficient: a torn old/new pair is rejected by signature.
    const uint16_t meta = data1_[index].load(std::memory_order_relaxed);
    const uint64_t payload = data2_[index].load(std::memory_order_relaxed);
    if (meta == 0 || payload == 0 || uint16_t(key >> 48) != uint16_t(payload & 0xffff))
        return {};
    Entry result;
    result.key = key;
    const uint16_t moveBits = uint16_t((payload >> 16) & 0xffff);
    result.move = moveBits ? decodeJavaMove(moveBits).code() : 0;
    result.eval = int16_t((payload >> 32) & 0xffff);
    result.score = int16_t((payload >> 48) & 0xffff);
    result.depth = int16_t(int((meta >> 8) & 0xff) - 4);
    result.bound = int8_t(meta & 0x03);
    result.hit = true;
    return result;
}

void TranspositionTable::store(uint64_t key, Move move, int score, int eval, int depth, int bound, int /*ply*/) {
    if (size_ == 0) return;
    const size_t index = size_t(key) & (size_ - 1);
    const uint16_t oldMeta = data1_[index].load(std::memory_order_relaxed);
    const uint64_t oldPayload = data2_[index].load(std::memory_order_relaxed);
    const bool oldHit = oldMeta != 0 && oldPayload != 0 &&
                        uint16_t(key >> 48) == uint16_t(oldPayload & 0xffff);
    const int oldDepth = int((oldMeta >> 8) & 0xff) - 4;
    // Original Java rule: replace an empty/colliding slot, any slot for an
    // exact node, or an entry at least four plies shallower.
    if (!oldHit || bound == BOUND_EXACT || depth > oldDepth - 4) {
        const uint16_t moveBits = encodeJavaMove(move);
        const uint16_t meta = uint16_t((uint16_t((depth + 4) & 0xff) << 8) | (bound & 0x03));
        const uint64_t payload = uint64_t(uint16_t(key >> 48)) |
            (uint64_t(moveBits) << 16) |
            (uint64_t(uint16_t(eval)) << 32) |
            (uint64_t(uint16_t(score)) << 48);
        // Match Java write order: metadata fragment then payload fragment.
        data1_[index].store(meta, std::memory_order_relaxed);
        data2_[index].store(payload, std::memory_order_relaxed);
    }
}

int TranspositionTable::hashfull() const {
    const size_t count = std::min<size_t>(1000, size_);
    int used = 0;
    for (size_t i = 0; i < count; ++i)
        if (data2_[i].load(std::memory_order_relaxed) != 0) ++used;
    return used;
}

Searcher::Searcher(const Network& network, TranspositionTable& tt)
    : net_(network), tt_(tt), captureHistory_(13 * 64 * 7, 0),
      continuationHistory_(13 * 65 * 13 * 64, 0) {
    buildReductionTable();
    reset();
}

void Searcher::buildReductionTable() {
    for (int d = 0; d <= MAX_PLY; ++d) {
        for (int m = 0; m <= MAX_PLY; ++m) {
            if (d == 0 || m == 0) reduction_[d][m] = std::numeric_limits<int>::min() / 4;
            else reduction_[d][m] = int(1.60 + std::log(double(d)) * std::log(double(m)) / 2.17);
        }
    }
}

void Searcher::reset() {
    history_.fill(0);
    std::fill(captureHistory_.begin(), captureHistory_.end(), 0);
    std::fill(continuationHistory_.begin(), continuationHistory_.end(), 0);
    for (auto& x : dummyContinuation_) x.fill(0);
    for (auto& st : stack_) st = SearchState{};
    for (int i = 1; i <= 6; ++i) state(-i).continuationHistory = dummyContinuation_[size_t(i - 1)].data();
    for (auto& p : pv_) p.clear();
    nodes_ = 0;
    rootBestMove_ = Move{};
    seldepth_ = 0;
    nmpMinPly_ = 0;
    aborted_ = false;
}

int* Searcher::continuationContext(int previousPiece, int previousTo) {
    previousPiece = std::clamp(previousPiece, 0, 12);
    previousTo = std::clamp(previousTo, 0, 64);
    const size_t index = (size_t(previousPiece) * 65 + size_t(previousTo)) * (13 * 64);
    return continuationHistory_.data() + index;
}

void Searcher::recordNode() {
    ++nodes_;
    if (sharedNodes_) sharedNodes_->fetch_add(1, std::memory_order_relaxed);
}

bool Searcher::softTimeExpired() const {
    return useTime_ && std::chrono::steady_clock::now() >= softDeadline_;
}

bool Searcher::shouldStop() {
    if (stop_ && stop_->load(std::memory_order_relaxed)) return true;
    if (!coordinator_) return false;
    if (limits_.nodes > 0 && nodes_ > uint64_t(limits_.nodes)) return true;
    if ((nodes_ & 1023) == 0 && useTime_ && std::chrono::steady_clock::now() >= hardDeadline_) return true;
    return false;
}

int Searcher::evaluate(const Board& b) {
    int v = net_.evaluate(b, accum_->current());
    int material = 0;
    for (Piece p : b.squares) if (p != EMPTY) {
        PieceType t = typeOf(p);
        if (t == BISHOP || t == KNIGHT) material += 3;
        else if (t == ROOK) material += 5;
        else if (t == QUEEN) material += 10;
    }
    v = v * (206 + material) / 256;
    return std::clamp(v, -MATE_IN_MAX_PLY, MATE_IN_MAX_PLY);
}

int Searcher::quietHistory(Move m) const {
    return history_[size_t(m.from) * 64 + m.to];
}

int Searcher::captureHistoryValue(const Board& b, Move m) const {
    if (m.from >= 64 || m.to >= 64) return 0;
    const int p = pieceIndex(b.squares[m.from]);
    const int victim = victimType(b, m);
    const size_t i = (size_t(p) * 64 + m.to) * 7 + size_t(victim);
    return captureHistory_[i];
}

void Searcher::updateHistoryValue(int& entry, int bonus) {
    const int clamped = std::clamp(bonus, -STAT_MAX, STAT_MAX);
    entry += clamped - entry * std::abs(clamped) / STAT_MAX;
}

void Searcher::updateContinuationHistories(int ply, int depth, const Board& board, Move move,
                                           const std::vector<Move>& quiets) {
    const int bonus = depth * 300 - 300;
    const int malus = -bonus;
    const Piece moving = board.squares[move.from];
    if (moving == EMPTY) return;
    const size_t index = size_t(pieceIndex(moving)) * 64 + move.to;
    for (int distance : {1, 2, 4, 6}) {
        int* history = state(ply - distance).continuationHistory;
        if (!history) continue;
        updateHistoryValue(history[index], distance == 6 ? bonus / 2 : bonus);
        for (Move q : quiets) {
            if (q.from >= 64 || q.to >= 64) continue;
            Piece qPiece = board.squares[q.from];
            if (qPiece == EMPTY) continue;
            const size_t qi = size_t(pieceIndex(qPiece)) * 64 + q.to;
            updateHistoryValue(history[qi], distance == 6 ? malus / 2 : malus);
        }
    }
}

int Searcher::movePickerScore(const Board& b, Move m, Move killer, int /*ply*/,
                              const std::array<int*,6>& continuation, bool qsearchCaptureOnly) const {
    if (!b.isQuiet(m)) {
        const Piece target = (m.to < 64 ? b.squares[m.to] : EMPTY);
        const int victimValue = target == EMPTY ? 0 : (int(typeOf(target)) + 1) * 100;
        if (qsearchCaptureOnly)
            return victimValue + captureHistoryValue(b, m) / 256;
        const int seeScore = b.staticExchangeEvaluation(m, -20) ? 900000000 : -1000000;
        return seeScore + victimValue + captureHistoryValue(b, m) / 256;
    }
    if (sameMove(m, killer)) return 800000000;
    int value = quietHistory(m);
    const Piece moving = b.squares[m.from];
    const size_t index = size_t(pieceIndex(moving)) * 64 + m.to;
    if (continuation[0]) value += continuation[0][index];
    if (continuation[1]) value += continuation[1][index];
    if (continuation[3]) value += continuation[3][index];
    if (continuation[5]) value += continuation[5][index] / 2;
    return value;
}

std::vector<Move> Searcher::pickMoves(Board& b, Move ttMove, Move killer, int ply,
                                      const std::array<int*,6>& continuation, bool qsearch, bool inCheck) {
    // Reproduce Java MovePicker's staged behavior, including its selection-swap
    // semantics. In particular, the TT move remains in the scored move array:
    // after returning it in the TT stage, Java's normal stage later selects and
    // skips that same entry. Removing it up-front changes tie ordering.
    std::vector<Move> moves;
    b.generatePseudo(moves, qsearch && !inCheck);

    bool ttUsable = ttMove.valid() && b.isMovePseudoLegal(ttMove);
    if (qsearch && !inCheck && ttUsable && !b.isCapture(ttMove)) ttUsable = false;

    std::vector<int> scores;
    scores.reserve(moves.size());
    for (Move m : moves)
        scores.push_back(movePickerScore(b, m, killer, ply, continuation, qsearch && !inCheck));

    std::vector<Move> ordered;
    ordered.reserve(moves.size() + (ttUsable ? 1U : 0U));
    if (ttUsable) ordered.push_back(ttMove); // STAGE_NORMAL_TT / STAGE_QSEARCH_TT

    size_t moveIndex = 0;
    auto selectMove = [&]() -> Move {
        if (moveIndex >= moves.size()) return Move{};
        size_t swapIndex = moveIndex;
        int maxScore = scores[moveIndex];
        for (size_t i = moveIndex + 1; i < moves.size(); ++i) {
            const int currScore = scores[i];
            if (maxScore < currScore) { // strict comparison is intentional (Java)
                swapIndex = i;
                maxScore = currScore;
            }
        }
        std::swap(moves[swapIndex], moves[moveIndex]);
        std::swap(scores[swapIndex], scores[moveIndex]);
        return moves[moveIndex++];
    };

    while (moveIndex < moves.size()) {
        Move selected = selectMove();
        if (ttUsable && selected == ttMove) {
            // Java MovePicker.next() calls selectMove() a second time when the
            // TT move is encountered again in the scored list.
            if (moveIndex >= moves.size()) break;
            selected = selectMove();
        }
        ordered.push_back(selected);
    }
    return ordered;
}

int Searcher::quiesce(Board& board, int alpha, int beta, int ply) {
    recordNode();
    seldepth_ = std::max(seldepth_, ply);
    SearchState& sse = state(ply);

    if (board.repetition(3) || board.halfmove > 100) return 0;
    if ((nodes_ & 1023) == 0 && shouldStop()) { aborted_ = true; return 0; }

    const bool isPV = beta - alpha > 1;
    const int oldAlpha = alpha;
    TranspositionTable::Entry entry = tt_.probe(board.hash);
    bool ttHit = entry.hit;
    Move ttMove = ttHit && entry.move ? decodeMove(entry.move) : Move{};

    if (!isPV && ttHit && entry.bound != BOUND_NONE) {
        switch (entry.bound) {
            case BOUND_EXACT: return entry.score;
            case BOUND_UPPER: if (entry.score <= alpha) return entry.score; break;
            case BOUND_LOWER: if (entry.score >= beta) return entry.score; break;
            default: ttHit = false; break;
        }
    }

    if (ply >= MAX_PLY) return evaluate(board);
    const bool inCheck = sse.inCheck = board.inCheck(board.side);
    int bestScore;
    int futilityBase;
    std::array<int*,6> continuation = {
        state(ply-1).continuationHistory, state(ply-2).continuationHistory, nullptr,
        state(ply-4).continuationHistory, nullptr, state(ply-6).continuationHistory
    };

    if (inCheck) {
        bestScore = futilityBase = MIN_EVAL;
    } else {
        if (ttHit) bestScore = sse.staticEval = entry.eval;
        else {
            bestScore = sse.staticEval = evaluate(board);
            tt_.store(board.hash, Move{}, VALUE_NONE, sse.staticEval, -3, BOUND_NONE, ply);
        }
        alpha = std::max(alpha, sse.staticEval);
        if (alpha >= beta) return alpha;
        futilityBase = sse.staticEval + 205;
    }

    std::vector<Move> moves = pickMoves(board, ttMove, Move{}, ply, continuation, true, inCheck);
    int legalCount = 0;
    Move bestMove{};
    for (Move move : moves) {
        if (aborted_) break;
        if (move.from >= 64 || move.to >= 64) continue;

        if (!board.isMoveLegal(move)) continue;

        if (bestScore > -MATE_IN_MAX_PLY && futilityBase < alpha &&
            !board.staticExchangeEvaluation(move, 1) && board.hasNonPawnMaterial(board.side)) {
            bestScore = std::max(bestScore, futilityBase);
            continue;
        }
        if (!inCheck && !board.staticExchangeEvaluation(move, -20)) continue;

        auto oldSquares = board.squares;
        const int oldWK = board.kingSquare(WHITE), oldBK = board.kingSquare(BLACK);
        const Color us = board.side;
        Undo undo;
        if (!board.makeMove(move, undo)) continue;
        if (board.inCheck(us)) { board.unmakeMove(move, undo); continue; }
        ++legalCount;
        accum_->push(oldSquares, oldWK, oldBK, board);
        sse.move = move;
        sse.continuationHistory = continuationContext(EMPTY, move.to);
        const int score = -quiesce(board, -beta, -alpha, ply + 1);
        accum_->pop();
        board.unmakeMove(move, undo);
        if (aborted_) return 0;

        if (score > bestScore) { bestScore = score; bestMove = move; }
        alpha = std::max(alpha, bestScore);
        if (alpha >= beta) break;
    }

    if (inCheck && legalCount == 0) return -MATE + ply;
    if (alpha >= oldAlpha)
        tt_.store(board.hash, rootBestMove_, bestScore, sse.staticEval, -1, BOUND_LOWER, ply);
    else
        tt_.store(board.hash, ttMove, bestScore, sse.staticEval, -1, BOUND_UPPER, ply);
    return bestScore;
}

int Searcher::mainSearch(Board& board, int depth, int alpha, int beta, int ply, bool cutNode) {
    recordNode();
    state(ply + 2).killer = Move{};
    seldepth_ = std::max(seldepth_, ply);
    SearchState& sse = state(ply);
    int bestValue = MIN_EVAL;
    Move bestMove{};
    sse.moveCount = 0;
    const bool isPV = beta - alpha > 1;
    const bool inCheck = sse.inCheck = board.inCheck(board.side);
    const bool inSingularSearch = sse.excludedMove.valid();
    if (isPV) pv_[size_t(ply)].clear();

    if ((nodes_ & 1023) == 0 && shouldStop()) { aborted_ = true; return 0; }
    if (ply > 0 && (board.repetition(2) || board.halfmove > 100 || board.insufficientMaterial())) return 0;

    if (ply > 0) {
        alpha = std::max(alpha, -MATE + ply);
        beta = std::min(beta, MATE - ply - 1);
        if (alpha >= beta) return alpha;
    }
    if (depth <= 0 || ply >= MAX_PLY) {
        --nodes_;
        if (sharedNodes_) sharedNodes_->fetch_sub(1, std::memory_order_relaxed);
        return quiesce(board, alpha, beta, ply);
    }
    depth = std::min(depth, MAX_PLY - 1);

    TranspositionTable::Entry entry = tt_.probe(board.hash);
    sse.ttHit = entry.hit;
    if (!inSingularSearch && !isPV && sse.ttHit && entry.depth >= depth) {
        const int value = entry.score;
        switch (entry.bound) {
            case BOUND_EXACT: return value;
            case BOUND_UPPER: if (value <= alpha) return value; break;
            case BOUND_LOWER: if (value >= beta) return value; break;
            default: sse.ttHit = false; break;
        }
    }

    Move ttMove = sse.ttHit && entry.move ? decodeMove(entry.move) : Move{};
    const bool ttCapture = ttMove.valid() && !board.isQuiet(ttMove);
    int eval;
    if (inCheck) {
        eval = sse.staticEval = VALUE_NONE;
    } else if (sse.ttHit) {
        eval = sse.staticEval = entry.eval;
        if (entry.score != VALUE_NONE) {
            eval = entry.score;
            switch (entry.bound) {
                case BOUND_EXACT: break;
                case BOUND_UPPER: if (eval > sse.staticEval) eval = sse.staticEval; break;
                case BOUND_LOWER: if (eval < sse.staticEval) eval = sse.staticEval; break;
                default: sse.ttHit = false; break;
            }
        }
    } else {
        eval = sse.staticEval = evaluate(board);
        tt_.store(board.hash, Move{}, VALUE_NONE, sse.staticEval, -3, BOUND_NONE, ply);
    }

    bool improving = false;
    if (!inCheck) {
        if (state(ply - 2).staticEval != VALUE_NONE) improving = state(ply - 2).staticEval < sse.staticEval;
        else if (state(ply - 4).staticEval != VALUE_NONE) improving = state(ply - 4).staticEval < sse.staticEval;
        else improving = true;
    }

    // Reverse futility pruning.
    if (!inSingularSearch && !isPV && !inCheck && (!ttMove.valid() || ttCapture) && depth < 7 &&
        eval >= beta && eval - depth * 70 + (improving ? 70 : 0) >= beta) {
        return beta > -MATE_IN_MAX_PLY ? beta + (eval - beta) / 3 : eval;
    }

    // Null-move pruning with verification search at high depth.
    if (!inSingularSearch && cutNode && ply > 0 && eval >= beta && beta < MATE_IN_MAX_PLY &&
        !inCheck && !(state(ply - 1).move.from == 64 && state(ply - 1).move.to == 64) &&
        board.hasNonPawnMaterial(board.side)) {
        const int r = depth / 3 + 4 + std::min((eval - beta) / 200, 3);
        Undo nullUndo;
        board.makeNullMove(nullUndo);
        sse.move = Move{64,64,0};
        sse.continuationHistory = continuationContext(EMPTY, 64);
        const int nullEval = -mainSearch(board, depth - r, -beta, -beta + 1, ply + 1, !cutNode);
        board.unmakeNullMove(nullUndo);
        if (aborted_) return 0;
        if (nullEval >= beta && nullEval < MATE_IN_MAX_PLY) {
            if (nmpMinPly_ != 0 || depth < 12) return nullEval;
            nmpMinPly_ = ply + 3 * (depth - r) / 4;
            const int verify = mainSearch(board, depth - r, -beta, -beta + 1, ply, false);
            nmpMinPly_ = 0;
            if (aborted_) return 0;
            if (verify >= beta) return nullEval;
        }
    }

    // Razoring.
    if (!inCheck && depth <= 5 && eval + 256 * depth < alpha) {
        const int razor = quiesce(board, alpha, alpha + 1, ply);
        if (aborted_) return 0;
        if (razor <= alpha) return razor;
    }

    const int oldAlpha = alpha;
    std::array<int*,6> continuation = {
        state(ply - 1).continuationHistory, state(ply - 2).continuationHistory, nullptr,
        state(ply - 4).continuationHistory, nullptr, state(ply - 6).continuationHistory
    };
    std::vector<Move> quietsSearched;
    std::vector<Move> capturesSearched;

    if (isPV && !ttMove.valid() && currentRootDepth_ > 1 && depth > 5) depth -= 2;

    // MovePicker orders TT move, then captures by SEE/victim/capture history, then
    // killer, quiet history and continuation history, matching Java MovePicker.
    std::vector<Move> moves = pickMoves(board, ttMove, sse.killer, ply, continuation, false, inCheck);

    for (Move move : moves) {
        if (aborted_) return 0;
        if (sameMove(move, sse.excludedMove)) continue;
        if (move.from >= 64 || move.to >= 64) continue;

        if (!board.isMoveLegal(move)) continue;
        auto oldSquares = board.squares;
        const int oldWK = board.kingSquare(WHITE), oldBK = board.kingSquare(BLACK);
        Undo undo;

        ++sse.moveCount;
        const bool isQuiet = board.isQuiet(move);
        const bool givesCheck = board.givesCheck(move);
        const int rTable = reduction_[std::clamp(depth,0,MAX_PLY)][std::clamp(sse.moveCount,0,MAX_PLY)];
        int r = rTable;
        const int newDepthBase = depth - 1;
        const int lmrDepth = depth - r;

        if (isQuiet && !isPV && !givesCheck &&
            sse.moveCount > 3 + depth * depth / (improving ? 1 : 2) && alpha > -MATE_IN_MAX_PLY)
            continue;

        if (bestValue > -MATE_IN_MAX_PLY && ply > 0 && board.hasNonPawnMaterial(board.side)) {
            if (!inCheck && !givesCheck && isQuiet && lmrDepth <= 8 &&
                sse.staticEval + lmrDepth * 150 + 150 <= alpha)
                continue;
            const int seeThreshold = isQuiet && !givesCheck ? -65 * depth : -38 * depth * depth;
            if (depth < 9 && !board.staticExchangeEvaluation(move, seeThreshold)) continue;
        }

        int extension = 0;
        if (!inSingularSearch && ply > 0 && sse.ttHit && sameMove(move, ttMove) && depth >= 4 &&
            std::abs(int(entry.score)) < MATE_IN_MAX_PLY &&
            (entry.bound == BOUND_EXACT || entry.bound == BOUND_LOWER) && entry.depth > depth - 4) {
            const int singularBeta = int(entry.score) - 2 * depth;
            const int singularDepth = depth / 2;
            const int moveCountBackup = sse.moveCount;
            sse.excludedMove = move;
            const int singularValue = mainSearch(board, singularDepth, singularBeta - 1, singularBeta, ply, cutNode);
            sse.excludedMove = Move{};
            sse.moveCount = moveCountBackup;
            if (aborted_) return 0;
            if (singularValue < singularBeta) {
                extension = 1;
                if (!isPV && !ttMove.promo) extension = 2;
            } else if (singularValue >= beta) {
                return singularValue;
            }
        }

        const int newDepth = newDepthBase + extension;
        if (isQuiet) {
            int h = quietHistory(move) * 2 + 6628;
            const Piece moving = board.squares[move.from];
            const size_t idx = size_t(pieceIndex(moving)) * 64 + move.to;
            if (continuation[0]) h += continuation[0][idx];
            if (continuation[1]) h += continuation[1][idx];
            if (continuation[3]) h += continuation[3][idx];
            r -= h / 10000;
        } else {
            r -= (captureHistoryValue(board, move) - 6284) / 9000;
        }

        if (!board.makeMove(move, undo)) continue;
        accum_->push(oldSquares, oldWK, oldBK, board);
        sse.move = move;
        sse.continuationHistory = continuationContext(EMPTY, move.to);
        int thisMoveEval = MIN_EVAL;

        if (sse.moveCount > 1 + (ply == 0 ? 1 : 0) && depth > 2) {
            r -= isPV ? 1 : 0;
            r -= givesCheck ? 1 : 0;
            r -= !isQuiet ? 1 : 0;
            r += cutNode ? 1 : 0;
            const int d = std::min(newDepth, newDepth - r);
            thisMoveEval = -mainSearch(board, d, -(alpha + 1), -alpha, ply + 1, true);
            if (!aborted_ && thisMoveEval > alpha)
                thisMoveEval = -mainSearch(board, newDepth, -(alpha + 1), -alpha, ply + 1, !cutNode);
        } else if (!isPV || sse.moveCount > 1) {
            thisMoveEval = -mainSearch(board, newDepth, -(alpha + 1), -alpha, ply + 1, !cutNode);
        }

        if (!aborted_ && isPV && (sse.moveCount == 1 || thisMoveEval > alpha))
            thisMoveEval = -mainSearch(board, newDepth, -beta, -alpha, ply + 1, false);

        accum_->pop();
        board.unmakeMove(move, undo);
        if (aborted_) return 0;

        if (thisMoveEval > bestValue) {
            bestValue = thisMoveEval;
            bestMove = move;
            if (isPV) {
                pv_[size_t(ply)].clear();
                pv_[size_t(ply)].push_back(move);
                const auto& child = pv_[size_t(ply + 1)];
                pv_[size_t(ply)].insert(pv_[size_t(ply)].end(), child.begin(), child.end());
            }
        }

        if (thisMoveEval > alpha) {
            alpha = thisMoveEval;
            if (ply == 0) rootBestMove_ = move;
            if (alpha >= beta) {
                const int bonus = depth * 300 - 300;
                const int malus = -bonus;
                if (isQuiet) {
                    sse.killer = move;
                    updateHistoryValue(history_[size_t(move.from) * 64 + move.to], bonus);
                    for (Move q : quietsSearched)
                        updateHistoryValue(history_[size_t(q.from) * 64 + q.to], malus);
                    updateContinuationHistories(ply, depth, board, move, quietsSearched);
                } else {
                    const size_t idx = (size_t(pieceIndex(board.squares[move.from])) * 64 + move.to) * 7 +
                                       size_t(victimType(board, move));
                    updateHistoryValue(captureHistory_[idx], bonus);
                    for (Move c : capturesSearched) {
                        const size_t ci = (size_t(pieceIndex(board.squares[c.from])) * 64 + c.to) * 7 +
                                          size_t(victimType(board, c));
                        updateHistoryValue(captureHistory_[ci], malus);
                    }
                }
                break;
            }
        }

        if (isQuiet) quietsSearched.push_back(move);
        else capturesSearched.push_back(move);
    }

    if (sse.moveCount == 0) {
        if (inSingularSearch) return alpha;
        if (inCheck) return -MATE + ply;
        return 0;
    }

    if (!inSingularSearch) {
        if (alpha >= beta)
            tt_.store(board.hash, bestMove, bestValue, sse.staticEval, depth, BOUND_LOWER, ply);
        else if (alpha == oldAlpha)
            tt_.store(board.hash, ttMove, bestValue, sse.staticEval, depth, BOUND_UPPER, ply);
        else if (alpha > oldAlpha)
            tt_.store(board.hash, bestMove, bestValue, sse.staticEval, depth, BOUND_EXACT, ply);
    }
    return bestValue;
}

Move Searcher::search(Board board, const SearchLimits& limits,
                      const std::function<void(const SearchInfo&)>& callback,
                      std::atomic<bool>& stop, bool coordinator, std::atomic<uint64_t>* sharedNodes) {
    limits_ = limits;
    stop_ = &stop;
    sharedNodes_ = sharedNodes;
    coordinator_ = coordinator;
    nodes_ = 0;
    rootBestMove_ = Move{};
    seldepth_ = 0;
    nmpMinPly_ = 0;
    aborted_ = false;
    for (auto& st : stack_) st = SearchState{};
    for (int i = 1; i <= 6; ++i) state(-i).continuationHistory = dummyContinuation_[size_t(i-1)].data();
    for (auto& p : pv_) p.clear();

    start_ = std::chrono::steady_clock::now();
    useTime_ = false;
    int64_t timeLeft = -1, increment = 0;
    int movesToGo = limits_.movestogo;
    if (limits_.movetime >= 0) {
        timeLeft = limits_.movetime;
        movesToGo = -1;
    } else {
        timeLeft = board.side == WHITE ? limits_.wtime : limits_.btime;
        increment = board.side == WHITE ? limits_.winc : limits_.binc;
    }
    if (coordinator_) {
        // TimeManager.set() in Java substitutes 1000 ms for an unset/negative
        // clock, then applies Move_Overhead in all timing modes.
        if (timeLeft < 0) timeLeft = 1000;
        timeLeft -= std::min<int64_t>(std::max(0, limits_.moveOverheadMs), timeLeft) / 2;
        int64_t hardLimit = 0, softLimit = 0;
        if (movesToGo != 0 && movesToGo != -1) {
            const int mtg = std::max(1, movesToGo);
            hardLimit = timeLeft / mtg + increment * 3 / 4;
            softLimit = hardLimit / 2;
        } else if (movesToGo == -1) {
            hardLimit = softLimit = timeLeft;
        } else {
            const int baseTime = javaSaturatingDoubleToInt(double(timeLeft) * 0.054 + double(increment) * 0.85);
            const int maxTime = javaSaturatingDoubleToInt(double(timeLeft) * 0.76);
            hardLimit = std::min(maxTime, javaSaturatingDoubleToInt(double(baseTime) * 3.04));
            softLimit = std::min(maxTime, javaSaturatingDoubleToInt(double(baseTime) * 0.76));
        }
        useTime_ = true;
        hardDeadline_ = start_ + std::chrono::milliseconds(std::max<int64_t>(0, hardLimit));
        softDeadline_ = start_ + std::chrono::milliseconds(std::max<int64_t>(0, softLimit));
    }

    // Java creates a fresh AccumulatorStack for each search invocation. Its
    // king-bucket cache therefore lives for this search tree, not across go.
    accum_ = std::make_unique<AccumulatorStack>(net_);
    accum_->init(board);
    std::vector<Move> legal;
    board.generateLegal(legal);
    if (legal.empty()) {
        if (coordinator_ && stop_) stop_->store(true, std::memory_order_relaxed);
        return Move{};
    }
    Move fallback = legal.front();
    Move bestMove = fallback;
    int currentScore = MIN_EVAL;
    int alpha = MIN_EVAL, beta = MAX_EVAL, delta = VALUE_NONE;
    std::vector<Move> lastCompletePV;
    const int maxDepth = coordinator_ ? std::clamp(limits_.depth, 1, MAX_PLY - 1) : MAX_PLY - 1;

    for (int depth = 1; depth <= maxDepth; ++depth) {
        if (stop.load(std::memory_order_relaxed)) break;
        if (coordinator_ && (depth > limits_.depth || softTimeExpired())) break;
        currentRootDepth_ = depth;
        rootBestMove_ = Move{};
        seldepth_ = 0;
        state(0).excludedMove = Move{};
        if (depth > 3) {
            delta = 25;
            alpha = std::max(currentScore - delta, MIN_EVAL);
            beta = std::min(currentScore + delta, MAX_EVAL);
        }

        bool completed = false;
        while (!completed) {
            const int newScore = mainSearch(board, depth, alpha, beta, 0, false);
            if (aborted_ || stop.load(std::memory_order_relaxed)) break;
            if (newScore > alpha && newScore < beta) {
                currentScore = newScore;
                lastCompletePV = pv_[0];
                if (!lastCompletePV.empty()) bestMove = lastCompletePV.front();
                SearchInfo info;
                info.depth = depth;
                info.seldepth = seldepth_;
                info.score = currentScore;
                info.nodes = sharedNodes_ ? sharedNodes_->load(std::memory_order_relaxed) : nodes_;
                info.hashfull = tt_.hashfull();
                info.timeMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - start_).count();
                info.pv = lastCompletePV;
                if (coordinator_ && callback) callback(info);
                completed = true;
            } else if (newScore <= alpha) {
                beta = (alpha + beta) / 2;
                alpha = std::max(alpha - delta, MIN_EVAL);
            } else {
                beta = std::min(beta + delta, MAX_EVAL);
            }
            delta += delta * 3;
            if (delta > MAX_EVAL * 4) delta = MAX_EVAL * 4;
        }
        if (aborted_ || stop.load(std::memory_order_relaxed) || !completed) break;
        if (std::abs(currentScore) > MATE_IN_MAX_PLY) break;
    }

    if (coordinator_ && stop_) stop_->store(true, std::memory_order_relaxed);
    if (rootBestMove_.valid()) bestMove = rootBestMove_;
    else if (!lastCompletePV.empty()) bestMove = lastCompletePV.front();
    return bestMove.valid() ? bestMove : fallback;
}

}
