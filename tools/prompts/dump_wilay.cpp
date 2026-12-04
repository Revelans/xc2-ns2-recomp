// Decode a .wilay prompt atlas (LAHD container) and write a contact sheet PNG, so the cells of the prompt
// atlas can be identified offline instead of by trial in game.
//
//   dump_wilay <file> <w> <h> <bc7|bc3> <data_off> <out.png> [switch2] [scale]
//
// <w> <h> are the texture's own size and <data_off> the byte offset of its first block inside the .wilay:
// the container has a 0x1000-byte LAHD header and the block data follows, so read both off the file.
// The contact sheet gets a red grid every 64 px (BC7) or 48 px (BC3) and a mid-grey background under the
// alpha, which is what makes a single cell readable; [scale] upscales it nearest-neighbour.
//
// [switch2] selects the Switch 2 GOB order. Leave it 0: the atlases in this game are tiled in the Switch 1
// order even on Switch 2 hardware, and the wrong order turns the sheet into diagonal streaks (HANDOVER 152).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "tegra_tiling.h"
#include "bc7decomp.h"
#include "lodepng.h"

static std::vector<unsigned char> read_all(const char* path) {
    std::vector<unsigned char> b;
    FILE* f = std::fopen(path, "rb");
    if (!f) { std::fprintf(stderr, "cannot open %s\n", path); return b; }
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    b.resize(static_cast<size_t>(n));
    if (std::fread(b.data(), 1, b.size(), f) != b.size()) b.clear();
    std::fclose(f);
    return b;
}

// BC3 (DXT5) block -> 16 RGBA pixels.
static void decode_bc3(const unsigned char* blk, unsigned char* out, int w) {
    unsigned char pal[8][4];
    const unsigned char* c = blk + 8;
    unsigned short c0 = static_cast<unsigned short>(c[0] | (c[1] << 8));
    unsigned short c1 = static_cast<unsigned short>(c[2] | (c[3] << 8));
    auto rgb = [](unsigned short v, unsigned char* d) {
        const int r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
        d[0] = static_cast<unsigned char>((r << 3) | (r >> 2));
        d[1] = static_cast<unsigned char>((g << 2) | (g >> 4));
        d[2] = static_cast<unsigned char>((b << 3) | (b >> 2));
        d[3] = 255;
    };
    rgb(c0, pal[0]); rgb(c1, pal[1]);
    for (int i = 0; i < 3; ++i) pal[2][i] = static_cast<unsigned char>((2 * pal[0][i] + pal[1][i]) / 3);
    for (int i = 0; i < 3; ++i) pal[3][i] = static_cast<unsigned char>((pal[0][i] + 2 * pal[1][i]) / 3);
    pal[2][3] = pal[3][3] = 255;
    unsigned char a[8];
    a[0] = blk[0]; a[1] = blk[1];
    if (a[0] > a[1]) {
        for (int i = 1; i < 7; ++i) a[i + 1] = static_cast<unsigned char>(((7 - i) * a[0] + i * a[1]) / 7);
    } else {
        for (int i = 1; i < 5; ++i) a[i + 1] = static_cast<unsigned char>(((5 - i) * a[0] + i * a[1]) / 5);
        a[6] = 0; a[7] = 255;
    }
    unsigned long long abits = 0;
    for (int i = 0; i < 6; ++i) abits |= static_cast<unsigned long long>(blk[2 + i]) << (8 * i);
    unsigned int cbits = static_cast<unsigned int>(c[4] | (c[5] << 8) | (c[6] << 16) | (static_cast<unsigned int>(c[7]) << 24));
    for (int i = 0; i < 16; ++i) {
        const int ai = static_cast<int>((abits >> (3 * i)) & 7);
        const int ci = (cbits >> (2 * i)) & 3;
        unsigned char* o = out + (static_cast<size_t>(i / 4) * w + (i % 4)) * 4;
        o[0] = pal[ci][0]; o[1] = pal[ci][1]; o[2] = pal[ci][2];
        o[3] = a[ai];
    }
}

