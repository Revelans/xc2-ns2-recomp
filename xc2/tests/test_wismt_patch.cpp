// SPDX-License-Identifier: GPL-3.0-or-later
// Host-side C++20 unit tests for Switch 1 -> Switch 2 .wismt SPCH shader transplant and RFC-1950/1951 inflate.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "wismt_patch.h"

namespace {

using nxrt::svc::DrsmHeaderInfo;
using nxrt::svc::WismtTransplantResult;
using nxrt::svc::inflate_zlib;
using nxrt::svc::is_ns1_drsm_flags;
using nxrt::svc::parse_drsm_header;
using nxrt::svc::transplant_wismt_shaders;

void wr16(std::vector<uint8_t>& buf, size_t off, uint16_t v) {
    buf[off + 0] = static_cast<uint8_t>(v & 0xFFu);
    buf[off + 1] = static_cast<uint8_t>(v >> 8);
}

void wr32(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
    buf[off + 0] = static_cast<uint8_t>(v & 0xFFu);
    buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    buf[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    buf[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

uint32_t rd32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint32_t adler32(const std::vector<uint8_t>& d) {
    uint32_t a = 1u, b = 0u;
    for (uint8_t c : d) {
        a = (a + c) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

std::vector<uint8_t> make_stored_zlib(const std::vector<uint8_t>& raw) {
    std::vector<uint8_t> out;
    out.push_back(0x78u);
    out.push_back(0x01u);
    const size_t blocks = raw.empty() ? 1u : ((raw.size() + 65534u) / 65535u);
    size_t rp = 0;
    for (size_t i = 0; i < blocks; ++i) {
        const uint16_t blen = static_cast<uint16_t>(std::min<size_t>(65535u, raw.size() - rp));
        const uint16_t nlen = static_cast<uint16_t>(~blen);
        out.push_back((i + 1u == blocks) ? 0x01u : 0x00u);
        out.push_back(static_cast<uint8_t>(blen & 0xFFu));
        out.push_back(static_cast<uint8_t>(blen >> 8));
        out.push_back(static_cast<uint8_t>(nlen & 0xFFu));
        out.push_back(static_cast<uint8_t>(nlen >> 8));
        out.insert(out.end(), raw.begin() + rp, raw.begin() + rp + blen);
        rp += blen;
    }
    const uint32_t a = adler32(raw);
    out.push_back(static_cast<uint8_t>((a >> 24) & 0xFFu));
    out.push_back(static_cast<uint8_t>((a >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((a >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(a & 0xFFu));
    return out;
}

// Builds a synthetic DRSM .wismt prefix (header + 3 entries in stream[0] + 2 streams: stream[0] and stream[1]).
std::vector<uint8_t> make_synthetic_drsm(uint32_t flags, uint32_t geo_sz, uint32_t spch_sz,
                                         uint32_t lowtex_sz, uint32_t slct_cnt, uint8_t geo_fill,
                                         uint8_t spch_fill, uint8_t lowtex_fill,
                                         const std::vector<uint8_t>* custom_zlib = nullptr) {
    std::vector<uint8_t> s0(geo_sz + spch_sz + lowtex_sz, 0);
    std::memset(s0.data(), geo_fill, geo_sz);
    std::memset(s0.data() + geo_sz, spch_fill, spch_sz);
    std::memcpy(s0.data() + geo_sz, "HCPS", 4);
    wr32(s0, geo_sz + 0x04, 1010u);
    wr32(s0, geo_sz + 0x08, 0x20u);
    wr32(s0, geo_sz + 0x0C, slct_cnt);
    std::memset(s0.data() + geo_sz + spch_sz, lowtex_fill, lowtex_sz);

    const std::vector<uint8_t> z = custom_zlib ? *custom_zlib : make_stored_zlib(s0);
    const size_t xbc_raw = 0x30u + z.size();
    const size_t xbc_aligned = (xbc_raw + 15u) & ~size_t{15u};
    std::vector<uint8_t> xbc(xbc_aligned, 0);
    std::memcpy(xbc.data(), "xbc1", 4);
    wr32(xbc, 0x04, 1u);
    wr32(xbc, 0x08, static_cast<uint32_t>(s0.size()));
    wr32(xbc, 0x0C, static_cast<uint32_t>(z.size()));
    wr32(xbc, 0x10, 0u);
    std::memcpy(xbc.data() + 0x14, "model_s0", 8);
    std::memcpy(xbc.data() + 0x30, z.data(), z.size());

    // Header layout: DRSM (0x10) + StreamHeader (0x30) + 3 StreamEntries (3*20=0x3C) + 2 Streams (2*12=0x18) -> align to 0x100
    constexpr uint32_t kMainOff = 0x10u;
    constexpr uint32_t kEntryOff = 0x30u;   // rel to main_off -> abs 0x40
    constexpr uint32_t kStreamOff = 0x70u;  // rel to main_off -> abs 0x80
    constexpr uint32_t kS0Off = 0x100u;

    std::vector<uint8_t> out(kS0Off, 0);
    std::memcpy(out.data(), "DRSM", 4);
    wr32(out, 0x04, 10001u);
    wr32(out, 0x08, kS0Off - kMainOff);
    wr32(out, 0x0C, kMainOff);

    // StreamHeader at 0x10
    wr32(out, kMainOff + 0x00, 0x1001u);
    wr32(out, kMainOff + 0x04, flags);
    wr32(out, kMainOff + 0x08, 3u);          // entry_cnt
    wr32(out, kMainOff + 0x0C, kEntryOff);
    wr32(out, kMainOff + 0x10, 2u);          // stream_cnt
    wr32(out, kMainOff + 0x14, kStreamOff);
    wr32(out, kMainOff + 0x18, 0u);          // idx_geo
    wr32(out, kMainOff + 0x1C, 1u);          // idx_spch
    wr32(out, kMainOff + 0x20, 2u);          // idx_lowtex

    // StreamEntries at 0x40
    const size_t e0 = kMainOff + kEntryOff;
    wr32(out, e0 + 0x00, 0u);
    wr32(out, e0 + 0x04, geo_sz);
    wr16(out, e0 + 0x08, 0u);
    wr16(out, e0 + 0x0A, 0u);

    const size_t e1 = e0 + 20u;
    wr32(out, e1 + 0x00, geo_sz);
    wr32(out, e1 + 0x04, spch_sz);
    wr16(out, e1 + 0x08, 0u);
    wr16(out, e1 + 0x0A, 1u);

    const size_t e2 = e1 + 20u;
    wr32(out, e2 + 0x00, geo_sz + spch_sz);
    wr32(out, e2 + 0x04, lowtex_sz);
    wr16(out, e2 + 0x08, 0u);
    wr16(out, e2 + 0x0A, 2u);

    // Streams at 0x80
    const size_t s0_tab = kMainOff + kStreamOff;
    wr32(out, s0_tab + 0x00, static_cast<uint32_t>(xbc.size()));
    wr32(out, s0_tab + 0x04, static_cast<uint32_t>(s0.size()));
    wr32(out, s0_tab + 0x08, kS0Off);

    const size_t s1_tab = s0_tab + 12u;
    wr32(out, s1_tab + 0x00, 0x2000u);
    wr32(out, s1_tab + 0x04, 0x4000u);
    wr32(out, s1_tab + 0x08, kS0Off + static_cast<uint32_t>(xbc.size()));

    out.insert(out.end(), xbc.begin(), xbc.end());
    return out;
}

void test_transplant_basic_and_offset_shift() {
    // Mod is NS1 (0x0f), SPCH = 0x2000; Stock is NS2 (0x3f), SPCH = 0x1000 (different size!)
    const auto mod = make_synthetic_drsm(0x0fu, 0x3000u, 0x2000u, 0x1000u, 23u, 0xAAu, 0x11u, 0xBBu);
    const auto stock = make_synthetic_drsm(0x3fu, 0x2000u, 0x1000u, 0x1000u, 23u, 0xCCu, 0x22u, 0xDDu);

    WismtTransplantResult res;
    std::string reason;
    assert(transplant_wismt_shaders(mod.data(), mod.size(), stock.data(), stock.size(), res, &reason));
    assert(res.shader_count == 23u);
    assert(res.mod_file_skip == mod.size());

    // Parse patched header and verify flags, entry table, stream table, and re-inflated stream[0].
    DrsmHeaderInfo pi{};
    assert(parse_drsm_header(res.prefix.data(), res.prefix.size(), pi));
    assert(!is_ns1_drsm_flags(pi.flags));
    assert(pi.flags == 0x3fu);
    assert(pi.spch_off == 0x3000u);
    assert(pi.spch_sz == 0x1000u);
    assert(pi.s0_uncomp == 0x3000u + 0x1000u + 0x1000u);
    assert(pi.prefix_bytes() == res.prefix.size());

    // Verify entry[2] (lowtex) offset shifted from 0x5000 -> 0x4000.
    const size_t e2 = static_cast<size_t>(pi.main_off) + pi.entry_off + 2u * 20u;
    assert(rd32(res.prefix.data() + e2 + 0x00) == 0x4000u);

    // Verify stream[1].offset equals new stream[0] end (exact continuity into mod's stream[1+]).
    const size_t s1 = static_cast<size_t>(pi.main_off) + pi.stream_off + 12u;
    assert(rd32(res.prefix.data() + s1 + 0x08) == res.prefix.size());

    // Re-inflate the patched xbc1 stream[0] and verify geo=mod, spch=stock, lowtex=mod!
    const uint8_t* xbc = res.prefix.data() + pi.s0_off;
    assert(std::memcmp(xbc, "xbc1", 4) == 0);
    const uint32_t zlen = rd32(xbc + 0x0C);
    std::vector<uint8_t> inflated;
    assert(inflate_zlib(xbc + 0x30, zlen, pi.s0_uncomp, inflated));
    assert(inflated.size() == 0x5000u);
    for (size_t i = 0; i < 0x3000u; ++i) assert(inflated[i] == 0xAAu);
    assert(std::memcmp(inflated.data() + 0x3000u, "HCPS", 4) == 0);
    assert(rd32(inflated.data() + 0x3000u + 0x0C) == 23u);
    for (size_t i = 0x3010u; i < 0x4000u; ++i) assert(inflated[i] == 0x22u);
    for (size_t i = 0x4000u; i < 0x5000u; ++i) assert(inflated[i] == 0xBBu);
    std::puts("  [ok] test_transplant_basic_and_offset_shift");
}

void test_rejects_ns2_mod_and_slct_mismatch() {
    const auto ns2_mod = make_synthetic_drsm(0x3fu, 0x1000u, 0x1000u, 0x1000u, 19u, 0xAAu, 0x11u, 0xBBu);
    const auto stock = make_synthetic_drsm(0x3fu, 0x1000u, 0x1000u, 0x1000u, 19u, 0xCCu, 0x22u, 0xDDu);
    WismtTransplantResult res;
    std::string reason;
    assert(!transplant_wismt_shaders(ns2_mod.data(), ns2_mod.size(), stock.data(), stock.size(), res, &reason));

    const auto mismatch_mod = make_synthetic_drsm(0x0fu, 0x1000u, 0x1000u, 0x1000u, 18u, 0xAAu, 0x11u, 0xBBu);
    assert(!transplant_wismt_shaders(mismatch_mod.data(), mismatch_mod.size(), stock.data(), stock.size(), res, &reason));
    std::puts("  [ok] test_rejects_ns2_mod_and_slct_mismatch");
}

void test_inflate_bad_adler_fails() {
    const std::vector<uint8_t> raw = {'H', 'e', 'l', 'l', 'o', ' ', 'X', 'C', '2'};
    auto z = make_stored_zlib(raw);
    std::vector<uint8_t> out;
    assert(inflate_zlib(z.data(), z.size(), raw.size(), out));
    assert(out == raw);
    z.back() ^= 0xFFu;  // corrupt Adler-32
    assert(!inflate_zlib(z.data(), z.size(), raw.size(), out));
    std::puts("  [ok] test_inflate_bad_adler_fails");
}

void test_inflate_external_vector(const char* raw_path, const char* z_path) {
    auto read_all = [](const char* p) {
        std::ifstream f(p, std::ios::binary);
        assert(f.good());
        return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    const auto raw = read_all(raw_path);
    const auto z = read_all(z_path);
    std::vector<uint8_t> out;
    assert(inflate_zlib(z.data(), z.size(), raw.size(), out));
    assert(out == raw);
    std::puts("  [ok] test_inflate_external_vector (real dynamic-Huffman zlib)");
}

}  // namespace

int main(int argc, char** argv) {
    test_transplant_basic_and_offset_shift();
    test_rejects_ns2_mod_and_slct_mismatch();
    test_inflate_bad_adler_fails();
    if (argc == 3) {
        test_inflate_external_vector(argv[1], argv[2]);
    }
    return 0;
}
