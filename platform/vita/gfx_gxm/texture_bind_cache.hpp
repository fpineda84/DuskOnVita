#pragma once
// Reuse an already-bound GXM texture descriptor on a fragment slot.
// SDK-independent: compatible with SceGxmTexture and with host test descriptors.
// The owner must reset() after BeginScene and any context state operation that
// may invalidate texture binding state. Only call should_bind() after the final
// sampler words have been applied to the descriptor.
#include <array>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace twv::gxm {
template <class Descriptor, unsigned Slots = 16>
class TextureBindCache {
    static_assert(std::is_trivially_copyable<Descriptor>::value,
                  "GXM texture descriptor must be trivially copyable");
    static_assert(Slots > 0 && Slots <= 32, "slot mask is 32 bits");
public:
    void enable(bool on) noexcept { enabled_ = on; reset(); }
    bool enabled() const noexcept { return enabled_; }
    void reset() noexcept { valid_ = 0; }
    // Returns true when the backend must issue sceGxmSetFragmentTexture.
    // An out-of-range slot always falls back to a real bind.
    bool should_bind(unsigned slot, const Descriptor& descriptor) noexcept {
        ++requests_;
        if (!enabled_ || slot >= Slots) return true;
        const uint32_t bit = uint32_t(1) << slot;
        if ((valid_ & bit) && std::memcmp(&bound_[slot], &descriptor, sizeof descriptor) == 0) {
            ++skipped_;
            return false;
        }
        std::memcpy(&bound_[slot], &descriptor, sizeof descriptor);
        valid_ |= bit;
        return true;
    }
    uint64_t requests() const noexcept { return requests_; }
    uint64_t skipped() const noexcept { return skipped_; }
private:
    bool enabled_ = false;
    uint32_t valid_ = 0;
    std::array<Descriptor, Slots> bound_{};
    uint64_t requests_ = 0, skipped_ = 0;
};
}  // namespace twv::gxm
