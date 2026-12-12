#include "engine.hpp"
#include <iostream>
#include <sstream>
#include <thread>
#include <mutex>
#include <iomanip>
#include <cstring>

using namespace serendipity;
namespace {
std::mutex outputMutex;
void out(const std::string& s){std::lock_guard<std::mutex> lock(outputMutex);std::cout<<s<<std::endl;}
std::string scoreText(int score){
    std::ostringstream s;
    if(std::abs(score)>MATE-256){int plies=MATE-std::abs(score);int mate=(plies+1)/2;if(score<0)mate=-mate;s<<"mate "<<mate;}
    else s<<"cp "<<score;
    return s.str();
}
SearchLimits parseGo(const std::vector<std::string>& t,Color side){
    SearchLimits l;
    for(size_t i=1;i<t.size();++i){
        auto number=[&](int64_t& v){if(i+1<t.size()){try{v=std::stoll(t[++i]);}catch(...){v=-1;}}};
        if(t[i]=="wtime")number(l.wtime);else if(t[i]=="btime")number(l.btime);
        else if(t[i]=="winc")number(l.winc);else if(t[i]=="binc")number(l.binc);
        else if(t[i]=="movetime")number(l.movetime);else if(t[i]=="nodes")number(l.nodes);
        else if(t[i]=="movestogo"){int64_t v=l.movestogo;number(v);l.movestogo=int(std::max<int64_t>(1,v));}
        else if(t[i]=="depth"){int64_t v=l.depth;number(v);l.depth=int(std::clamp<int64_t>(v,1,MAX_PLY-1));}
        else if(t[i]=="infinite"||t[i]=="ponder")l.infinite=true;
    }
    return l;
}
void printInfo(const SearchInfo& i){
    std::ostringstream s;uint64_t nps=i.timeMs>0?i.nodes*1000/uint64_t(i.timeMs):i.nodes*1000;
    s<<"info depth "<<i.depth<<" seldepth "<<i.seldepth<<" score "<<scoreText(i.score)
     <<" nodes "<<i.nodes<<" nps "<<nps<<" time "<<i.timeMs<<" pv";
    for(Move m:i.pv)s<<' '<<Board::moveToUci(m);
    out(s.str());
}
void printPerft(Board b,int depth){
    if(depth<=0){out("Nodes searched: 1");return;}
    std::vector<Move> moves;b.generateLegal(moves);uint64_t total=0;
    for(Move m:moves){Undo u;b.makeMove(m,u);uint64_t n=b.perft(depth-1);b.unmakeMove(m,u);total+=n;out(Board::moveToUci(m)+":\t"+std::to_string(n));}
    out("Nodes searched:\t"+std::to_string(total));
}
bool selfTest(){
    struct Case{const char* fen;int depth;uint64_t expected;};
    const Case tests[]={
      {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",4,197281},
      {"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",3,97862},
      {"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - -",4,43238},
      {"r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",3,9467},
      {"rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",3,62379},
      {"r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",3,89890}
    };
    bool ok=true;
    for(const auto& t:tests){Board b;if(!b.setFen(t.fen)){std::cerr<<"SELFTEST FEN parse failed\n";return false;}uint64_t got=b.perft(t.depth);std::cout<<"perft depth "<<t.depth<<": "<<got<<" expected "<<t.expected<<std::endl;if(got!=t.expected)ok=false;}
    return ok;
}

bool selfTestNetwork(const std::string& path){
    Network net;std::string error;if(!net.load(path,error)){std::cerr<<"NNUE load failed: "<<error<<std::endl;return false;}
    auto check=[&](Board& b,AccumulatorStack& acc){
        for(Color c:{WHITE,BLACK}){std::array<int16_t,HIDDEN> full{};net.refresh(b,c,full.data());if(std::memcmp(full.data(),acc.current()[c].data(),sizeof(full))!=0){std::cerr<<"Accumulator mismatch for "<<(c==WHITE?"white":"black")<<" at "<<b.fen()<<std::endl;return false;}}
        return true;
    };
    Board b;AccumulatorStack acc(net);acc.init(b);
    const char* seq[]={"e2e4","a7a6","e4e5","d7d5","e5d6","g8f6","g1f3","b8c6","f1e2","e7e6","e1g1"};
    if(!check(b,acc))return false;
    for(const char* ms:seq){auto old=b.squares;int wk=b.kingSquare(WHITE),bk=b.kingSquare(BLACK);Undo u;if(!b.applyUciMove(ms)){// applyUciMove updates the board itself; reconstruct the undo delta for NNUE parity below.
            std::cerr<<"Illegal self-test move "<<ms<<std::endl;return false;
        }
        acc.push(old,wk,bk,b);if(!check(b,acc))return false;
    }
    Board p;if(!p.setFen("7k/P7/8/8/8/8/8/7K w - - 0 1"))return false;
    AccumulatorStack promotion(net);promotion.init(p);auto old=p.squares;int wk=p.kingSquare(WHITE),bk=p.kingSquare(BLACK);
    if(!p.applyUciMove("a7a8q")) return false;
    promotion.push(old,wk,bk,p);
    if(!check(p,promotion))return false;
    std::cout<<"NNUE load and incremental accumulator checks passed; eval="<<net.evaluate(b,acc.current())<<std::endl;
    return true;
}
}

int main(int argc,char** argv){
    if(argc>=3&&std::string(argv[1])=="--nnue-test")return selfTestNetwork(argv[2])?0:1;
    if(argc>=2&&std::string(argv[1])=="--perft"){
        Board b;int depth=argc>=3?std::stoi(argv[2]):4;
        if(argc>=4){std::string fen;for(int i=3;i<argc;++i){if(i>3)fen+=' ';fen+=argv[i];}if(!b.setFen(fen)){std::cerr<<"Invalid FEN\n";return 2;}}
        auto t0=std::chrono::steady_clock::now();uint64_t n=b.perft(depth);auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-t0).count();
        std::cout<<"Nodes searched: "<<n<<"\nTime spent (ms): "<<ms<<"\nNodes per second: "<<(ms? n*1000/uint64_t(ms):n*1000)<<std::endl;return 0;
    }
    if(argc>=2&&std::string(argv[1])=="--selftest")return selfTest()?0:1;

