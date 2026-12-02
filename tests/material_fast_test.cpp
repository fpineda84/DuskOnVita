#include "gfx_gxm/material_fast.hpp"
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

struct FakeVertexVariant {
    TwvVitaVertexLayout layout{};
    std::array<uint8_t, TwvVertexAttributeCount> formats{}, counts{};
    unsigned id = 0;
};
struct FakeFragmentVariant {uint32_t blend;unsigned id;};

static uint32_t reference_vertex(const std::vector<FakeVertexVariant>& v, const TwvVitaDrawState& s) {
    for (uint32_t i=0;i<v.size();++i)
        if (std::memcmp(&v[i].layout, &s.vertex_layout, sizeof s.vertex_layout)==0 &&
            std::memcmp(v[i].formats.data(),s.vertex_formats,TwvVertexAttributeCount)==0 &&
            std::memcmp(v[i].counts.data(),s.vertex_counts,TwvVertexAttributeCount)==0) return i;
    return twv::gxm::NoVariant;
}
int main() {
    // All combinations of eight fragment samplers preserve ordering and skip absent units.
    for(unsigned mask=0;mask<256;++mask) {
        twv::gxm::ActiveTextureUnits active;
        for(unsigned i=0;i<8;++i)if(mask&(1u<<i)) active.add(i);
        unsigned n=0;
        for(unsigned i=0;i<8;++i)if(mask&(1u<<i)) assert(active.units[n++]==i);
        assert(n==active.count);
    }
    std::mt19937 rng(20261202);
    std::vector<FakeVertexVariant> variants;
    std::vector<FakeFragmentVariant> fragments;
    uint32_t lastVertex=twv::gxm::NoVariant,lastFragment=twv::gxm::NoVariant;
    uint64_t vertexFastHits=0, fragmentFastHits=0;
    for(unsigned i=0;i<256;++i) {
        FakeVertexVariant v;
        v.layout.stride=uint32_t(i%11*4+16);
        v.layout.offsets[0]=i*4;
        v.layout.components[0]=uint8_t(i%4+1);
        v.formats[0]=uint8_t(i%6);
        v.counts[0]=uint8_t(i%4+1);
        v.id=i;
        variants.push_back(v);
        fragments.push_back({uint32_t(i*1721u+7u),i});
    }
    TwvVitaDrawState state{};
    for(unsigned round=0;round<1000000;++round) {
        // Long bursts of the same material with intermittent state changes.
        const uint32_t idx=(round%19<14)?(round/19)%256:rng()%256;
        const auto& want=variants[idx];
        state.vertex_layout=want.layout;
        std::memcpy(state.vertex_formats,want.formats.data(),TwvVertexAttributeCount);
        std::memcpy(state.vertex_counts,want.counts.data(),TwvVertexAttributeCount);
        if(round%97==0) state.vertex_layout.stride+=3; // intentional cache miss
        const uint32_t expected=reference_vertex(variants,state);
        const uint32_t found=twv::gxm::find_vertex_variant(variants,lastVertex,state);
        assert(found==expected);
        if(found==lastVertex)++vertexFastHits;
        lastVertex=found;
        const uint32_t blend=fragments[idx].blend+(round%113==0 ? 17u : 0u);
        uint32_t expectedFragment=twv::gxm::NoVariant;
        for(uint32_t i=0;i<fragments.size();++i)if(fragments[i].blend==blend){expectedFragment=i;break;}
        const uint32_t frag=twv::gxm::find_fragment_variant(fragments,lastFragment,blend);
        assert(frag==expectedFragment);
        if(frag==lastFragment)++fragmentFastHits;
        lastFragment=frag;
    }
    assert(vertexFastHits>10000 && fragmentFastHits>10000);
    std::printf("Stage 3 material lookup: 1,000,000 requests matched baseline; fast hits v=%llu f=%llu\n",
                (unsigned long long)vertexFastHits,(unsigned long long)fragmentFastHits);
}
