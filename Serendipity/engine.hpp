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
#include <optional>

namespace serendipity {
constexpr int MAX_PLY = 245;
constexpr int INF = 32767;
constexpr int MATE = 32700;
constexpr int HIDDEN = 1536;
constexpr int FEATURES = 768;
constexpr int INPUT_BUCKETS = 7;
constexpr int OUTPUT_BUCKETS = 8;

enum Color : int { WHITE = 0, BLACK = 1 };
enum PieceType : int { PAWN = 0, KNIGHT = 1, BISHOP = 2, ROOK = 3, QUEEN = 4, KING = 5, NONE = 6 };
enum class CastleRight : int { NONE = 0, KING_SIDE = 1, QUEEN_SIDE = 2, KING_AND_QUEEN_SIDE = 3 };
enum Piece : int { EMPTY = 0, WP = 1, WN, WB, WR, WQ, WK, BP, BN, BB, BR, BQ, BK };
inline Color opposite(Color c) { return Color(c ^ 1); }
inline Color colorOf(Piece p) { return p <= WK ? WHITE : BLACK; }
inline PieceType typeOf(Piece p) { return PieceType((int(p) - 1) % 6); }
inline Piece makePiece(Color c, PieceType t) { return Piece(1 + int(c) * 6 + int(t)); }
constexpr Piece WHITE_PAWN=WP, WHITE_KNIGHT=WN, WHITE_BISHOP=WB, WHITE_ROOK=WR, WHITE_QUEEN=WQ, WHITE_KING=WK;
constexpr Piece BLACK_PAWN=BP, BLACK_KNIGHT=BN, BLACK_BISHOP=BB, BLACK_ROOK=BR, BLACK_QUEEN=BQ, BLACK_KING=BK;
inline uint64_t bit(int sq) { return uint64_t(1) << sq; }

struct Move {
    uint8_t from = 0, to = 0, promo = 0; // promo: 0 none, 1 N, 2 B, 3 R, 4 Q
    int score = 0; // Java Move.score; excluded from identity and binary encoding.
    bool valid() const { return from < 64 && to < 64 && (from != to || promo != 0); }
    uint32_t code() const { return uint32_t(from) | (uint32_t(to) << 6) | (uint32_t(promo) << 12); }
    int getFrom() const { return from; }
    int getTo() const { return to; }
    PieceType getPromotion() const { return promo >= 1 && promo <= 4 ? PieceType(promo) : NONE; }
    bool isPromotion() const { return promo != 0; }
    int getScore() const { return score; }
    void setScore(int value) { score=value; }
    std::string toString() const {
        // Java Move.toString() delegates to Square.toString(); Square.NONE is
        // the enum name "NONE", so the empty move renders as "nonenone".
        if (from >= 64 || to >= 64) return "nonenone";
        std::string value; value += char('a' + (from & 7)); value += char('1' + (from >> 3));
        value += char('a' + (to & 7)); value += char('1' + (to >> 3));
        if (promo) { static constexpr char suffix[] = " nbrq"; value += suffix[promo]; }
        return value;
    }
    int32_t hashCode() const {
        uint32_t h = 0;
        for (unsigned char ch : toString()) h = h * 31u + uint32_t(ch);
        return static_cast<int32_t>(h);
    }
    int asBytes() const {
        const int promotionBits = promo ? (0x8 | (int(promo)-1)) : 0;
        return (promotionBits << 12) | (int(from) << 6) | int(to);
    }
    static Move fromBytes(int bytes) {
        const int promotionBits = (bytes >> 12) & 0x0f;
        const int promotion = promotionBits ? ((promotionBits & 0x07) + 1) : 0;
        Move m{uint8_t((bytes >> 6) & 0x3f), uint8_t(bytes & 0x3f), uint8_t(promotion)};
        return m;
    }
    bool operator==(const Move& o) const { return code() == o.code(); }
    bool operator!=(const Move& o) const { return !(*this == o); }
};

struct Undo {
    Piece captured = EMPTY;
    int capturedSq = -1;
    int ep = -1, epTarget = -1, halfmove = 0, fullmove = 1;
    uint8_t castle = 0;
    uint64_t hash = 0;
    bool castleMove = false;
    bool historyAdded = false;
    int rookFrom = -1, rookTo = -1;
};

// C++ counterpart of Java BoardContext. It deliberately keeps the four
// castling definitions configurable instead of baking orthodox coordinates
// into Board. `emptyMask` contains squares that must be vacant; `kingPath`
// contains the king's traversed squares that must not be attacked.
struct CastleSpec {
    Move kingMove{};
    Move rookMove{};
    std::vector<int> kingPath;
    uint64_t emptyMask = 0;
    uint64_t kingPathMask = 0;
    bool enabled = false;
};

class BoardContext {
public:
    std::array<CastleSpec,4> castling{}; // white O-O, white O-O-O, black O-O, black O-O-O
    std::string startFEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

