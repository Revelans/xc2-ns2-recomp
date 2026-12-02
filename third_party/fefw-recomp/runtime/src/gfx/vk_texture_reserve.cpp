// SPDX-License-Identifier: GPL-3.0-or-later
// Texture memory reserve. See vk_texture_reserve.h.
#include "vk_texture_reserve.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "nxrt/config.h"
#include "nxrt/gauge.h"
#include "nxrt/log.h"
#include "vk_texture_reserve_logic.h"

namespace nxrt::gfx {
namespace {

constexpr const char* kTag = "vk.texres";

std::atomic<uint64_t> g_misses{0};
const bool g_hitch_registered = (nxrt::hitch_add_counter("tex_reserve_misses", [] { return g_misses.load(std::memory_order_relaxed); }), true);

// One block: a VMA pool of exactly one block that never grows, so allocating from it never calls the driver.
struct Block {
    VmaPool pool = VK_NULL_HANDLE;
    std::atomic<int64_t> free{0};   // estimate: lowered by each allocation, refreshed from VMA by the thread
};

}  // namespace

struct TextureReserve::Impl {
    VkDevice device = VK_NULL_HANDLE;
    VmaAllocator vma = nullptr;
    uint32_t mem_type = 0;
    uint32_t heap = 0;
    uint64_t block_bytes = 0;
    uint64_t target = 0;

    std::mutex mu;                                // blocks (the list); allocations are made under it
    std::vector<std::unique_ptr<Block>> blocks;
    std::condition_variable cv;
    bool stop = false;
    std::thread thread;

    // counters for the summary line
    std::atomic<uint64_t> hits{0}, hit_bytes{0}, not_eligible{0}, too_big{0}, dedicated{0};
    uint64_t made = 0, released = 0, budget_skips = 0;

    VmaPool make_pool() {
        VmaPoolCreateInfo pci = {};
        pci.memoryTypeIndex = mem_type;
        pci.flags = VMA_POOL_CREATE_IGNORE_BUFFER_IMAGE_GRANULARITY_BIT;   // optimal-tiling images only
        pci.blockSize = block_bytes;
        pci.minBlockCount = 1;
        pci.maxBlockCount = 1;
        VmaPool p = VK_NULL_HANDLE;
        if (vmaCreatePool(vma, &pci, &p) != VK_SUCCESS) return VK_NULL_HANDLE;
        vmaSetPoolName(vma, p, "texture reserve");
        return p;
    }

    void refresh_locked(uint64_t& free_total, size_t& empty_idx) {
        free_total = 0;
        empty_idx = SIZE_MAX;
        for (size_t i = 0; i < blocks.size(); ++i) {
            VmaStatistics st = {};
            vmaGetPoolStatistics(vma, blocks[i]->pool, &st);
            const int64_t f = static_cast<int64_t>(st.blockBytes - st.allocationBytes);
            blocks[i]->free.store(f, std::memory_order_relaxed);
            free_total += static_cast<uint64_t>(f);
            if (st.allocationCount == 0) empty_idx = i;
        }
    }

