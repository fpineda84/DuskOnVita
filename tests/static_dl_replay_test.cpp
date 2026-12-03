#include "gfx_vgl/static_dl_replay.hpp"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>
#include <cstring>
using namespace twv::vita;

struct Event {
    uint8_t kind=0;
    uint16_t address=0;
    std::vector<uint8_t> bytes;
    bool operator==(const Event&) const = default;
};
static void push32(std::vector<uint8_t>& b,uint32_t w) {
    b.push_back(uint8_t(w>>24));b.push_back(uint8_t(w>>16));b.push_back(uint8_t(w>>8));b.push_back(uint8_t(w));
}
static std::vector<Event> original(const std::vector<uint8_t>& buf) {
    std::vector<Event> events;
    size_t p=0;
    while(p<buf.size()) {
        const uint8_t cmd=buf[p++];
        if(!cmd) continue;
        if(cmd==0x61) { // bp
            assert(p+4<=buf.size());
            events.push_back({cmd,0,{buf.begin()+p,buf.begin()+p+4}});p+=4;
        } else if(cmd==0x08) {
            assert(p+5<=buf.size());
            const uint8_t a=buf[p++];
            events.push_back({cmd,a,{buf.begin()+p,buf.begin()+p+4}});p+=4;
        } else if(cmd==0x10) {
            assert(p+4<=buf.size());
            const uint32_t hdr=static_dl_be32(buf.data()+p);p+=4;
            const size_t bytes=((hdr>>16)+1)*4;
            assert(p+bytes<=buf.size());
            events.push_back({cmd,uint16_t(hdr),{buf.begin()+p,buf.begin()+p+bytes}});p+=bytes;
        } else assert(false);
    }
    return events;
}
static void replay_event(const StaticDlOp& op,const uint8_t* b,std::vector<Event>& out) {
    switch(op.kind) {
    case StaticDlOpKind::BP: {
        std::vector<uint8_t> bytes;push32(bytes,op.value);
        out.push_back({0x61,0,std::move(bytes)});break;
    }
    case StaticDlOpKind::CP: {
        std::vector<uint8_t> bytes;push32(bytes,op.value);
        out.push_back({0x08,op.cpRegister,std::move(bytes)});break;
    }
    case StaticDlOpKind::XF: {
        const auto* start=b+op.dataOffset;
        out.push_back({0x10,op.xfAddress,{start,start+op.xfWords*4}});break;
    }
    }
}
int main() {
    StaticDlReplay<> cache;
    std::mt19937 rng{0x7A11DA1u};
    uint64_t total=0;
    for(uint32_t round=1;round<=4000;++round) {
        std::vector<uint8_t> data;
        const int steps=1+int(rng()%100);
        for(int i=0;i<steps;++i) {
            const auto kind=rng()%4;
            if(kind==0) data.push_back(0);
            if(kind==1) { data.push_back(0x61);push32(data,(uint32_t(0x80|(rng()%0x60))<<24)|(rng()&0xFFFFFF)); }
            if(kind==2) { data.push_back(0x08);data.push_back(uint8_t(rng()));push32(data,rng()); }
            if(kind==3) {const uint16_t len=1+uint16_t(rng()%16);data.push_back(0x10);
                push32(data,(uint32_t(len-1)<<16)|uint16_t(rng()));
                for(uint16_t j=0;j<len;++j)push32(data,rng());}
        }
        const auto expected=original(data);
        std::vector<Event> got;
        auto sink=[&](const StaticDlOp& o,const uint8_t* b){replay_event(o,b,got);};
        const auto a=cache.run(data.data(),uint32_t(data.size()),round,sink);
        assert(a.code==StaticDlResultCode::Compiled && got.empty());
        for(int i=0;i<5;++i){got.clear();const auto b=cache.run(data.data(),uint32_t(data.size()),round,sink);
            assert(b.replayed() && got==expected);total+=got.size();}
        // New generation at the same address must not reuse stale commands.
        got.clear();const auto d=cache.run(data.data(),uint32_t(data.size()),round+10000,sink);
        assert(d.code==StaticDlResultCode::Compiled && got.empty());
        got.clear();assert(cache.run(data.data(),uint32_t(data.size()),round+10000,sink).replayed());
        assert(got==expected);
    }
    // Invalid/truncated/side-effecting command streams fall back and stay rejected.
    for(auto input : {std::vector<uint8_t>{0x80,0x00},std::vector<uint8_t>{0x61,0x45,0,0,2},
                      std::vector<uint8_t>{0x10,0,3,0,0,1},std::vector<uint8_t>{0x08,1,2,3},
                      std::vector<uint8_t>{0x61,0,1,2}}) {
        auto sink=[](const StaticDlOp&,const uint8_t*){assert(false);};
        assert(cache.run(input.data(),uint32_t(input.size()),0xDEADBEEFu,sink).code==StaticDlResultCode::Unsupported);
        assert(cache.run(input.data(),uint32_t(input.size()),0xDEADBEEFu,sink).code==StaticDlResultCode::Unsupported);
    }
    std::printf("Stage 4 static DL predecode: %llu operations replayed; randomized parity and fallback checks passed\n",
                (unsigned long long)total);
}
