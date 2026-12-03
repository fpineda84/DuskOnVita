#pragma once
// Stage 4 experimental: compile safe, immutable GX static register lists into
// typed operations once; on later calls replay the operations without parsing the
// GameCube byte stream again. No VitaSDK/Aurora dependencies.
//
// IMPORTANT: Callers must use GXInvalidateDisplayListStatic whenever a list's
// bytes may change. The key includes the static-list generation ID. Unsupported
// lists always fall back to Aurora's original process(). No geometry drawing,
// indexed loads, Aurora subcommands, nested lists or draw-done triggers are cached.
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace twv::vita {
enum class StaticDlOpKind : uint8_t { BP=1, CP=2, XF=3 };
struct StaticDlOp {
    StaticDlOpKind kind{};
    uint8_t cpRegister=0;
    uint16_t xfAddress=0;
    uint16_t xfWords=0;
    uint32_t value=0;
    uint32_t dataOffset=0;
};
enum class StaticDlResultCode : uint32_t { Bypass=0, Compiled=1, Replayed=2, Unsupported=3 };
struct StaticDlResult {
    StaticDlResultCode code = StaticDlResultCode::Bypass;
    uint32_t operations=0;
    bool replayed() const noexcept { return code == StaticDlResultCode::Replayed; }
};

inline uint32_t static_dl_be32(const uint8_t* p) noexcept {
    return uint32_t(p[0])<<24 | uint32_t(p[1])<<16 | uint32_t(p[2])<<8 | uint32_t(p[3]);
}
inline bool compile_static_dl_ops(const uint8_t* data, uint32_t size,
                                  std::vector<StaticDlOp>& ops) {
    ops.clear();
    // Limit both parsing time and memory. Large shape lists take the original path.
    if (!data || !size || size > 8192) return false;
    uint32_t at=0;
    while (at < size) {
        const uint8_t cmd=data[at];
        if(cmd==0) { ++at; continue; }  // GX_NOP/padding has no effects.
        if(ops.size() >= 256) { ops.clear(); return false; }
        const uint32_t left=size-at;
        StaticDlOp op{};
        if(cmd==0x61) { // GX_LOAD_BP_REG: opcode + one big-endian word.
            if(left<5) break;
            op.kind=StaticDlOpKind::BP;
            op.value=static_dl_be32(data+at+1);
            // GXDrawDone terminates process() immediately. Do not cache lists
            // with commands whose stream-level control flow matters.
            if((op.value >> 24)==0x45) break;
            at+=5;
        } else if(cmd==0x08) { // GX_LOAD_CP_REG: opcode, address, word.
            if(left<6) break;
            op.kind=StaticDlOpKind::CP;
            op.cpRegister=data[at+1];
            op.value=static_dl_be32(data+at+2);
            at+=6;
        } else if(cmd==0x10) { // GX_LOAD_XF_REG: header + N big-endian words.
            if(left<5) break;
            const uint32_t header=static_dl_be32(data+at+1);
            const uint32_t words=(header>>16)+1;
            if(words > (left-5)/4 || words>UINT16_MAX) break;
            op.kind=StaticDlOpKind::XF;
            op.xfAddress=uint16_t(header);
            op.xfWords=uint16_t(words);
            op.dataOffset=at+5;
            at+=5+words*4;
        } else {
            // Draws, indexed loads, Aurora commands and unknown opcodes must
            // retain Aurora's exact original parser and draw pipeline.
            break;
        }
        ops.push_back(op);
    }
    if(at!=size) { ops.clear(); return false; }
    return true;
}

template<std::size_t Sets=128, std::size_t Ways=4>
class StaticDlReplay {
    static_assert(Sets && (Sets&(Sets-1))==0 && Ways>0);
    struct Entry {
        const uint8_t* address=nullptr;
        uint32_t bytes=0, identity=0;
        uint64_t lastUse=0;
        bool initialized=false, supported=false;
        std::vector<StaticDlOp> commands;
    };
    std::array<std::array<Entry,Ways>,Sets> slots_{};
    uint64_t useSerial_=0;
public:
    // Returns Compiled on first supported sighting; caller executes the original
    // interpreter once. On a subsequent hit, invokes sink(op, original_bytes)
    // in the same command order and returns Replayed.
    template<class Sink>
    StaticDlResult run(const uint8_t* data,uint32_t size,uint32_t id,Sink&& sink) {
        if(!data || !size || !id) return {};
        const uintptr_t addr=reinterpret_cast<uintptr_t>(data);
        const size_t bucket=((addr>>4) ^ (size_t(id)*0x9e3779b1u) ^ size_t(size)) & (Sets-1);
        Entry* victim=nullptr;
        for(auto& candidate:slots_[bucket]) {
            if(candidate.initialized && candidate.address==data && candidate.bytes==size &&
               candidate.identity==id) {
                candidate.lastUse=++useSerial_;
                if(!candidate.supported) return {StaticDlResultCode::Unsupported,0};
                for(const auto& command:candidate.commands) sink(command,data);
                return {StaticDlResultCode::Replayed, uint32_t(candidate.commands.size())};
            }
            if(!victim || !candidate.initialized || candidate.lastUse<victim->lastUse) victim=&candidate;
        }
        victim->initialized=true;
        victim->address=data;
        victim->bytes=size;
        victim->identity=id;
        victim->lastUse=++useSerial_;
        victim->supported=compile_static_dl_ops(data,size,victim->commands);
        return {victim->supported ? StaticDlResultCode::Compiled : StaticDlResultCode::Unsupported,
                uint32_t(victim->commands.size())};
    }
};
} // namespace twv::vita