    void run() {
        uint64_t last_log = 0, last_hits = ~0ull;
        auto t0 = std::chrono::steady_clock::now();
        for (;;) {
            uint64_t free_total = 0;
            size_t empty_idx = SIZE_MAX;
            VmaPool to_release = VK_NULL_HANDLE;
            VmaBudget budgets[VK_MAX_MEMORY_HEAPS] = {};
            {
                std::unique_lock<std::mutex> lk(mu);
                cv.wait_for(lk, std::chrono::milliseconds(250));
                if (stop) return;
                vmaGetHeapBudgets(vma, budgets);
                refresh_locked(free_total, empty_idx);
                if (empty_idx != SIZE_MAX &&
                    texres::release_empty_block(free_total, target, block_bytes, budgets[heap].usage, budgets[heap].budget)) {
                    to_release = blocks[empty_idx]->pool;   // empty under the lock, and allocations take the lock: nothing can land in it now
                    blocks.erase(blocks.begin() + static_cast<std::ptrdiff_t>(empty_idx));
                    free_total -= block_bytes;
                }
            }
            if (to_release) {
                vmaDestroyPool(vma, to_release);
                ++released;
            }
            vmaGetHeapBudgets(vma, budgets);
            const uint32_t add = texres::blocks_to_add(free_total, target, block_bytes, budgets[heap].usage, budgets[heap].budget);
            if (add == 0 && free_total < target) ++budget_skips;
            for (uint32_t i = 0; i < add; ++i) {
                VmaPool p = make_pool();   // the driver allocation happens here, off the render thread and outside the lock
                if (!p) break;
                auto b = std::make_unique<Block>();
                b->pool = p;
                b->free.store(static_cast<int64_t>(block_bytes), std::memory_order_relaxed);
                std::lock_guard<std::mutex> lk(mu);
                blocks.push_back(std::move(b));
                ++made;
            }
            const uint64_t now_s = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - t0).count());
            const uint64_t h = hits.load(std::memory_order_relaxed);
            if (now_s - last_log >= 10 && h != last_hits) {
                last_log = now_s;
                last_hits = h;
                size_t n = 0;
                {
                    std::lock_guard<std::mutex> lk(mu);
                    n = blocks.size();
                }
                NXLOG_I(kTag, "texture reserve: %zu blocks (%llu MiB), %llu MiB free; images %llu (%llu MiB), no room %llu, kept out: render targets/storage %llu, "
                              "over half a block %llu, driver needs its own memory %llu; blocks made %llu, given back %llu, budget kept it small %llu times",
                        n, static_cast<unsigned long long>(n * block_bytes / texres::kMiB), static_cast<unsigned long long>(free_total / texres::kMiB),
                        static_cast<unsigned long long>(h), static_cast<unsigned long long>(hit_bytes.load() / texres::kMiB),
                        static_cast<unsigned long long>(g_misses.load()), static_cast<unsigned long long>(not_eligible.load()),
                        static_cast<unsigned long long>(too_big.load()), static_cast<unsigned long long>(dedicated.load()),
                        static_cast<unsigned long long>(made), static_cast<unsigned long long>(released), static_cast<unsigned long long>(budget_skips));
            }
        }
    }
};

TextureReserve::TextureReserve(Impl* impl) : impl_(impl) {}

std::unique_ptr<TextureReserve> TextureReserve::create(VkDevice device, VkPhysicalDevice physical, VmaAllocator vma) {
    VkPhysicalDeviceMemoryProperties mp = {};
    vkGetPhysicalDeviceMemoryProperties(physical, &mp);
    VkPhysicalDeviceProperties props = {};
    vkGetPhysicalDeviceProperties(physical, &props);
    // The memory type VMA picks for a typical game texture on the normal path (BC7 where the GPU has it, else RGBA8).
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.extent = {256, 256, 1};
    ci.mipLevels = 1;
    ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo aci = {};
    aci.usage = VMA_MEMORY_USAGE_AUTO;   // same as Device::create_image
    uint32_t type = 0;
    ci.format = VK_FORMAT_BC7_UNORM_BLOCK;
    if (vmaFindMemoryTypeIndexForImageInfo(vma, &ci, &aci, &type) != VK_SUCCESS) {
        ci.format = VK_FORMAT_R8G8B8A8_UNORM;
        if (vmaFindMemoryTypeIndexForImageInfo(vma, &ci, &aci, &type) != VK_SUCCESS) return nullptr;
    }
    const uint32_t heap = mp.memoryTypes[type].heapIndex;

    const std::string setting = config_get_str("gfx", "texture_reserve_mb", "auto");
    uint64_t target = 0;
    if (setting.empty() || setting == "auto") target = texres::auto_reserve_bytes(mp.memoryHeaps[heap].size, props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU);
    else target = static_cast<uint64_t>(std::max<int64_t>(0, config_get_int("gfx", "texture_reserve_mb", 0))) * texres::kMiB;
    if (!target) {
        NXLOG_I(kTag, "texture reserve: off");
        return nullptr;
    }
    const uint64_t block = static_cast<uint64_t>(std::clamp<int64_t>(config_get_int("gfx", "texture_reserve_block_mb", 128), 16, 1024)) * texres::kMiB;

    auto* impl = new Impl();
    impl->device = device;
    impl->vma = vma;
    impl->mem_type = type;
    impl->heap = heap;
    impl->block_bytes = block;
    impl->target = target;
    impl->thread = std::thread([impl] {
        log_set_thread_name("vk-texres");
        impl->run();
    });
    NXLOG_I(kTag, "texture reserve: keeps %llu MiB ready in %llu MiB blocks (memory type %u, heap %u of %llu MiB)", static_cast<unsigned long long>(target / texres::kMiB),
            static_cast<unsigned long long>(block / texres::kMiB), type, heap, static_cast<unsigned long long>(mp.memoryHeaps[heap].size / texres::kMiB));
    return std::unique_ptr<TextureReserve>(new TextureReserve(impl));
}

