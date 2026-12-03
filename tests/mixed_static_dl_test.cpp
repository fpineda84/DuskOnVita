#include "gfx_vgl/mixed_static_dl.hpp"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <random>
#include <algorithm>
using namespace twv::vita;
static void be32(std::vector<uint8_t>& b,uint32_t x){
    b.push_back(uint8_t(x>>24));b.push_back(uint8_t(x>>16));
    b.push_back(uint8_t(x>>8));b.push_back(uint8_t(x));
}
struct Event {MixedDlKind kind;std::vector<uint8_t> bytes;bool operator==(const Event&)const=default;};
int main(){
    MixedStaticDlCache<> cache;
    std::mt19937 g(0xDA5C2026u);
    uint64_t replayState=0,replayRaw=0;
    for(uint32_t trial=1;trial<10000;++trial){
        std::vector<uint8_t> data;
        std::vector<Event> reference;
        const unsigned ops=1+g()%90;
        for(unsigned i=0;i<ops;++i){
            std::vector<uint8_t> cmd;
            switch(g()%6){
            case 0:cmd={0};break;
            case 1:cmd={0x61};be32(cmd,(0x80+(g()%0x40))<<24 | (g()&0xffffff));break;
            case 2:cmd={0x08,uint8_t(g())};be32(cmd,g());break;
            case 3:{unsigned n=1+g()%7;cmd={0x10};be32(cmd,((n-1)<<16)|(g()&0xffff));for(unsigned k=0;k<n;++k)be32(cmd,g());break;}
            case 4:cmd={0x80,0x00,0x03};for(unsigned k=0;k<15;++k)cmd.push_back(uint8_t(g()));break;
            default:cmd={0x20,0x10,0x22,0x08,0x44};break;
            }
            MixedDlKind kind=MixedDlKind::Raw;
            if(cmd[0]==0)kind=MixedDlKind::Nop;
            else if(cmd[0]==0x61)kind=MixedDlKind::BP;
            else if(cmd[0]==0x08)kind=MixedDlKind::CP;
            else if(cmd[0]==0x10)kind=MixedDlKind::XF;
            else if(cmd[0]>=0x80)kind=MixedDlKind::Draw;
            reference.push_back({kind,cmd});
            data.insert(data.end(),cmd.begin(),cmd.end());
        }
        const uint32_t id=trial;
        auto* e=cache.prepare(data.data(),uint32_t(data.size()),id);
        assert(e && !e->complete);
        size_t off=0;
        for(const Event& ev:reference){
            auto* ptr=cache.find(data.data(),uint32_t(data.size()),id);
            assert(ptr==e);
            MixedStaticDlCache<>::record(e,data.data(),uint32_t(off),uint32_t(off+ev.bytes.size()));
            off+=ev.bytes.size();
        }
        MixedStaticDlCache<>::finish(e,uint32_t(data.size()),false);
        assert(e->complete && !e->rejected && e->commands.size()==reference.size());
        auto* hit=cache.find(data.data(),uint32_t(data.size()),id);
        assert(hit==e);
        std::vector<Event> replay;
        for(const auto& op:hit->commands){
            std::vector<uint8_t> bytes(data.begin()+op.offset,data.begin()+op.offset+op.bytes);
            replay.push_back({op.kind,std::move(bytes)});
            if(op.kind==MixedDlKind::BP||op.kind==MixedDlKind::CP||op.kind==MixedDlKind::XF)++replayState;
            else if(op.kind!=MixedDlKind::Nop)++replayRaw;
        }
        assert(replay==reference);
        // A new generation can't reuse a stale list even at the same address.
        assert(cache.find(data.data(),uint32_t(data.size()),id+100000)==nullptr);
    }
    // Reject gap, overlap, truncation, premature termination, giant lists and
    // a draw-done register command, rather than accidentally changing control flow.
    const std::vector<uint8_t> b{0x61,0x45,0,0,0};
    auto* e=cache.prepare(b.data(),uint32_t(b.size()),12345);
    MixedStaticDlCache<>::record(e,b.data(),0,5);
    MixedStaticDlCache<>::finish(e,5,false);
    assert(e->complete && e->stateOps==0);
    e=cache.prepare(b.data(),uint32_t(b.size()),12346);
    MixedStaticDlCache<>::record(e,b.data(),1,5);
    MixedStaticDlCache<>::finish(e,5,false);
    assert(e->rejected);
    e=cache.prepare(b.data(),uint32_t(b.size()),12347);
    MixedStaticDlCache<>::record(e,b.data(),0,5);
    MixedStaticDlCache<>::finish(e,5,true);
    assert(e->rejected);
    // Nested static list: reject rather than replay a recursive cache entry.
    const std::vector<uint8_t> nested{0x50,0x00,0x42,0,0,0};
    e=cache.prepare(nested.data(),uint32_t(nested.size()),12348);
    MixedStaticDlCache<>::record(e,nested.data(),0,uint32_t(nested.size()));
    MixedStaticDlCache<>::finish(e,uint32_t(nested.size()),false);
    assert(e->rejected);
    std::printf("Stage 5 mixed-list tape: %llu state ops, %llu raw ops, 9999 generated lists; replay parity and rejection checks passed\n",
      (unsigned long long)replayState,(unsigned long long)replayRaw);
}
