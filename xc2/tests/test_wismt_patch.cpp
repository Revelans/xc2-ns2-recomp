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
using nxrt::svc::patch_wimdo_stream_header;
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

// Builds a DRSM .wismt whose SPCH is a real program table: header + a u64 offset table + one fixed-size program
// blob per shader carrying its declared uniform names as plain strings. `names[i]` is the name set of program i.
std::vector<uint8_t> make_drsm_with_names(uint32_t flags, uint32_t slct_cnt,
                                          const std::vector<std::vector<std::string>>& names,
                                          uint32_t geo_sz = 0x1000u, uint32_t lowtex_sz = 0x1000u) {
    const uint32_t tbl = 0x20u;                       // offset table begins here (relative to SPCH)
    const uint32_t base = (tbl + 8u * slct_cnt + 15u) & ~15u;  // program 0 begins here
    const uint32_t prog_sz = 0x100u;
    const uint32_t spch_sz = base + prog_sz * slct_cnt;

    std::vector<uint8_t> spch(spch_sz, 0);
    std::memcpy(spch.data(), "HCPS", 4);
    wr32(spch, 0x08, tbl);
    wr32(spch, 0x0C, slct_cnt);
    wr32(spch, 0x18, base);
    auto wr64le = [](std::vector<uint8_t>& b, size_t off, uint64_t v) {
        for (int k = 0; k < 8; ++k) b[off + k] = static_cast<uint8_t>((v >> (8 * k)) & 0xFFu);
    };
    for (uint32_t i = 0; i < slct_cnt; ++i) wr64le(spch, tbl + 8 * i, static_cast<uint64_t>(i) * prog_sz);
    for (uint32_t i = 0; i < slct_cnt; ++i) {
        const size_t p = static_cast<size_t>(i) * prog_sz;
        std::string body;
        for (const std::string& n : names[i]) body += n, body.push_back('\0');
        std::memcpy(spch.data() + base + p, body.data(), std::min(body.size(), static_cast<size_t>(prog_sz)));
    }

    std::vector<uint8_t> s0(geo_sz + spch_sz + lowtex_sz, 0);
    std::memset(s0.data(), 0xAAu, geo_sz);
    std::memcpy(s0.data() + geo_sz, spch.data(), spch_sz);
    std::memset(s0.data() + geo_sz + spch_sz, 0xBBu, lowtex_sz);

    const std::vector<uint8_t> z = make_stored_zlib(s0);
    const size_t xbc_raw = 0x30u + z.size();
    const size_t xbc_aligned = (xbc_raw + 15u) & ~size_t{15u};
    std::vector<uint8_t> xbc(xbc_aligned, 0);
    std::memcpy(xbc.data(), "xbc1", 4);
    wr32(xbc, 0x04, 1u);
    wr32(xbc, 0x08, static_cast<uint32_t>(s0.size()));
    wr32(xbc, 0x0C, static_cast<uint32_t>(z.size()));
    std::memcpy(xbc.data() + 0x14, "model_s0", 8);
    std::memcpy(xbc.data() + 0x30, z.data(), z.size());

    constexpr uint32_t kMainOff = 0x10u, kEntryOff = 0x30u, kStreamOff = 0x70u, kS0Off = 0x100u;
    std::vector<uint8_t> out(kS0Off, 0);
    std::memcpy(out.data(), "DRSM", 4);
    wr32(out, 0x04, 10001u);
    wr32(out, 0x08, kS0Off - kMainOff);
    wr32(out, 0x0C, kMainOff);
    wr32(out, kMainOff + 0x00, 0x1001u);
    wr32(out, kMainOff + 0x04, flags);
    wr32(out, kMainOff + 0x08, 3u);
    wr32(out, kMainOff + 0x0C, kEntryOff);
    wr32(out, kMainOff + 0x10, 2u);
    wr32(out, kMainOff + 0x14, kStreamOff);
    wr32(out, kMainOff + 0x1C, 1u);  // idx_spch
    const size_t e1 = kMainOff + kEntryOff + 20u;
    wr32(out, e1 + 0x00, geo_sz);
    wr32(out, e1 + 0x04, spch_sz);
    const size_t s0_tab = kMainOff + kStreamOff;
    wr32(out, s0_tab + 0x00, static_cast<uint32_t>(xbc.size()));
    wr32(out, s0_tab + 0x04, static_cast<uint32_t>(s0.size()));
    wr32(out, s0_tab + 0x08, kS0Off);
    const size_t s1_tab = s0_tab + 12u;
    wr32(out, s1_tab + 0x08, kS0Off + static_cast<uint32_t>(xbc.size()));
    out.insert(out.end(), xbc.begin(), xbc.end());
    return out;
}

uint64_t rd64_at(const std::vector<uint8_t>& b, size_t off) {
    return static_cast<uint64_t>(rd32(b.data() + off)) | (static_cast<uint64_t>(rd32(b.data() + off + 4)) << 32);
}

