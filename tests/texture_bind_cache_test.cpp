// Host-only correctness test: cached binds must leave each slot with exactly the
// same descriptor as the unoptimized path, over randomized command sequences.
#include "gfx_gxm/texture_bind_cache.hpp"
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

struct Descriptor { uint32_t words[4]{}; };
static_assert(sizeof(Descriptor) == 16);
int main() {
    using Cache = twv::gxm::TextureBindCache<Descriptor, 16>;
    Cache cache;
    Descriptor a{{1,2,3,4}}, b{{1,2,3,5}};
    assert(cache.should_bind(3,a));  // disabled => real bind
    cache.enable(true);
    assert(cache.should_bind(3,a));
    assert(!cache.should_bind(3,a));
    assert(cache.should_bind(3,b));
    assert(cache.should_bind(4,b)); // a different slot
    cache.reset();
    assert(cache.should_bind(3,b));
    assert(cache.should_bind(16,b)); // conservative out-of-range fallback
    cache.enable(false);
    assert(cache.should_bind(3,b) && cache.should_bind(3,b));

    cache.enable(true);
    std::array<Descriptor,16> reference{};
    std::array<Descriptor,16> optimized{};
    uint32_t seed = 0x8e11a22u;
    auto rnd = [&]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
    uint64_t binds = 0;
    for (unsigned i=0;i<1000000;++i) {
        // Realistic patterns: most consecutive requests repeat, with occasional
        // texture changes and scene/program invalidations.
        const unsigned slot = rnd() % 16;
        Descriptor next = reference[slot];
        if (i < 16 || (rnd() % 4) == 0) next.words[rnd() % 4] = rnd();
        if ((i % 127) == 0) cache.reset();
        reference[slot] = next;
        if (cache.should_bind(slot,next)) { optimized[slot] = next; ++binds; }
        assert(std::memcmp(&reference[slot],&optimized[slot],sizeof next) == 0);
    }
    assert(cache.skipped() > 100000 && binds > 0);
    for (unsigned i=0;i<16;++i)
        assert(std::memcmp(&reference[i],&optimized[i],sizeof(Descriptor)) == 0);
    std::printf("texture_bind_cache_test OK: %llu actual of 1000000 synthetic requests (%llu skipped)\n",
      static_cast<unsigned long long>(binds),
      static_cast<unsigned long long>(cache.skipped()));
}
