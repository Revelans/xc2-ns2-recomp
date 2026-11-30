// SPDX-License-Identifier: GPL-3.0-or-later
#include "wismt_patch.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <set>
#include <string>

namespace nxrt::svc {
namespace {

constexpr uint32_t kDrsmVersion = 10001u;
constexpr uint32_t kStreamHeaderVersion = 0x1001u;
constexpr uint32_t kMaxStream0Uncomp = 64u * 1024u * 1024u;  // 64 MiB sanity bound
constexpr size_t kXbc1HeaderSize = 0x30;

inline uint16_t rd16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t rd32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline uint64_t rd64(const uint8_t* p) {
    return static_cast<uint64_t>(rd32(p)) | (static_cast<uint64_t>(rd32(p + 4)) << 32);
}

inline void wr32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

inline uint32_t adler32_bytes(const uint8_t* data, size_t len) {
    constexpr uint32_t kMod = 65521u;
    uint32_t a = 1u, b = 0u;
    size_t i = 0;
    while (i < len) {
        const size_t chunk = std::min<size_t>(len - i, 5552u);
        for (size_t j = 0; j < chunk; ++j) {
            a += data[i + j];
            b += a;
        }
        a %= kMod;
        b %= kMod;
        i += chunk;
    }
    return (b << 16) | a;
}

// ---- RFC-1951 DEFLATE bit reader & canonical Huffman decoder --------------------------------------------------------

struct BitReader {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;
    uint32_t buf = 0;
    int bits = 0;

    bool read_bits(int n, uint32_t& out) {
        while (bits < n) {
            if (pos >= size) return false;
            buf |= static_cast<uint32_t>(data[pos++]) << bits;
            bits += 8;
        }
        out = buf & ((1u << n) - 1u);
        buf >>= n;
        bits -= n;
        return true;
    }

    void align_byte() {
        const int drop = bits & 7;
        buf >>= drop;
        bits -= drop;
    }

    bool read_aligned_u16(uint16_t& out) {
        uint32_t v = 0;
        if (!read_bits(16, v)) return false;
        out = static_cast<uint16_t>(v);
        return true;
    }

    bool copy_aligned_bytes(size_t n, std::vector<uint8_t>& dst) {
        // Drain any whole bytes already buffered in `buf`.
        while (n > 0 && bits >= 8) {
            dst.push_back(static_cast<uint8_t>(buf & 0xFFu));
            buf >>= 8;
            bits -= 8;
            --n;
        }
        if (n > size - pos) return false;
        dst.insert(dst.end(), data + pos, data + pos + n);
        pos += n;
        return true;
    }
};

struct HuffTable {
    static constexpr int kMaxBits = 15;
    std::array<uint16_t, kMaxBits + 1> count{};
    std::array<uint16_t, 288> sym{};

    bool build(const uint8_t* lens, int num_syms) {
        count.fill(0);
        for (int i = 0; i < num_syms; ++i) {
            if (lens[i] > kMaxBits) return false;
            count[lens[i]]++;
        }
        if (count[0] == num_syms) return true;  // empty table (e.g., unused distance alphabet)

        // Check Kraft inequality (reject oversubscribed trees).
        int left = 1;
        for (int len = 1; len <= kMaxBits; ++len) {
            left <<= 1;
            left -= count[len];
            if (left < 0) return false;
        }

        std::array<uint16_t, kMaxBits + 1> offs{};
        for (int len = 1; len < kMaxBits; ++len) {
            offs[len + 1] = static_cast<uint16_t>(offs[len] + count[len]);
        }
        for (int i = 0; i < num_syms; ++i) {
            if (lens[i] != 0) {
                sym[offs[lens[i]]++] = static_cast<uint16_t>(i);
            }
        }
        return true;
    }