    BoardContext() { loadDefaults(); }
    void loadDefaults() {
        setCastle(0, {4,6,0}, {7,5,0}, {5,6}, bit(5)|bit(6));
        setCastle(1, {4,2,0}, {0,3,0}, {3,2}, bit(3)|bit(2)|bit(1));
        setCastle(2, {60,62,0}, {63,61,0}, {61,62}, bit(61)|bit(62));
        setCastle(3, {60,58,0}, {56,59,0}, {59,58}, bit(59)|bit(58)|bit(57));
    }
    void setCastle(int index, Move king, Move rook, std::vector<int> path, uint64_t emptyMask) {
        if (index < 0 || index >= 4) return;
        uint64_t pathMask = 0; for (int sq : path) if (sq >= 0 && sq < 64) pathMask |= bit(sq);
        castling[size_t(index)] = CastleSpec{king, rook, std::move(path), emptyMask, pathMask, king.valid() && rook.valid()};
    }
    const CastleSpec& spec(int index) const { return castling.at(size_t(index)); }
    CastleSpec& spec(int index) { return castling.at(size_t(index)); }
    int findKingMove(Move m) const {
        for (int i=0;i<4;++i) if (castling[size_t(i)].enabled && castling[size_t(i)].kingMove == m) return i;
        return -1;
    }
    int rightIndex(Color c, bool kingSide) const { return (c == WHITE ? 0 : 2) + (kingSide ? 0 : 1); }
    const CastleSpec& forRight(Color c, bool kingSide) const { return spec(rightIndex(c, kingSide)); }
    Move getKingCastleMove(Color c, CastleRight right) const {
        if (right == CastleRight::KING_SIDE) return forRight(c,true).kingMove;
        if (right == CastleRight::QUEEN_SIDE) return forRight(c,false).kingMove;
        return Move{};
    }
    Move getRookCastleMove(Color c, CastleRight right) const {
        if (right == CastleRight::KING_SIDE) return forRight(c,true).rookMove;
        if (right == CastleRight::QUEEN_SIDE) return forRight(c,false).rookMove;
        return Move{};
    }
    bool isCastleMove(Move m) const { return findKingMove(m) >= 0; }
    bool isKingSideCastle(Move m) const { const int i=findKingMove(m); return i==0 || i==2; }
    bool isQueenSideCastle(Move m) const { const int i=findKingMove(m); return i==1 || i==3; }
    bool hasCastleRight(Move m, CastleRight r) const {
        if (r == CastleRight::KING_AND_QUEEN_SIDE) return true;
        const int i=findKingMove(m);
        return (r==CastleRight::KING_SIDE && (i==0 || i==2)) ||
               (r==CastleRight::QUEEN_SIDE && (i==1 || i==3));
    }
    Move getoo(Color c) const { return forRight(c,true).kingMove; }
    Move getooo(Color c) const { return forRight(c,false).kingMove; }
    Move getRookoo(Color c) const { return forRight(c,true).rookMove; }
    Move getRookooo(Color c) const { return forRight(c,false).rookMove; }
    std::vector<int> getooSquares(Color c) const { return forRight(c,true).kingPath; }
    std::vector<int> getoooSquares(Color c) const { return forRight(c,false).kingPath; }
    uint64_t getooSquaresBb(Color c) const { return forRight(c,true).kingPathMask; }
    uint64_t getoooSquaresBb(Color c) const { return forRight(c,false).kingPathMask; }
    uint64_t getooAllSquaresBb(Color c) const { return forRight(c,true).emptyMask; }
    uint64_t getoooAllSquaresBb(Color c) const { return forRight(c,false).emptyMask; }
    Move getWhiteoo() const { return spec(0).kingMove; }
    Move getWhiteooo() const { return spec(1).kingMove; }
    Move getBlackoo() const { return spec(2).kingMove; }
    Move getBlackooo() const { return spec(3).kingMove; }
    Move getWhiteRookoo() const { return spec(0).rookMove; }
    Move getWhiteRookooo() const { return spec(1).rookMove; }
    Move getBlackRookoo() const { return spec(2).rookMove; }
    Move getBlackRookooo() const { return spec(3).rookMove; }
    void setWhiteoo(Move m) { spec(0).kingMove=m; spec(0).enabled=m.valid()&&spec(0).rookMove.valid(); }
    void setWhiteooo(Move m) { spec(1).kingMove=m; spec(1).enabled=m.valid()&&spec(1).rookMove.valid(); }
    void setBlackoo(Move m) { spec(2).kingMove=m; spec(2).enabled=m.valid()&&spec(2).rookMove.valid(); }
    void setBlackooo(Move m) { spec(3).kingMove=m; spec(3).enabled=m.valid()&&spec(3).rookMove.valid(); }
    void setWhiteRookoo(Move m) { spec(0).rookMove=m; spec(0).enabled=m.valid()&&spec(0).kingMove.valid(); }
    void setWhiteRookooo(Move m) { spec(1).rookMove=m; spec(1).enabled=m.valid()&&spec(1).kingMove.valid(); }
    void setBlackRookoo(Move m) { spec(2).rookMove=m; spec(2).enabled=m.valid()&&spec(2).kingMove.valid(); }
    void setBlackRookooo(Move m) { spec(3).rookMove=m; spec(3).enabled=m.valid()&&spec(3).kingMove.valid(); }
    std::vector<int> getWhiteooSquares() const { return spec(0).kingPath; }
    std::vector<int> getWhiteoooSquares() const { return spec(1).kingPath; }
    std::vector<int> getBlackooSquares() const { return spec(2).kingPath; }
    std::vector<int> getBlackoooSquares() const { return spec(3).kingPath; }
    void setWhiteooSquares(std::vector<int> v) { spec(0).kingPath=std::move(v); }
    void setWhiteoooSquares(std::vector<int> v) { spec(1).kingPath=std::move(v); }
    void setBlackooSquares(std::vector<int> v) { spec(2).kingPath=std::move(v); }
    void setBlackoooSquares(std::vector<int> v) { spec(3).kingPath=std::move(v); }
    uint64_t getWhiteooSquaresBb() const { return spec(0).kingPathMask; }
    uint64_t getWhiteoooSquaresBb() const { return spec(1).kingPathMask; }
    uint64_t getBlackooSquaresBb() const { return spec(2).kingPathMask; }
    uint64_t getBlackoooSquaresBb() const { return spec(3).kingPathMask; }
    void setWhiteooSquaresBb(uint64_t v) { spec(0).kingPathMask=v; }
    void setWhiteoooSquaresBb(uint64_t v) { spec(1).kingPathMask=v; }
    void setBlackooSquaresBb(uint64_t v) { spec(2).kingPathMask=v; }
    void setBlackoooSquaresBb(uint64_t v) { spec(3).kingPathMask=v; }
    uint64_t getWhiteooAllSquaresBb() const { return spec(0).emptyMask; }
    uint64_t getWhiteoooAllSquaresBb() const { return spec(1).emptyMask; }
    uint64_t getBlackooAllSquaresBb() const { return spec(2).emptyMask; }
    uint64_t getBlackoooAllSquaresBb() const { return spec(3).emptyMask; }
    void setWhiteooAllSquaresBb(uint64_t v) { spec(0).emptyMask=v; }
    void setWhiteoooAllSquaresBb(uint64_t v) { spec(1).emptyMask=v; }
    void setBlackooAllSquaresBb(uint64_t v) { spec(2).emptyMask=v; }
    void setBlackoooAllSquaresBb(uint64_t v) { spec(3).emptyMask=v; }
    void setStartFEN(const std::string& fen) { startFEN=fen; }
    const std::string& getStartFEN() const { return startFEN; }
};

class AccumulatorDiff;
struct AppliedMove { Move move{}; Undo undo{}; bool nullMove = false; };

class Board {
public:
    std::array<Piece,64> squares{};
    Color side = WHITE;
    uint8_t castle = 15; // WK WQ BK BQ
    int ep = -1, epTarget = -1, halfmove = 0, fullmove = 1;
    uint64_t hash = 0;
    std::vector<uint64_t> hashes;
    std::vector<struct AppliedMove> backup;
    BoardContext context{};
    bool updateHistory = true;
    bool enableEvents = true; // Java API compatibility; this native core has no GUI event bus.

