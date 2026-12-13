#include "move_list.hpp"
#include "compat.hpp"
#include <algorithm>
#include <cctype>
#include <sstream>

namespace serendipity {
namespace {
int promoFromChar(char c) {
    switch(static_cast<char>(std::tolower(static_cast<unsigned char>(c)))) {
        case 'n': return 1; case 'b': return 2; case 'r': return 3; case 'q': return 4; default: return 0;
    }
}
char sanPiece(PieceType t) {
    switch(t) { case KNIGHT:return 'N'; case BISHOP:return 'B'; case ROOK:return 'R'; case QUEEN:return 'Q'; case KING:return 'K'; default:return '\0'; }
}
std::string fanPiece(Piece p) {
    static const char* fan[13] = {"", "♙","♘","♗","♖","♕","♔","♟","♞","♝","♜","♛","♚"};
    return fan[static_cast<int>(p)];
}
std::string squareName(int sq) {
    if(sq<0||sq>=64) return "--";
    std::string s(2,' '); s[0]=char('a'+(sq&7)); s[1]=char('1'+(sq>>3)); return s;
}
bool parseSquare(const std::string& s,int& square) {
    if(s.size()!=2) return false;
    char f=static_cast<char>(std::tolower(static_cast<unsigned char>(s[0]))),r=s[1];
    if(f<'a'||f>'h'||r<'1'||r>'8') return false;
    square=(r-'1')*8+(f-'a'); return true;
}
}

MoveList::MoveList(std::string fen):startFen_(std::move(fen)) {}
// Java's copy constructor copies only the initial FEN and move sequence;
// parent/index are ordinary fields and therefore retain their default zero.
MoveList::MoveList(const MoveList& o):startFen_(o.startFen_),moves_(o.moves_),parent_(0),index_(0){}
MoveList MoveList::createMoveListFrom(const MoveList& src,int finalIndex) {
    Board b; if(!b.setFen(src.startFen_)) throw MoveConversionError("Invalid start FEN");
    int limit=src.moves_.empty()?0:(finalIndex<=0?1:std::min<int>(finalIndex,src.moves_.size()));
    for(int i=0;i<limit;++i) {
        Move m=src.moves_[static_cast<std::size_t>(i)]; Undo u;
        if(isNullMove(m)) b.makeNullMove(u); else if(!b.makeMove(m,u)) throw MoveConversionError("Invalid move while creating prefix");
    }
    return MoveList(b.fen());
}
Move MoveList::at(std::size_t i) const { if(i>=moves_.size()) throw std::out_of_range("MoveList index"); return moves_[i]; }
Move MoveList::set(std::size_t i,Move m) { if(i>=moves_.size()) throw std::out_of_range("MoveList index"); Move old=moves_[i]; moves_[i]=m; dirty_=true; return old; }
bool MoveList::contains(Move m) const { return std::find(moves_.begin(),moves_.end(),m)!=moves_.end(); }
int MoveList::indexOf(Move m) const { auto it=std::find(moves_.begin(),moves_.end(),m); return it==moves_.end()?-1:static_cast<int>(it-moves_.begin()); }
bool MoveList::add(Move m) { moves_.push_back(m); dirty_=true; return true; }
void MoveList::insert(std::size_t i,Move m) { if(i>moves_.size()) throw std::out_of_range("MoveList index"); moves_.insert(moves_.begin()+static_cast<std::ptrdiff_t>(i),m); dirty_=true; }
bool MoveList::remove(Move m) { auto i=std::find(moves_.begin(),moves_.end(),m); if(i==moves_.end()) return false; moves_.erase(i); dirty_=true; return true; }
Move MoveList::removeAt(std::size_t i) { if(i>=moves_.size()) throw std::out_of_range("MoveList index"); Move m=moves_[i]; moves_.erase(moves_.begin()+static_cast<std::ptrdiff_t>(i)); dirty_=true; return m; }
void MoveList::clear() { moves_.clear(); dirty_=true; sanCache_.clear(); fanCache_.clear(); }
bool MoveList::addAll(const std::vector<Move>& ms) { if(ms.empty()) return false; moves_.insert(moves_.end(),ms.begin(),ms.end()); dirty_=true; return true; }
bool MoveList::addAll(std::size_t i,const std::vector<Move>& ms) { if(i>moves_.size()) throw std::out_of_range("MoveList index"); if(ms.empty()) return false; moves_.insert(moves_.begin()+static_cast<std::ptrdiff_t>(i),ms.begin(),ms.end()); dirty_=true; return true; }

Board MoveList::replayTo(std::size_t count) const {
    Board b; if(!b.setFen(startFen_)) throw MoveConversionError("Invalid start FEN");
    count=std::min(count,moves_.size());
    for(std::size_t i=0;i<count;++i) {
        Move m=moves_[i]; Undo u;
        if(isNullMove(m)) b.makeNullMove(u); else if(!b.makeMove(m,u)) throw MoveConversionError("Illegal move at index "+std::to_string(i)+": "+Board::moveToUci(m));
    }
    return b;
}

std::string MoveList::encode(const Board& input,Move m,bool fan) {
    if(isNullMove(m)) return "Z0";
    Board b=input;
    if(m.from>=64||m.to>=64||b.squares[m.from]==EMPTY) throw MoveConversionError("Invalid move to encode");
    Piece moving=b.squares[m.from]; PieceType type=typeOf(moving);
    std::string result;
    if(type==KING && std::abs(int(m.to&7)-int(m.from&7))>=2) {
        result=(int(m.to&7)>int(m.from&7))?"O-O":"O-O-O";
    } else {
        const bool capture=b.isCapture(m);
        if(fan) result=fanPiece(moving);
        else if(type!=PAWN) result.push_back(sanPiece(type));
        if(type!=PAWN) {
            std::vector<Move> legal; b.generateLegal(legal);
            std::vector<Move> ambiguous;
            for(Move x:legal) if(x.to==m.to&&x.from!=m.from&&typeOf(b.squares[x.from])==type) ambiguous.push_back(x);
            if(!ambiguous.empty()) {
                bool shareFile=false,shareRank=false;
                for(Move x:ambiguous) { shareFile |= (x.from&7)==(m.from&7); shareRank |= (x.from>>3)==(m.from>>3); }
                if(!shareFile) result.push_back(char('a'+(m.from&7)));
                else if(!shareRank) result.push_back(char('1'+(m.from>>3)));
                else result+=squareName(m.from);
            }
        } else if(capture) result.push_back(char('a'+(m.from&7)));
        if(capture) result.push_back('x');
        result+=squareName(m.to);
        if(m.promo) {
            result.push_back('=');
            PieceType promotionType = m.promo==1?KNIGHT:m.promo==2?BISHOP:m.promo==3?ROOK:QUEEN;
            Piece promoted=makePiece(b.side,promotionType);
            if(fan) result+=fanPiece(promoted); else result.push_back(sanPiece(typeOf(promoted)));
        }
    }
    Undo u; if(!b.makeMove(m,u)) throw MoveConversionError("Illegal move to encode: "+Board::moveToUci(m));
    if(b.inCheck(b.side)) {
        std::vector<Move> legal; b.generateLegal(legal);
        result+=(legal.empty() ? "#" : "+");
    }
    return result;
}

std::string MoveList::stripSanDecoration(std::string san) {
    san=StringUtil::replaceAll(std::move(san),"+","");
    san=StringUtil::replaceAll(std::move(san),"#","");
    san=StringUtil::replaceAll(std::move(san),"!","");
    san=StringUtil::replaceAll(std::move(san),"?","");
    san=StringUtil::replaceAll(std::move(san),"ep","");
    san=StringUtil::replaceAll(std::move(san),"0-0","O-O");
    san=StringUtil::replaceAll(std::move(san),"0-O","O-O");
    san=StringUtil::replaceAll(std::move(san),"O-0","O-O");
    san=StringUtil::replaceAll(std::move(san),"0-0-0","O-O-O");
    return san;
}

Move MoveList::decodeSan(const Board& b,const std::string& raw,bool fullValidation) {
    std::string san=stripSanDecoration(raw);
    san.erase(std::remove_if(san.begin(),san.end(),[](unsigned char c){return std::isspace(c);}),san.end());
    if(san.empty()) throw MoveConversionError("Empty SAN move");
    if(san=="Z0"||san=="z0") return nullMove();
    Board legalBoard=b; std::vector<Move> legal; legalBoard.generateLegal(legal);
    if(san=="O-O"||san=="O-O-O") {
        for(Move m:legal) if(typeOf(b.squares[m.from])==KING && std::abs(int(m.to&7)-int(m.from&7))>=2 && ((int(m.to&7)>int(m.from&7))==(san=="O-O"))) return m;
        throw MoveConversionError("Castling is not legal in this position: "+raw);
    }
    // Coordinate UCI/algebraic is accepted as a convenience by Java's move API.
    if(san.size()==4||san.size()==5) {
        int from=-1,to=-1;
        if(parseSquare(san.substr(0,2),from)&&parseSquare(san.substr(2,2),to)) {
            int promo=san.size()==5?promoFromChar(san[4]):0;
            for(Move m:legal) if(m.from==from&&m.to==to&&m.promo==promo) return m;
        }
    }
    int promo=0;
    auto eq=san.find('=');
    if(eq!=std::string::npos) { if(eq+1>=san.size()) throw MoveConversionError("Missing promotion piece: "+raw); promo=promoFromChar(san[eq+1]); san=san.substr(0,eq); }
    else if(san.size()>=3) {
        char last=san.back(); int p=promoFromChar(last); int dummy=-1;
        if(p && parseSquare(san.substr(san.size()-3,2),dummy)) { promo=p; san.pop_back(); }
    }
    if(san.size()<2) throw MoveConversionError("Missing SAN destination: "+raw);
    int to=-1; if(!parseSquare(san.substr(san.size()-2),to)) throw MoveConversionError("Invalid SAN destination: "+raw);
    std::string prefix=san.substr(0,san.size()-2);
    prefix.erase(std::remove(prefix.begin(),prefix.end(),'x'),prefix.end());
    PieceType wanted=PAWN;
    if(!prefix.empty() && std::string("KQRBN").find(prefix.front())!=std::string::npos) { char c=prefix.front(); prefix.erase(prefix.begin()); wanted=(c=='K'?KING:c=='Q'?QUEEN:c=='R'?ROOK:c=='B'?BISHOP:KNIGHT); }
    std::vector<Move> candidates;
    for(Move m:legal) {
        if(m.to!=to||m.promo!=promo||typeOf(b.squares[m.from])!=wanted) continue;
        bool matches=true;
        if(prefix.size()==1) {
            char c=prefix[0];
            if(c>='a'&&c<='h') matches=(m.from&7)==(c-'a');
            else if(c>='1'&&c<='8') matches=(m.from>>3)==(c-'1');
            else matches=false;
        } else if(prefix.size()==2) { int hint=-1; matches=parseSquare(prefix,hint)&&m.from==hint; }
        else if(!prefix.empty()) matches=false;
        if(matches) candidates.push_back(m);
    }
    if(candidates.empty()) throw MoveConversionError("No legal move matches SAN: "+raw+" in "+b.fen());
    if(candidates.size()>1) throw MoveConversionError("Ambiguous SAN move: "+raw);
    (void)fullValidation;
    return candidates.front();
}

std::vector<std::string> MoveList::toSanArray() const {
    if(!dirty_&&!sanCache_.empty()) return sanCache_;
    sanCache_.clear(); Board b; if(!b.setFen(startFen_)) throw MoveConversionError("Invalid starting FEN");
    for(Move m:moves_) { sanCache_.push_back(encode(b,m,false)); Undo u; if(isNullMove(m)) b.makeNullMove(u); else if(!b.makeMove(m,u)) throw MoveConversionError("Invalid stored move while encoding"); }
    dirty_=false; return sanCache_;
}
std::vector<std::string> MoveList::toFanArray() const {
    if(!dirty_&&!fanCache_.empty()) return fanCache_;
    fanCache_.clear(); Board b; if(!b.setFen(startFen_)) throw MoveConversionError("Invalid starting FEN");
    for(Move m:moves_) { fanCache_.push_back(encode(b,m,true)); Undo u; if(isNullMove(m)) b.makeNullMove(u); else if(!b.makeMove(m,u)) throw MoveConversionError("Invalid stored move while encoding"); }
    dirty_=false; return fanCache_;
}
namespace {
std::string join(const std::vector<std::string>& values,bool numbers) {
    std::ostringstream out;
    for(std::size_t i=0;i<values.size();++i) { if(numbers&&i%2==0) out<<(i/2+1)<<". "; out<<values[i]<<' '; }
    return out.str();
}
}
std::string MoveList::toSan() const { return join(toSanArray(),false); }
std::string MoveList::toSanWithMoveNumbers() const { return join(toSanArray(),true); }
std::string MoveList::toFan() const { return join(toFanArray(),false); }
std::string MoveList::toFanWithMoveNumbers() const { return join(toFanArray(),true); }

void MoveList::loadFromText(const std::string& text) {
    // Match the Java API: parse coordinate tokens into Move objects only. It
    // does not validate legality or advance its cached Board, and inserts each
    // parsed move at its increasing index (preserving any old tail entries).
    Board b; if(!b.setFen(startFen_)) throw MoveConversionError("Invalid starting FEN");
    Color sideToMove = b.side;
    std::istringstream in(StringUtil::normalize(text)); std::string tok;
    std::size_t insertAt = 0;
    while(in>>tok) {
        int from=-1,to=-1; if(tok.size()!=4&&tok.size()!=5) throw MoveConversionError("Invalid coordinate move: "+tok);
        if(!parseSquare(tok.substr(0,2),from)||!parseSquare(tok.substr(2,2),to)) throw MoveConversionError("Invalid coordinate move: "+tok);
        int promo=tok.size()==5?promoFromChar(tok[4]):0;
        if (tok.size()==5 && promo==0) throw MoveConversionError("Invalid promotion piece: "+tok);
        Move move{static_cast<uint8_t>(from),static_cast<uint8_t>(to),static_cast<uint8_t>(promo)};
        moves_.insert(moves_.begin()+static_cast<std::ptrdiff_t>(insertAt),move);
        ++insertAt;
        sideToMove=opposite(sideToMove);
    }
    (void)sideToMove; // Promotion color is encoded by PieceType only in native Move.
    dirty_=true;
}
void MoveList::addSanMove(const std::string& san,bool replay,bool fullValidation) {
    Board b;
    if(replay) { if(!b.setFen(startFen_)) throw MoveConversionError("Invalid starting FEN"); for(Move x:moves_) {Undo u; if(isNullMove(x)) b.makeNullMove(u); else if(!b.makeMove(x,u)) throw MoveConversionError("Invalid move in current list");} }
    else { b=replayTo(moves_.size()); }
    Move m=decodeSan(b,san,fullValidation); if(isNullMove(m)) { moves_.push_back(m); dirty_=true; return; }
    Undo u; if(!b.makeMove(m,u)) throw MoveConversionError("Illegal SAN move: "+san);
    moves_.push_back(m); dirty_=true;
}
void MoveList::loadFromSan(const std::string& text) {
    // Java resets its thread-local parsing board to startFen but appends parsed
    // SAN moves to the inherited LinkedList instead of clearing existing ones.
    Board b; if(!b.setFen(startFen_)) throw MoveConversionError("Invalid starting FEN");
    std::istringstream in(StringUtil::normalize(text)); std::string token;
    while(in>>token) {
        if(token.empty()||token[0]=='$'||token.find("...")!=std::string::npos) continue;
        auto dot=token.find('.'); if(dot!=std::string::npos) token=token.substr(dot+1);
        if(token.empty()||token=="1-0"||token=="0-1"||token=="1/2-1/2"||token=="*") continue;
        Move m=decodeSan(b,token,true);
        moves_.push_back(m); dirty_=true;
        Undo u; if(isNullMove(m)) b.makeNullMove(u); else if(!b.makeMove(m,u)) throw MoveConversionError("Invalid move in SAN text: "+token);
    }
}
std::string MoveList::getFen(int index,bool includeCounters) const {
    // Match the Java implementation's 1-based loop/early-return semantics.
    Board b; if(!b.setFen(startFen_)) throw MoveConversionError("Invalid start FEN");
    int i=0;
    for(Move m:moves_) { ++i; Undo u; if(isNullMove(m)) b.makeNullMove(u); else if(!b.makeMove(m,u)) throw MoveConversionError("Invalid stored move"); if(i>=index) { std::string f=b.fen(); if(!includeCounters) { std::istringstream in(f); std::string a,bx,c,d; in>>a>>bx>>c>>d; return a+" "+bx+" "+c+" "+d; } return f; } }
    return {};
}
std::string MoveList::getFen() const { return getFen(static_cast<int>(moves_.size()),true); }
std::string MoveList::toString() const {
    std::string value;
    for (Move move : moves_) {
        if (!value.empty()) value += ' ';
        value += move.toString();
    }
    return value;
}

int32_t MoveList::hashCode() const {
    // Java LinkedList.hashCode(), followed by the additional toString hash
    // included by Serendipity's MoveList override. Use unsigned arithmetic to
    // reproduce Java's defined 32-bit overflow without C++ signed-overflow UB.
    uint32_t listHash = 1;
    for (Move m : moves_) {
        uint32_t moveHash = 0;
        const std::string text = m.toString();
        for (unsigned char ch : text) moveHash = moveHash * 31u + uint32_t(ch);
        listHash = listHash * 31u + moveHash;
    }
    uint32_t textHash = 0;
    for (unsigned char ch : toString()) textHash = textHash * 31u + uint32_t(ch);
    return static_cast<int32_t>(listHash * 31u + textHash);
}

bool applyMoveNotation(Board& board,const std::string& notation) {
    // Try UCI coordinate notation first.
    std::vector<Move> legal; board.generateLegal(legal);
    for(Move m:legal) if(Board::moveToUci(m)==notation) { Undo u; return board.makeMove(m,u); }
    try {
        Move m=MoveList::decodeSan(board,notation,true);
        Undo u; return MoveList::isNullMoveValue(m) ? board.makeNullMove(u) : board.makeMove(m,u);
    } catch(...) { return false; }
}
}