    bool decode(BitReader& br, uint16_t& out) const {
        int code = 0;
        int first = 0;
        int index = 0;
        for (int len = 1; len <= kMaxBits; ++len) {
            uint32_t bit = 0;
            if (!br.read_bits(1, bit)) return false;
            code = (code << 1) | static_cast<int>(bit);
            const int cnt = count[len];
            if (code - cnt < first) {
                out = sym[index + (code - first)];
                return true;
            }
            index += cnt;
            first = (first + cnt) << 1;
        }
        return false;
    }
};

bool build_fixed_tables(HuffTable& litlen, HuffTable& dist) {
    uint8_t ll[288];
    for (int i = 0; i <= 143; ++i) ll[i] = 8;
    for (int i = 144; i <= 255; ++i) ll[i] = 9;
    for (int i = 256; i <= 279; ++i) ll[i] = 7;
    for (int i = 280; i <= 287; ++i) ll[i] = 8;
    uint8_t dl[30];
    std::fill(std::begin(dl), std::end(dl), uint8_t{5});
    return litlen.build(ll, 288) && dist.build(dl, 30);
}

bool build_dynamic_tables(BitReader& br, HuffTable& litlen, HuffTable& dist) {
    uint32_t hlit_r = 0, hdist_r = 0, hclen_r = 0;
    if (!br.read_bits(5, hlit_r) || !br.read_bits(5, hdist_r) || !br.read_bits(4, hclen_r)) return false;
    const int hlit = static_cast<int>(hlit_r) + 257;
    const int hdist = static_cast<int>(hdist_r) + 1;
    const int hclen = static_cast<int>(hclen_r) + 4;
    if (hlit > 286 || hdist > 30) return false;

    static constexpr int kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    uint8_t cl_lens[19]{};
    for (int i = 0; i < hclen; ++i) {
        uint32_t v = 0;
        if (!br.read_bits(3, v)) return false;
        cl_lens[kOrder[i]] = static_cast<uint8_t>(v);
    }
    HuffTable cl_tab;
    if (!cl_tab.build(cl_lens, 19)) return false;

    uint8_t lens[286 + 30]{};
    int idx = 0;
    const int total = hlit + hdist;
    while (idx < total) {
        uint16_t sym = 0;
        if (!cl_tab.decode(br, sym)) return false;
        if (sym < 16) {
            lens[idx++] = static_cast<uint8_t>(sym);
        } else {
            uint8_t val = 0;
            uint32_t rep = 0;
            if (sym == 16) {
                if (idx == 0 || !br.read_bits(2, rep)) return false;
                val = lens[idx - 1];
                rep += 3;
            } else if (sym == 17) {
                if (!br.read_bits(3, rep)) return false;
                rep += 3;
            } else if (sym == 18) {
                if (!br.read_bits(7, rep)) return false;
                rep += 11;
            } else {
                return false;
            }
            if (idx + static_cast<int>(rep) > total) return false;
            while (rep-- > 0) lens[idx++] = val;
        }
    }
    return litlen.build(lens, hlit) && dist.build(lens + hlit, hdist);
}

bool decode_huffman_block(BitReader& br, const HuffTable& litlen, const HuffTable& dist,
                          size_t expected_out_len, std::vector<uint8_t>& out) {
    static constexpr uint16_t kLenBase[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static constexpr uint8_t kLenExtra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static constexpr uint16_t kDistBase[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
    };
    static constexpr uint8_t kDistExtra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };

    for (;;) {
        uint16_t sym = 0;
        if (!litlen.decode(br, sym)) return false;
        if (sym < 256) {
            if (out.size() >= expected_out_len) return false;
            out.push_back(static_cast<uint8_t>(sym));
        } else if (sym == 256) {
            return true;
        } else {
            const int li = static_cast<int>(sym) - 257;
            if (li < 0 || li >= 29) return false;
            uint32_t extra = 0;
            if (kLenExtra[li] > 0 && !br.read_bits(kLenExtra[li], extra)) return false;
            const size_t match_len = static_cast<size_t>(kLenBase[li]) + extra;

            uint16_t dsym = 0;
            if (!dist.decode(br, dsym) || dsym >= 30) return false;
            uint32_t dextra = 0;
            if (kDistExtra[dsym] > 0 && !br.read_bits(kDistExtra[dsym], dextra)) return false;
            const size_t match_dist = static_cast<size_t>(kDistBase[dsym]) + dextra;

            if (match_dist == 0 || match_dist > out.size() || match_len > expected_out_len - out.size()) {
                return false;
            }
            size_t src_idx = out.size() - match_dist;
            for (size_t i = 0; i < match_len; ++i) {
                out.push_back(out[src_idx + i]);
            }
        }
    }
}

// ---- xbc1 inflate & stored-zlib re-wrap helpers ---------------------------------------------------------------------

bool inflate_xbc1_stream0(const uint8_t* block, size_t block_len, uint32_t expected_uncomp,
                          std::vector<uint8_t>& out, std::array<uint8_t, 28>* out_name = nullptr) {
    if (block_len < kXbc1HeaderSize || std::memcmp(block, "xbc1", 4) != 0) return false;
    const uint32_t ver = rd32(block + 0x04);
    const uint32_t unc = rd32(block + 0x08);
    const uint32_t cmp = rd32(block + 0x0C);
    if (ver != 1u || unc != expected_uncomp || cmp == 0u) return false;
    if (kXbc1HeaderSize + static_cast<size_t>(cmp) > block_len) return false;
    if (out_name) std::memcpy(out_name->data(), block + 0x14, out_name->size());
    return inflate_zlib(block + kXbc1HeaderSize, cmp, unc, out);
}

// Wraps `raw` as an xbc1 header + RFC-1950 stored-zlib stream (level 0), padded with zeros to a 16-byte boundary.
std::vector<uint8_t> wrap_stored_xbc1_aligned16(const std::vector<uint8_t>& raw,
                                                const std::array<uint8_t, 28>& name_field) {
    const size_t blocks = raw.empty() ? 1u : ((raw.size() + 65534u) / 65535u);
    const size_t z_size = 2u + blocks * 5u + raw.size() + 4u;
    const size_t total = kXbc1HeaderSize + z_size;
    const size_t aligned = (total + 15u) & ~size_t{15u};

    std::vector<uint8_t> out(aligned, 0);
    std::memcpy(out.data(), "xbc1", 4);
    wr32(out.data() + 0x04, 1u);
    wr32(out.data() + 0x08, static_cast<uint32_t>(raw.size()));
    wr32(out.data() + 0x0C, static_cast<uint32_t>(z_size));
    wr32(out.data() + 0x10, 0u);  // hash = 0 (accepted by XC2 loader)
    std::memcpy(out.data() + 0x14, name_field.data(), name_field.size());

    size_t wp = kXbc1HeaderSize;
    out[wp++] = 0x78u;
    out[wp++] = 0x01u;

    size_t rp = 0;
    for (size_t bi = 0; bi < blocks; ++bi) {
        const uint16_t blen = static_cast<uint16_t>(std::min<size_t>(65535u, raw.size() - rp));
        const uint16_t nlen = static_cast<uint16_t>(~blen);
        out[wp++] = (bi + 1u == blocks) ? 0x01u : 0x00u;
        out[wp++] = static_cast<uint8_t>(blen & 0xFFu);
        out[wp++] = static_cast<uint8_t>(blen >> 8);
        out[wp++] = static_cast<uint8_t>(nlen & 0xFFu);
        out[wp++] = static_cast<uint8_t>(nlen >> 8);
        if (blen > 0) {
            std::memcpy(out.data() + wp, raw.data() + rp, blen);
            wp += blen;
            rp += blen;
        }
    }

    const uint32_t adler = adler32_bytes(raw.data(), raw.size());
    out[wp++] = static_cast<uint8_t>((adler >> 24) & 0xFFu);
    out[wp++] = static_cast<uint8_t>((adler >> 16) & 0xFFu);
    out[wp++] = static_cast<uint8_t>((adler >> 8) & 0xFFu);
    out[wp++] = static_cast<uint8_t>(adler & 0xFFu);
    return out;
}

bool parse_spch_slct_count(const uint8_t* data, size_t size, uint32_t& out_count) {
    if (size < 0x10 || std::memcmp(data, "HCPS", 4) != 0) return false;
    out_count = rd32(data + 0x0C);
    return out_count > 0u;
}

// The uniforms and samplers one shader program declares, read out of the program's own bytes: the game names
// them `gSomething` / `U_Something` and stores the names as plain strings, and nothing else in a .wismt uses
// that spelling. Deliberately a fingerprint, not a parser: it only has to tell two programs apart.
void collect_declared_names(const uint8_t* p, size_t size, std::set<std::string>& out) {
    for (size_t i = 0; i < size;) {
        const bool g_name = p[i] == 'g' && i + 1 < size && p[i + 1] >= 'A' && p[i + 1] <= 'Z';
        const bool u_name = p[i] == 'U' && i + 1 < size && p[i + 1] == '_';
        if (!g_name && !u_name) {
            ++i;
            continue;
        }
        size_t j = i;
        while (j < size && ((p[j] >= 'a' && p[j] <= 'z') || (p[j] >= 'A' && p[j] <= 'Z') ||
                            (p[j] >= '0' && p[j] <= '9') || p[j] == '_')) {
            ++j;
        }
        if (j - i >= 3) out.insert(std::string(reinterpret_cast<const char*>(p + i), j - i));
        i = j > i ? j : i + 1;
    }
}

// Walks both SPCH shader tables (which already matched on slct_cnt) and counts, per shader index, the declared
// names that only one side has. `io.shader_cnt` must hold the count to walk; anything the walk cannot read
// leaves the census as far as it got, which the log reports as such.
void census_spch_iface(const uint8_t* mod_s0, const DrsmHeaderInfo& mi, const uint8_t* stock_s0,
                       const DrsmHeaderInfo& si, WismtIfaceCensus& io) {
    const uint8_t* ma = mod_s0 + mi.spch_off;
    const uint8_t* sa = stock_s0 + si.spch_off;
    const uint32_t m_sz = mi.spch_sz;
    const uint32_t s_sz = si.spch_sz;
    const uint32_t cnt = io.shader_cnt;
    const uint32_t m_tbl = rd32(ma + 0x08);   // u64 per shader, at SPCH + the header's own size field
    const uint32_t s_tbl = rd32(sa + 0x08);
    const uint64_t m_base = rd32(ma + 0x18);  // where shader 0 begins, relative to its SPCH
    const uint64_t s_base = rd32(sa + 0x18);
    for (uint32_t i = 0; i < cnt; ++i) {
        const uint64_t mp = m_tbl + 8ull * i, sp = s_tbl + 8ull * i;
        if (mp + 8 > m_sz || sp + 8 > s_sz) return;
        const uint64_t m_off = m_base + rd64(ma + mp), s_off = s_base + rd64(sa + sp);
        const uint64_t m_end = (i + 1 < cnt && mp + 16 <= m_sz) ? m_base + rd64(ma + mp + 8) : m_sz;
        const uint64_t s_end = (i + 1 < cnt && sp + 16 <= s_sz) ? s_base + rd64(sa + sp + 8) : s_sz;
        if (m_off >= m_end || s_off >= s_end || m_end > m_sz || s_end > s_sz) return;
        std::set<std::string> mn, sn;
        collect_declared_names(ma + m_off, static_cast<size_t>(m_end - m_off), mn);
        collect_declared_names(sa + s_off, static_cast<size_t>(s_end - s_off), sn);
        uint32_t here = 0;
        for (const std::string& n : mn) {
            if (sn.count(n)) continue;
            ++here;
            ++io.mod_only;
            if (io.mod_only_names.size() < 96) {
                if (!io.mod_only_names.empty()) io.mod_only_names += ',';
                io.mod_only_names += n;
            }
        }
        for (const std::string& n : sn) {
            if (!mn.count(n)) ++io.stock_only;
        }
        if (here && io.bad_index == 0) io.bad_index = i + 1;  // 1-based; 0 means every index lined up
    }
}

}  // namespace

bool inflate_zlib(const uint8_t* src, size_t src_len, size_t expected_out_len, std::vector<uint8_t>& out) {
    out.clear();
    if (!src || src_len < 6u) return false;
    const uint8_t cmf = src[0];
    const uint8_t flg = src[1];
    if ((cmf & 0x0Fu) != 8u || (cmf >> 4) > 7u) return false;
    if (((static_cast<uint16_t>(cmf) << 8) | flg) % 31u != 0u) return false;
    if ((flg & 0x20u) != 0u) return false;  // preset dictionary not used in xbc1

    out.reserve(expected_out_len);
    BitReader br{src + 2, src_len - 2, 0, 0, 0};

    uint32_t bfinal = 0;
    do {
        uint32_t btype = 0;
        if (!br.read_bits(1, bfinal) || !br.read_bits(2, btype)) return false;
        if (btype == 0u) {
            br.align_byte();
            uint16_t len = 0, nlen = 0;
            if (!br.read_aligned_u16(len) || !br.read_aligned_u16(nlen)) return false;
            if (static_cast<uint16_t>(len ^ 0xFFFFu) != nlen) return false;
            if (len > expected_out_len - out.size()) return false;
            if (!br.copy_aligned_bytes(len, out)) return false;
        } else if (btype == 1u) {
            HuffTable ll, dl;
            if (!build_fixed_tables(ll, dl) || !decode_huffman_block(br, ll, dl, expected_out_len, out)) return false;
        } else if (btype == 2u) {
            HuffTable ll, dl;
            if (!build_dynamic_tables(br, ll, dl) || !decode_huffman_block(br, ll, dl, expected_out_len, out)) {
                return false;
            }
        } else {
            return false;
        }
    } while (bfinal == 0u);

    if (out.size() != expected_out_len) return false;

    // Verify 4-byte big-endian Adler-32 trailer.
    br.align_byte();
    uint32_t b0 = 0, b1 = 0, b2 = 0, b3 = 0;
    if (!br.read_bits(8, b0) || !br.read_bits(8, b1) || !br.read_bits(8, b2) || !br.read_bits(8, b3)) return false;
    const uint32_t want_adler = (b0 << 24) | (b1 << 16) | (b2 << 8) | b3;
    return adler32_bytes(out.data(), out.size()) == want_adler;
}

bool parse_drsm_header(const uint8_t* data, size_t size, DrsmHeaderInfo& out) {
    out = {};
    if (!data || size < 0x40 || std::memcmp(data, "DRSM", 4) != 0) return false;
    if (rd32(data + 0x04) != kDrsmVersion) return false;

    const uint32_t main_off = rd32(data + 0x0C);
    if (main_off < 0x10u || static_cast<uint64_t>(main_off) + 0x24ull > size) return false;

    const uint8_t* sh = data + main_off;
    if (rd32(sh + 0x00) != kStreamHeaderVersion) return false;

    const uint32_t flags = rd32(sh + 0x04);
    const uint32_t entry_cnt = rd32(sh + 0x08);
    const uint32_t entry_off = rd32(sh + 0x0C);
    const uint32_t stream_cnt = rd32(sh + 0x10);
    const uint32_t stream_off = rd32(sh + 0x14);
    const uint32_t idx_spch = rd32(sh + 0x1C);

    if (stream_cnt == 0u || entry_cnt == 0u || idx_spch >= entry_cnt) return false;
    const uint64_t entries_abs = static_cast<uint64_t>(main_off) + entry_off;
    const uint64_t entries_end = entries_abs + static_cast<uint64_t>(entry_cnt) * 20ull;
    const uint64_t streams_abs = static_cast<uint64_t>(main_off) + stream_off;
    const uint64_t streams_end = streams_abs + static_cast<uint64_t>(stream_cnt) * 12ull;
    if (entries_end > size || streams_end > size) return false;

    const uint8_t* s0 = data + streams_abs;
    const uint32_t s0_comp = rd32(s0 + 0x00);
    const uint32_t s0_uncomp = rd32(s0 + 0x04);
    const uint32_t s0_off = rd32(s0 + 0x08);
    if (s0_off < entries_end || s0_off < streams_end) return false;
    if (s0_comp < kXbc1HeaderSize || s0_uncomp == 0u || s0_uncomp > kMaxStream0Uncomp) return false;

    const uint8_t* spch_ent = data + entries_abs + static_cast<size_t>(idx_spch) * 20u;
    const uint32_t spch_off = rd32(spch_ent + 0x00);
    const uint32_t spch_sz = rd32(spch_ent + 0x04);
    const uint16_t spch_stream_idx = rd16(spch_ent + 0x08);
    if (spch_stream_idx != 0u || spch_sz < 0x10u) return false;
    if (static_cast<uint64_t>(spch_off) + spch_sz > s0_uncomp) return false;

    out.main_off = main_off;
    out.flags = flags;
    out.entry_cnt = entry_cnt;
    out.entry_off = entry_off;
    out.stream_cnt = stream_cnt;
    out.stream_off = stream_off;
    out.idx_spch = idx_spch;
    out.s0_comp = s0_comp;
    out.s0_uncomp = s0_uncomp;
    out.s0_off = s0_off;
    out.spch_off = spch_off;
    out.spch_sz = spch_sz;
    return true;
}

bool transplant_wismt_shaders(const uint8_t* mod_prefix, size_t mod_prefix_size,
                              const uint8_t* stock_prefix, size_t stock_prefix_size,
                              WismtTransplantResult& out, std::string* reason, bool strict) {
    auto fail = [&](std::string msg) {
        if (reason) *reason = std::move(msg);
        return false;
    };

    DrsmHeaderInfo mi{}, si{};
    if (!parse_drsm_header(mod_prefix, mod_prefix_size, mi)) return fail("invalid mod DRSM header");
    if (!parse_drsm_header(stock_prefix, stock_prefix_size, si)) return fail("invalid stock DRSM header");
    if (!is_ns1_drsm_flags(mi.flags)) return fail("mod is already Switch 2 format");
    if (is_ns1_drsm_flags(si.flags)) return fail("stock archive entry is not Switch 2 format");
    if (mi.prefix_bytes() > mod_prefix_size) return fail("mod prefix truncated");
    if (si.prefix_bytes() > stock_prefix_size) return fail("stock prefix truncated");

    std::vector<uint8_t> mod_s0, stock_s0;
    std::array<uint8_t, 28> xbc1_name{};
    if (!inflate_xbc1_stream0(mod_prefix + mi.s0_off, mi.s0_comp, mi.s0_uncomp, mod_s0, &xbc1_name)) {
        return fail("failed to inflate mod stream[0]");
    }
    if (!inflate_xbc1_stream0(stock_prefix + si.s0_off, si.s0_comp, si.s0_uncomp, stock_s0)) {
        return fail("failed to inflate stock stream[0]");
    }

    uint32_t mod_slct = 0, stock_slct = 0;
    if (!parse_spch_slct_count(mod_s0.data() + mi.spch_off, mi.spch_sz, mod_slct)) {
        return fail("invalid mod SPCH chunk");
    }
    if (!parse_spch_slct_count(stock_s0.data() + si.spch_off, si.spch_sz, stock_slct)) {
        return fail("invalid stock SPCH chunk");
    }
    out.shader_count = stock_slct;
    out.iface.shader_cnt = stock_slct;
    if (mod_slct != stock_slct) {
        return fail("SPCH shader count mismatch between mod and stock");
    }
    // The counts agreeing is not the same as the tables agreeing: index i of the Switch 1 SPCH has to be the
    // same program as index i of the 3.0.1 one, or the mod's materials end up driving the wrong shaders.
    census_spch_iface(mod_s0.data(), mi, stock_s0.data(), si, out.iface);
    if (strict && out.iface.mod_only != 0) {
        return fail("shader " + std::to_string(out.iface.bad_index ? out.iface.bad_index - 1 : 0) +
                    " of the mod declares names the 3.0.1 file does not at that index (" +
                    out.iface.mod_only_names + ")");
    }

    // Preserve 4096-byte alignment of subsequent stream[0] entries if the mod's SPCH slot was 4096-byte aligned.
    uint32_t new_spch_slot_sz = si.spch_sz;
    if ((mi.spch_sz & 0xFFFu) == 0u && (new_spch_slot_sz & 0xFFFu) != 0u) {
        new_spch_slot_sz = (new_spch_slot_sz + 0xFFFu) & ~0xFFFu;
    }

    const size_t mod_spch_end = static_cast<size_t>(mi.spch_off) + mi.spch_sz;
    const size_t tail_after_spch = mod_s0.size() - mod_spch_end;
    const uint64_t new_s0_uncomp64 = static_cast<uint64_t>(mi.spch_off) + new_spch_slot_sz + tail_after_spch;
    if (new_s0_uncomp64 > kMaxStream0Uncomp) return fail("transplanted stream[0] exceeds size bound");

    std::vector<uint8_t> new_s0;
    new_s0.reserve(static_cast<size_t>(new_s0_uncomp64));
    new_s0.insert(new_s0.end(), mod_s0.begin(), mod_s0.begin() + mi.spch_off);
    new_s0.insert(new_s0.end(), stock_s0.begin() + si.spch_off, stock_s0.begin() + si.spch_off + si.spch_sz);
    if (new_spch_slot_sz > si.spch_sz) {
        new_s0.insert(new_s0.end(), new_spch_slot_sz - si.spch_sz, 0u);
    }
    new_s0.insert(new_s0.end(), mod_s0.begin() + mod_spch_end, mod_s0.end());

    const std::vector<uint8_t> wrapped_s0 = wrap_stored_xbc1_aligned16(new_s0, xbc1_name);
    if (wrapped_s0.size() > 0xFFFFFFFFull) return fail("wrapped stream[0] overflow");
    const uint32_t new_s0_comp = static_cast<uint32_t>(wrapped_s0.size());

    // Build patched header + new stream[0].
    std::vector<uint8_t> patched;
    patched.reserve(mi.s0_off + wrapped_s0.size());
    patched.insert(patched.end(), mod_prefix, mod_prefix + mi.s0_off);

    // 1. Upgrade StreamHeader.flags bits 4..5 (0x30) from stock Switch 2.
    const uint32_t new_flags = (mi.flags & ~0x30u) | (si.flags & 0x30u);
    wr32(patched.data() + mi.main_off + 0x04, new_flags);

    // 2. Patch StreamEntry table (SPCH size and subsequent stream[0] entry offsets).
    const int64_t delta_uncomp = static_cast<int64_t>(new_spch_slot_sz) - static_cast<int64_t>(mi.spch_sz);
    const size_t entries_abs = static_cast<size_t>(mi.main_off) + mi.entry_off;
    wr32(patched.data() + entries_abs + static_cast<size_t>(mi.idx_spch) * 20u + 0x04, si.spch_sz);
    for (uint32_t i = 0; i < mi.entry_cnt; ++i) {
        if (i == mi.idx_spch) continue;
        uint8_t* ep = patched.data() + entries_abs + static_cast<size_t>(i) * 20u;
        if (rd16(ep + 0x08) != 0u) continue;
        const uint32_t eoff = rd32(ep + 0x00);
        if (eoff >= mod_spch_end) {
            const int64_t shifted = static_cast<int64_t>(eoff) + delta_uncomp;
            if (shifted < 0 || shifted > 0xFFFFFFFFll) return fail("stream[0] entry offset overflow");
            wr32(ep + 0x00, static_cast<uint32_t>(shifted));
        }
    }

    // 3. Patch Stream table (stream[0] sizes and stream[1..N-1] offsets).
    const size_t streams_abs = static_cast<size_t>(mi.main_off) + mi.stream_off;
    wr32(patched.data() + streams_abs + 0x00, new_s0_comp);
    wr32(patched.data() + streams_abs + 0x04, static_cast<uint32_t>(new_s0.size()));

    const uint64_t old_s0_end = mi.prefix_bytes();
    const int64_t delta_comp = static_cast<int64_t>(new_s0_comp) - static_cast<int64_t>(mi.s0_comp);
    for (uint32_t j = 1; j < mi.stream_cnt; ++j) {
        uint8_t* sp = patched.data() + streams_abs + static_cast<size_t>(j) * 12u;
        const uint32_t soff = rd32(sp + 0x08);
        if (soff >= old_s0_end) {
            const int64_t shifted = static_cast<int64_t>(soff) + delta_comp;
            if (shifted < 0 || shifted > 0xFFFFFFFFll) return fail("stream offset overflow");
            wr32(sp + 0x08, static_cast<uint32_t>(shifted));
        }
    }

    patched.insert(patched.end(), wrapped_s0.begin(), wrapped_s0.end());

    out.prefix = std::move(patched);
    out.mod_file_skip = old_s0_end;
    return true;
}

}  // namespace nxrt::svc