TextureReserve::~TextureReserve() {
    {
        std::lock_guard<std::mutex> lk(impl_->mu);
        impl_->stop = true;
    }
    impl_->cv.notify_all();
    if (impl_->thread.joinable()) impl_->thread.join();
    // Blocks still holding images stay (the process is ending or the device goes with them); empty ones go back.
    for (auto& b : impl_->blocks) {
        VmaStatistics st = {};
        vmaGetPoolStatistics(impl_->vma, b->pool, &st);
        if (st.allocationCount == 0) vmaDestroyPool(impl_->vma, b->pool);
    }
    delete impl_;
}

bool TextureReserve::eligible(const VkImageCreateInfo& ci) const {
    const bool ok = texres::eligible_image(ci.usage, ci.flags, ci.samples, ci.tiling);
    if (!ok) impl_->not_eligible.fetch_add(1, std::memory_order_relaxed);
    return ok;
}

bool TextureReserve::allocate(VkImage image, VmaAllocation* out) {
    Impl& s = *impl_;
    VkMemoryDedicatedRequirements ded = {VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
    VkMemoryRequirements2 req2 = {VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2};
    req2.pNext = &ded;
    VkImageMemoryRequirementsInfo2 ri = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2};
    ri.image = image;
    vkGetImageMemoryRequirements2(s.device, &ri, &req2);
    const VkMemoryRequirements& req = req2.memoryRequirements;
    if (ded.requiresDedicatedAllocation) { s.dedicated.fetch_add(1, std::memory_order_relaxed); return false; }
    if (!(req.memoryTypeBits & (1u << s.mem_type))) { s.not_eligible.fetch_add(1, std::memory_order_relaxed); return false; }
    if (!texres::fits_block(req.size, s.block_bytes)) { s.too_big.fetch_add(1, std::memory_order_relaxed); return false; }

    VmaAllocation alloc = nullptr;
    bool low = false;
    {
        std::lock_guard<std::mutex> lk(s.mu);
        const int64_t need = static_cast<int64_t>(req.size + req.alignment);
        for (auto it = s.blocks.rbegin(); it != s.blocks.rend(); ++it) {   // the newest blocks have the most room
            Block& b = **it;
            if (b.free.load(std::memory_order_relaxed) < need) continue;
            VmaAllocationCreateInfo aci = {};
            aci.pool = b.pool;
            aci.flags = VMA_ALLOCATION_CREATE_NEVER_ALLOCATE_BIT;
            if (vmaAllocateMemory(s.vma, &req, &aci, &alloc, nullptr) == VK_SUCCESS) {
                low = b.free.fetch_sub(static_cast<int64_t>(req.size), std::memory_order_relaxed) - static_cast<int64_t>(req.size) <
                      static_cast<int64_t>(s.block_bytes / 4);
                break;
            }
            b.free.store(0, std::memory_order_relaxed);   // fragmented: skip it until the thread looks again
            alloc = nullptr;
        }
    }
    if (!alloc || low) s.cv.notify_one();   // the thread tops the reserve up
    if (!alloc) {
        g_misses.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    if (vmaBindImageMemory(s.vma, alloc, image) != VK_SUCCESS) {
        vmaFreeMemory(s.vma, alloc);
        return false;
    }
    s.hits.fetch_add(1, std::memory_order_relaxed);
    s.hit_bytes.fetch_add(req.size, std::memory_order_relaxed);
    *out = alloc;
    return true;
}

uint64_t texture_reserve_misses() { return g_misses.load(std::memory_order_relaxed); }

}  // namespace nxrt::gfx