// Inflates the transplanted stream[0] and returns the SPCH program-table slot offsets (relative to base) as the
// game would now read them, so a test can assert which stock program landed in each mod slot.
std::vector<uint64_t> patched_spch_slots(const WismtTransplantResult& res) {
    DrsmHeaderInfo pi{};
    assert(parse_drsm_header(res.prefix.data(), res.prefix.size(), pi));
    const uint8_t* xbc = res.prefix.data() + pi.s0_off;
    std::vector<uint8_t> inf;
    assert(inflate_zlib(xbc + 0x30, rd32(xbc + 0x0C), pi.s0_uncomp, inf));
    const uint8_t* sp = inf.data() + pi.spch_off;
    const uint32_t tbl = rd32(sp + 0x08), cnt = rd32(sp + 0x0C);
    std::vector<uint64_t> out;
    for (uint32_t i = 0; i < cnt; ++i) out.push_back(rd64_at(std::vector<uint8_t>(sp, sp + pi.spch_sz), tbl + 8 * i));
    return out;
}

void test_subsequence_transplant() {
    // Stock has 5 programs; the mod dropped #2 and keeps #3,#4 in order. Names are per-program unique plus a
    // shared token, and stock adds an extra motion token over the mod (subset holds).
    std::vector<std::vector<std::string>> stock = {
        {"gA0", "gSh", "gMv"}, {"gA1", "gSh", "gMv"}, {"gA2", "gSh", "gMv"},
        {"gA3", "gSh", "gMv"}, {"gA4", "gSh", "gMv"}};
    std::vector<std::vector<std::string>> mod = {
        {"gA0", "gSh"}, {"gA1", "gSh"}, {"gA3", "gSh"}, {"gA4", "gSh"}};
    const auto m = make_drsm_with_names(0x0fu, 4u, mod);
    const auto s = make_drsm_with_names(0x3fu, 5u, stock);
    WismtTransplantResult res;
    std::string reason;
    assert(transplant_wismt_shaders(m.data(), m.size(), s.data(), s.size(), res, &reason));
    assert(res.shader_count == 4u);
    assert(res.iface.mod_only == 0u);
    assert(res.iface.stock_only == 4u);  // gMv on each of the four mapped programs (stock adds the motion output)
    const auto slots = patched_spch_slots(res);
    const uint32_t prog_sz = 0x100u;  // a slot holds prog_sz * <which stock program>
    assert(slots.size() == 4u);
    assert(slots[0] == 0u * prog_sz && slots[1] == 1u * prog_sz);
    assert(slots[2] == 3u * prog_sz && slots[3] == 4u * prog_sz);  // #2 dropped; #3,#4 wired into slots 2,3
    std::puts("  [ok] test_subsequence_transplant");
}

void test_rejects_bad_subsequences() {
    std::vector<std::vector<std::string>> stock = {{"gA0", "gSh", "gMv"}, {"gA1", "gSh", "gMv"},
                                                   {"gA2", "gSh", "gMv"}};
    // (a) a mod program whose names are not a subset of any stock program: cannot be placed.
    std::vector<std::vector<std::string>> bogus = {{"gA0", "gSh"}, {"gZ9", "gSh"}};
    WismtTransplantResult res;
    std::string reason;
    {
        const auto bm = make_drsm_with_names(0x0fu, 2u, bogus);
        const auto bs = make_drsm_with_names(0x3fu, 3u, stock);
        assert(!transplant_wismt_shaders(bm.data(), bm.size(), bs.data(), bs.size(), res, &reason));
        assert(reason.find("does not line up") != std::string::npos);
    }
    // (b) mod declares MORE programs than stock: refused.
    {
        std::vector<std::vector<std::string>> big = {{"gA0", "gSh"}, {"gA1", "gSh"}, {"gA2", "gSh"}, {"gA0", "gSh"}};
        const auto bm = make_drsm_with_names(0x0fu, 4u, big);
        const auto bs = make_drsm_with_names(0x3fu, 3u, stock);
        assert(!transplant_wismt_shaders(bm.data(), bm.size(), bs.data(), bs.size(), res, &reason));
        assert(reason.find("more shaders") != std::string::npos);
    }
    std::puts("  [ok] test_rejects_bad_subsequences");
}

void test_subsequence_disambiguates_vtex_and_samplers() {
    // Regression test for Mythra "Hikari" blue-skin bug: stock[0] and stock[1] share identical uniforms
    // (gSh, U_Mate), but only stock[1] declares vTex1. A mod program declaring vTex1 must map to stock[1],
    // not greedily to stock[0]. Similarly, stock[2] vs stock[3] differ only by sampler count (s0..s1 vs s0..s2).
    std::vector<std::vector<std::string>> stock = {
        {"gSh", "U_Mate", "gMv", "vPos", "vTex0", "s0"},
        {"gSh", "U_Mate", "gMv", "vPos", "vTex0", "vTex1", "s0"},
        {"gSh", "U_Mate", "gMv", "s0", "s1"},
        {"gSh", "U_Mate", "gMv", "s0", "s1", "s2"},
    };
    std::vector<std::vector<std::string>> mod = {
        {"gSh", "U_Mate", "vPos", "vTex0", "vTex1", "s0"},
        {"gSh", "U_Mate", "s0", "s1", "s2"},
    };
    const auto m = make_drsm_with_names(0x0fu, 2u, mod);
    const auto s = make_drsm_with_names(0x3fu, 4u, stock);
    WismtTransplantResult res;
    std::string reason;
    assert(transplant_wismt_shaders(m.data(), m.size(), s.data(), s.size(), res, &reason));
    const auto slots = patched_spch_slots(res);
    const uint32_t prog_sz = 0x100u;
    assert(slots.size() == 2u);
    assert(slots[0] == 1u * prog_sz);  // vTex1 selects stock[1], not stock[0]
    assert(slots[1] == 3u * prog_sz);  // s2 selects stock[3], not stock[2]
    std::puts("  [ok] test_subsequence_disambiguates_vtex_and_samplers");
}

