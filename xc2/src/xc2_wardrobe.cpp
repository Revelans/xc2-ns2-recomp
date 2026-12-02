// SPDX-License-Identifier: GPL-3.0-or-later
// Wardrobe for Xenoblade Chronicles 2 (Switch 2 Edition 3.0.1).
//
// The game asks two functions which outfit a character wears: f_71003420d0 (Driver: the equipped accessories) and
// f_7100341b50 (Blade: Poppi's parts, the equipped Aux Cores, then the New Style option for Pyra and Mythra). Both
// return a model path such as "bl/bl110101", or null for the character's own model. Entry hooks answer for the
// characters picked in F1 > Gameplay instead; nothing is equipped and the save is never written.
// A change is shown at once through the game's own "outfit changed" listeners (f_7100327970 Driver, f_7100327570
// Blade), which reload a party member's model only when it differs from the current one.

#include "xc2_wardrobe.h"

#include <array>
#include <atomic>
#include <string>
#include <vector>

#include "nxrt/config.h"
#include "nxrt/dispatch.h"
#include "nxrt/hooks.h"
#include "nxrt/log.h"
#include "play_types.h"
#include "xc2_game_state.h"
#include "xc2_wardrobe_logic.h"

namespace xc2::wardrobe {
namespace {

using game::deref_ptr;
using game::deref_ptr2;
using game::read_guest;

// ---- module state ---------------------------------------------------------------------------------------------------

uint64_t g_main_base = 0;
std::atomic<bool> g_enabled{false};                       // [xc2] wardrobe (default off)
std::array<std::atomic<uint8_t>, kCharacterCount> g_pick;  // per character, read by the outfit hooks on any thread
std::array<std::atomic<uint8_t>, kCharacterCount> g_logged_pick;  // last pick the hook logged (0xff = none yet)
std::atomic<bool> g_driver_hook_seen{false};
std::atomic<bool> g_blade_hook_seen{false};

// Owned by the GameApplet tick.
uint32_t g_dirty = 0;  // bit i: character i may need its model reloaded
int g_config_countdown = 0;
nxrt::GuestFn g_orig_game_applet_update = nullptr;

static_assert(kCharacterCount <= 32, "g_dirty is a 32-bit mask");

// ---- outfit models --------------------------------------------------------------------------------------------------

struct SourceFns {
    uint64_t model;  // (bdat mgr, item id) -> const char* Model
    uint64_t owner;  // (bdat mgr, item id) -> the Driver / Blade the item belongs to
};

SourceFns source_fns(Source s) {
    switch (s) {
    case Source::PcEquip: return {0x225dd0ull, 0x225dc0ull};
    case Source::OrbEquip: return {0x224ee0ull, 0x224ef0ull};
    case Source::HanaAssist: return {0x226e80ull, 0x226e70ull};
    }
    return {0, 0};
}

// The guest pointer to the outfit's model path, or 0 when the table does not give one for this character.
uint64_t outfit_model(::Ctx* c, const Outfit& o, uint32_t owner_id) {
    const uint64_t mgr = deref_ptr2(g_main_base + 0xe67e18ull);
    const SourceFns fns = source_fns(o.source);
    if (!mgr || !fns.model) return 0;
    c->x[0] = mgr;
    c->x[1] = o.item_id;
    nxrt::dispatch_call(c, g_main_base + fns.model);
    const uint64_t model = c->x[0];
    uint8_t first = 0;
    if (!model || !read_guest(model, first) || first == 0) return 0;
    c->x[0] = mgr;
    c->x[1] = o.item_id;
    nxrt::dispatch_call(c, g_main_base + fns.owner);
    if (static_cast<uint32_t>(c->x[0]) != owner_id) return 0;
    return model;
}

std::string guest_string(uint64_t addr, size_t max_len = 32) {
    std::string s;
    for (size_t i = 0; i < max_len; ++i) {
        char ch = 0;
        if (!read_guest(addr + i, ch) || ch == 0) break;
        s.push_back(ch);
    }
    return s;
}

bool is_ira(::Ctx* c) {
    nxrt::dispatch_call(c, g_main_base + 0x305bc0ull);  // isIra()
    return (c->x[0] & 1ull) != 0;
}

void log_pick_once(int idx, uint8_t pick, const char* model) {
    if (g_logged_pick[static_cast<size_t>(idx)].exchange(pick, std::memory_order_relaxed) == pick) return;
    const Character& ch = kCharacters[idx];
    NXLOG_I("wardrobe", "%s wears %s (%s)", ch.name_en, pick_value(ch, pick), model ? model : "own model");
}

// Shared body of both outfit hooks. Returns 1 with x0 set when the wardrobe answers, 0 to let the game decide.
int answer_outfit(::Ctx* c, Kind kind) {
    if (!g_enabled.load(std::memory_order_relaxed)) return 0;
    const uint32_t id = static_cast<uint32_t>(c->x[0]);
    const int idx = find_character(kind, id);
    if (idx < 0) return 0;
    const uint8_t pick = g_pick[static_cast<size_t>(idx)].load(std::memory_order_relaxed);
    if (pick == kPickGame) return 0;

    const ::Ctx saved = *c;
    const bool alt_flag = (saved.x[1] & 1ull) != 0;
    if (is_ira(c)) {
        *c = saved;
        return 0;
    }
    const Character& ch = kCharacters[idx];
    const Override o = decide(ch, effective_pick(true, false, pick));
    if (o.action == Override::Action::Stock) {
        *c = saved;
        return 0;
    }
    uint64_t model = 0;
    if (o.action == Override::Action::Outfit) {
        model = outfit_model(c, *o.outfit, id);
        if (!model) {
            *c = saved;
            return 0;
        }
        if (kind == Kind::Driver && morag_alt_model(id, alt_flag, guest_string(model)))
            model = g_main_base + 0xc2ca9cull;  // "pc/pc110602"
    }
    *c = saved;
    c->x[0] = model;
    log_pick_once(idx, pick, model ? guest_string(model).c_str() : nullptr);
    return 1;
}

int hook_driver_outfit(::Ctx* c, uint64_t, void*) {
    if (!g_driver_hook_seen.exchange(true, std::memory_order_relaxed)) NXLOG_I("wardrobe", "Driver outfit hook live");
    return answer_outfit(c, Kind::Driver);
}

int hook_blade_outfit(::Ctx* c, uint64_t, void*) {
    if (!g_blade_hook_seen.exchange(true, std::memory_order_relaxed)) NXLOG_I("wardrobe", "Blade outfit hook live");
    return answer_outfit(c, Kind::Blade);
}

// ---- live changes ---------------------------------------------------------------------------------------------------

// Re-reads [xc2] wardrobe and the rows; marks every character whose pick in effect changed.
void sync_config(bool mark_dirty) {
    const bool was_on = g_enabled.load(std::memory_order_relaxed);
    const bool on = nxrt::config_get_bool("xc2", "wardrobe", false);
    for (size_t i = 0; i < kCharacterCount; ++i) {
        const Character& ch = kCharacters[i];
        const uint8_t was = g_pick[i].load(std::memory_order_relaxed);
        const uint8_t now = parse_pick(ch, nxrt::config_get_str("xc2", ch.key, kValueGame));
        if (mark_dirty && needs_refresh(was_on, was, on, now)) g_dirty |= 1u << i;
        g_pick[i].store(now, std::memory_order_relaxed);
    }
    if (on != was_on) NXLOG_I("wardrobe", "wardrobe %s", on ? "on" : "off");
    g_enabled.store(on, std::memory_order_relaxed);
}

// Reloads the party's models once the field can take a party change; others pick their outfit when they next appear.
void apply_dirty(::Ctx* c) {
    if (!g_dirty) return;
    if (game::field_state().block != game::FieldBlock::None || game::queued_party_tasks() != 0) return;
    const uint64_t req = game::request_buffer_below_sp(c);
    if (!req) return;

    const ::Ctx saved = *c;
    c->x[31] = req;
    const game::GameMode mode = game::query_game_mode(c);
    if (mode.in_battle) {
        *c = saved;
        return;
    }
    if (mode.ira) {
        g_dirty = 0;  // Torna's cast is left stock
        *c = saved;
        return;
    }

    game::fill_party_request(c, req);
    uint32_t in_party = 0;
    for (int s = 0; s < 3; ++s) {
        const uint64_t slot = req + static_cast<uint64_t>(s) * 20ull;
        uint32_t driver = 0;
        read_guest(slot, driver);
        if (driver == 0) break;
        if (const int i = find_character(Kind::Driver, driver); i >= 0) in_party |= 1u << i;
        for (int b = 0; b < 3; ++b) {
            uint16_t blade = 0;
            read_guest(slot + 8ull + static_cast<uint64_t>(b) * 2ull, blade);
            if (const int i = find_character(Kind::Blade, blade); i >= 0) in_party |= 1u << i;
        }
    }

    g_dirty &= in_party;
    if (g_dirty) {
        // The game's own outfit listeners only run in its main menu, so queue their party reload directly.
        for (size_t i = 0; i < kCharacterCount; ++i) {
            if (g_dirty & (1u << i)) NXLOG_I("wardrobe", "%s: model reload", kCharacters[i].name_en);
        }
        g_dirty = 0;
        c->x[0] = req + 0x120ull;
        nxrt::dispatch_call(c, g_main_base + 0x31c420ull);  // keep the party's positions
        c->x[0] = req;
        nxrt::dispatch_call(c, g_main_base + 0x63ddb0ull);  // enqueuePartyChange(req)
        NXLOG_I("wardrobe", "party reload queued (task=%u)", static_cast<uint32_t>(c->x[0]));
    }
    *c = saved;
}

void wrap_game_applet_update(::Ctx* c) {
    if (c) {
        if (--g_config_countdown <= 0) {
            g_config_countdown = 10;
            sync_config(true);
        }
        apply_dirty(c);
    }
    if (g_orig_game_applet_update) g_orig_game_applet_update(c);
}

// ---- F1 rows --------------------------------------------------------------------------------------------------------

constexpr const char* kRowDescZh =
    "「不更改」：由游戏决定（装备的饰品、辅助核心、花的零件或「新造型」选项）。「经典造型」：原本的外观。"
    "纯外观：不会装备或卸下任何物品，也不写入存档。在大地图上立即生效；战斗或过场动画中则在结束后生效。";
constexpr const char* kRowDescEn =
    "Unchanged: the game decides (equipped accessory, Aux Core, Poppi part, or the New Style option). Classic: the "
    "original look. Purely visual: nothing is equipped or removed and the save is not written. Applies in the field "
    "right away; during a battle or cutscene, right after it.";

struct F1Rows {
    std::vector<std::vector<nxrt::play::GameChoiceOption>> options;
    std::vector<nxrt::play::GameChoice> rows;
};

const F1Rows& f1_rows() {
    static const F1Rows r = [] {
        F1Rows out;
        out.options.resize(kCharacterCount);
        for (size_t i = 0; i < kCharacterCount; ++i) {
            const Character& ch = kCharacters[i];
            auto& opts = out.options[i];
            opts.push_back({kValueGame, "不更改", "Unchanged"});
            opts.push_back({kValueClassic, "经典造型", "Classic"});
            for (uint8_t k = 0; k < ch.outfit_count; ++k)
                opts.push_back({ch.outfits[k].value, ch.outfits[k].name_zh, ch.outfits[k].name_en});
        }
        for (size_t i = 0; i < kCharacterCount; ++i) {
            const Character& ch = kCharacters[i];
            nxrt::play::GameChoice row;
            row.id = ch.key;
            row.section = "xc2";
            row.key = ch.key;
            row.parent_key = "wardrobe";
            row.label_zh = ch.name_zh;
            row.label_en = ch.name_en;
            row.desc_zh = kRowDescZh;
            row.desc_en = kRowDescEn;
            row.options = out.options[i].data();
            row.option_count = static_cast<unsigned>(out.options[i].size());
            out.rows.push_back(row);
        }
        return out;
    }();
    return r;
}

}  // namespace

const nxrt::play::GameChoice* f1_choices(unsigned* count) {
    const F1Rows& r = f1_rows();
    if (count) *count = static_cast<unsigned>(r.rows.size());
    return r.rows.data();
}

void arm_301(uint64_t main_base) {
    g_main_base = main_base;
    game::set_main_base(main_base);
    for (auto& p : g_pick) p.store(kPickGame, std::memory_order_relaxed);
    for (auto& p : g_logged_pick) p.store(0xff, std::memory_order_relaxed);
    sync_config(false);
    NXLOG_I("wardrobe", "wardrobe=%s ([xc2] wardrobe; F1 > Gameplay toggles it live)",
            g_enabled.load(std::memory_order_relaxed) ? "on" : "off");

    nxrt::hook_add_entry(main_base + 0x3420d0ull, hook_driver_outfit);
    nxrt::hook_add_entry(main_base + 0x341b50ull, hook_blade_outfit);

    const uint64_t va = main_base + 0x149250ull;  // GameApplet::update (already wrapped by the party switch)
    g_orig_game_applet_update = nxrt::fn_lookup(va);
    if (g_orig_game_applet_update) {
        nxrt::fn_register(va, wrap_game_applet_update);
        NXLOG_I("wardrobe", "outfit hooks armed (Driver 0x%llx, Blade 0x%llx)",
                static_cast<unsigned long long>(main_base + 0x3420d0ull),
                static_cast<unsigned long long>(main_base + 0x341b50ull));
    } else {
        NXLOG_W("wardrobe", "GameApplet::update 0x%llx NOT found in dispatch table; live changes need a reload",
                static_cast<unsigned long long>(va));
    }
}

}  // namespace xc2::wardrobe
