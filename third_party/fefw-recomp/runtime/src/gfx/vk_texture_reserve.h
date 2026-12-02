// SPDX-License-Identifier: GPL-3.0-or-later
// Texture memory reserve: GPU memory blocks made ahead on a background thread, so a new sampled texture never waits for the driver
// to allocate on the render thread. [gfx] texture_reserve_mb (auto, 0 = off), texture_reserve_block_mb. Decisions: vk_texture_reserve_logic.h.
#pragma once

#include <cstdint>
#include <memory>

#include <volk.h>
#include <vk_mem_alloc.h>

namespace nxrt::gfx {

class TextureReserve {
public:
    // Null when the reserve is off or the GPU has no suitable memory type.
    static std::unique_ptr<TextureReserve> create(VkDevice device, VkPhysicalDevice physical, VmaAllocator vma);
    ~TextureReserve();   // stops the thread; gives back the blocks no image uses any more

    bool eligible(const VkImageCreateInfo& ci) const;
    // Any thread. True: the image is bound to memory from a block and *out owns it (vmaDestroyImage frees it as usual).
    // False: nothing was allocated; the caller allocates the image itself.
    bool allocate(VkImage image, VmaAllocation* out);

    struct Impl;

private:
    explicit TextureReserve(Impl* impl);
    Impl* impl_;
};

// Hitch-log counter: eligible images that found no room in the reserve.
uint64_t texture_reserve_misses();

}  // namespace nxrt::gfx
