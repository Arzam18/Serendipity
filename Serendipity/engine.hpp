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
    bool makeMove(Move m, Undo& u);
    void unmakeMove(Move m, const Undo& u);
    bool attacked(int sq, Color by) const;
    bool inCheck(Color c) const;
    int kingSquare(Color c) const;
    bool isDraw() const;
    bool insufficientMaterial() const;
    bool isCapture(Move m) const;
    bool isQuiet(Move m) const;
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
    const Network& net_;
    std::array<std::array<std::array<int16_t,HIDDEN>,2>,MAX_PLY+2> stack_{};
    int ply_ = 0;
};

struct SearchLimits {
    int depth = MAX_PLY;
    int movestogo = 30;
    int64_t movetime = -1, wtime = -1, btime = -1, winc = 0, binc = 0, nodes = 0;
    bool infinite = false;
};
struct SearchInfo { int depth=0, seldepth=0, score=0; uint64_t nodes=0; int64_t timeMs=0; std::vector<Move> pv; };

class TranspositionTable {
public:
    struct Entry { uint64_t key=0; uint32_t move=0; int16_t score=0, eval=0; int8_t depth=-1, bound=0; uint8_t age=0; };
    void resize(int mb);
    void clear();
    Entry* probe(uint64_t key);
    void store(uint64_t key, Move move, int score, int eval, int depth, int bound, int ply);
private:
    std::vector<Entry> table_;
    uint8_t age_ = 0;
};

class Searcher {
public:
    Searcher(const Network& network, TranspositionTable& tt);
    Move search(Board board, const SearchLimits& limits,
                const std::function<void(const SearchInfo&)>& callback,
                std::atomic<bool>& stop);
    uint64_t nodes() const { return nodes_; }
private:
    const Network& net_;
    TranspositionTable& tt_;
    std::unique_ptr<AccumulatorStack> accum_;
    std::array<std::array<Move,2>,MAX_PLY> killers_{};
    int history_[2][64][64]{};
    std::array<std::vector<Move>,MAX_PLY> pv_{};
    std::array<int,MAX_PLY> pvLen_{};
    uint64_t nodes_ = 0;
    int seldepth_ = 0;
    SearchLimits limits_{};
    std::atomic<bool>* stop_ = nullptr;
    std::chrono::steady_clock::time_point start_, deadline_;
    int64_t timeLimitMs_ = 0;
    bool shouldStop();
    int evaluate(const Board& b);
    int qsearch(Board& b, int alpha, int beta, int ply);
    int alphaBeta(Board& b, int depth, int alpha, int beta, int ply, bool pvNode, bool allowNull);
    int moveScore(const Board& b, Move m, Move ttMove, int ply) const;
    int scoreToTT(int s, int ply) const;
    int scoreFromTT(int s, int ply) const;
};

int runPerft(Board board, int depth);
}