void test_best_match_prefers_unused_stock_shader() {
    // Regression test for reordered shaders with identical signatures (e.g. bl110201 Bathrobe Mythra, where
    // mod[8] and mod[9] are swapped vs stock[8]/stock[9] and stock[7]/stock[9] share identical declared symbols):
    // mod[1] is equidistant from stock[0] (already claimed by mod[0]) and stock[2] (unused), so it must pick stock[2].
    std::vector<std::vector<std::string>> stock = {
        {"gSh", "U_Mate", "gMv", "vPos", "vOldPos", "s0"},
        {"gSh", "U_Mate", "gMv", "vPos", "vOldPos", "vColor"},
        {"gSh", "U_Mate", "gMv", "vPos", "vOldPos", "s0"},
    };
    std::vector<std::vector<std::string>> mod = {
        {"gSh", "U_Mate", "vPos", "vOldPos", "s0"},
        {"gSh", "U_Mate", "vPos", "vOldPos", "s0"},
        {"gSh", "U_Mate", "vPos", "vOldPos", "vColor"},
    };
    const auto m = make_drsm_with_names(0x0fu, 3u, mod);
    const auto s = make_drsm_with_names(0x3fu, 3u, stock);
    WismtTransplantResult res;
    std::string reason;
    assert(transplant_wismt_shaders(m.data(), m.size(), s.data(), s.size(), res, &reason));
    const auto slots = patched_spch_slots(res);
    const uint32_t prog_sz = 0x100u;
    assert(slots.size() == 3u);
    assert(slots[0] == 0u * prog_sz);
    assert(slots[1] == 2u * prog_sz);  // picks unclaimed stock[2] instead of colliding on stock[0]
    assert(slots[2] == 1u * prog_sz);
    std::puts("  [ok] test_best_match_prefers_unused_stock_shader");
}

void test_patch_wimdo_stream_header() {
    // Build a synthetic Switch 1 DRSM, transplant a larger Switch 2 SPCH into it, and verify
    // patch_wimdo_stream_header() synchronizes MXMD+0x24's embedded StreamHeader copy.
    std::vector<std::vector<std::string>> names = {{"gSh", "U_Mate", "vPos", "s0"}};
    const auto m = make_drsm_with_names(0x0fu, 1u, names);
    const auto s = make_drsm_with_names(0x3fu, 1u, names);
    WismtTransplantResult res;
    std::string reason;
    assert(transplant_wismt_shaders(m.data(), m.size(), s.data(), s.size(), res, &reason));

    DrsmHeaderInfo mi{}, pi{};
    assert(parse_drsm_header(m.data(), m.size(), mi));
    assert(parse_drsm_header(res.prefix.data(), res.prefix.size(), pi));
    const size_t sh_len = std::max(size_t(mi.entry_off) + size_t(mi.entry_cnt) * 20u,
                                   size_t(mi.stream_off) + size_t(mi.stream_cnt) * 12u);

    std::vector<uint8_t> wimdo(0x80 + sh_len, 0u);
    std::memcpy(wimdo.data(), "DMXM", 4);
    wr32(wimdo, 0x24, 0x80u);
    std::memcpy(wimdo.data() + 0x80, m.data() + mi.main_off, sh_len);

    assert(patch_wimdo_stream_header(wimdo, res.prefix.data(), res.prefix.size()));
    assert(std::memcmp(wimdo.data() + 0x80, res.prefix.data() + pi.main_off, sh_len) == 0);
    assert(rd32(wimdo.data() + 0x80 + 0x04) == pi.flags);

    // Reject non-DMXM files.
    wimdo[0] = 'X';
    assert(!patch_wimdo_stream_header(wimdo, res.prefix.data(), res.prefix.size()));
    std::puts("  [ok] test_patch_wimdo_stream_header");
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
    test_subsequence_transplant();
    test_rejects_bad_subsequences();
    test_subsequence_disambiguates_vtex_and_samplers();
    test_best_match_prefers_unused_stock_shader();
    test_patch_wimdo_stream_header();
    test_inflate_bad_adler_fails();
    if (argc == 3) {
        test_inflate_external_vector(argv[1], argv[2]);
    }
    return 0;
}
