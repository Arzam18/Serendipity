#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <functional>
#include <string>
#include <vector>
#include <algorithm>
#include <limits>
#include <mutex>

namespace serendipity {
constexpr int MAX_PLY = 245;
constexpr int INF = 32767;
constexpr int MATE = 32700;
constexpr int HIDDEN = 1536;
constexpr int FEATURES = 768;
constexpr int INPUT_BUCKETS = 7;
constexpr int OUTPUT_BUCKETS = 8;

enum Color : int { WHITE = 0, BLACK = 1 };
enum PieceType : int { PAWN = 0, KNIGHT = 1, BISHOP = 2, ROOK = 3, QUEEN = 4, KING = 5 };
enum Piece : int { EMPTY = 0, WP = 1, WN, WB, WR, WQ, WK, BP, BN, BB, BR, BQ, BK };
inline Color opposite(Color c) { return Color(c ^ 1); }
inline Color colorOf(Piece p) { return p <= WK ? WHITE : BLACK; }
inline PieceType typeOf(Piece p) { return PieceType((int(p) - 1) % 6); }
inline Piece makePiece(Color c, PieceType t) { return Piece(1 + int(c) * 6 + int(t)); }
inline uint64_t bit(int sq) { return uint64_t(1) << sq; }

struct Move {
    uint8_t from = 0, to = 0, promo = 0; // promo: 0 none, 1 N, 2 B, 3 R, 4 Q
    bool valid() const { return from < 64 && to < 64 && (from != to || promo != 0); }
    uint32_t code() const { return uint32_t(from) | (uint32_t(to) << 6) | (uint32_t(promo) << 12); }
    bool operator==(const Move& o) const { return code() == o.code(); }
    bool operator!=(const Move& o) const { return !(*this == o); }
};

struct Undo {
    Piece captured = EMPTY;
    int capturedSq = -1;
    int ep = -1, halfmove = 0, fullmove = 1;
    uint8_t castle = 0;
    uint64_t hash = 0;
};

class Board {
public:
    std::array<Piece,64> squares{};
    Color side = WHITE;
    uint8_t castle = 15; // WK WQ BK BQ
    int ep = -1, halfmove = 0, fullmove = 1;
    uint64_t hash = 0;
    std::vector<uint64_t> hashes;

