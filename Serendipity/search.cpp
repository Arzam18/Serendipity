#include "engine.hpp"
#include <cmath>
#include <thread>
#include <numeric>

namespace serendipity {
namespace {
constexpr int BOUND_NONE=0, BOUND_UPPER=1, BOUND_LOWER=2, BOUND_EXACT=3;
constexpr int pieceValue[6]={100,320,335,510,950,20000};
Move decodeMove(uint32_t c) { return Move{uint8_t(c&63),uint8_t((c>>6)&63),uint8_t((c>>12)&7)}; }
int promotionValue(int code) { static const int v[5]={0,320,335,510,950}; return v[std::clamp(code,0,4)]; }
}

void TranspositionTable::resize(int mb) {
    mb=std::clamp(mb,1,4096);
    size_t bytes=size_t(mb)*1024*1024;
    size_t n=std::max<size_t>(1,bytes/sizeof(Entry));
    size_t pow2=1;while((pow2<<1)<=n)pow2<<=1;
    table_.assign(pow2,Entry{});age_=0;
}
void TranspositionTable::clear(){std::fill(table_.begin(),table_.end(),Entry{});++age_;}
TranspositionTable::Entry* TranspositionTable::probe(uint64_t key){if(table_.empty())return nullptr;return &table_[size_t(key)&(table_.size()-1)];}
void TranspositionTable::store(uint64_t key,Move move,int score,int eval,int depth,int bound,int ply) {
    if(table_.empty()) return;
    Entry& e=table_[size_t(key)&(table_.size()-1)];
    if(e.key!=key || bound==BOUND_EXACT || depth>=e.depth-3 || e.age!=age_) {
        if(score>MATE-256)score+=ply;else if(score< -MATE+256)score-=ply;
        e.key=key;e.move=move.valid()?move.code():0;e.score=int16_t(std::clamp(score,-32767,32767));e.eval=int16_t(std::clamp(eval,-32767,32767));e.depth=int8_t(std::clamp(depth,-1,120));e.bound=int8_t(bound);e.age=age_;
    }
}

Searcher::Searcher(const Network& network,TranspositionTable& tt):net_(network),tt_(tt) { }

int Searcher::scoreToTT(int s,int ply) const {if(s>MATE-256)return s+ply;if(s< -MATE+256)return s-ply;return s;}
int Searcher::scoreFromTT(int s,int ply) const {if(s>MATE-256)return s-ply;if(s< -MATE+256)return s+ply;return s;}

bool Searcher::shouldStop() {
    if(stop_&&stop_->load(std::memory_order_relaxed))return true;
    if(limits_.nodes>0&&nodes_>=uint64_t(limits_.nodes))return true;
    if((nodes_&1023)==0 && timeLimitMs_>0) {
        auto now=std::chrono::steady_clock::now();
        if(now>=deadline_)return true;
    }
    return false;
}

int Searcher::evaluate(const Board& b) {
    int v=net_.evaluate(b,accum_->current());
    int material=0;for(Piece p:b.squares)if(p!=EMPTY){PieceType t=typeOf(p);if(t==BISHOP||t==KNIGHT)material+=3;else if(t==ROOK)material+=5;else if(t==QUEEN)material+=10;}
    v=v*(206+material)/256;
    return std::clamp(v,-(MATE-MAX_PLY),MATE-MAX_PLY);
}

int Searcher::moveScore(const Board& b,Move m,Move ttMove,int ply) const {
    if(m==ttMove&&ttMove.valid())return 20000000;
    Piece moving=b.squares[m.from],captured=b.squares[m.to];
    if(captured==EMPTY&&typeOf(moving)==PAWN&&m.to==b.ep&&(m.from&7)!=(m.to&7))captured=makePiece(opposite(b.side),PAWN);
    if(captured!=EMPTY){int victim=pieceValue[typeOf(captured)],attacker=pieceValue[typeOf(moving)];return 10000000+victim*16-attacker+(m.promo?promotionValue(m.promo):0);}
    if(m.promo)return 9000000+promotionValue(m.promo);
    if(ply<MAX_PLY){if(m==killers_[ply][0])return 8000000;if(m==killers_[ply][1])return 7990000;}
    return history_[b.side][m.from][m.to];
}

int Searcher::qsearch(Board& b,int alpha,int beta,int ply) {
    ++nodes_;seldepth_=std::max(seldepth_,ply);
    if((nodes_&1023)==0&&shouldStop())return 0;
    if(ply>=MAX_PLY-1)return evaluate(b);
    if(ply>0&&b.isDraw())return 0;
    bool check=b.inCheck(b.side);
    int stand=-INF;
    if(!check){stand=evaluate(b);if(stand>=beta)return stand;if(stand>alpha)alpha=stand;}
    std::vector<Move> moves;b.generatePseudo(moves,!check);
    std::sort(moves.begin(),moves.end(),[&](Move a,Move c){return moveScore(b,a,Move{},ply)>moveScore(b,c,Move{},ply);});
    int legal=0,best=check?-INF:stand;
    for(Move m:moves){
        if(shouldStop())break;
        auto oldSquares=b.squares;int oldWK=b.kingSquare(WHITE),oldBK=b.kingSquare(BLACK);
        Undo u;if(!b.makeMove(m,u))continue;
        if(b.inCheck(opposite(b.side))){b.unmakeMove(m,u);continue;}
        ++legal;accum_->push(oldSquares,oldWK,oldBK,b);
        int score=-qsearch(b,-beta,-alpha,ply+1);
        accum_->pop();b.unmakeMove(m,u);
        if(score>best)best=score;
        if(score>alpha)alpha=score;
        if(alpha>=beta)break;
    }
    if(check&&legal==0)return -MATE+ply;
    if(!check&&legal==0){std::vector<Move> allLegal;b.generateLegal(allLegal);if(allLegal.empty())return 0;}
    return best;
}

int Searcher::alphaBeta(Board& b,int depth,int alpha,int beta,int ply,bool pvNode,bool allowNull) {
    if(ply>=MAX_PLY-1)return evaluate(b);
    if(depth<=0)return qsearch(b,alpha,beta,ply);
    ++nodes_;seldepth_=std::max(seldepth_,ply);pv_[ply].clear();
    if((nodes_&1023)==0&&shouldStop())return 0;
    if(ply>0&&b.isDraw())return 0;
    const int originalAlpha=alpha;
    bool inCheck=b.inCheck(b.side);
    auto* entry=tt_.probe(b.hash);
    bool ttHit=entry&&entry->key==b.hash&&entry->bound!=BOUND_NONE;
    Move ttMove=ttHit&&entry->move?decodeMove(entry->move):Move{};
    if(!pvNode&&ttHit&&entry->depth>=depth){
        int t=scoreFromTT(entry->score,ply);
        if(entry->bound==BOUND_EXACT||(entry->bound==BOUND_LOWER&&t>=beta)||(entry->bound==BOUND_UPPER&&t<=alpha))return t;
    }
    int staticEval=inCheck?0:evaluate(b);
    if(!pvNode&&!inCheck&&depth<=3&&staticEval-105*depth>=beta)return staticEval-105*depth;

    // A conservative null-move-style pruning is intentionally omitted until null-position
    // repetition and accumulator semantics can be reproduced exactly.
    std::vector<Move> moves;b.generateLegal(moves);
    if(moves.empty())return inCheck?-MATE+ply:0;
    std::sort(moves.begin(),moves.end(),[&](Move a,Move c){return moveScore(b,a,ttMove,ply)>moveScore(b,c,ttMove,ply);});

    int best=-INF;Move bestMove{};int searched=0;
    for(Move m:moves){
        if(shouldStop())break;
        bool quiet=b.isQuiet(m);
        if(!inCheck&&!pvNode&&depth<=3&&searched>0&&quiet&&staticEval+depth*110<=alpha)continue;
        auto oldSquares=b.squares;int oldWK=b.kingSquare(WHITE),oldBK=b.kingSquare(BLACK);
        Undo u;if(!b.makeMove(m,u))continue;
        accum_->push(oldSquares,oldWK,oldBK,b);
        int score;
        int reduction=0;
        if(searched>=3&&depth>=3&&quiet&&!inCheck&&!pvNode){
            reduction=int(std::log(double(depth))*std::log(double(searched+1))/2.25);
            reduction=std::clamp(reduction,0,depth-2);
        }
        if(searched==0){score=-alphaBeta(b,depth-1,-beta,-alpha,ply+1,pvNode,true);}
        else {
            score=-alphaBeta(b,depth-1-reduction,-alpha-1,-alpha,ply+1,false,true);
            if(score>alpha&&reduction>0)score=-alphaBeta(b,depth-1,-alpha-1,-alpha,ply+1,false,true);
            if(score>alpha&&score<beta)score=-alphaBeta(b,depth-1,-beta,-alpha,ply+1,pvNode,true);
        }
        accum_->pop();b.unmakeMove(m,u);++searched;
        if(score>best){best=score;bestMove=m;}
        if(score>alpha){
            alpha=score;
            pv_[ply].clear();pv_[ply].push_back(m);
            const auto& child=pv_[ply+1];pv_[ply].insert(pv_[ply].end(),child.begin(),child.end());
        }
        if(alpha>=beta){
            if(quiet){if(killers_[ply][0]!=m){killers_[ply][1]=killers_[ply][0];killers_[ply][0]=m;}int& h=history_[b.side][m.from][m.to];h=std::clamp(h+depth*depth*24,-16000,16000);}
            break;
        }
    }
    if(searched==0&&best==-INF)return inCheck?-MATE+ply:0;
    int bound=best<=originalAlpha?BOUND_UPPER:(best>=beta?BOUND_LOWER:BOUND_EXACT);
    tt_.store(b.hash,bestMove,best,staticEval,depth,bound,ply);
    return best;
}

Move Searcher::search(Board board,const SearchLimits& limits,const std::function<void(const SearchInfo&)>& callback,std::atomic<bool>& stop) {
    limits_=limits;stop_=&stop;nodes_=0;seldepth_=0;start_=std::chrono::steady_clock::now();
    timeLimitMs_=0;
    if(limits_.movetime>=0)timeLimitMs_=std::max<int64_t>(1,limits_.movetime);
    else if(!limits_.infinite){int64_t remain=board.side==WHITE?limits_.wtime:limits_.btime;int64_t inc=board.side==WHITE?limits_.winc:limits_.binc;if(remain>=0){int mtg=std::max(1,limits_.movestogo);timeLimitMs_=std::max<int64_t>(10,remain/mtg+inc*3/4);timeLimitMs_=std::min<int64_t>(timeLimitMs_,std::max<int64_t>(10,remain*8/10));}}
    deadline_=start_+std::chrono::milliseconds(std::max<int64_t>(1,timeLimitMs_));
    accum_=std::make_unique<AccumulatorStack>(net_);accum_->init(board);
    std::vector<Move> legal;board.generateLegal(legal);if(legal.empty())return Move{};
    Move bestMove=legal.front();int previous=0;
    int maxDepth=std::clamp(limits_.depth,1,MAX_PLY-1);
    for(int depth=1;depth<=maxDepth;++depth){
        if(shouldStop())break;
        int window=depth>=4?24:INF;int alpha=std::max(-INF,previous-window),beta=std::min(INF,previous+window);int score=0;
        for(;;){
            score=alphaBeta(board,depth,alpha,beta,0,true,true);
            if(shouldStop())break;
            if(score<=alpha){alpha=std::max(-INF,alpha-window);window*=2;continue;}
            if(score>=beta){beta=std::min(INF,beta+window);window*=2;continue;}
            break;
        }
        if(shouldStop())break;
        previous=score;
        if(!pv_[0].empty())bestMove=pv_[0][0];
        SearchInfo info;info.depth=depth;info.seldepth=seldepth_;info.score=score;info.nodes=nodes_;
        info.timeMs=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start_).count();info.pv=pv_[0];
        if(callback)callback(info);
        if(std::abs(score)>MATE-256)break;
    }
    return bestMove;
}
}
