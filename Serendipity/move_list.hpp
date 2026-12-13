#pragma once
#include "engine.hpp"
#include <stdexcept>

namespace serendipity {
class MoveConversionError : public std::runtime_error {
public: using std::runtime_error::runtime_error;
};

// C++ equivalent of the original Java MoveList collection. The board and
// coordinate conventions are identical (a1 == 0, h8 == 63).
class MoveList {
public:
    explicit MoveList(std::string initialFen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    explicit MoveList(const MoveList& other);
    static MoveList createMoveListFrom(const MoveList& source, int finalIndex);

    const std::string& getStartFen() const { return startFen_; }
    int getIndex() const { return index_; }
    void setIndex(int index) { index_=index; }
    int getParent() const { return parent_; }
    void setParent(int parent) { parent_=parent; }
    std::size_t size() const { return moves_.size(); }
    bool empty() const { return moves_.empty(); }
    const std::vector<Move>& moves() const { return moves_; }
    Move at(std::size_t index) const;
    Move get(std::size_t index) const { return at(index); }
    Move set(std::size_t index, Move move);
    bool contains(Move move) const;
    int indexOf(Move move) const;
    bool add(Move move);
    void insert(std::size_t index, Move move);
    bool remove(Move move);
    Move removeAt(std::size_t index);
    void clear();
    bool addAll(const std::vector<Move>& moves);
    bool addAll(std::size_t index, const std::vector<Move>& moves);
    Move removeFirst() { return removeAt(0); }
    Move removeLast() { return removeAt(moves_.size()-1); }

    std::string toSan() const;
    std::string toSanWithMoveNumbers() const;
    std::string toFan() const;
    std::string toFanWithMoveNumbers() const;
    std::vector<std::string> toSanArray() const;
    std::vector<std::string> toFanArray() const;
    void loadFromText(const std::string& coordinateMoves);
    void addSanMove(const std::string& san, bool replay=false, bool fullValidation=true);
    void loadFromSan(const std::string& sanText);
    static Move decodeSan(const Board& board, const std::string& san, bool fullValidation=true);
    static bool isNullMoveValue(Move move) { return move.from==255 && move.to==255; }
    std::string getFen(int atMoveIndex, bool includeCounters=true) const;
    std::string getFen() const;
    std::string toString() const;
    int32_t hashCode() const;
    bool operator==(const MoveList& other) const { return moves_==other.moves_; }
    bool operator!=(const MoveList& other) const { return !(*this==other); }

private:
    std::string startFen_;
    std::vector<Move> moves_;
    int parent_=0, index_=0;
    mutable bool dirty_=true;
    mutable std::vector<std::string> sanCache_, fanCache_;
    static constexpr Move nullMove() { return Move{255,255,0}; }
    static bool isNullMove(Move move) { return move.from==255 && move.to==255; }
    static std::string encode(const Board& board, Move move, bool figurine);
    static std::string stripSanDecoration(std::string san);
    Board replayTo(std::size_t count) const;
};

// Apply coordinate notation or SAN to a live board. Used by UCI `position ... moves`.
bool applyMoveNotation(Board& board, const std::string& notation);
}
