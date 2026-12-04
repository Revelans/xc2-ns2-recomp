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

#include <algorithm>
#include <array>
#include <cstring>
#include <atomic>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nxrt/config.h"
#include "nxrt/dispatch.h"
#include "nxrt/hooks.h"
#include "nxrt/log.h"
#include "nxrt/memory.h"
#include "play_types.h"
#include "xc2_game_state.h"
#include "xc2_wardrobe_logic.h"

namespace nxrt::services::fs {
const std::vector<std::pair<std::string, std::string>>& romfs_costume_mods();   // (identity path, mod folder)
const std::vector<std::pair<std::string, std::string>>& romfs_wardrobe_mods();  // (virtual slot path, mod folder)
}

namespace xc2::wardrobe {
namespace {

using game::deref_ptr;
using game::deref_ptr2;
using game::read_guest;

// ---- mod wardrobe slots ---------------------------------------------------------------------------------------------
// [xc2] wardrobe_<key>_mods = "bl/bl150201, bl/bl160201": model paths enabled mods supply, in slot order. Each
// becomes a choice after that character's stock outfits; wearing one answers the outfit hooks with the path, so
// the game opens the mod's own .arc/.wimdo/.wismt. Built once (the romfs image, and so the mod file list, is
// fixed at boot; a mid-session ini edit to *_mods cannot add files the image never got).
struct ModSlot;
struct F1Rows;
extern F1Rows* g_f1_rows;              // defined with the rows below
void publish_mod_options();            // fills the F1 rows once the slots below exist (defined with the rows)
bool g_f1_publish_pending = false;     // discovery done, rows waiting for a safe (game-tick) publish
struct ModSlot {
    std::string identity;    // F1 & nxrt.ini value (e.g. "mod:<folder>" for drop-in, or "bl/bl150201" for manual)
    std::string model_path;  // guest model path returned by outfit hooks (e.g. "bl/bl150201")
    std::string name_en;     // F1 display label (folder name for drop-in wardrobe/ mods)
    std::string name_zh;
    uint64_t guest = 0;      // guest-memory copy of model_path, what the hooks return
};
std::array<std::vector<ModSlot>, kCharacterCount> g_mods;
std::array<std::vector<std::string_view>, kCharacterCount> g_mod_views;  // identity spans for the logic helpers
std::atomic<bool> g_mods_ready{false};  // release-stored only after g_mods and g_mod_views are immutable

constexpr unsigned kOptionHeadroom = 24;  // stock options (<= 7) + mod slots

void sync_config(bool mark_dirty);

std::string lower_str(std::string s) {
    for (char& c : s) c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
    return s;
}

// Maps a model path ("bl/bl150201", "pc/pc150101") to its character index in kCharacters, or -1 if unknown.
int character_index_for_model(const std::string& model_path) {
    const size_t sl = model_path.find_last_of('/');
    const std::string tail = (sl == std::string::npos) ? model_path : model_path.substr(sl + 1);
    if (tail.size() != 8) return -1;
    if (tail[4] < '0' || tail[4] > '9' || tail[5] < '0' || tail[5] > '9') return -1;
    if (tail[6] != '0' || tail[7] != '1') return -1;
    const uint32_t num = static_cast<uint32_t>((tail[4] - '0') * 10 + (tail[5] - '0'));
    if (tail.compare(0, 2, "pc") == 0) return find_character(Kind::Driver, num);
    if (tail.compare(0, 2, "bl") == 0) return find_character(Kind::Blade, 1000u + num);
    return -1;
}

void ensure_mod_slots() {
    if (g_mods_ready.load(std::memory_order_acquire)) return;
    // The F1 menu builds its rows (and calls this) very early; refuse to latch until the config file is actually
    // in (config_load_file sets the path). A latch on an unloaded config would freeze the rows without any slot.
    if (nxrt::config_file_path().empty()) {
        NXLOG_I("wardrobe", "mod-slot discovery deferred: config file not loaded yet");
        return;
    }
    const auto& drop_in = nxrt::services::fs::romfs_wardrobe_mods();
    const auto& supplied = nxrt::services::fs::romfs_costume_mods();
    NXLOG_I("wardrobe", "mod-slot discovery: cfg='%s' wardrobe_dropin=%zu supplied=%zu",
            nxrt::config_file_path().c_str(), drop_in.size(), supplied.size());

    auto add_slot = [&](size_t ci, std::string config_val, std::string model_path, std::string label_en,
                        std::string label_zh) {
        const size_t stock_opts = static_cast<size_t>(kPickFirstOutfit + kCharacters[ci].outfit_count);
        const size_t max_mods = (kOptionHeadroom > stock_opts) ? (kOptionHeadroom - stock_opts) : 0;
        const bool dup = std::any_of(g_mods[ci].begin(), g_mods[ci].end(),
                                     [&](const ModSlot& existing) { return existing.identity == config_val; });
        if (dup) return;
        if (g_mods[ci].size() >= max_mods) {
            NXLOG_W("wardrobe", "%s: option headroom full, ignored mod slot '%s'", kCharacters[ci].name_en,
                    config_val.c_str());
            return;
        }
        if (model_path.empty() || model_path.size() > 60) return;
        const uint64_t guest = nxrt::mem::alloc_kernel(64, 16);
        if (!guest) {
            NXLOG_W("wardrobe", "%s: cannot allocate guest memory for mod slot '%s'", kCharacters[ci].name_en,
                    config_val.c_str());
            return;
        }
        std::memcpy(reinterpret_cast<void*>(guest), model_path.c_str(), model_path.size() + 1);
        ModSlot ms;
        ms.identity = std::move(config_val);
        ms.model_path = std::move(model_path);
        ms.name_en = std::move(label_en);
        ms.name_zh = std::move(label_zh);
        ms.guest = guest;
        g_mods[ci].push_back(std::move(ms));
    };

    // 1. Auto-discovered drop-in wardrobe/<folder> costumes (keyed directly off the folder name).
    for (const auto& e : drop_in) {
        const std::string& slot_path = e.first;
        const std::string& folder = e.second;
        const int ci = character_index_for_model(slot_path);
        if (ci < 0) {
            NXLOG_W("wardrobe", "wardrobe/%s: slot '%s' does not match any wardrobe character; skipped",
                    folder.c_str(), slot_path.c_str());
            continue;
        }
        add_slot(static_cast<size_t>(ci), "mod:" + folder, slot_path, folder, folder);
    }

    // 2. Manual [xc2] wardrobe_<key>_mods entries (power-user / custom identity paths).
    for (size_t i = 0; i < kCharacterCount; ++i) {
        const std::string key = std::string(kCharacters[i].key) + "_mods";
        const std::string spec = nxrt::config_get_str("xc2", key.c_str(), "");
        if (!spec.empty())
            NXLOG_I("wardrobe", "  [xc2] %s = '%s' (source %s)", key.c_str(), spec.c_str(),
                    nxrt::config_source("xc2", key.c_str()));
        size_t p = 0;
        while (p < spec.size()) {
            size_t comma = spec.find(',', p);
            if (comma == std::string::npos) comma = spec.size();
            const size_t a = spec.find_first_not_of(" \t", p);
            const size_t b = spec.find_last_not_of(" \t", comma - 1 < a ? a : comma - 1);
            p = comma + 1;
            if (a == std::string::npos || a >= comma) continue;
            std::string ident = lower_str(spec.substr(a, (b < a ? a : b) - a + 1));
            std::replace(ident.begin(), ident.end(), '\\', '/');
            if (ident.empty() || ident.size() > 60) continue;
            const auto it = std::find_if(supplied.begin(), supplied.end(),
                                         [&](const auto& e) { return e.first == ident; });
            const std::string owner = it != supplied.end() ? it->second : "";
            if (owner.empty())
                NXLOG_W("wardrobe", "%s: no enabled mod supplies '%s' in this launch (the slot wears what the game has)",
                        kCharacters[i].name_en, ident.c_str());
            const std::string label = owner.empty() ? ident : owner;
            add_slot(i, ident, ident, label, label);
        }
        g_mod_views[i].reserve(g_mods[i].size());
        for (const ModSlot& ms : g_mods[i]) g_mod_views[i].push_back(ms.identity);
        if (!g_mods[i].empty())
            NXLOG_I("wardrobe", "%s: %u mod slot(s) after stock", kCharacters[i].name_en,
                    static_cast<unsigned>(g_mods[i].size()));
    }
    g_mods_ready.store(true, std::memory_order_release);
    sync_config(false);  // pick up any boot-time mod-slot selections cleanly without flagging a spurious reload
    if (g_f1_rows) g_f1_publish_pending = true;  // the tick publishes, not boot (publish() skips if already done)
}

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
    const std::string what(pick_value(ch, pick, g_mod_views[static_cast<size_t>(idx)]));
    NXLOG_I("wardrobe", "%s wears %s (%s)", ch.name_en, what.c_str(), model ? model : "own model");
}

// Shared body of both outfit hooks. Returns 1 with x0 set when the wardrobe answers, 0 to let the game decide.
int answer_outfit(::Ctx* c, Kind kind) {
    if (!g_enabled.load(std::memory_order_acquire)) return 0;
    const uint32_t id = static_cast<uint32_t>(c->x[0]);
    const int idx = find_character(kind, id);
    if (idx < 0) return 0;
    const uint8_t pick = g_pick[static_cast<size_t>(idx)].load(std::memory_order_acquire);
    if (pick == kPickGame) return 0;

    const ::Ctx saved = *c;
    const bool alt_flag = (saved.x[1] & 1ull) != 0;
    if (is_ira(c)) {
        *c = saved;
        return 0;
    }
    const Character& ch = kCharacters[idx];
    const Mods mods = g_mods_ready.load(std::memory_order_acquire) ? Mods{g_mod_views[static_cast<size_t>(idx)]} : Mods{};
    const Override o = decide(ch, effective_pick(true, false, pick), mods);
    if (o.action == Override::Action::Stock) {
        *c = saved;
        return 0;
    }
    if (o.action == Override::Action::Mod) {
        // A mod costume: answer with its model path so the game opens the mod's own files.
        const int slot = mod_slot(ch, mods, pick);
        const auto& vec = g_mods[static_cast<size_t>(idx)];
        if (slot < 0 || static_cast<size_t>(slot) >= vec.size() || !vec[static_cast<size_t>(slot)].guest) {
            *c = saved;
            return 0;
        }
        const ModSlot& ms = vec[static_cast<size_t>(slot)];
        *c = saved;
        c->x[0] = ms.guest;
        log_pick_once(idx, pick, ms.model_path.c_str());
        return 1;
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

// A costume mod served under a borrowed (registered) identity loads and renders, but the game never runs its
// membership-gated registration for it, so the per-identity model table M ([C2+0x28]) stays null. Rendering and
// animation are independent of M, but the party-change reload f_7100028200 dereferences it without the null check
// its sibling f_71005c6140 has. Point x8 at a zeroed stub so the unmodified count-load reads 0 and the existing
// cbz takes the engine's own no-match tail (the same path a genuine unmatched identity already uses).
int guard_identity_reload(::Ctx* c, uint64_t, void*) {   // midhook 0x28eb8: before ldr w21,[x8,#0x38]
    if (c->x[8] != 0) return 0;
    static uint64_t stub = 0;
    static bool logged = false;
    if (!stub) {
        stub = nxrt::mem::alloc_kernel(0x400, 16);
        if (!stub) return 0;
        std::memset(reinterpret_cast<void*>(stub), 0, 0x400);
    }
    if (!logged) { logged = true; NXLOG_I("wardrobe", "identity-reload guard active (null model table -> graceful tail)"); }
    c->x[8] = stub;
    return 0;
}

// ---- live changes ---------------------------------------------------------------------------------------------------

// Re-reads [xc2] wardrobe and the rows; marks every character whose pick in effect changed.
// When [xc2] wardrobe is toggled off, every overridden party member is marked dirty so the next field tick
// reloads them back to the game's default look (and g_logged_pick is cleared so re-enabling logs cleanly).
void sync_config(bool mark_dirty) {
    const bool was_on = g_enabled.load(std::memory_order_relaxed);
    const bool on = nxrt::config_get_bool("xc2", "wardrobe", false);
    const bool mods_ready = g_mods_ready.load(std::memory_order_acquire);
    if (!on && was_on) {
        g_enabled.store(false, std::memory_order_release);
        for (auto& p : g_logged_pick) p.store(0xff, std::memory_order_relaxed);
    }
    for (size_t i = 0; i < kCharacterCount; ++i) {
        const Character& ch = kCharacters[i];
        const uint8_t was = g_pick[i].load(std::memory_order_relaxed);
        const Mods mods = mods_ready ? Mods{g_mod_views[i]} : Mods{};
        const uint8_t now = parse_pick(ch, nxrt::config_get_str("xc2", ch.key, kValueGame), mods);
        if (mark_dirty && needs_refresh(was_on, was, on, now)) g_dirty |= 1u << i;
        g_pick[i].store(now, std::memory_order_release);
        if (now == kPickGame) g_logged_pick[i].store(0xff, std::memory_order_relaxed);
    }
    if (on != was_on) {
        NXLOG_I("wardrobe", "wardrobe %s%s", on ? "on" : "off",
                (!on && g_dirty) ? " (restoring default outfits)" : "");
    }
    g_enabled.store(on, std::memory_order_release);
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
        // Mod slots are discovered here, not at arm: by the first tick the config file and the romfs mod
        // overlay (which names the supplying mod for the row labels) both exist. ensure is cheap after that;
        // the publish runs on the game thread, well after the play overlay finished coming up.
        ensure_mod_slots();
        if (g_f1_publish_pending) publish_mod_options();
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
    bool mods_published = false;  // mod options are in options[i] and counted
};

// The play menu registers these rows once at play-mode start - before the game modules arm and, with them, the
// [xc2] wardrobe_<key>_mods read - and keeps the returned pointers for the life of the process. So the rows are
// built once with headroom in every option vector (data() never moves); publish_mod_options() appends the mod
// choices into that headroom later and refreshes each row's option_count, which play_ui re-reads every frame.
// The publish from discovery is deferred to the GameApplet tick (see g_f1_publish_pending): mutating the rows
// while the play overlay boots alongside the modules is what stopped the F1 menu from opening on 2026-12-03.
F1Rows* g_f1_rows = nullptr;

void publish_mod_options() {
    if (!g_f1_rows || g_f1_rows->mods_published || !g_mods_ready.load(std::memory_order_acquire)) return;
    g_f1_rows->mods_published = true;
    g_f1_publish_pending = false;
    unsigned added = 0;
    for (size_t i = 0; i < kCharacterCount; ++i) {
        auto& opts = g_f1_rows->options[i];
        for (const ModSlot& ms : g_mods[i]) {
            if (opts.size() >= kOptionHeadroom) {
                NXLOG_W("wardrobe", "%s: option headroom full, dropped mod slot '%s'", kCharacters[i].name_en,
                        ms.identity.c_str());
                break;
            }
            opts.push_back({ms.identity.c_str(), ms.name_zh.c_str(), ms.name_en.c_str()});
            ++added;
        }
        g_f1_rows->rows[i].option_count = static_cast<unsigned>(opts.size());
    }
    if (added) NXLOG_I("wardrobe", "published %u mod option(s) into the F1 rows", added);
}

F1Rows& f1_rows() {
    static F1Rows r = [] {
        ensure_mod_slots();  // when config is already in, the mod options ride along on the first build
        F1Rows out;
        out.options.resize(kCharacterCount);
        for (size_t i = 0; i < kCharacterCount; ++i) {
            const Character& ch = kCharacters[i];
            auto& opts = out.options[i];
            opts.reserve(kOptionHeadroom);
            opts.push_back({kValueGame, "不更改", "Unchanged"});
            opts.push_back({kValueClassic, "经典造型", "Classic"});
            for (uint8_t k = 0; k < ch.outfit_count; ++k)
                opts.push_back({ch.outfits[k].value, ch.outfits[k].name_zh, ch.outfits[k].name_en});
        }
        out.rows.reserve(kCharacterCount);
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
    g_f1_rows = &r;              // the stable address of the function-local static (the menu keeps r.rows.data())
    publish_mod_options();       // mods discovered since the last call (or by ensure above) merge in, once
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
    // (ensure_mod_slots runs on the first game tick - see wrap_game_applet_update: it needs both the config
    // and the romfs mod overlay, which postdate the arm.)
    sync_config(false);
    NXLOG_I("wardrobe", "wardrobe=%s ([xc2] wardrobe; F1 > Gameplay toggles it live)",
            g_enabled.load(std::memory_order_relaxed) ? "on" : "off");

    nxrt::hook_add_entry(main_base + 0x3420d0ull, hook_driver_outfit);
    nxrt::hook_add_entry(main_base + 0x341b50ull, hook_blade_outfit);

    nxrt::hook_add_mid(main_base + 0x28eb8ull, guard_identity_reload);  // wardrobe mod slot: null model-table guard on the reload (needs midhook site)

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
