// SPDX-License-Identifier: GPL-3.0-or-later
// Texture memory reserve, pure decisions (vk_texture_reserve.cpp): which images take reserved memory, how much to keep ready, and when
// a block is made or given back. No Vulkan calls, so the host tests check it without a device.
#pragma once

#include <cstdint>

#include <vulkan/vulkan.h>

namespace nxrt::gfx::texres {

constexpr uint64_t kMiB = 1ull << 20;

// Plain sampled images only: render targets and storage images keep the driver's own (often dedicated) memory.
inline bool eligible_image(VkImageUsageFlags usage, VkImageCreateFlags flags, VkSampleCountFlagBits samples, VkImageTiling tiling) {
    constexpr VkImageUsageFlags kNo = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                      VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT |
                                      VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
    constexpr VkImageCreateFlags kNoFlags = VK_IMAGE_CREATE_SPARSE_BINDING_BIT | VK_IMAGE_CREATE_SPARSE_RESIDENCY_BIT |
                                            VK_IMAGE_CREATE_SPARSE_ALIASED_BIT | VK_IMAGE_CREATE_ALIAS_BIT |
                                            VK_IMAGE_CREATE_DISJOINT_BIT | VK_IMAGE_CREATE_PROTECTED_BIT;
    return (usage & VK_IMAGE_USAGE_SAMPLED_BIT) && !(usage & kNo) && !(flags & kNoFlags) && samples == VK_SAMPLE_COUNT_1_BIT &&
           tiling == VK_IMAGE_TILING_OPTIMAL;
}

// An image fits when it takes at most half a block (bigger ones would waste most of a block).
inline bool fits_block(uint64_t image_bytes, uint64_t block_bytes) { return image_bytes > 0 && image_bytes <= block_bytes / 2; }

// [gfx] texture_reserve_mb = auto: how much ready memory to keep, from the size of the GPU's own memory.
// Integrated GPUs: off, their "video memory" is the system RAM the game also needs.
inline uint64_t auto_reserve_bytes(uint64_t device_heap_bytes, bool discrete) {
    if (!discrete) return 0;
    if (device_heap_bytes >= 16ull * 1024 * kMiB) return 512 * kMiB;
    if (device_heap_bytes >= 10ull * 1024 * kMiB) return 256 * kMiB;
    if (device_heap_bytes >= 6ull * 1024 * kMiB) return 128 * kMiB;
    return 0;   // small cards: no reserve, every byte goes to the game
}

// Blocks to add now so that at least `target` bytes are free, never past the budget headroom.
inline uint32_t blocks_to_add(uint64_t free_bytes, uint64_t target, uint64_t block_bytes, uint64_t heap_usage, uint64_t heap_budget) {
    if (!block_bytes || free_bytes >= target) return 0;
    uint32_t n = static_cast<uint32_t>((target - free_bytes + block_bytes - 1) / block_bytes);
    const uint64_t cap = heap_budget - heap_budget / 10;   // keep 10 % of the budget for everything else
    while (n && heap_usage + uint64_t(n) * block_bytes > cap) --n;
    return n;
}

// An empty block goes back to the driver when the others still hold twice the target free, or when GPU memory runs short.
inline bool release_empty_block(uint64_t free_bytes, uint64_t target, uint64_t block_bytes, uint64_t heap_usage, uint64_t heap_budget) {
    if (free_bytes < block_bytes) return false;
    return free_bytes - block_bytes >= 2 * target || heap_usage > heap_budget - heap_budget / 10;
}

}  // namespace nxrt::gfx::texres