    Network network;std::string netError;
    bool netOk=network.load("",netError);
    if(!netOk)std::cerr<<"info string NNUE not loaded: "<<netError<<" (perft remains available)\n";
    Board board;TranspositionTable tt;tt.resize(4);
    std::atomic<bool> stop{false};std::thread worker;
    int hashMb=4;std::string nnueFile="net2.nnue";
    auto joinWorker=[&](){if(worker.joinable()){stop.store(true);worker.join();}stop.store(false);};
    std::string line;
    while(std::getline(std::cin,line)){
        std::istringstream iss(line);std::vector<std::string> tok;std::string v;while(iss>>v)tok.push_back(v);if(tok.empty())continue;
        const std::string& cmd=tok[0];
        if(cmd=="uci"){
            out("id name Serendipity C++ Native");out("id author Shawn Xu / native port");
            out("option name Hash type spin default 4 min 1 max 4096");
            out("option name Threads type spin default 1 min 1 max 1");
            out("option name NNUEFile type string default net2.nnue");out("uciok");
        } else if(cmd=="isready")out("readyok");
        else if(cmd=="quit"){joinWorker();break;}
        else if(cmd=="stop"){joinWorker();}
        else if(cmd=="ucinewgame"){joinWorker();tt.clear();board=Board();}
        else if(cmd=="setoption"){
            joinWorker();std::string name,value;size_t n=0;
            for(size_t i=1;i<tok.size();++i){if(tok[i]=="name"){n=i+1;while(n<tok.size()&&tok[n]!="value"){if(!name.empty())name+=' ';name+=tok[n++];}if(n<tok.size()&&tok[n]=="value")++n;for(;n<tok.size();++n){if(!value.empty())value+=' ';value+=tok[n];}break;}}
            if(name=="Hash"){try{hashMb=std::clamp(std::stoi(value),1,4096);tt.resize(hashMb);}catch(...){out("info string invalid Hash value");}}
            else if(name=="Threads"){if(value!="1")out("info string native build currently supports Threads=1");}
            else if(name=="NNUEFile"){nnueFile=value;netOk=network.load(nnueFile,netError);if(!netOk)out("info string NNUE load failed: "+netError);}
        } else if(cmd=="position"){
            joinWorker();size_t i=1;
            if(i<tok.size()&&tok[i]=="startpos"){board=Board();++i;}
            else if(i<tok.size()&&tok[i]=="fen"){
                ++i;std::string fen;
                for(int n=0;n<6&&i<tok.size()&&tok[i]!="moves";++n,++i){if(!fen.empty())fen+=' ';fen+=tok[i];}
                if(!board.setFen(fen))out("info string invalid FEN");
            }
            if(i<tok.size()&&tok[i]=="moves"){
                ++i;for(;i<tok.size();++i)if(!board.applyUciMove(tok[i])){out("info string illegal move in position: "+tok[i]);break;}
            }
        } else if(cmd=="go"){
            joinWorker();if(!netOk){out("info string ERROR: NNUE network is required for search");out("bestmove 0000");continue;}
            SearchLimits limits=parseGo(tok,board.side);Board root=board;stop.store(false);
            worker=std::thread([&,root,limits]() mutable {
                Searcher searcher(network,tt);
                Move best=searcher.search(root,limits,printInfo,stop);
                out("bestmove "+(best.valid()?Board::moveToUci(best):std::string("0000")));
            });
        } else if(cmd=="perft"){
            joinWorker();int depth=tok.size()>1?std::max(0,std::stoi(tok[1])):4;printPerft(board,depth);
        } else if(cmd=="eval"){
            joinWorker();if(!netOk){out("info string NNUE network is required for eval");continue;}AccumulatorStack acc(network);acc.init(board);out("info string eval "+std::to_string(network.evaluate(board,acc.current())));
        } else if(cmd=="d")out(board.fen());
    }
    joinWorker();return 0;
}
