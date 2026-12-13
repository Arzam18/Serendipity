#include "chess_api.hpp"
#include "move_list.hpp"
#include <algorithm>
#include <sstream>

namespace serendipity {
namespace {
constexpr int rankOf(int sq) { return sq >> 3; }
constexpr int fileOf(int sq) { return sq & 7; }
uint64_t sliding(int square, uint64_t occupied, const int dirs[][2], int count) {
    if (square < 0 || square >= 64) return 0;
    uint64_t result = 0;
    for (int i = 0; i < count; ++i) {
        int f = fileOf(square), r = rankOf(square);
        for (;;) {
            f += dirs[i][0]; r += dirs[i][1];
            if (f < 0 || f > 7 || r < 0 || r > 7) break;
            const int target = r * 8 + f;
            result |= bit(target);
            if (occupied & bit(target)) break;
        }
    }
    return result;
}
void addPromotions(std::vector<Move>& moves, Color side, int from, int to) {
    const bool promotes = (side == WHITE && rankOf(to) == 7) || (side == BLACK && rankOf(to) == 0);
    if (!promotes) { moves.push_back({uint8_t(from), uint8_t(to), 0}); return; }
    // Match Java MoveGenerator order: queen, rook, bishop, knight.
    for (int promo : {4,3,2,1}) moves.push_back({uint8_t(from), uint8_t(to), uint8_t(promo)});
}
void generatePieceMoves(Board& board, std::vector<Move>& moves, PieceType type, uint64_t mask) {
    const Color side = board.side;
    const uint64_t pieces = board.bitboard(side, type);
    uint64_t remaining = pieces;
    while (remaining) {
        const int from = Bitboard::bitScanForward(remaining);
        remaining = Bitboard::extractLsb(remaining);
        uint64_t attacks = 0;
        switch (type) {
            case KNIGHT: attacks = Attacks::getKnightAttacks(from, mask); break;
            case BISHOP: attacks = Attacks::getBishopAttacks(board.bitboard(), from) & mask; break;
            case ROOK: attacks = Attacks::getRookAttacks(board.bitboard(), from) & mask; break;
            case QUEEN: attacks = Attacks::getQueenAttacks(board.bitboard(), from) & mask; break;
            case KING: attacks = Attacks::getKingAttacks(from, mask); break;
            default: break;
        }
        while (attacks) {
            const int to = Bitboard::bitScanForward(attacks);
            attacks = Bitboard::extractLsb(attacks);
            moves.push_back({uint8_t(from), uint8_t(to), 0});
        }
    }
}
}

uint64_t Attacks::shift(uint64_t bb, Direction direction) {
    constexpr uint64_t fileA = 0x0101010101010101ULL;
    constexpr uint64_t fileH = 0x8080808080808080ULL;
    switch (direction) {
        case Direction::NORTH: return bb << 8;
        case Direction::SOUTH: return bb >> 8;
        case Direction::EAST: return (bb & ~fileH) << 1;
        case Direction::WEST: return (bb & ~fileA) >> 1;
        case Direction::NORTHEAST: return (bb & ~fileH) << 9;
        case Direction::NORTHWEST: return (bb & ~fileA) << 7;
        case Direction::SOUTHEAST: return (bb & ~fileH) >> 7;
        case Direction::SOUTHWEST: return (bb & ~fileA) >> 9;
    }
    return bb;
}
int Attacks::shift(int square, Direction direction) {
    if (square < 0 || square >= 64) return -1;
    uint64_t bb = shift(bit(square), direction);
    return bb ? Bitboard::bitScanForward(bb) : -1;
}
uint64_t Attacks::getPawnAttacks(Color side, uint64_t pawns) {
    return side == WHITE ? shift(pawns, Direction::NORTHEAST) | shift(pawns, Direction::NORTHWEST)
                         : shift(pawns, Direction::SOUTHEAST) | shift(pawns, Direction::SOUTHWEST);
}
uint64_t Attacks::getPawnCaptures(Color side, uint64_t pawns, uint64_t occupied, int enPassantTarget) {
    // Java receives the square occupied by the pawn that advanced two squares.
    // The actual en-passant destination is one rank ahead for White, one behind for Black.
    if (enPassantTarget >= 0 && enPassantTarget < 64) {
        const int landing = enPassantTarget + (side == WHITE ? 8 : -8);
        if (landing >= 0 && landing < 64) occupied |= bit(landing);
    }
    return getPawnAttacks(side, pawns) & occupied;
}
uint64_t Attacks::getPawnMoves(Color side, uint64_t pawns, uint64_t occupied) {
    const uint64_t one = shift(pawns, side == WHITE ? Direction::NORTH : Direction::SOUTH) & ~occupied;
    const uint64_t doublePushTargetRank = side == WHITE ? 0x00000000FF000000ULL : 0x0000FF0000000000ULL;
    const uint64_t two = shift(one, side == WHITE ? Direction::NORTH : Direction::SOUTH) & doublePushTargetRank & ~occupied;
    return one | two;
}
uint64_t Attacks::getKnightAttacks(int sq, uint64_t mask) {
    if (sq < 0 || sq >= 64) return 0;
    const int df[] = {1,2,2,1,-1,-2,-2,-1};
    const int dr[] = {2,1,-1,-2,-2,-1,1,2};
    uint64_t result = 0;
    for (int i=0;i<8;++i) { int f=fileOf(sq)+df[i], r=rankOf(sq)+dr[i]; if(f>=0&&f<8&&r>=0&&r<8) result |= bit(r*8+f); }
    return result & mask;
}
uint64_t Attacks::getBishopAttacks(uint64_t occupied, int sq) {
    static constexpr int dirs[4][2]={{1,1},{-1,1},{1,-1},{-1,-1}};
    return sliding(sq, occupied, dirs, 4);
}
uint64_t Attacks::getRookAttacks(uint64_t occupied, int sq) {
    static constexpr int dirs[4][2]={{0,1},{0,-1},{1,0},{-1,0}};
    return sliding(sq, occupied, dirs, 4);
}
uint64_t Attacks::getQueenAttacks(uint64_t occupied, int sq) { return getBishopAttacks(occupied,sq)|getRookAttacks(occupied,sq); }
uint64_t Attacks::getKingAttacks(int sq, uint64_t mask) {
    if (sq < 0 || sq >= 64) return 0;
    uint64_t result=0;
    for(int df=-1;df<=1;++df) for(int dr=-1;dr<=1;++dr) if(df||dr) {
        int f=fileOf(sq)+df, r=rankOf(sq)+dr;
        if(f>=0&&f<8&&r>=0&&r<8) result|=bit(r*8+f);
    }
    return result & mask;
}

int Bitboard::bitScanForward(uint64_t bb) { return bb ? __builtin_ctzll(bb) : 64; }
int Bitboard::bitScanReverse(uint64_t bb) { return bb ? 63-__builtin_clzll(bb) : -1; }
uint64_t Bitboard::bitsBetween(uint64_t bb, int sq1, int sq2) {
    if (sq1 < 0 || sq1 >= 64 || sq2 < 0 || sq2 >= 64) return 0;
    // Preserve the exact bit interval used by Java's precomputed bbTable.
    const uint64_t a = uint64_t(1) << sq2;
    const uint64_t b = a - (uint64_t(1) << sq1);
    return (a | b) & bb;
}
std::vector<int> Bitboard::bbToSquareList(uint64_t bb) {
    std::vector<int> result;
    while (bb) { const int sq=bitScanForward(bb); bb=extractLsb(bb); result.push_back(sq); }
    return result;
}
std::array<uint64_t,8> Bitboard::getRankbb() {
    std::array<uint64_t,8> result{}; for(int i=0;i<8;++i) result[size_t(i)]=0xFFULL<<(8*i); return result;
}
std::array<uint64_t,8> Bitboard::getFilebb() {
    std::array<uint64_t,8> result{}; for(int i=0;i<8;++i) result[size_t(i)]=0x0101010101010101ULL<<i; return result;
}
uint64_t Bitboard::getRankbb(int sq) { return (sq>=0&&sq<64)?getRankbb()[size_t(rankOf(sq))]:0; }
uint64_t Bitboard::getFilebb(int sq) { return (sq>=0&&sq<64)?getFilebb()[size_t(fileOf(sq))]:0; }
std::string Bitboard::bitboardToString(uint64_t bb) {
    std::string out; out.reserve(72);
    for(int i=0;i<64;++i) { out += (bb & bit(i)) ? '1' : '0'; if((i+1)%8==0) out+='\n'; }
    return out;
}

void MoveGenerator::generatePawnCaptures(Board& board, std::vector<Move>& moves) {
    const Color side=board.side; uint64_t pawns=board.bitboard(side,PAWN);
    const uint64_t occupied=board.bitboard();
    while(pawns) {
        int from=Bitboard::bitScanForward(pawns); pawns=Bitboard::extractLsb(pawns);
        uint64_t targets=Attacks::getPawnCaptures(side,bit(from),occupied,board.epTarget) & ~board.bitboard(side);
        while(targets) { int to=Bitboard::bitScanForward(targets); targets=Bitboard::extractLsb(targets); addPromotions(moves,side,from,to); }
    }
}
void MoveGenerator::generatePawnMoves(Board& board, std::vector<Move>& moves) {
    const Color side=board.side; uint64_t pawns=board.bitboard(side,PAWN); const uint64_t occupied=board.bitboard();
    while(pawns) {
        int from=Bitboard::bitScanForward(pawns); pawns=Bitboard::extractLsb(pawns);
        uint64_t targets=Attacks::getPawnMoves(side,bit(from),occupied);
        while(targets) { int to=Bitboard::bitScanForward(targets); targets=Bitboard::extractLsb(targets); addPromotions(moves,side,from,to); }
    }
}
void MoveGenerator::generateKnightMoves(Board& b,std::vector<Move>& m,uint64_t mask){generatePieceMoves(b,m,KNIGHT,mask);}
void MoveGenerator::generateKnightMoves(Board& b,std::vector<Move>& m){generateKnightMoves(b,m,~b.bitboard(b.side));}
void MoveGenerator::generateBishopMoves(Board& b,std::vector<Move>& m,uint64_t mask){generatePieceMoves(b,m,BISHOP,mask);}
void MoveGenerator::generateBishopMoves(Board& b,std::vector<Move>& m){generateBishopMoves(b,m,~b.bitboard(b.side));}
void MoveGenerator::generateRookMoves(Board& b,std::vector<Move>& m,uint64_t mask){generatePieceMoves(b,m,ROOK,mask);}
void MoveGenerator::generateRookMoves(Board& b,std::vector<Move>& m){generateRookMoves(b,m,~b.bitboard(b.side));}
void MoveGenerator::generateQueenMoves(Board& b,std::vector<Move>& m,uint64_t mask){generatePieceMoves(b,m,QUEEN,mask);}
void MoveGenerator::generateQueenMoves(Board& b,std::vector<Move>& m){generateQueenMoves(b,m,~b.bitboard(b.side));}
void MoveGenerator::generateKingMoves(Board& b,std::vector<Move>& m,uint64_t mask){generatePieceMoves(b,m,KING,mask);}
void MoveGenerator::generateKingMoves(Board& b,std::vector<Move>& m){generateKingMoves(b,m,~b.bitboard(b.side));}
void MoveGenerator::generateCastleMoves(Board& b,std::vector<Move>& moves) {
    const uint64_t occupied=b.bitboard();
    for(int idx=0;idx<4;++idx) {
        if((idx<2?WHITE:BLACK)!=b.side || !(b.castle&(1u<<idx))) continue;
        const CastleSpec& s=b.context.spec(idx);
        if(!s.enabled || b.squares[s.kingMove.from]!=makePiece(b.side,KING) || b.squares[s.rookMove.from]!=makePiece(b.side,ROOK)) continue;
        if((occupied&s.emptyMask)!=0 || b.attacked(s.kingMove.from,opposite(b.side)) || b.squareListAttacked(s.kingPath,opposite(b.side))) continue;
        moves.push_back(s.kingMove);
    }
}
void MoveGenerator::generatePseudoLegalMoves(Board& b,std::vector<Move>& moves) {
    generatePawnCaptures(b,moves); generatePawnMoves(b,moves); generateKnightMoves(b,moves);
    generateBishopMoves(b,moves); generateRookMoves(b,moves); generateQueenMoves(b,moves); generateKingMoves(b,moves); generateCastleMoves(b,moves);
}
void MoveGenerator::generatePseudoLegalCaptures(Board& b,std::vector<Move>& moves) {
    generatePawnCaptures(b,moves); const uint64_t enemy=b.bitboard(opposite(b.side));
    generateKnightMoves(b,moves,enemy); generateBishopMoves(b,moves,enemy); generateRookMoves(b,moves,enemy);
    generateQueenMoves(b,moves,enemy); generateKingMoves(b,moves,enemy);
}
void MoveGenerator::generateLegalMoves(Board& b,std::vector<Move>& moves) { b.generateLegal(moves); }

void AccumulatorDiff::addPiece(Piece piece,int square) {
    if(addedCount_>=2) throw std::length_error("AccumulatorDiff supports at most two added features");
    added_[size_t(addedCount_++)]={piece,square};
}
void AccumulatorDiff::removePiece(Piece piece,int square) {
    if(removedCount_>=2) throw std::length_error("AccumulatorDiff supports at most two removed features");
    removed_[size_t(removedCount_++)]={piece,square};
}
const AccumulatorDiff::DiffInfo& AccumulatorDiff::getAdded(int index) const {
    if(index<0||index>=addedCount_) throw std::out_of_range("AccumulatorDiff added index");
    return added_[size_t(index)];
}
const AccumulatorDiff::DiffInfo& AccumulatorDiff::getRemoved(int index) const {
    if(index<0||index>=removedCount_) throw std::out_of_range("AccumulatorDiff removed index");
    return removed_[size_t(index)];
}

AccumulatorDiff Board::doMove(Move move) {
    std::vector<Move> pseudo;
    generatePseudo(pseudo, false);
    if (std::find(pseudo.begin(), pseudo.end(), move) == pseudo.end() || !isMoveLegal(move))
        throw std::invalid_argument("Illegal or non-pseudo-legal move");
    const auto before = squares;
    Undo undo;
    if (!makeMove(move, undo)) throw std::runtime_error("Unable to apply move");
    backup.push_back(AppliedMove{move, undo, false});
    AccumulatorDiff diff;
    for (int sq=0; sq<64; ++sq) {
        const Piece oldPiece = before[size_t(sq)];
        const Piece newPiece = squares[size_t(sq)];
        if (oldPiece == newPiece) continue;
        if (oldPiece != EMPTY) diff.removePiece(oldPiece, sq);
        if (newPiece != EMPTY) diff.addPiece(newPiece, sq);
    }
    return diff;
}

AccumulatorDiff Board::doMove(const std::string& notation) {
    std::vector<Move> legal;
    generateLegal(legal);
    for (Move candidate : legal)
        if (Board::moveToUci(candidate) == notation) return doMove(candidate);
    const Move sanMove = MoveList::decodeSan(*this, notation, true);
    return doMove(sanMove);
}

bool Board::doNullMove() {
    Undo undo;
    if (!makeNullMove(undo)) return false;
    backup.push_back(AppliedMove{Move{255,255,0}, undo, true});
    return true;
}

Move Board::undoMove() {
    if (backup.empty()) return Move{255,255,0};
    const AppliedMove last = backup.back();
    backup.pop_back();
    if (last.nullMove) unmakeNullMove(last.undo);
    else unmakeMove(last.move, last.undo);
    return last.move;
}

void MoveBackup::makeBackup(const Board& board,Move move) {
    snapshot_=board; snapshotValid_=true; move_=move; side_=board.side;
    ep_=board.ep; epTarget_=board.epTarget; fullmove_=board.fullmove; halfmove_=board.halfmove;
    castleRights_={board.getCastleRight(WHITE),board.getCastleRight(BLACK)};
    hash_=board.hash; capturedSquare_=move.to<64?int(move.to):-1;
    capturedPiece_=move.to<64?board.squares[move.to]:EMPTY;
    movingPiece_=move.from<64?board.squares[move.from]:EMPTY;
    castleMove_=false; enPassantMove_=false; rookMove_=Move{};
    if (movingPiece_!=EMPTY && typeOf(movingPiece_)==KING) {
        const int index=board.context.findKingMove(move);
        if(index>=0) { castleMove_=true; rookMove_=board.context.spec(index).rookMove; }
    }
    enPassantMove_=movingPiece_!=EMPTY && typeOf(movingPiece_)==PAWN && move.to==board.ep && capturedPiece_==EMPTY;
    if(enPassantMove_) capturedSquare_=board.epTarget;
    valid_=true;
}
void MoveBackup::restore(Board& board) const {
    if(!valid_) throw std::logic_error("MoveBackup has no saved position");
    if(snapshotValid_) { board=snapshot_; return; }
    if(move_.from<64 && move_.to<64) {
        if(castleMove_ && rookMove_.from<64 && rookMove_.to<64) {
            board.squares[rookMove_.to]=EMPTY; board.squares[rookMove_.from]=makePiece(side_,ROOK);
        }
        board.squares[move_.to]=EMPTY;
        board.squares[move_.from]=movingPiece_;
        if(capturedPiece_!=EMPTY && capturedSquare_>=0 && capturedSquare_<64)
            board.squares[size_t(capturedSquare_)]=capturedPiece_;
    }
    board.side=side_; board.ep=ep_; board.epTarget=epTarget_; board.fullmove=fullmove_; board.halfmove=halfmove_;
    board.setCastleRight(WHITE,castleRights_[0]); board.setCastleRight(BLACK,castleRights_[1]); board.hash=hash_;
}

} // namespace serendipity
