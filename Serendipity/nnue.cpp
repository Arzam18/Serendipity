#include "engine.hpp"
#include <fstream>
#include <cstring>
#include <sstream>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#ifdef SERENDIPITY_EMBEDDED_NET
extern "C" const unsigned char serendipity_nnue_start[];
extern "C" const unsigned char serendipity_nnue_end[];
#endif

namespace serendipity {
namespace {
constexpr int COLOR_STRIDE = 64*6;
constexpr int PIECE_STRIDE = 64;
constexpr int NET_BYTES = (FEATURES*INPUT_BUCKETS*HIDDEN + HIDDEN + HIDDEN*2*OUTPUT_BUCKETS + OUTPUT_BUCKETS) * 2;
constexpr int inputMap[64] = {
    0,0,1,1,2,2,3,3, 4,4,4,4,5,5,5,5,
    6,6,6,6,6,6,6,6, 6,6,6,6,6,6,6,6,
    6,6,6,6,6,6,6,6, 6,6,6,6,6,6,6,6,
    6,6,6,6,6,6,6,6, 6,6,6,6,6,6,6,6
};
inline int16_t readI16(const unsigned char* p) {
    return static_cast<int16_t>(uint16_t(p[0]) | (uint16_t(p[1])<<8));
}
}

bool Network::load(const std::string& path,std::string& error) {
    loaded_=false;
    std::vector<unsigned char> file;
    const unsigned char* data=nullptr; size_t size=0;
#ifdef SERENDIPITY_EMBEDDED_NET
    const unsigned char* embeddedBegin=&serendipity_nnue_start[0];
    const unsigned char* embeddedEnd=&serendipity_nnue_end[0];
    if(path.empty() && embeddedEnd>embeddedBegin) {
        data=embeddedBegin; size=size_t(embeddedEnd-embeddedBegin);
    }
#endif
    if(!data) {
        std::string filename=path.empty()?"net2.nnue":path;
        std::ifstream in(filename,std::ios::binary);
        if(!in){error="Cannot open NNUE network: "+filename;return false;}
        file.assign(std::istreambuf_iterator<char>(in),{});data=file.data();size=file.size();
    }
    // Match the original Java loader: it reads the serialized tensors in order
    // and closes the stream without requiring EOF. Some official network files
    // therefore contain trailing bytes after the model payload. Only the first
    // NET_BYTES bytes are model data; any trailing bytes are intentionally ignored.
    if(size<NET_BYTES) {
        std::ostringstream s;s<<"NNUE file too small: expected at least "<<NET_BYTES
                              <<" model bytes, got "<<size;
        error=s.str();return false;
    }
    size_t off=0;
    l1_.resize(size_t(FEATURES)*INPUT_BUCKETS*HIDDEN);
    for(size_t i=0;i<l1_.size();++i,off+=2)l1_[i]=readI16(data+off);
    for(int i=0;i<HIDDEN;++i,off+=2)bias_[i]=readI16(data+off);
    // The Java serializer writes L2 weights interleaved by output bucket.
    for(int i=0;i<HIDDEN*2;++i)for(int b=0;b<OUTPUT_BUCKETS;++b,off+=2)l2_[b][i]=readI16(data+off);
    for(int b=0;b<OUTPUT_BUCKETS;++b,off+=2)outBias_[b]=readI16(data+off);
    loaded_=true;return true;
}

int Network::bucket(const Board& board,Color perspective) const {
    int k=board.kingSquare(perspective);if(k<0)return 0;
    if(perspective==BLACK)k^=56;
    return inputMap[k];
}

int Network::featureIndex(int sq,Piece p,Color perspective) const {
    int pc=int(p)-1;int pieceColor=pc/6;int type=pc%6;
    if(perspective==BLACK){pieceColor^=1;sq^=56;}
    return pieceColor*COLOR_STRIDE+type*PIECE_STRIDE+sq;
}

void Network::applyFeature(int16_t* acc,int b,int feature,int sign) const {
    const int16_t* w=l1_.data()+(size_t(b*FEATURES+feature)*HIDDEN);
#if defined(__aarch64__) && defined(__ARM_NEON)
    for(int i=0;i<HIDDEN;i+=8){
        int16x8_t a=vld1q_s16(acc+i),v=vld1q_s16(w+i);
        a=sign>0?vaddq_s16(a,v):vsubq_s16(a,v);
        vst1q_s16(acc+i,a);
    }
#else
    for(int i=0;i<HIDDEN;++i){uint16_t a;std::memcpy(&a,acc+i,2);uint16_t v;std::memcpy(&v,w+i,2);a=uint16_t(a+(sign>0?v:uint16_t(0-v)));std::memcpy(acc+i,&a,2);}
#endif
}

void Network::refresh(const Board& board,Color perspective,int16_t* out) const {
    std::memcpy(out,bias_.data(),sizeof(int16_t)*HIDDEN);
    int b=bucket(board,perspective);
    for(int sq=0;sq<64;++sq){Piece p=board.squares[sq];if(p!=EMPTY)applyFeature(out,b,featureIndex(sq,p,perspective),1);}
}

void Network::update(const std::array<Piece,64>& oldSquares,int oldKingSquare,const Board& newBoard,Color perspective,const int16_t* previous,int16_t* out) const {
    int oldBucket=oldKingSquare<0?0:inputMap[perspective==BLACK?(oldKingSquare^56):oldKingSquare];
    if(oldBucket!=bucket(newBoard,perspective)){refresh(newBoard,perspective,out);return;}
    std::memcpy(out,previous,sizeof(int16_t)*HIDDEN);
    int b=bucket(newBoard,perspective);
    for(int sq=0;sq<64;++sq){Piece oldp=oldSquares[sq],newp=newBoard.squares[sq];if(oldp==newp)continue;if(oldp!=EMPTY)applyFeature(out,b,featureIndex(sq,oldp,perspective),-1);if(newp!=EMPTY)applyFeature(out,b,featureIndex(sq,newp,perspective),1);}
}

int Network::evaluate(const Board& board,const std::array<std::array<int16_t,HIDDEN>,2>& acc) const {
    if(!loaded_)return 0;
    int pieces=0;for(Piece p:board.squares)if(p!=EMPTY)++pieces;
    int outBucket=std::clamp((pieces-2)/4,0,7);
    const int16_t* w=l2_[outBucket].data();
    const int16_t* us=acc[board.side].data();
    const int16_t* them=acc[opposite(board.side)].data();
    uint32_t sumBits=0;
#if defined(__aarch64__) && defined(__ARM_NEON)
    int32x4_t sum=vdupq_n_s32(0);
    const int16x8_t zero=vdupq_n_s16(0), maxv=vdupq_n_s16(255);
    for(int i=0;i<HIDDEN;i+=4){
        int16x4_t a16=vmin_s16(vmax_s16(vld1_s16(us+i),vget_low_s16(zero)),vget_low_s16(maxv));
        int16x4_t b16=vmin_s16(vmax_s16(vld1_s16(them+i),vget_low_s16(zero)),vget_low_s16(maxv));
        int32x4_t a=vmovl_s16(a16),b=vmovl_s16(b16);
        int32x4_t wa=vmovl_s16(vld1_s16(w+i));
        int32x4_t wb=vmovl_s16(vld1_s16(w+HIDDEN+i));
        sum=vaddq_s32(sum,vmulq_s32(vmulq_s32(a,a),wa));
        sum=vaddq_s32(sum,vmulq_s32(vmulq_s32(b,b),wb));
    }
    alignas(16) int32_t lanes[4];vst1q_s32(lanes,sum);
    sumBits=uint32_t(lanes[0])+uint32_t(lanes[1])+uint32_t(lanes[2])+uint32_t(lanes[3]);
#else
    for(int i=0;i<HIDDEN;++i){int a=std::clamp<int>(us[i],0,255),b=std::clamp<int>(them[i],0,255);sumBits+=uint32_t(a*a)*uint32_t(int32_t(w[i]));sumBits+=uint32_t(b*b)*uint32_t(int32_t(w[HIDDEN+i]));}
#endif
    int32_t eval;std::memcpy(&eval,&sumBits,sizeof(eval));
    eval/=255;eval+=outBias_[outBucket];eval*=400;eval/=(255*64);
    return eval;
}

void AccumulatorStack::loadFromCache(const Board& board, Color perspective, int16_t* out) {
    CacheEntry& entry = cache_[size_t(perspective)][size_t(net_.bucket(board, perspective))];
    if (!entry.valid) {
        net_.refresh(board, perspective, entry.values.data());
    } else {
        // The cache entry is tied to one king-input bucket. Reapply only the
        // piece-square differences since this bucket was last used, exactly
        // like Java AccumulatorCache.updateFromCache().
        std::array<int16_t,HIDDEN> updated{};
        net_.update(entry.squares, entry.kingSquare, board, perspective,
                    entry.values.data(), updated.data());
        entry.values = updated;
    }
    entry.squares = board.squares;
    entry.kingSquare = board.kingSquare(perspective);
    entry.valid = true;
    std::memcpy(out, entry.values.data(), sizeof(entry.values));
}

void AccumulatorStack::init(const Board& board) {
    ply_ = 0;
    loadFromCache(board, WHITE, stack_[0][WHITE].data());
    loadFromCache(board, BLACK, stack_[0][BLACK].data());
}

void AccumulatorStack::push(const std::array<Piece,64>& oldSquares, int oldWhiteKing,
                             int oldBlackKing, const Board& newBoard) {
    if (ply_ >= MAX_PLY) return;
    ++ply_;
    for (Color perspective : {WHITE, BLACK}) {
        const int oldKing = perspective == WHITE ? oldWhiteKing : oldBlackKing;
        const int oldBucket = oldKing < 0 ? 0 :
            inputMap[perspective == BLACK ? (oldKing ^ 56) : oldKing];
        const int newBucket = net_.bucket(newBoard, perspective);
        int16_t* destination = stack_[ply_][perspective].data();
        if (oldBucket == newBucket) {
            net_.update(oldSquares, oldKing, newBoard, perspective,
                        stack_[ply_-1][perspective].data(), destination);
        } else {
            // When the king crosses a bucket boundary, use the matching cached
            // accumulator rather than rebuilding all 768 input features.
            loadFromCache(newBoard, perspective, destination);
        }
    }
}
}
