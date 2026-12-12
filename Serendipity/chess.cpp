#include "engine.hpp"
#include <sstream>
#include <cctype>
#include <cmath>
#include <cstring>

namespace serendipity {
namespace {
uint64_t splitmix64(uint64_t& x) {
    uint64_t z = (x += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}
struct Zobrist {
    uint64_t piece[13][64]{};
    uint64_t castle[16]{};
    uint64_t ep[8]{};
    uint64_t side = 0;
    Zobrist() {
        uint64_t seed = 49109794719ULL;
        for (int p=1;p<=12;++p) for(int s=0;s<64;++s) piece[p][s]=splitmix64(seed);
        for (auto& x:castle) x=splitmix64(seed);
        for (auto& x:ep) x=splitmix64(seed);
        side=splitmix64(seed);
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
}

Board::Board() { setFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"); }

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
    ep=-1;
    if(eps!="-") { if(eps.size()!=2 || eps[0]<'a' || eps[0]>'h' || eps[1]<'1' || eps[1]>'8') return false; ep=(eps[1]-'1')*8+(eps[0]-'a'); }
    halfmove=std::max(0,hm); fullmove=std::max(1,fm);
    hash=computeHash(); hashes.clear(); hashes.push_back(hash);
    return kingSquare(WHITE)>=0 && kingSquare(BLACK)>=0;
}

std::string Board::fen() const {
    std::ostringstream s;
    for(int r=7;r>=0;--r) {
        int empty=0;
        for(int f=0;f<8;++f) { Piece p=squares[r*8+f]; if(p==EMPTY) ++empty; else { if(empty){s<<empty;empty=0;} s<<pieceChar(p); } }
        if(empty) s<<empty;
        if(r) s<<'/';
    }
    s<<(side==WHITE?" w ":" b ");
    if(!castle)s<<'-'; else { if(castle&1)s<<'K';if(castle&2)s<<'Q';if(castle&4)s<<'k';if(castle&8)s<<'q'; }
    s<<' ';
    if(ep<0)s<<'-'; else { s<<char('a'+(ep&7))<<char('1'+(ep>>3)); }
    s<<' '<<halfmove<<' '<<fullmove;
    return s.str();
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
    const Color c=side; const int f=sq&7, r=sq>>3; const int step=c==WHITE?8:-8; const int last=c==WHITE?7:0;
    auto add=[&](int to,int promo=0){out.push_back(Move{uint8_t(sq),uint8_t(to),uint8_t(promo)});};
    auto promos=[&](int to){ for(int p=1;p<=4;++p)add(to,p); };
    for(int df : {-1,1}) {
        int x=f+df,y=r+(c==WHITE?1:-1); if(x<0||x>7||y<0||y>7)continue;
        int to=y*8+x;
        if(squares[to]!=EMPTY&&colorOf(squares[to])!=c) { if(y==last)promos(to); else add(to); }
        else if(to==ep) add(to);
    }
    if(capturesOnly)return;
    int one=sq+step;
    if(one>=0&&one<64&&squares[one]==EMPTY) {
        if((one>>3)==last)promos(one); else {
            add(one);
            int two=sq+2*step;
            if((r==(c==WHITE?1:6))&&squares[two]==EMPTY)add(two);
        }
    }
}

void Board::generatePseudo(std::vector<Move>& out, bool capturesOnly) const {
    out.clear(); out.reserve(64);
    static constexpr int kn[8][2]={{1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2}};
    static constexpr int dirs[8][2]={{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}};
    for(int sq=0;sq<64;++sq) {
        Piece p=squares[sq]; if(p==EMPTY||colorOf(p)!=side)continue;
        PieceType t=typeOf(p); int f=sq&7,r=sq>>3;
        if(t==PAWN){addPawnMoves(out,sq,capturesOnly);continue;}
        if(t==KNIGHT||t==KING) {
            if(t==KNIGHT) {
                for(auto& d:kn){int x=f+d[0],y=r+d[1];if(x<0||x>7||y<0||y>7)continue;int to=y*8+x;Piece q=squares[to];if(q==EMPTY){if(!capturesOnly)out.push_back({uint8_t(sq),uint8_t(to),0});}else if(colorOf(q)!=side)out.push_back({uint8_t(sq),uint8_t(to),0});}
            } else {
                for(auto& d:dirs){int x=f+d[0],y=r+d[1];if(x<0||x>7||y<0||y>7)continue;int to=y*8+x;Piece q=squares[to];if(q==EMPTY){if(!capturesOnly)out.push_back({uint8_t(sq),uint8_t(to),0});}else if(colorOf(q)!=side)out.push_back({uint8_t(sq),uint8_t(to),0});}
            }
            continue;
        }
        int first=(t==ROOK?0:(t==BISHOP?4:0)); int last=(t==ROOK?4:(t==BISHOP?8:8));
        for(int d=first;d<last;++d) {
            if(t==QUEEN || (t==ROOK&&d<4)||(t==BISHOP&&d>=4)) {
                int x=f+dirs[d][0],y=r+dirs[d][1];
                while(x>=0&&x<8&&y>=0&&y<8){int to=y*8+x;Piece q=squares[to];if(q==EMPTY){if(!capturesOnly)out.push_back({uint8_t(sq),uint8_t(to),0});}else{if(colorOf(q)!=side)out.push_back({uint8_t(sq),uint8_t(to),0});break;}x+=dirs[d][0];y+=dirs[d][1];}
            }
        }
    }
    if(!capturesOnly) {
        if(side==WHITE && squares[4]==WK) {
            if((castle&1)&&squares[5]==EMPTY&&squares[6]==EMPTY&&squares[7]==WR&&!attacked(4,BLACK)&&!attacked(5,BLACK)&&!attacked(6,BLACK))out.push_back({4,6,0});
            if((castle&2)&&squares[3]==EMPTY&&squares[2]==EMPTY&&squares[1]==EMPTY&&squares[0]==WR&&!attacked(4,BLACK)&&!attacked(3,BLACK)&&!attacked(2,BLACK))out.push_back({4,2,0});
        }
        if(side==BLACK && squares[60]==BK) {
            if((castle&4)&&squares[61]==EMPTY&&squares[62]==EMPTY&&squares[63]==BR&&!attacked(60,WHITE)&&!attacked(61,WHITE)&&!attacked(62,WHITE))out.push_back({60,62,0});
            if((castle&8)&&squares[59]==EMPTY&&squares[58]==EMPTY&&squares[57]==EMPTY&&squares[56]==BR&&!attacked(60,WHITE)&&!attacked(59,WHITE)&&!attacked(58,WHITE))out.push_back({60,58,0});
        }
    }
}

bool Board::makeMove(Move m, Undo& u) {
    if(m.from>=64||m.to>=64)return false;
    Piece moving=squares[m.from]; if(moving==EMPTY||colorOf(moving)!=side)return false;
    u.ep=ep;u.halfmove=halfmove;u.fullmove=fullmove;u.castle=castle;u.hash=hash;u.captured=EMPTY;u.capturedSq=m.to;
    if(typeOf(moving)==PAWN&&m.to==ep&&squares[m.to]==EMPTY&&((m.to&7)!=(m.from&7))) {
        u.capturedSq=m.to+(side==WHITE?-8:8);u.captured=squares[u.capturedSq];squares[u.capturedSq]=EMPTY;
    } else u.captured=squares[m.to];
    squares[m.from]=EMPTY;
    Piece placed=moving;
    if(m.promo) placed=makePiece(side,PieceType(promoType(m.promo)));
    squares[m.to]=placed;
    if(typeOf(moving)==KING&&std::abs(int(m.to)-int(m.from))==2) {
        if(m.to==6){squares[5]=WR;squares[7]=EMPTY;}
        else if(m.to==2){squares[3]=WR;squares[0]=EMPTY;}
        else if(m.to==62){squares[61]=BR;squares[63]=EMPTY;}
        else if(m.to==58){squares[59]=BR;squares[56]=EMPTY;}
    }
    if(moving==WK) castle&=uint8_t(~3);
    if(moving==BK) castle&=uint8_t(~12);
    if(m.from==0||m.to==0) castle&=uint8_t(~2);
    if(m.from==7||m.to==7) castle&=uint8_t(~1);
    if(m.from==56||m.to==56) castle&=uint8_t(~8);
    if(m.from==63||m.to==63) castle&=uint8_t(~4);
    ep=-1;
    if(typeOf(moving)==PAWN&&std::abs(int(m.to)-int(m.from))==16)ep=(int(m.from)+int(m.to))/2;
    halfmove=(typeOf(moving)==PAWN||u.captured!=EMPTY)?0:halfmove+1;
    if(side==BLACK)++fullmove;
    side=opposite(side);
    hash=computeHash(); hashes.push_back(hash);
    return true;
}

void Board::unmakeMove(Move m,const Undo& u) {
    side=opposite(side);
    Piece moving=Piece(0);
    if(m.promo) moving=makePiece(side,PAWN); else moving=squares[m.to];
    squares[m.from]=moving;
    squares[m.to]=EMPTY;
    if(typeOf(moving)==KING&&std::abs(int(m.to)-int(m.from))==2) {
        if(m.to==6){squares[7]=WR;squares[5]=EMPTY;}
        else if(m.to==2){squares[0]=WR;squares[3]=EMPTY;}
        else if(m.to==62){squares[63]=BR;squares[61]=EMPTY;}
        else if(m.to==58){squares[56]=BR;squares[59]=EMPTY;}
    }
    if(u.captured!=EMPTY&&u.capturedSq>=0)squares[u.capturedSq]=u.captured;
    ep=u.ep;halfmove=u.halfmove;fullmove=u.fullmove;castle=u.castle;hash=u.hash;
    if(!hashes.empty())hashes.pop_back();
}

void Board::generateLegal(std::vector<Move>& out) {
    std::vector<Move> pseudo;generatePseudo(pseudo,false);out.clear();out.reserve(pseudo.size());
    Color us=side;
    for(Move m:pseudo){Undo u;if(!makeMove(m,u))continue;bool ok=!inCheck(us);unmakeMove(m,u);if(ok)out.push_back(m);}
}

bool Board::isCapture(Move m) const { return squares[m.to]!=EMPTY || (typeOf(squares[m.from])==PAWN && m.to==ep && (m.from&7)!=(m.to&7)); }
bool Board::isQuiet(Move m) const { return !isCapture(m) && m.promo==0; }
bool Board::isDraw() const {
    if(halfmove>=100)return true;
    if(hashes.size()>2){int maxBack=std::min<int>(halfmove,int(hashes.size())-1);for(int back=2;back<=maxBack;back+=2)if(hashes[hashes.size()-1-back]==hash)return true;}
    return insufficientMaterial();
}
bool Board::insufficientMaterial() const {
    int minors=0;int bishopColor=-1;
    for(int s=0;s<64;++s){Piece p=squares[s];if(p==EMPTY||typeOf(p)==KING)continue;PieceType t=typeOf(p);if(t==PAWN||t==ROOK||t==QUEEN)return false;if(t==KNIGHT){++minors;}else if(t==BISHOP){++minors;int c=((s&7)+(s>>3))&1;if(bishopColor==-1)bishopColor=c;else if(bishopColor!=c)return false;}}
    return minors<=1 || (minors>0 && bishopColor>=0 && [&](){for(Piece p:squares)if(p!=EMPTY&&typeOf(p)==KNIGHT)return false;return true;}());
}
uint64_t Board::computeHash() const {
    uint64_t h=0;for(int s=0;s<64;++s)if(squares[s]!=EMPTY)h^=Z.piece[int(squares[s])][s];
    h^=Z.castle[castle];if(ep>=0)h^=Z.ep[ep&7];if(side==BLACK)h^=Z.side;return h;
}

std::string Board::moveToUci(Move m) {
    std::string s; s+=char('a'+(m.from&7));s+=char('1'+(m.from>>3));s+=char('a'+(m.to&7));s+=char('1'+(m.to>>3));
    if(m.promo){static const char pc[]={' ','n','b','r','q'};s+=pc[m.promo];}return s;
}
bool Board::applyUciMove(const std::string& s) {
    std::vector<Move> moves;generateLegal(moves);
    for(Move m:moves) { if(moveToUci(m)==s) { Undo u; return makeMove(m,u); } }
    return false;
}
uint64_t Board::perft(int depth) {
    if(depth<=0) return 1;
    std::vector<Move> moves;generateLegal(moves);uint64_t n=0;
    for(Move m:moves){Undo u;makeMove(m,u);n+=perft(depth-1);unmakeMove(m,u);}return n;
}
int runPerft(Board board,int depth){return int(board.perft(depth));}
}
