#include "engine.hpp"
#include "move_list.hpp"
#include "chess_api.hpp"
#include <sstream>
#include <cctype>
#include <cmath>
#include <cstring>

namespace serendipity {
namespace {
struct Zobrist {
    std::array<uint64_t, 2000> keys{};
    Zobrist() {
        // Exact port of Board.XorShiftRandom with RANDOM_SEED=49109794719L.
        uint64_t seed = 49109794719ULL;
        for (uint64_t& value : keys) {
            seed ^= seed >> 12;
            seed ^= seed << 25;
            seed ^= seed >> 27;
            value = seed * 0x2545F4914F6CDD1DULL;
        }
    }
};
const Zobrist Z{};

char pieceChar(Piece p) {
    static const char chars[] = ".PNBRQKpnbrqk";
    return chars[int(p)];
}
Piece charPiece(char c) {
    switch(c) {
        case 'P': return WP; case 'N': return WN; case 'B': return WB; case 'R': return WR; case 'Q': return WQ; case 'K': return WK;
        case 'p': return BP; case 'n': return BN; case 'b': return BB; case 'r': return BR; case 'q': return BQ; case 'k': return BK;
        default: return EMPTY;
    }
}
int promoType(int code) {
    static const int map[] = {0, KNIGHT, BISHOP, ROOK, QUEEN};
    return map[std::clamp(code,0,4)];
}

bool attacksWithOccupancy(const std::array<Piece,64>& pieces, int from, int to, uint64_t occupied) {
    if (from == to || from < 0 || from >= 64 || to < 0 || to >= 64) return false;
    Piece p = pieces[from];
    if (p == EMPTY) return false;
    PieceType t = typeOf(p);
    int fx = from & 7, fy = from >> 3, tx = to & 7, ty = to >> 3;
    int dx = tx - fx, dy = ty - fy;
    if (t == PAWN) return std::abs(dx) == 1 && dy == (colorOf(p) == WHITE ? 1 : -1);
    if (t == KNIGHT) return (std::abs(dx) == 1 && std::abs(dy) == 2) || (std::abs(dx) == 2 && std::abs(dy) == 1);
    if (t == KING) return std::max(std::abs(dx), std::abs(dy)) == 1;
    bool diagonal = std::abs(dx) == std::abs(dy) && dx != 0;
    bool straight = (dx == 0) != (dy == 0);
    if (t == BISHOP && !diagonal) return false;
    if (t == ROOK && !straight) return false;
    if (t == QUEEN && !diagonal && !straight) return false;
    int sx = (dx > 0) - (dx < 0), sy = (dy > 0) - (dy < 0);
    int x = fx + sx, y = fy + sy;
    while (x != tx || y != ty) {
        int sq = y * 8 + x;
        if (occupied & bit(sq)) return false;
        x += sx; y += sy;
    }
    return true;
}

inline uint64_t pieceZobrist(Piece p, int square) {
    return p == EMPTY ? 0ULL : Z.keys[57 * (int(p) - 1) + 13 * square];
}

inline uint64_t sideZobrist(Color side) {
    return Z.keys[3 * int(side) + 500];
}

uint64_t castleZobrist(uint8_t rights) {
    uint64_t value = 0;
    for (Color c : {WHITE, BLACK}) {
        const uint8_t kingSide = c == WHITE ? 1 : 4;
        const uint8_t queenSide = c == WHITE ? 2 : 8;
        const bool k = (rights & kingSide) != 0;
        const bool q = (rights & queenSide) != 0;
        if (k || q) {
            const int rightOrdinal = (k && q) ? 2 : (k ? 0 : 1);
            value ^= Z.keys[3 * rightOrdinal + 300 + 3 * int(c)];
        }
    }
    return value;
}

uint64_t enPassantZobrist(const Board& board) {
    const int ep = board.ep;
    if (ep < 0 || ep >= 64) return 0;
    const int capturedSq = ep + (board.side == WHITE ? -8 : 8);
    if (capturedSq < 0 || capturedSq >= 64 ||
        board.squares[capturedSq] != makePiece(opposite(board.side), PAWN)) return 0;

    uint64_t occupied = 0;
    for (int sq = 0; sq < 64; ++sq)
        if (board.squares[sq] != EMPTY) occupied |= bit(sq);

    for (int from = 0; from < 64; ++from) {
        if (board.squares[from] != makePiece(board.side, PAWN) ||
            !attacksWithOccupancy(board.squares, from, ep, occupied)) continue;
        Board after = board;
        after.squares[from] = EMPTY;
        after.squares[capturedSq] = EMPTY;
        after.squares[ep] = makePiece(board.side, PAWN);
        const int king = after.kingSquare(board.side);
        if (king >= 0 && !after.attacked(king, opposite(board.side)))
            return Z.keys[3 * capturedSq + 400];
    }
    return 0;
}
}

Board::Board() { setFen(context.startFEN); }

Board::Board(const BoardContext& gameContext, bool keepHistory) : context(gameContext), updateHistory(keepHistory) {
    setFen(context.startFEN);
}

bool Board::setFen(const std::string& f) {
    std::istringstream ss(f);
    std::string placement, stm, cr, eps;
    if (!(ss>>placement>>stm>>cr>>eps)) return false;
    int hm=0, fm=1; ss>>hm>>fm;
    squares.fill(EMPTY);
    int rank=7, file=0;
    for(char c:placement) {
        if(c=='/') { if(file!=8) return false; --rank; file=0; continue; }
        if(std::isdigit(static_cast<unsigned char>(c))) { file += c-'0'; continue; }
        Piece p=charPiece(c); if(p==EMPTY||rank<0||file>=8) return false;
        squares[rank*8+file]=p; ++file;
    }
    if(rank!=0 || file!=8) return false;
    if(stm!="w"&&stm!="b") return false;
    side = stm=="w"?WHITE:BLACK;
    castle=0;
    if(cr!="-") { for(char c:cr) { if(c=='K')castle|=1; if(c=='Q')castle|=2; if(c=='k')castle|=4; if(c=='q')castle|=8; } }
    ep=-1; epTarget=-1;
    if(eps!="-") { if(eps.size()!=2 || eps[0]<'a' || eps[0]>'h' || eps[1]<'1' || eps[1]>'8') return false; ep=(eps[1]-'1')*8+(eps[0]-'a'); }
    halfmove=std::max(0,hm); fullmove=std::max(1,fm);
    if (ep >= 0 && enPassantZobrist(*this) != 0) epTarget = ep + (side == WHITE ? -8 : 8);
    hash=computeHash(); hashes.clear(); if (updateHistory) hashes.push_back(hash);
    backup.clear();
    return kingSquare(WHITE)>=0 && kingSquare(BLACK)>=0;
}

std::string Board::fen() const { return getFen(true, false); }

std::string Board::getFen(bool includeCounters) const {
    return getFen(includeCounters, false);
}

std::string Board::getFen(bool includeCounters, bool onlyOutputEnPassantIfCapturable) const {
    std::ostringstream out;
    for (int rank = 7; rank >= 0; --rank) {
        int empty = 0;
        for (int file = 0; file < 8; ++file) {
            const Piece p = squares[size_t(rank * 8 + file)];
            if (p == EMPTY) {
                ++empty;
            } else {
                if (empty) { out << empty; empty = 0; }
                out << pieceChar(p);
            }
        }
        if (empty) out << empty;
        if (rank != 0) out << '/';
    }
    out << (side == WHITE ? " w " : " b ");
    std::string rights;
    if ((castle & 1) && (castle & 2)) rights += "KQ";
    else if (castle & 1) rights += 'K';
    else if (castle & 2) rights += 'Q';
    if ((castle & 4) && (castle & 8)) rights += "kq";
    else if (castle & 4) rights += 'k';
    else if (castle & 8) rights += 'q';
    out << (rights.empty() ? "-" : rights) << ' ';
    if (ep < 0 || ep >= 64 || (onlyOutputEnPassantIfCapturable && epTarget < 0)) {
        out << '-';
    } else {
        out << char('a' + (ep & 7)) << char('1' + (ep >> 3));
    }
    if (includeCounters) out << ' ' << halfmove << ' ' << fullmove;
    return out.str();
}

std::string Board::toStringFromWhiteViewPoint() const { return toStringFromViewPoint(WHITE); }
std::string Board::toStringFromBlackViewPoint() const { return toStringFromViewPoint(BLACK); }
std::string Board::toStringFromViewPoint(Color viewpoint) const {
    std::string out;
    out.reserve(72);
    for (int ri = 0; ri < 8; ++ri) {
        const int rank = viewpoint == WHITE ? 7 - ri : ri;
        for (int fi = 0; fi < 8; ++fi) {
            const int file = viewpoint == WHITE ? fi : 7 - fi;
            out += pieceChar(squares[size_t(rank * 8 + file)]);
        }
        out += '\n';
    }
    return out;
}

int Board::kingSquare(Color c) const {
    Piece k=makePiece(c,KING);
    for(int s=0;s<64;++s) if(squares[s]==k)return s;
    return -1;
}

bool Board::attacked(int sq, Color by) const {
    if(sq<0||sq>=64)return false;
    int f=sq&7, r=sq>>3;
    // Pawn attack origins (reverse of the attack direction).
    if(by==WHITE) {
        if(r>0&&f>0&&squares[sq-9]==WP)return true;
        if(r>0&&f<7&&squares[sq-7]==WP)return true;
    } else {
        if(r<7&&f>0&&squares[sq+7]==BP)return true;
        if(r<7&&f<7&&squares[sq+9]==BP)return true;
    }
    static constexpr int knight[8][2]={{1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2}};
    for(auto& d:knight) { int x=f+d[0],y=r+d[1]; if(x>=0&&x<8&&y>=0&&y<8&&squares[y*8+x]==makePiece(by,KNIGHT))return true; }
    for(int df=-1;df<=1;++df)for(int dr=-1;dr<=1;++dr)if(df||dr){int x=f+df,y=r+dr;if(x>=0&&x<8&&y>=0&&y<8&&squares[y*8+x]==makePiece(by,KING))return true;}
    static constexpr int dirs[8][2]={{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}};
    for(int i=0;i<8;++i) {
        int x=f+dirs[i][0],y=r+dirs[i][1],dist=1;
        while(x>=0&&x<8&&y>=0&&y<8) {
            Piece p=squares[y*8+x];
            if(p!=EMPTY) {
                if(colorOf(p)==by) {
                    PieceType t=typeOf(p);
                    if(t==QUEEN || (i<4&&t==ROOK) || (i>=4&&t==BISHOP)) return true;
                }
                break;
            }
            x+=dirs[i][0];y+=dirs[i][1];++dist;
        }
    }
    return false;
}
bool Board::inCheck(Color c) const { return attacked(kingSquare(c),opposite(c)); }

void Board::addPawnMoves(std::vector<Move>& out, int sq, bool capturesOnly) const {
    const Color c = side;
    const int file = sq & 7, rank = sq >> 3;
    const int step = c == WHITE ? 8 : -8;
    const int lastRank = c == WHITE ? 7 : 0;
    auto append = [&](int to) {
        if ((to >> 3) == lastRank) {
            // Original Java addPromotions() order: Q, R, B, N.
            out.push_back(Move{uint8_t(sq), uint8_t(to), 4});
            out.push_back(Move{uint8_t(sq), uint8_t(to), 3});
            out.push_back(Move{uint8_t(sq), uint8_t(to), 2});
            out.push_back(Move{uint8_t(sq), uint8_t(to), 1});
        } else {
            out.push_back(Move{uint8_t(sq), uint8_t(to), 0});
        }
    };

    std::vector<int> targets;
    for (int to = 0; to < 64; ++to) {
        const int tf = to & 7, tr = to >> 3;
        if (std::abs(tf - file) == 1 && tr - rank == (c == WHITE ? 1 : -1)) {
            if ((squares[to] != EMPTY && colorOf(squares[to]) != c) || to == ep)
                targets.push_back(to);
        }
    }
    std::sort(targets.begin(), targets.end());
    for (int to : targets) append(to);
    if (capturesOnly) return;

    targets.clear();
    const int one = sq + step;
    if (one >= 0 && one < 64 && squares[one] == EMPTY) {
        targets.push_back(one);
        const int startRank = c == WHITE ? 1 : 6;
        const int two = sq + 2 * step;
        if (rank == startRank && two >= 0 && two < 64 && squares[two] == EMPTY)
            targets.push_back(two);
    }
    std::sort(targets.begin(), targets.end());
    for (int to : targets) append(to);
}


bool Board::isMoveLegal(Move move, bool fullValidation) const {
    if (move.from >= 64 || move.to >= 64) return false;
    const Piece fromPiece = squares[move.from];
    const Piece toPiece = squares[move.to];
    if (fullValidation) {
        if (fromPiece == EMPTY) return false;
        if (toPiece != EMPTY && colorOf(toPiece) == colorOf(fromPiece)) return false;
        if (colorOf(fromPiece) != side) return false;
        const bool pawnPromotion = typeOf(fromPiece) == PAWN &&
            ((side == WHITE && (move.to >> 3) == 7) || (side == BLACK && (move.to >> 3) == 0));
        if ((move.promo != 0) != pawnPromotion || move.promo > 4) return false;
        if (typeOf(fromPiece) == KING) {
            const int index = context.findKingMove(move);
            if (index >= 0) {
                const CastleSpec& cs = context.spec(index);
                if (!(castle & (1u << index))) return false;
                if (squares[cs.kingMove.from] != makePiece(side,KING) ||
                    squares[cs.rookMove.from] != makePiece(side,ROOK)) return false;
                if ((bitboard() & cs.emptyMask) != 0 || attacked(cs.kingMove.from,opposite(side))) return false;
                for (int sq : cs.kingPath) if (attacked(sq,opposite(side))) return false;
                return true;
            }
        }
    }
    return isMoveLegal(move);
}

bool Board::isMovePseudoLegal(Move move) const {
    if (move.from >= 64 || move.to >= 64) return false;
    const Piece piece = squares[move.from];
    if (piece == EMPTY || colorOf(piece) != side || !isMoveLegal(move,true)) return false;
    if (typeOf(piece) == KING && context.findKingMove(move) >= 0) return !inCheck(side);
    if (squares[move.to] != EMPTY && colorOf(squares[move.to]) == side) return false;
    const uint64_t fromBB = bit(move.from), toBB = bit(move.to), occupied = bitboard();
    switch (typeOf(piece)) {
        case PAWN: {
            const uint64_t captures = Attacks::getPawnCaptures(side,fromBB,occupied,epTarget);
            const uint64_t pushes = Attacks::getPawnMoves(side,fromBB,occupied);
            return ((captures | pushes) & toBB) != 0;
        }
        case KNIGHT: return (Attacks::getKnightAttacks(move.from,~bitboard(side)) & toBB) != 0;
        case BISHOP: return (Attacks::getBishopAttacks(occupied,move.from) & toBB) != 0;
        case ROOK: return (Attacks::getRookAttacks(occupied,move.from) & toBB) != 0;
        case QUEEN: return (Attacks::getQueenAttacks(occupied,move.from) & toBB) != 0;
        case KING: return (Attacks::getKingAttacks(move.from,~bitboard(side)) & toBB) != 0;
        default: return false;
    }
}

bool Board::isAttackedBy(Move move) const {
    if (move.from >= 64 || move.to >= 64) return false;
    const Piece piece = squares[move.from];
    if (piece == EMPTY) return false;
    const uint64_t toBB = bit(move.to), fromBB = bit(move.from), occupied = bitboard();
    switch (typeOf(piece)) {
        case PAWN:
            if ((move.from & 7) != (move.to & 7))
                return (Attacks::getPawnCaptures(side,fromBB,occupied,epTarget) & toBB) != 0;
            return (Attacks::getPawnMoves(side,fromBB,occupied) & toBB) != 0;
        case KNIGHT: return (Attacks::getKnightAttacks(move.from,~bitboard(side)) & toBB) != 0;
        case BISHOP: return (Attacks::getBishopAttacks(occupied,move.from) & toBB) != 0;
        case ROOK: return (Attacks::getRookAttacks(occupied,move.from) & toBB) != 0;
        case QUEEN: return (Attacks::getQueenAttacks(occupied,move.from) & toBB) != 0;
        case KING: return (Attacks::getKingAttacks(move.from,~bitboard(side)) & toBB) != 0;
        default: return false;
    }
}

void Board::generatePseudo(std::vector<Move>& out, bool capturesOnly) const {
    out.clear();
    out.reserve(64);

    // Java MoveGenerator emits whole piece-type stages, not a square-by-square
    // mixed list. Each bitboard is scanned LSB-first, and each target bitboard
    // is also scanned LSB-first. Keeping this ordering is important because
    // selection-sort MovePicker ties retain generation order.
    for (int sq = 0; sq < 64; ++sq)
        if (squares[sq] == makePiece(side, PAWN)) addPawnMoves(out, sq, true);
    if (!capturesOnly) {
        for (int sq = 0; sq < 64; ++sq) {
            if (squares[sq] != makePiece(side, PAWN)) continue;
            std::vector<Move> pawnMoves;
            addPawnMoves(pawnMoves, sq, false);
            for (Move move : pawnMoves) {
                // Captures (including en-passant) were emitted in the first
                // pawn stage; retain only ordinary empty-square pushes here.
                if (squares[move.to] == EMPTY &&
                    !(move.to == ep && ((move.to & 7) != (move.from & 7))))
                    out.push_back(move);
            }
        }
    }

    const uint64_t occupied = [&]() {
        uint64_t mask = 0;
        for (int sq = 0; sq < 64; ++sq) if (squares[sq] != EMPTY) mask |= bit(sq);
        return mask;
    }();
    for (PieceType type : {KNIGHT, BISHOP, ROOK, QUEEN, KING}) {
        for (int from = 0; from < 64; ++from) {
            const Piece moving = squares[from];
            if (moving != makePiece(side, type)) continue;
            for (int to = 0; to < 64; ++to) {
                const Piece target = squares[to];
                if (target != EMPTY && colorOf(target) == side) continue;
                if (capturesOnly && target == EMPTY) continue;
                if (attacksWithOccupancy(squares, from, to, occupied))
                    out.push_back(Move{uint8_t(from), uint8_t(to), 0});
            }
        }
    }

    if (!capturesOnly) {
        // Java BoardContext supports four independently configurable castle
        // moves. Keep the same right ordering: short before long.
        for (int index = 0; index < 4; ++index) {
            const Color castleSide = index < 2 ? WHITE : BLACK;
            if (castleSide != side || !(castle & (1u << index))) continue;
            const CastleSpec& spec = context.spec(index);
            if (!spec.enabled || spec.kingMove.from >= 64 || spec.kingMove.to >= 64 ||
                spec.rookMove.from >= 64 || spec.rookMove.to >= 64) continue;
            if (squares[spec.kingMove.from] != makePiece(side, KING) ||
                squares[spec.rookMove.from] != makePiece(side, ROOK)) continue;
            if ((occupied & spec.emptyMask) != 0 || attacked(spec.kingMove.from, opposite(side))) continue;
            bool pathSafe = true;
            for (int sq : spec.kingPath) {
                if (sq < 0 || sq >= 64 || attacked(sq, opposite(side))) { pathSafe = false; break; }
            }
            if (pathSafe) out.push_back(spec.kingMove);
        }
    }
}

bool Board::makeMove(Move m, Undo& u) {
    if (m.from >= 64 || m.to >= 64) return false;
    const Piece moving = squares[m.from];
    if (moving == EMPTY || colorOf(moving) != side) return false;

    const int matchedCastleIndex = context.findKingMove(m);
    const int castleIndex = (typeOf(moving) == KING && matchedCastleIndex >= 0 &&
        ((matchedCastleIndex < 2 && side == WHITE) || (matchedCastleIndex >= 2 && side == BLACK)) &&
        (castle & (1u << matchedCastleIndex))) ? matchedCastleIndex : -1;
    const CastleSpec* castleSpec = castleIndex >= 0 ? &context.spec(castleIndex) : nullptr;
    u.ep = ep; u.epTarget = epTarget; u.halfmove = halfmove; u.fullmove = fullmove;
    u.castle = castle; u.hash = hash; u.captured = EMPTY; u.capturedSq = m.to;
    u.castleMove = castleSpec != nullptr;
    u.rookFrom = castleSpec ? int(castleSpec->rookMove.from) : -1;
    u.rookTo = castleSpec ? int(castleSpec->rookMove.to) : -1;

    if (!u.castleMove) {
        if (typeOf(moving) == PAWN && m.to == ep && squares[m.to] == EMPTY &&
            ((m.to & 7) != (m.from & 7))) {
            u.capturedSq = m.to + (side == WHITE ? -8 : 8);
            u.captured = squares[u.capturedSq];
        } else {
            u.captured = squares[m.to];
        }
    }

    uint64_t nextHash = hash;
    nextHash ^= sideZobrist(side);
    nextHash ^= castleZobrist(castle);
    nextHash ^= enPassantZobrist(*this);
    nextHash ^= pieceZobrist(moving, m.from);

    if (u.castleMove) {
        const int rookFrom = u.rookFrom, rookTo = u.rookTo;
        const Piece rook = squares[rookFrom];
        if (rook != makePiece(side, ROOK)) return false;
        nextHash ^= pieceZobrist(rook, rookFrom);
        nextHash ^= pieceZobrist(moving, m.to);
        nextHash ^= pieceZobrist(rook, rookTo);
        // Clear both origins before placing either piece; this also handles
        // Chess960-style origin/destination overlap cases.
        squares[m.from] = EMPTY;
        squares[rookFrom] = EMPTY;
        squares[m.to] = EMPTY;
        squares[rookTo] = EMPTY;
        squares[m.to] = moving;
        squares[rookTo] = rook;
    } else {
        if (u.captured != EMPTY) nextHash ^= pieceZobrist(u.captured, u.capturedSq);
        if (u.capturedSq != m.to && u.captured != EMPTY) squares[u.capturedSq] = EMPTY;
        squares[m.from] = EMPTY;
        Piece placed = moving;
        if (m.promo) placed = makePiece(side, PieceType(promoType(m.promo)));
        squares[m.to] = placed;
        nextHash ^= pieceZobrist(placed, m.to);
    }

    if (typeOf(moving) == KING) {
        if (side == WHITE) castle &= uint8_t(~3u); else castle &= uint8_t(~12u);
    }
    // A rook move or capture from a configured castling-rook origin revokes
    // precisely that right; this is BoardContext-aware rather than corner-based.
    for (int index = 0; index < 4; ++index) {
        const CastleSpec& spec = context.spec(index);
        if (!spec.enabled) continue;
        if (int(m.from) == int(spec.rookMove.from) ||
            (!u.castleMove && u.captured != EMPTY && u.capturedSq == int(spec.rookMove.from)))
            castle &= uint8_t(~(1u << index));
    }

    ep = -1; epTarget = -1;
    if (!u.castleMove && typeOf(moving) == PAWN && std::abs(int(m.to) - int(m.from)) == 16)
        ep = (int(m.from) + int(m.to)) / 2;
    halfmove = (!u.castleMove && (typeOf(moving) == PAWN || u.captured != EMPTY)) ? 0 : halfmove + 1;
    if (side == BLACK) ++fullmove;
    side = opposite(side);
    if (ep >= 0 && enPassantZobrist(*this) != 0) epTarget = m.to;

    nextHash ^= castleZobrist(castle);
    nextHash ^= enPassantZobrist(*this);
    nextHash ^= sideZobrist(side);
    hash = nextHash;
    u.historyAdded = updateHistory;
    if (updateHistory) hashes.push_back(hash);
    return true;
}

void Board::unmakeMove(Move m,const Undo& u) {
    side = opposite(side);
    if (u.castleMove) {
        const Piece king = makePiece(side, KING);
        const Piece rook = makePiece(side, ROOK);
        squares[m.to] = EMPTY;
        squares[u.rookTo] = EMPTY;
        squares[m.from] = king;
        squares[u.rookFrom] = rook;
    } else {
        Piece moving = m.promo ? makePiece(side, PAWN) : squares[m.to];
        squares[m.from] = moving;
        squares[m.to] = EMPTY;
        if (u.captured != EMPTY && u.capturedSq >= 0) squares[u.capturedSq] = u.captured;
    }
    ep = u.ep; epTarget = u.epTarget; halfmove = u.halfmove; fullmove = u.fullmove; castle = u.castle; hash = u.hash;
    if (u.historyAdded && !hashes.empty()) hashes.pop_back();
}

bool Board::isMoveLegal(Move move) const {
    if (move.from >= 64 || move.to >= 64) return false;
    const Piece moving = squares[move.from];
    if (moving == EMPTY || colorOf(moving) != side) return false;

    const int castleIndex = typeOf(moving) == KING ? context.findKingMove(move) : -1;
    if (castleIndex >= 0) {
        if (!(castle & (1u << castleIndex))) return false;
        const CastleSpec& spec = context.spec(castleIndex);
        if (squares[spec.rookMove.from] != makePiece(side, ROOK)) return false;
        uint64_t occupied = bitboard();
        if ((occupied & spec.emptyMask) != 0 || attacked(spec.kingMove.from, opposite(side))) return false;
        for (int sq : spec.kingPath)
            if (sq < 0 || sq >= 64 || attacked(sq, opposite(side))) return false;
        return true;
    }

    const bool kingMove = typeOf(moving) == KING;
    const int kingSq = kingMove ? int(move.to) : kingSquare(side);
    if (kingSq < 0 || kingSq >= 64) return false;

    uint64_t occupied = 0;
    for (int sq = 0; sq < 64; ++sq)
        if (squares[sq] != EMPTY) occupied |= bit(sq);
    occupied ^= bit(move.from);

    int epCapturedSq = -1;
    if (typeOf(moving) == PAWN && move.to == ep && squares[move.to] == EMPTY &&
        ((move.from & 7) != (move.to & 7))) {
        epCapturedSq = int(move.to) + (side == WHITE ? -8 : 8);
        if (epCapturedSq < 0 || epCapturedSq >= 64 ||
            squares[epCapturedSq] != makePiece(opposite(side), PAWN)) return false;
        occupied ^= bit(epCapturedSq);
    }
    occupied |= bit(move.to);

    const Color enemy = opposite(side);
    // Match Java Board.isMoveLegal(move, false): remove the captured piece
    // from the enemy attack set, then test the king against the resulting
    // occupancy (including discovered slider attacks and en-passant removal).
    for (int from = 0; from < 64; ++from) {
        const Piece attacker = squares[from];
        if (attacker == EMPTY || colorOf(attacker) != enemy ||
            from == int(move.to) || from == epCapturedSq) continue;
        if (attacksWithOccupancy(squares, from, kingSq, occupied)) return false;
    }
    return true;
}

void Board::generateLegal(std::vector<Move>& out) {
    std::vector<Move> pseudo;
    generatePseudo(pseudo, false);
    out.clear();
    out.reserve(pseudo.size());
    for (Move move : pseudo)
        if (isMoveLegal(move)) out.push_back(move);
}

bool Board::isCapture(Move m) const {
    if (m.from >= 64 || m.to >= 64) return false;
    return squares[m.to] != EMPTY || (typeOf(squares[m.from]) == PAWN && m.to == ep);
}
bool Board::isQuiet(Move m) const { return !isCapture(m) && m.promo == 0; }

bool Board::repetition(int count) const {
    // Same backward scan and count semantics as Java Board.isRepetition(n).
    if (hashes.empty()) return false;
    const int i = std::min<int>(int(hashes.size()) - 1, halfmove);
    if (hashes.size() >= 4) {
        const uint64_t lastKey = hashes.back();
        int repetitions = 0;
        for (int x = 4; x <= i; x += 2) {
            const size_t index = hashes.size() - size_t(x) - 1;
            if (hashes[index] == lastKey && ++repetitions >= count - 1)
                return true;
        }
    }
    return false;
}

bool Board::isDraw() { return repetition(3) || insufficientMaterial() || halfmove >= 100 || isStalemate(); }

bool Board::hasNonPawnMaterial(Color c) const {
    for (Piece p : squares) {
        if (p != EMPTY && colorOf(p) == c) {
            PieceType t = typeOf(p);
            if (t != PAWN && t != KING) return true;
        }
    }
    return false;
}

int Board::moveEstimatedValue(Move m) const {
    static constexpr int seeValue[6] = {103, 422, 437, 694, 1313, 0};
    if (m.from >= 64 || m.to >= 64 || squares[m.from] == EMPTY) return 0;
    int value = squares[m.to] != EMPTY ? seeValue[typeOf(squares[m.to])] : 0;
    if (m.promo) value += seeValue[promoType(m.promo)] - seeValue[PAWN];
    else if (typeOf(squares[m.from]) == PAWN && m.to == ep) value = seeValue[PAWN];
    return value;
}

bool Board::staticExchangeEvaluation(Move m, int threshold) const {
    static constexpr int seeValue[6] = {103, 422, 437, 694, 1313, 0};
    if (m.from >= 64 || m.to >= 64 || squares[m.from] == EMPTY) return false;
    const Piece moving = squares[m.from];
    const bool isPromotion = m.promo != 0;
    const bool isEnPassant = typeOf(moving) == PAWN && m.to == ep;
    PieceType nextVictim = !isPromotion ? typeOf(moving) : PieceType(promoType(m.promo));
    int balance = moveEstimatedValue(m) - threshold;
    if (balance < 0) return false;
    balance -= seeValue[nextVictim];
    if (balance >= 0) return true;

    uint64_t pieceBits[2][6]{};
    uint64_t bishops = 0, rooks = 0, occupied = 0;
    for (int sq = 0; sq < 64; ++sq) {
        const Piece p = squares[sq];
        if (p == EMPTY) continue;
        const Color c = colorOf(p);
        const PieceType t = typeOf(p);
        pieceBits[c][t] |= bit(sq);
        occupied |= bit(sq);
        if (t == BISHOP || t == QUEEN) bishops |= bit(sq);
        if (t == ROOK || t == QUEEN) rooks |= bit(sq);
    }

    // Treat the requested move as made without mutating the board, matching
    // the original Java SEE's occupancy-based exchange sequence.
    occupied = (occupied ^ bit(m.from)) | bit(m.to);
    if (isEnPassant) {
        const int epCaptured = m.to + (side == WHITE ? -8 : 8);
        if (epCaptured >= 0 && epCaptured < 64) occupied ^= bit(epCaptured);
    }

    auto attackersTo = [&](Color color, uint64_t occ, bool maskByOccupancy) {
        uint64_t result = 0;
        for (int sq = 0; sq < 64; ++sq) {
            const Piece p = squares[sq];
            if (p == EMPTY || colorOf(p) != color) continue;
            const PieceType t = typeOf(p);
            const bool attacks = attacksWithOccupancy(squares, sq, m.to, occ);
            if (!attacks) continue;
            // In Board.squareAttackedBy Java, pawn, knight and king lookups
            // are masked by occupancy, while slider lookup masks by ray blockers
            // and is subsequently intersected with occupancy by SEE.
            if ((maskByOccupancy || t == PAWN || t == KNIGHT || t == KING) && !(occ & bit(sq)))
                continue;
            result |= bit(sq);
        }
        return result;
    };

    uint64_t attackers = attackersTo(side, occupied, false) |
                         (attackersTo(opposite(side), occupied, true) & occupied);
    Color color = opposite(side);

    while (true) {
        const uint64_t myAttackers = attackers & (pieceBits[color][PAWN] | pieceBits[color][KNIGHT] |
                                     pieceBits[color][BISHOP] | pieceBits[color][ROOK] |
                                     pieceBits[color][QUEEN] | pieceBits[color][KING]);
        if (myAttackers == 0) break;

        if (myAttackers & pieceBits[color][PAWN]) nextVictim = PAWN;
        else if (myAttackers & pieceBits[color][KNIGHT]) nextVictim = KNIGHT;
        else if (myAttackers & pieceBits[color][BISHOP]) nextVictim = BISHOP;
        else if (myAttackers & pieceBits[color][ROOK]) nextVictim = ROOK;
        else if (myAttackers & pieceBits[color][QUEEN]) nextVictim = QUEEN;
        else nextVictim = KING;

        uint64_t candidates = myAttackers & pieceBits[color][nextVictim];
        const int attackerSq = __builtin_ctzll(candidates);
        occupied ^= bit(attackerSq);

        // Reveal x-ray attackers only in the direction opened by the piece
        // that just moved away from the target square, as in Java SEE.
        if (nextVictim == PAWN || nextVictim == BISHOP || nextVictim == QUEEN) {
            for (int sq = 0; sq < 64; ++sq) {
                if ((bishops & bit(sq)) && attacksWithOccupancy(squares, sq, m.to, occupied))
                    attackers |= bit(sq);
            }
        }
        if (nextVictim == ROOK || nextVictim == QUEEN) {
            for (int sq = 0; sq < 64; ++sq) {
                if ((rooks & bit(sq)) && attacksWithOccupancy(squares, sq, m.to, occupied))
                    attackers |= bit(sq);
            }
        }
        attackers &= occupied;
        color = opposite(color);
        balance = -balance - 1 - seeValue[nextVictim];
        if (balance >= 0) {
            if (nextVictim == KING && (attackers & (pieceBits[color][PAWN] | pieceBits[color][KNIGHT] |
                    pieceBits[color][BISHOP] | pieceBits[color][ROOK] | pieceBits[color][QUEEN] |
                    pieceBits[color][KING])) != 0)
                color = opposite(color);
            break;
        }
    }
    return color != side;
}

bool Board::givesCheck(Move m) const {
    Board copy = *this;
    Undo u;
    if (!copy.makeMove(m, u)) return false;
    return copy.inCheck(copy.side);
}

bool Board::makeNullMove(Undo& u) {
    u.ep = ep; u.epTarget = epTarget; u.halfmove = halfmove; u.fullmove = fullmove;
    u.castle = castle; u.hash = hash; u.captured = EMPTY; u.capturedSq = -1; u.castleMove = false; u.rookFrom = u.rookTo = -1;
    uint64_t nextHash = hash ^ sideZobrist(side) ^ enPassantZobrist(*this);
    ++halfmove;
    ep = -1; epTarget = -1;
    side = opposite(side);
    nextHash ^= sideZobrist(side);
    hash = nextHash;
    u.historyAdded = updateHistory;
    if (updateHistory) hashes.push_back(hash);
    return true;
}

void Board::unmakeNullMove(const Undo& u) {
    side = opposite(side);
    ep = u.ep; epTarget = u.epTarget; halfmove = u.halfmove; fullmove = u.fullmove;
    castle = u.castle; hash = u.hash;
    if (u.historyAdded && !hashes.empty()) hashes.pop_back();
}

void Board::clear() {
    squares.fill(EMPTY); side=WHITE; castle=0; ep=-1; epTarget=-1; halfmove=0; fullmove=1;
    hash=computeHash(); hashes.clear(); if (updateHistory) hashes.push_back(hash); backup.clear();
}

void Board::setPiece(Piece piece, int square) {
    if (square < 0 || square >= 64) throw std::out_of_range("square index");
    squares[size_t(square)] = piece;
    hash = computeHash();
    if (updateHistory && !hashes.empty()) hashes.back() = hash;
}

void Board::unsetPiece(Piece piece, int square) {
    if (square < 0 || square >= 64) throw std::out_of_range("square index");
    if (squares[size_t(square)] == piece) squares[size_t(square)] = EMPTY;
    hash = computeHash();
    if (updateHistory && !hashes.empty()) hashes.back() = hash;
}

bool Board::hasPiece(Piece piece, int* locations, size_t count) const {
    for (size_t i=0; i<count; ++i)
        if (locations[i] >= 0 && locations[i] < 64 && squares[size_t(locations[i])] == piece) return true;
    return false;
}

bool Board::insufficientMaterial() const {
    int total = 0, whiteCount = 0, blackCount = 0;
    int whiteBishops = 0, blackBishops = 0, whiteKnights = 0, blackKnights = 0;
    bool whiteLightBishop = false, whiteDarkBishop = false;
    bool blackLightBishop = false, blackDarkBishop = false;
    for (int sq = 0; sq < 64; ++sq) {
        const Piece p = squares[sq];
        if (p == EMPTY) continue;
        ++total;
        const Color c = colorOf(p);
        if (c == WHITE) ++whiteCount; else ++blackCount;
        const PieceType type = typeOf(p);
        if (type == PAWN || type == ROOK || type == QUEEN) return false;
        if (type == BISHOP) {
            if (c == WHITE) {
                ++whiteBishops;
                if (((sq & 7) + (sq >> 3)) & 1) whiteDarkBishop = true;
                else whiteLightBishop = true;
            } else {
                ++blackBishops;
                if (((sq & 7) + (sq >> 3)) & 1) blackDarkBishop = true;
                else blackLightBishop = true;
            }
        } else if (type == KNIGHT) {
            if (c == WHITE) ++whiteKnights; else ++blackKnights;
        }
    }
    if (total == 4) {
        if (whiteCount > 1 && blackCount > 1) {
            const bool oppositeColorSingleBishops = whiteBishops == 1 && blackBishops == 1 &&
                (whiteLightBishop != blackLightBishop);
            return !oppositeColorSingleBishops;
        }
        if (whiteCount == 3 || blackCount == 3) {
            if (whiteBishops == 2 && !(whiteLightBishop && whiteDarkBishop)) return true;
            return blackBishops == 2 && !(blackLightBishop && blackDarkBishop);
        }
        return whiteKnights == 2 || blackKnights == 2;
    }

    // For more than four pieces Java only recognizes the bishops-only case
    // when both sides have exclusively kings and bishops, and every bishop is
    // confined to one square color. Otherwise it falls back to total<4.
    bool onlyKingsAndBishops = true;
    for (Piece p : squares)
        if (p != EMPTY && typeOf(p) != KING && typeOf(p) != BISHOP) onlyKingsAndBishops = false;
    if (onlyKingsAndBishops) {
        const bool allBishopsLight = !whiteDarkBishop && !blackDarkBishop;
        const bool allBishopsDark = !whiteLightBishop && !blackLightBishop;
        return allBishopsLight || allBishopsDark;
    }
    return total < 4;
}

uint64_t Board::bitboard() const {
    uint64_t result = 0;
    for (int sq = 0; sq < 64; ++sq) if (squares[size_t(sq)] != EMPTY) result |= bit(sq);
    return result;
}

uint64_t Board::bitboard(Piece p) const {
    if (p == EMPTY) return 0;
    uint64_t result = 0;
    for (int sq = 0; sq < 64; ++sq) if (squares[size_t(sq)] == p) result |= bit(sq);
    return result;
}

uint64_t Board::bitboard(Color c, PieceType t) const { return bitboard(makePiece(c, t)); }

uint64_t Board::bitboard(PieceType t) const { return bitboard(WHITE, t) | bitboard(BLACK, t); }

uint64_t Board::bitboard(Color c) const {
    uint64_t result = 0;
    for (int sq = 0; sq < 64; ++sq) {
        const Piece p = squares[size_t(sq)];
        if (p != EMPTY && colorOf(p) == c) result |= bit(sq);
    }
    return result;
}

std::array<uint64_t,2> Board::sideBitboards() const { return {bitboard(WHITE), bitboard(BLACK)}; }

std::vector<int> Board::pieceLocations(Piece p) const {
    std::vector<int> result;
    for (int sq = 0; sq < 64; ++sq) if (squares[size_t(sq)] == p) result.push_back(sq);
    return result;
}

int Board::firstPieceLocation(Piece p) const {
    for (int sq = 0; sq < 64; ++sq) if (squares[size_t(sq)] == p) return sq;
    return -1;
}

uint64_t Board::squareAttackedBy(int sq, Color by) const { return squareAttackedBy(sq,by,bitboard()); }

uint64_t Board::squareAttackedBy(int sq, Color by, uint64_t occupancy) const {
    if (sq < 0 || sq >= 64) return 0;
    uint64_t attackers = 0;
    for (int from = 0; from < 64; ++from) {
        const Piece p = squares[size_t(from)];
        if (p != EMPTY && colorOf(p) == by && (occupancy & bit(from)) &&
            attacksWithOccupancy(squares, from, sq, occupancy)) attackers |= bit(from);
    }
    return attackers;
}

uint64_t Board::squareAttackedByPieceType(int sq, Color by, PieceType type) const {
    return squareAttackedByPieceType(sq,by,type,bitboard());
}

uint64_t Board::squareAttackedByPieceType(int sq, Color by, PieceType type, uint64_t occupancy) const {
    if (sq < 0 || sq >= 64) return 0;
    uint64_t attackers = 0;
    for (int from = 0; from < 64; ++from) {
        const Piece p = squares[size_t(from)];
        if (p != EMPTY && colorOf(p) == by && typeOf(p) == type && (occupancy & bit(from)) &&
            attacksWithOccupancy(squares, from, sq, occupancy)) attackers |= bit(from);
    }
    return attackers;
}

bool Board::squareListAttacked(const std::vector<int>& list, Color by) const {
    for (int sq : list) if (attacked(sq, by)) return true;
    return false;
}

bool Board::isMated() {
    if (!inCheck(side)) return false;
    std::vector<Move> moves;
    generateLegal(moves);
    return moves.empty();
}

bool Board::isStalemate() {
    if (inCheck(side)) return false;
    std::vector<Move> moves;
    generateLegal(moves);
    return moves.empty();
}

std::string Board::positionId() const {
    std::istringstream input(fen());
    std::string placement, stm, rights, epField;
    input >> placement >> stm >> rights >> epField;
    if (epTarget < 0 || ep < 0 || ep >= 64) epField = "-";
    return placement + " " + stm + " " + rights + " " + epField;
}

bool Board::equals(const Board& other) const {
    return squares == other.squares && side == other.side && castle == other.castle &&
        ep == other.ep && epTarget == other.epTarget;
}

bool Board::strictEquals(const Board& other) const {
    return equals(other) && hashes == other.hashes;
}

uint64_t Board::computeHash() const {
    uint64_t h = castleZobrist(castle) ^ sideZobrist(side) ^ enPassantZobrist(*this);
    for (int sq = 0; sq < 64; ++sq)
        h ^= pieceZobrist(squares[sq], sq);
    return h;
}

std::string Board::moveToUci(Move m) {
    std::string s; s+=char('a'+(m.from&7));s+=char('1'+(m.from>>3));s+=char('a'+(m.to&7));s+=char('1'+(m.to>>3));
    if(m.promo){static const char pc[]={' ','n','b','r','q'};s+=pc[m.promo];}return s;
}
bool Board::applyUciMove(const std::string& s) {
    return applyMoveNotation(*this, s);
}
uint64_t Board::perft(int depth) {
    if(depth<=0) return 1;
    std::vector<Move> moves;generateLegal(moves);uint64_t n=0;
    for(Move m:moves){Undo u;makeMove(m,u);n+=perft(depth-1);unmakeMove(m,u);}return n;
}
int runPerft(Board board,int depth){return int(board.perft(depth));}
}
