#pragma once
// Stage 5 experimental: trace *actual* GX command boundaries when Aurora processes a
// stable J3D display list for the first time. Subsequent calls replay the typed BP,
// CP and XF operations without re-parsing bytes; geometry and special commands are
// executed by the original Aurora interpreter on their exact original byte ranges.
//
// This is NOT a native J3D renderer. It preserves dynamic GX state and current
// geometry decode by delegating each raw command to Aurora.
// No VitaSDK, Aurora or heap management outside this cache.
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace twv::vita {
enum class MixedDlKind : uint8_t { Nop=0, BP=1, CP=2, XF=3, Draw=4, Raw=5 };
struct MixedDlCommand {
    uint32_t offset = 0, bytes = 0;
    MixedDlKind kind = MixedDlKind::Raw;
};

template<std::size_t Sets=128, std::size_t Ways=4>
class MixedStaticDlCache {
    static_assert(Sets && ((Sets & (Sets-1)) == 0) && Ways);
public:
    static constexpr uint32_t MaxBytes=32768, MaxCommands=512;
    struct Entry {
        const uint8_t* address=nullptr;
        uint32_t size=0,id=0;
        uint64_t serial=0;
        bool used=false,complete=false,rejected=false;
        std::vector<MixedDlCommand> commands;
        uint32_t stateOps=0,rawOps=0;
    };
private:
    std::array<std::array<Entry,Ways>,Sets> slots_{};
    uint64_t serial_=0;
    static std::size_t bucket(const uint8_t* address,uint32_t size,uint32_t id) noexcept {
        const uintptr_t ptr=reinterpret_cast<uintptr_t>(address);
        return ((ptr >> 4) ^ (size_t(id) * 0x9e3779b1u) ^ size) & (Sets-1);
    }
public:
    // The caller owns list lifetime and invalidation generation. No cache entry can
    // survive a new id for the same address/bytes.
    Entry* find(const uint8_t* data,uint32_t size,uint32_t id) noexcept {
        if(!data || !size || !id)return nullptr;
        for(auto& e:slots_[bucket(data,size,id)])
            if(e.used && e.address==data && e.size==size && e.id==id) {
                e.serial=++serial_;
                return &e;
            }
        return nullptr;
    }
    Entry* prepare(const uint8_t* data,uint32_t size,uint32_t id) noexcept {
        if(!data || !size || !id)return nullptr;
        auto& b=slots_[bucket(data,size,id)];
        Entry* victim=&b[0];
        for(auto& e:b) {
            if(!e.used){victim=&e;break;}
            if(e.serial<victim->serial)victim=&e;
        }
        victim->address=data;victim->size=size;victim->id=id;
        victim->serial=++serial_;victim->used=true;
        victim->complete=false;victim->rejected=size>MaxBytes;
        victim->commands.clear();victim->stateOps=0;victim->rawOps=0;
        return victim;
    }
    static void record(Entry* e,const uint8_t* source,uint32_t start,uint32_t end) noexcept {
        if(!e || e->rejected || e->complete)return;
        if(source!=e->address || end<=start || end>e->size ||
           e->commands.size()>=MaxCommands ||
           (!e->commands.empty() && e->commands.back().offset+e->commands.back().bytes!=start) ||
           (e->commands.empty() && start!=0)) {
            e->rejected=true;return;
        }
        const uint8_t command=source[start];
        // Nested Aurora static-list calls could evict this entry while it is
        // replayed recursively. Keep them exclusively on the original path.
        if(command==0x50 && end-start>=3 && source[start+1]==0x00 && source[start+2]==0x42){
            e->rejected=true;return;
        }
        MixedDlKind kind=MixedDlKind::Raw;
        if(command==0 && end-start==1)kind=MixedDlKind::Nop;
        else if(command==0x61 && end-start==5 && source[start+1]!=0x45)kind=MixedDlKind::BP;
        else if(command==0x08 && end-start==6)kind=MixedDlKind::CP;
        else if(command==0x10 && end-start>=9) {
            const uint32_t count=((uint32_t(source[start+1])<<8)|source[start+2])+1;
            if(count<=(end-start-5)/4 && 5+count*4==end-start)kind=MixedDlKind::XF;
        }
        else if(command>=0x80 && end-start>=3)kind=MixedDlKind::Draw;
        // Other opcodes (indexed matrix loads, Aurora-specific commands, nested
        // lists) use the exact original interpreter on their bounded range.
        e->commands.push_back({start,end-start,kind});
        if(kind==MixedDlKind::BP || kind==MixedDlKind::CP || kind==MixedDlKind::XF)++e->stateOps;
        else if(kind!=MixedDlKind::Nop)++e->rawOps;
    }
    static void finish(Entry* e,uint32_t processed,bool drawDone) noexcept {
        if(!e)return;
        if(drawDone || processed!=e->size || e->commands.empty() ||
           e->commands.back().offset+e->commands.back().bytes!=e->size)
            e->rejected=true;
        e->complete=true;
        if(e->rejected){e->commands.clear();e->stateOps=0;e->rawOps=0;}
    }
};
} // namespace twv::vita
