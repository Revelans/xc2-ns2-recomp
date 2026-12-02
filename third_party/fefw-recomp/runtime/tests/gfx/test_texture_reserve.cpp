// SPDX-License-Identifier: GPL-3.0-or-later
// Texture memory reserve decisions (vk_texture_reserve_logic.h): which images take reserved memory, how much is kept ready, and when
// blocks are made or given back.
#include "test_framework.h"

#include "vk_texture_reserve_logic.h"

NXTEST_GROUP(texture_reserve)

namespace {
namespace tr = nxrt::gfx::texres;
constexpr uint64_t MiB = tr::kMiB;
constexpr uint64_t GiB = 1024 * MiB;
constexpr VkImageUsageFlags kTex = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
}  // namespace

NXTEST(game_textures_are_eligible) {
    CHECK(tr::eligible_image(kTex, 0, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL));
    CHECK(tr::eligible_image(kTex, VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT | VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT, VK_SAMPLE_COUNT_1_BIT,
                             VK_IMAGE_TILING_OPTIMAL));
}

NXTEST(render_targets_and_special_images_keep_their_own_memory) {
    CHECK(!tr::eligible_image(kTex | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, 0, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL));
    CHECK(!tr::eligible_image(kTex | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, 0, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL));
    CHECK(!tr::eligible_image(kTex | VK_IMAGE_USAGE_STORAGE_BIT, 0, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL));
    CHECK(!tr::eligible_image(kTex, 0, VK_SAMPLE_COUNT_4_BIT, VK_IMAGE_TILING_OPTIMAL));
    CHECK(!tr::eligible_image(kTex, 0, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_LINEAR));
    CHECK(!tr::eligible_image(kTex, VK_IMAGE_CREATE_SPARSE_BINDING_BIT, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL));
    CHECK(!tr::eligible_image(kTex, VK_IMAGE_CREATE_ALIAS_BIT, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL));
    CHECK(!tr::eligible_image(VK_IMAGE_USAGE_TRANSFER_DST_BIT, 0, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL));   // never sampled
}

NXTEST(only_images_up_to_half_a_block_fit) {
    CHECK(tr::fits_block(64 * MiB, 128 * MiB));
    CHECK(!tr::fits_block(64 * MiB + 1, 128 * MiB));
    CHECK(!tr::fits_block(0, 128 * MiB));
}

NXTEST(auto_reserve_follows_gpu_memory) {
    CHECK_EQ(tr::auto_reserve_bytes(32 * GiB, true), 512 * MiB);
    CHECK_EQ(tr::auto_reserve_bytes(12 * GiB, true), 256 * MiB);
    CHECK_EQ(tr::auto_reserve_bytes(8 * GiB, true), 128 * MiB);
    CHECK_EQ(tr::auto_reserve_bytes(4 * GiB, true), 0ull);
    CHECK_EQ(tr::auto_reserve_bytes(32 * GiB, false), 0ull);   // integrated: shared system RAM
}

NXTEST(blocks_are_added_up_to_the_target) {
    CHECK_EQ(tr::blocks_to_add(0, 512 * MiB, 128 * MiB, 1 * GiB, 30 * GiB), 4u);
    CHECK_EQ(tr::blocks_to_add(400 * MiB, 512 * MiB, 128 * MiB, 1 * GiB, 30 * GiB), 1u);
    CHECK_EQ(tr::blocks_to_add(512 * MiB, 512 * MiB, 128 * MiB, 1 * GiB, 30 * GiB), 0u);
}

NXTEST(blocks_stay_inside_the_budget) {
    // 10 GiB budget, 90 % usable = 9216 MiB; 9000 MiB used leaves room for one 128 MiB block
    CHECK_EQ(tr::blocks_to_add(0, 512 * MiB, 128 * MiB, 9000 * MiB, 10 * GiB), 1u);
    CHECK_EQ(tr::blocks_to_add(0, 512 * MiB, 128 * MiB, 9300 * MiB, 10 * GiB), 0u);
    CHECK_EQ(tr::blocks_to_add(0, 512 * MiB, 128 * MiB, 12 * GiB, 10 * GiB), 0u);   // already over
}

NXTEST(empty_blocks_go_back_only_with_plenty_free) {
    CHECK(!tr::release_empty_block(512 * MiB, 512 * MiB, 128 * MiB, 1 * GiB, 30 * GiB));
    CHECK(!tr::release_empty_block(1100 * MiB, 512 * MiB, 128 * MiB, 1 * GiB, 30 * GiB));
    CHECK(tr::release_empty_block(1152 * MiB, 512 * MiB, 128 * MiB, 1 * GiB, 30 * GiB));
}

NXTEST(empty_blocks_go_back_when_gpu_memory_runs_short) {
    CHECK(tr::release_empty_block(200 * MiB, 128 * MiB, 128 * MiB, 7600 * MiB, 8 * GiB));    // over 90 % of the budget
    CHECK(!tr::release_empty_block(200 * MiB, 128 * MiB, 128 * MiB, 6000 * MiB, 8 * GiB));
    CHECK(!tr::release_empty_block(100 * MiB, 128 * MiB, 128 * MiB, 7600 * MiB, 8 * GiB));   // no empty block's worth free
}