int main(int argc, char** argv) {
    if (argc < 7) {
        std::fprintf(stderr, "usage: dump_wilay <file> <w> <h> <bc7|bc3> <data_off> <out.png> [switch2]\n");
        return 2;
    }
    const char* path = argv[1];
    const unsigned w = static_cast<unsigned>(std::atoi(argv[2]));
    const unsigned h = static_cast<unsigned>(std::atoi(argv[3]));
    const bool bc7 = std::strcmp(argv[4], "bc7") == 0;
    const unsigned off = static_cast<unsigned>(std::strtoul(argv[5], nullptr, 0));
    const char* outpng = argv[6];
    const bool switch2 = argc > 7 && std::atoi(argv[7]) != 0;

    std::vector<unsigned char> raw = read_all(path);
    if (raw.empty()) return 1;
    const unsigned blocks_x = w / 4, blocks_y = h / 4;
    const size_t need = static_cast<size_t>(blocks_x) * blocks_y * 16;
    if (raw.size() < off + need) { std::fprintf(stderr, "file too small: %zu < %u\n", raw.size(), off + (unsigned)need); return 1; }

    tegra::TextureDesc d{};
    d.width = w; d.height = h; d.depth = 1; d.levels = 1; d.layers = 1;
    d.block_w = 4; d.block_h = 4; d.bytes_per_block = 16;
    d.gob_blocks_y = tegra::default_gob_blocks_y(blocks_y);
    d.linear_stride_align = 1;
    d.gob_switch2 = switch2;
    const tegra::Layout L = tegra::compute_layout(d);
    if (!L.valid) { std::fprintf(stderr, "bad layout\n"); return 1; }

    std::vector<unsigned char> lin(L.linear_size, 0);
    tegra::untile_level(d, L.levels[0], raw.data() + off, lin.data());

    std::vector<unsigned char> rgba(static_cast<size_t>(w) * h * 4, 0);
    const size_t row_stride = L.levels[0].linear_row_stride;
    for (unsigned by = 0; by < blocks_y; ++by) {
        for (unsigned bx = 0; bx < blocks_x; ++bx) {
            const unsigned char* blk = lin.data() + by * row_stride + static_cast<size_t>(bx) * 16;
            unsigned char* dst = rgba.data() + (static_cast<size_t>(by) * 4 * w + bx * 4) * 4;
            if (bc7) {
                bc7decomp::color_rgba px[16];
                bc7decomp::unpack_bc7(blk, px);
                for (int i = 0; i < 16; ++i) {
                    unsigned char* o = dst + (static_cast<size_t>(i / 4) * w + (i % 4)) * 4;
                    o[0] = px[i].r; o[1] = px[i].g; o[2] = px[i].b; o[3] = px[i].a;
                }
            } else {
                decode_bc3(blk, dst, static_cast<int>(w));
            }
        }
    }

    // Opaque mid-grey behind the sheet, then a red 1px grid every 64/48 px so the cell edges are visible.
    const unsigned cell = bc7 ? 64u : 48u;
    for (size_t i = 0; i < rgba.size(); i += 4) {
        const float a = rgba[i + 3] / 255.0f;
        for (int c = 0; c < 3; ++c) rgba[i + c] = static_cast<unsigned char>(rgba[i + c] * a + 40 * (1 - a));
        rgba[i + 3] = 255;
    }
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x)
            if ((x % cell == 0) || (y % cell == 0)) {
                unsigned char* p = &rgba[(static_cast<size_t>(y) * w + x) * 4];
                p[0] = 255; p[1] = 0; p[2] = 0;
            }

    // Optional nearest-neighbour upscale so a single cell is readable.
    const int scale = argc > 8 ? std::atoi(argv[8]) : 1;
    unsigned ow = w, oh = h;
    if (scale > 1) {
        ow = w * scale; oh = h * scale;
        std::vector<unsigned char> big(static_cast<size_t>(ow) * oh * 4, 0);
        for (unsigned y = 0; y < oh; ++y)
            for (unsigned x = 0; x < ow; ++x)
                std::memcpy(&big[(static_cast<size_t>(y) * ow + x) * 4], &rgba[(static_cast<size_t>(y / scale) * w + x / scale) * 4], 4);
        rgba.swap(big);
    }

    const unsigned err = lodepng_encode32_file(outpng, rgba.data(), ow, oh);
    if (err) { std::fprintf(stderr, "png: %s\n", lodepng_error_text(err)); return 1; }
    std::printf("%s: %ux%u, %u cells of %u, grid %ux%u -> %s\n", path, w, h, (w / cell) * (h / cell), cell, w / cell, h / cell, outpng);
    return 0;
}