    Board();
    bool setFen(const std::string& fen);
    std::string fen() const;
    void generatePseudo(std::vector<Move>& out, bool capturesOnly = false) const;
    void generateLegal(std::vector<Move>& out);
    bool isMoveLegal(Move move) const; // Java Board.isMoveLegal(move, false) equivalent.
    bool makeMove(Move m, Undo& u);
    void unmakeMove(Move m, const Undo& u);
    bool attacked(int sq, Color by) const;
    bool inCheck(Color c) const;
    int kingSquare(Color c) const;
    bool isDraw() const;
    bool insufficientMaterial() const;
    bool repetition(int count) const;
    bool hasNonPawnMaterial(Color c) const;
    bool hasNonPawnMaterial() const { return hasNonPawnMaterial(side); }
    bool isCapture(Move m) const;
    bool isQuiet(Move m) const;
    bool givesCheck(Move m) const;
    int moveEstimatedValue(Move m) const;
    bool staticExchangeEvaluation(Move m, int threshold) const;
    bool makeNullMove(Undo& u);
    void unmakeNullMove(const Undo& u);
    uint64_t computeHash() const;
    uint64_t perft(int depth);
    bool applyUciMove(const std::string& s);
    static std::string moveToUci(Move m);
    static bool parseFen(const std::string& fen, Board& out);
private:
    void addPawnMoves(std::vector<Move>& out, int sq, bool capturesOnly) const;
};

class Network {
public:
    bool load(const std::string& path, std::string& error);
    bool loaded() const { return loaded_; }
    int evaluate(const Board& board, const std::array<std::array<int16_t,HIDDEN>,2>& acc) const;
    void refresh(const Board& board, Color perspective, int16_t* out) const;
    void update(const std::array<Piece,64>& oldSquares, int oldKingSquare, const Board& newBoard, Color perspective,
                const int16_t* previous, int16_t* out) const;
    int bucket(const Board& board, Color perspective) const;
private:
    bool loaded_ = false;
    std::vector<int16_t> l1_;
    std::array<int16_t,HIDDEN> bias_{};
    std::array<std::array<int16_t,HIDDEN*2>,OUTPUT_BUCKETS> l2_{};
    std::array<int16_t,OUTPUT_BUCKETS> outBias_{};
    int featureIndex(int sq, Piece p, Color perspective) const;
    void applyFeature(int16_t* acc, int bucket, int feature, int sign) const;
};

class AccumulatorStack {
public:
    explicit AccumulatorStack(const Network& net) : net_(net) {}
    void init(const Board& board);
    void push(const std::array<Piece,64>& oldSquares, int oldWhiteKing, int oldBlackKing, const Board& newBoard);
    void pop() { if (ply_ > 0) --ply_; }
    const std::array<std::array<int16_t,HIDDEN>,2>& current() const { return stack_[ply_]; }
private:
    struct CacheEntry {
        std::array<int16_t,HIDDEN> values{};
        std::array<Piece,64> squares{};
        int kingSquare = -1;
        bool valid = false;
    };
    const Network& net_;
    std::array<std::array<std::array<int16_t,HIDDEN>,2>,MAX_PLY+2> stack_{};
    std::array<std::array<CacheEntry,INPUT_BUCKETS>,2> cache_{};
    int ply_ = 0;
    void loadFromCache(const Board& board, Color perspective, int16_t* out);
};

struct SearchLimits {
    int depth = MAX_PLY;
    int movestogo = 0;
    int64_t movetime = -1, wtime = -1, btime = -1, winc = 0, binc = 0, nodes = 0;
    bool infinite = false;
    int moveOverheadMs = 100;
};
struct SearchInfo { int depth=0, seldepth=0, score=0, hashfull=0; uint64_t nodes=0; int64_t timeMs=0; std::vector<Move> pv; };

class TranspositionTable {
public:
    struct Entry { uint64_t key=0; uint32_t move=0; int16_t score=0, eval=0; int16_t depth=-4; int8_t bound=0; bool hit=false; };
    void resize(int mb);
    void clear();
    Entry probe(uint64_t key) const;
    void store(uint64_t key, Move move, int score, int eval, int depth, int bound, int ply);
    int hashfull() const;
private:
    // Java uses parallel short[] and long[] arrays (10 bytes per logical
    // entry). Atomic words preserve the same two-fragment layout while making
    // shared-TT access safe for Lazy SMP without a mutex on every node.
    std::unique_ptr<std::atomic<uint16_t>[]> data1_;
    std::unique_ptr<std::atomic<uint64_t>[]> data2_;
    size_t size_ = 0;
};

class Searcher {
public:
    Searcher(const Network& network, TranspositionTable& tt);
    Move search(Board board, const SearchLimits& limits,
                const std::function<void(const SearchInfo&)>& callback,
                std::atomic<bool>& stop, bool coordinator = true,
                std::atomic<uint64_t>* sharedNodes = nullptr);
    uint64_t nodes() const { return nodes_; }
    void reset();
private:
    struct SearchState {
        bool inCheck=false, ttHit=false;
        int moveCount=0, staticEval=30002;
        Move killer{}, move{}, excludedMove{};
        int* continuationHistory=nullptr;
    };
    const Network& net_;
    TranspositionTable& tt_;
    std::unique_ptr<AccumulatorStack> accum_;
    std::array<SearchState,MAX_PLY+9> stack_{};
    std::array<int,64*64> history_{};
    std::vector<int> captureHistory_;
    std::vector<int> continuationHistory_;
    std::array<std::array<int,13*64>,6> dummyContinuation_{};
    std::array<std::vector<Move>,MAX_PLY+1> pv_{};
    std::array<std::array<int,MAX_PLY+1>,MAX_PLY+1> reduction_{};
    uint64_t nodes_ = 0;
    int seldepth_ = 0;
    int nmpMinPly_ = 0;
    int currentRootDepth_ = 0;
    SearchLimits limits_{};
    std::atomic<bool>* stop_ = nullptr;
    std::atomic<uint64_t>* sharedNodes_ = nullptr;
    bool coordinator_ = true;
    bool aborted_ = false;
    std::chrono::steady_clock::time_point start_, hardDeadline_, softDeadline_;
    bool useTime_ = false;

    SearchState& state(int ply) { return stack_[size_t(ply+6)]; }
    const SearchState& state(int ply) const { return stack_[size_t(ply+6)]; }
    int* continuationContext(int previousPiece, int previousTo);
    void recordNode();
    bool shouldStop();
    bool softTimeExpired() const;
    int evaluate(const Board& b);
    int quiesce(Board& b, int alpha, int beta, int ply);
    int mainSearch(Board& b, int depth, int alpha, int beta, int ply, bool cutNode);
    int scoreToTT(int s, int ply) const;
    int scoreFromTT(int s, int ply) const;
    int quietHistory(Move m) const;
    int captureHistoryValue(const Board& b, Move m) const;
    void updateHistoryValue(int& entry, int bonus);
    void updateContinuationHistories(int ply, int depth, const Board& board, Move move, const std::vector<Move>& quiets);
    int movePickerScore(const Board& b, Move m, Move killer, int ply,
                        const std::array<int*,6>& continuation, bool qsearch) const;
    std::vector<Move> pickMoves(Board& b, Move ttMove, Move killer, int ply,
                                const std::array<int*,6>& continuation, bool qsearch, bool inCheck);
    void buildReductionTable();
};

int runPerft(Board board, int depth);
}
