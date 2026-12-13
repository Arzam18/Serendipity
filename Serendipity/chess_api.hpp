#pragma once
#include "engine.hpp"
#include <array>
#include <stdexcept>
#include <string>
#include <vector>

namespace serendipity {

// Java Chess.Attacks API, using integer square indices (a1=0 ... h8=63).
enum class Direction { NORTH, SOUTH, EAST, WEST, NORTHEAST, NORTHWEST, SOUTHEAST, SOUTHWEST };
class Attacks {
public:
    static uint64_t shift(uint64_t bb, Direction direction);
    static int shift(int square, Direction direction);
    static uint64_t getPawnAttacks(Color side, uint64_t pawnBB);
    static uint64_t getPawnCaptures(Color side, uint64_t pawnBB, uint64_t occupied, int enPassantTarget = -1);
    static uint64_t getPawnMoves(Color side, uint64_t pawnBB, uint64_t occupied);
    static uint64_t getKnightAttacks(int square, uint64_t mask = ~uint64_t(0));
    static uint64_t getBishopAttacks(uint64_t occupied, int square);
    static uint64_t getRookAttacks(uint64_t occupied, int square);
    static uint64_t getQueenAttacks(uint64_t occupied, int square);
    static uint64_t getKingAttacks(int square, uint64_t mask = ~uint64_t(0));
};

class Bitboard {
public:
    static constexpr uint64_t lightSquares = 0x55AA55AA55AA55AAULL;
    static constexpr uint64_t darkSquares = 0xAA55AA55AA55AA55ULL;
    static int bitScanForward(uint64_t bb);
    static int bitScanReverse(uint64_t bb);
    static uint64_t bitsBetween(uint64_t bb, int sq1, int sq2);
    static uint64_t extractLsb(uint64_t bb) { return bb & (bb - 1); }
    static bool hasOnly1Bit(uint64_t bb) { return bb != 0 && (bb & (bb - 1)) == 0; }
    static uint64_t getBbtable(int sq) { return (sq >= 0 && sq < 64) ? bit(sq) : 0; }
    static std::vector<int> bbToSquareList(uint64_t bb);
    static std::array<uint64_t,8> getRankbb();
    static std::array<uint64_t,8> getFilebb();
    static uint64_t getRankbb(int sq);
    static uint64_t getFilebb(int sq);
    static std::string bitboardToString(uint64_t bb);
};

class MoveGenerator {
public:
    static void generatePawnCaptures(Board& board, std::vector<Move>& moves);
    static void generatePawnMoves(Board& board, std::vector<Move>& moves);
    static void generateKnightMoves(Board& board, std::vector<Move>& moves, uint64_t mask);
    static void generateKnightMoves(Board& board, std::vector<Move>& moves);
    static void generateBishopMoves(Board& board, std::vector<Move>& moves, uint64_t mask);
    static void generateBishopMoves(Board& board, std::vector<Move>& moves);
    static void generateRookMoves(Board& board, std::vector<Move>& moves, uint64_t mask);
    static void generateRookMoves(Board& board, std::vector<Move>& moves);
    static void generateQueenMoves(Board& board, std::vector<Move>& moves, uint64_t mask);
    static void generateQueenMoves(Board& board, std::vector<Move>& moves);
    static void generateKingMoves(Board& board, std::vector<Move>& moves, uint64_t mask);
    static void generateKingMoves(Board& board, std::vector<Move>& moves);
    static void generateCastleMoves(Board& board, std::vector<Move>& moves);
    static void generatePseudoLegalMoves(Board& board, std::vector<Move>& moves);
    static void generatePseudoLegalCaptures(Board& board, std::vector<Move>& moves);
    static void generateLegalMoves(Board& board, std::vector<Move>& moves);
};

class AccumulatorDiff {
public:
    struct DiffInfo { Piece piece = EMPTY; int square = -1; };
    void addPiece(Piece piece, int square);
    void removePiece(Piece piece, int square);
    int getAddedCount() const { return addedCount_; }
    int getRemovedCount() const { return removedCount_; }
    const DiffInfo& getAdded(int index) const;
    const DiffInfo& getRemoved(int index) const;
private:
    std::array<DiffInfo,2> added_{};
    std::array<DiffInfo,2> removed_{};
    int addedCount_ = 0;
    int removedCount_ = 0;
};

// A value snapshot counterpart to Java MoveBackup. It preserves every board
// field, custom BoardContext and repetition history, then restores atomically.
class MoveBackup {
public:
    MoveBackup() = default;
    MoveBackup(const Board& board, Move move) { makeBackup(board, move); }
    void makeBackup(const Board& board, Move move);
    void restore(Board& board) const;
    Color getSideToMove() const { return side_; }
    void setSideToMove(Color value) { side_=value; }
    int getEnPassantTarget() const { return epTarget_; }
    void setEnPassantTarget(int value) { epTarget_=value; }
    int getEnPassant() const { return ep_; }
    void setEnPassant(int value) { ep_=value; }
    int getMoveCounter() const { return fullmove_; }
    void setMoveCounter(int value) { fullmove_=value; }
    int getHalfMoveCounter() const { return halfmove_; }
    void setHalfMoveCounter(int value) { halfmove_=value; }
    Move getMove() const { return move_; }
    void setMove(Move value) { move_=value; }
    Move getRookCastleMove() const { return rookMove_; }
    void setRookCastleMove(Move value) { rookMove_=value; }
    const std::array<CastleRight,2>& getCastleRight() const { return castleRights_; }
    void setCastleRight(Color side, CastleRight right) { castleRights_[size_t(side)]=right; }
    Piece getCapturedPiece() const { return capturedPiece_; }
    void setCapturedPiece(Piece value) { capturedPiece_=value; }
    int getCapturedSquare() const { return capturedSquare_; }
    void setCapturedSquare(int value) { capturedSquare_=value; }
    Piece getMovingPiece() const { return movingPiece_; }
    void setMovingPiece(Piece value) { movingPiece_=value; }
    bool isCastleMove() const { return castleMove_; }
    void setCastleMove(bool value) { castleMove_=value; }
    bool isEnPassantMove() const { return enPassantMove_; }
    void setEnPassantMove(bool value) { enPassantMove_=value; }
    uint64_t getIncrementalHashKey() const { return hash_; }
    void setIncrementalHashKey(uint64_t value) { hash_=value; }
    bool valid() const { return valid_; }
private:
    Board snapshot_{};
    Move move_{};
    Move rookMove_{};
    Color side_=WHITE;
    int epTarget_=-1, ep_=-1, fullmove_=1, halfmove_=0, capturedSquare_=-1;
    std::array<CastleRight,2> castleRights_{CastleRight::NONE,CastleRight::NONE};
    Piece capturedPiece_=EMPTY, movingPiece_=EMPTY;
    bool castleMove_=false, enPassantMove_=false;
    uint64_t hash_=0;
    bool snapshotValid_=false, valid_=false;
};

} // namespace serendipity
