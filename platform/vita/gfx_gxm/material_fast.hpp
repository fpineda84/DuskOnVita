#pragma once
// Stage 3: reuse the last successfully resolved shader variant and iterate only the
// sampler slots that exist in the linked fragment program. SDK independent.
// The exact layout, stored component formats/counts, and blend key must match;
// otherwise the ordinary slow lookup (or compilation) still runs.
#include "gfx_vgl/gpu_api.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace twv::gxm {
constexpr uint32_t NoVariant = UINT32_MAX;

struct ActiveTextureUnits {
    std::array<uint8_t, 8> units{};
    uint8_t count = 0;
    void add(unsigned unit) noexcept {
        // Called only once, in ascending order, for each shader sampler found in describe_program.
        if (unit < 8 && count < units.size()) units[count++] = static_cast<uint8_t>(unit);
    }
};

template<class Variant>
uint32_t find_vertex_variant(const std::vector<Variant>& variants, uint32_t hint,
                             const TwvVitaDrawState& state) noexcept {
    const auto matches = [&state](const Variant& v) noexcept {
        return std::memcmp(&v.layout, &state.vertex_layout, sizeof state.vertex_layout) == 0 &&
               std::memcmp(v.formats.data(), state.vertex_formats, TwvVertexAttributeCount) == 0 &&
               std::memcmp(v.counts.data(), state.vertex_counts, TwvVertexAttributeCount) == 0;
    };
    if (hint < variants.size() && matches(variants[hint])) return hint;
    for (uint32_t i = 0; i < variants.size(); ++i) {
        if (i != hint && matches(variants[i])) return i;
    }
    return NoVariant;
}

template<class Variant>
uint32_t find_fragment_variant(const std::vector<Variant>& variants, uint32_t hint,
                               uint32_t packedBlend) noexcept {
    if (hint < variants.size() && variants[hint].blend == packedBlend) return hint;
    for (uint32_t i = 0; i < variants.size(); ++i) {
        if (i != hint && variants[i].blend == packedBlend) return i;
    }
    return NoVariant;
}
} // namespace twv::gxm