    Board();
    explicit Board(const BoardContext& gameContext, bool keepHistory = true);
    Color getSideToMove() const { return side; }
    void setSideToMove(Color c) { side = c; }
    int getEnPassant() const { return ep; }
    void setEnPassant(int square) { ep = square; }
    int getEnPassantTarget() const { return epTarget; }
    void setEnPassantTarget(int square) { epTarget = square; }
    int getMoveCounter() const { return fullmove; }
    void setMoveCounter(int value) { fullmove = value; }
    int getHalfMoveCounter() const { return halfmove; }
    void setHalfMoveCounter(int value) { halfmove = value; }
    CastleRight getCastleRight(Color c) const {
        const uint8_t mask = c == WHITE ? 3 : 12;
        const int rights = (castle & mask) >> (c == WHITE ? 0 : 2);
        return static_cast<CastleRight>(rights);
    }
    std::array<CastleRight,2> getCastleRight() const { return {getCastleRight(WHITE),getCastleRight(BLACK)}; }
    void setCastleRight(Color c, CastleRight right) {
        const uint8_t mask = c == WHITE ? 3 : 12;
        const int shift = c == WHITE ? 0 : 2;
        castle = uint8_t((castle & ~mask) | ((int(right) & 3) << shift));
    }
    BoardContext& getContext() { return context; }
    const BoardContext& getContext() const { return context; }
    void setContext(const BoardContext& value) { context = value; }
    void clear();
    void setPiece(Piece piece, int square);
    void unsetPiece(Piece piece, int square);
    bool hasPiece(Piece piece, int* locations, size_t count) const;
    bool hasPiece(Piece piece, const std::vector<int>& locations) const { for (int sq : locations) if (pieceAt(sq)==piece) return true; return false; }
    bool setFen(const std::string& fen);
    bool loadFromFen(const std::string& fen) { return setFen(fen); }
    AccumulatorDiff doMove(Move move);
    AccumulatorDiff doMove(const std::string& notation);
    bool doNullMove();
    Move undoMove();
    std::string fen() const;
    std::string getFen(bool includeCounters) const;
    std::string getFen(bool includeCounters, bool onlyOutputEnPassantIfCapturable) const;
    std::string toStringFromWhiteViewPoint() const;
    std::string toStringFromBlackViewPoint() const;
    std::string toStringFromViewPoint(Color viewpoint) const;
    void generatePseudo(std::vector<Move>& out, bool capturesOnly = false) const;
    void generateLegal(std::vector<Move>& out);
    bool isMoveLegal(Move move) const; // king-safety validation used by search.
    bool isMoveLegal(Move move, bool fullValidation) const; // Java API.
    bool makeMove(Move m, Undo& u);
    void unmakeMove(Move m, const Undo& u);
    bool attacked(int sq, Color by) const;
    bool inCheck(Color c) const;
    int kingSquare(Color c) const;
    bool isDraw();
    bool insufficientMaterial() const;
    uint64_t bitboard() const;
    uint64_t bitboard(Piece p) const;
    uint64_t bitboard(Color c, PieceType t) const;
    uint64_t bitboard(PieceType t) const;
    uint64_t bitboard(Color c) const;
    uint64_t getBitboard() const { return bitboard(); }
    uint64_t getBitboard(Piece p) const { return bitboard(p); }
    uint64_t getBitboard(Color c, PieceType t) const { return bitboard(c,t); }
    uint64_t getBitboard(PieceType t) const { return bitboard(t); }
    uint64_t getBitboard(Color c) const { return bitboard(c); }
    Piece getPiece(int sq) const { return pieceAt(sq); }
    int getFistPieceLocation(Piece p) const { return firstPieceLocation(p); }
    std::array<uint64_t,2> sideBitboards() const;
    std::vector<int> pieceLocations(Piece p) const;
    std::vector<int> getPieceLocation(Piece p) const { return pieceLocations(p); }
    int firstPieceLocation(Piece p) const;
    int getFirstPieceLocation(Piece p) const { return firstPieceLocation(p); }
    Piece pieceAt(int sq) const { return (sq >= 0 && sq < 64) ? squares[size_t(sq)] : EMPTY; }
    uint64_t squareAttackedBy(int sq, Color by) const;
    uint64_t squareAttackedBy(int sq, Color by, uint64_t occupancy) const;
    uint64_t squareAttackedByPieceType(int sq, Color by, PieceType type) const;
    uint64_t squareAttackedByPieceType(int sq, Color by, PieceType type, uint64_t occupancy) const;
    bool squareListAttacked(const std::vector<int>& list, Color by) const;
    bool isCheck() const { return inCheck(side); }
    bool isMated();
    bool isStalemate();
    bool isStaleMate() { return isStalemate(); }
    bool isInsufficientMaterial() const { return insufficientMaterial(); }
    bool isRepetition(int n = 3) const { return repetition(n); }
    bool isQuietMove(Move m) const { return isQuiet(m); }
    bool isPromotion(Move m) const { return m.promo != 0; }
    bool isCaptureMove(Move m) const { return isCapture(m); }
    bool isSquareAttackedBy(const std::vector<int>& squares, Color by) const { return squareListAttacked(squares,by); }
    std::vector<uint64_t> getHistory() const { return hashes; }
    void setHistory(const std::vector<uint64_t>& value) { hashes=value; }
    const std::vector<AppliedMove>& getBackup() const { return backup; }
    std::array<uint64_t,2> getBbSide() const { return sideBitboards(); }
    std::string positionId() const;
    std::array<Piece,64> boardToArray() const { return squares; }
    bool equals(const Board& other) const;
    bool operator==(const Board& other) const { return equals(other); }
    bool operator!=(const Board& other) const { return !equals(other); }
    bool strictEquals(const Board& other) const;
    uint32_t hashCode() const { return static_cast<uint32_t>(hash); }
    Board clone() const { return *this; }
    bool isEnableEvents() const { return enableEvents; }
    void setEnableEvents(bool enabled) { enableEvents=enabled; }
    uint64_t getZobristKey() const { return hash; }
    uint64_t getIncrementalHashKey() const { return hash; }
    void setIncrementalHashKey(uint64_t value) { hash = value; }
    std::string getFen() const { return fen(); }
    std::string getPositionId() const { return positionId(); }
    std::vector<Move> legalMoves() { std::vector<Move> m; generateLegal(m); return m; }
    std::vector<Move> pseudoLegalMoves() { std::vector<Move> m; generatePseudo(m,false); return m; }
    std::vector<Move> pseudoLegalCaptures() { std::vector<Move> m; generatePseudo(m,true); return m; }
    bool isKingAttacked() const { return inCheck(side); }
    bool isAttackedBy(Move move) const;
    bool attacksKing(Move move) const { return givesCheck(move); }
    bool isMovePseudoLegal(Move move) const;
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
    Move rootBestMove_{};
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
