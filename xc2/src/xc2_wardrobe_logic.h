// SPDX-License-Identifier: GPL-3.0-or-later
// Wardrobe pure logic for XC2 3.0.1: the outfit catalog and the override decisions (no runtime or game memory).
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace xc2::wardrobe {

enum class Kind : uint8_t { Driver, Blade };

// The bdat table whose row holds the outfit's Model column (and the owner column the game checks it against).
enum class Source : uint8_t { PcEquip, OrbEquip, HanaAssist };

struct Outfit {
    const char* value;    // nxrt.ini value
    const char* name_en;
    const char* name_zh;  // the game's own Chinese item name
    Source source;
    uint16_t item_id;
};

struct Character {
    const char* key;      // nxrt.ini key in [xc2]
    Kind kind;
    uint16_t id;          // CHR_Dr / CHR_Bl row id
    const char* name_en;
    const char* name_zh;
    const Outfit* outfits;
    uint8_t outfit_count;
};

// Row values shared by every character.
constexpr const char* kValueGame = "game";        // leave the game's choice (accessory, Aux Core, New Style option)
constexpr const char* kValueClassic = "classic";  // the original look, whatever is equipped

// ---- catalog (item ids from ITM_PcEquip / ITM_OrbEquip / ITM_HanaAssist; each row's Model is that outfit) ----------

inline constexpr Outfit kRex[] = {
    {"prototype_suit", "Prototype Suit", "穿着试验品深潜服的莱克斯", Source::PcEquip, 648},
    {"cloud_sea_king", "Cloud Sea King", "穿着云海大王打捞服的莱克斯", Source::PcEquip, 654},
    {"cloud_sea_shark", "Cloud Sea Shark", "穿着云海鲨泳装的莱克斯", Source::PcEquip, 681},
};
inline constexpr Outfit kNia[] = {
    {"candy_stripe", "Candy Stripe", "穿着粉红套装的尼娅", Source::PcEquip, 649},
    {"blood_witch", "Blood Witch", "穿着潜行套装的尼娅", Source::PcEquip, 655},
    {"fancy_sundress", "Fancy Sundress", "穿着时髦泳装的尼娅", Source::PcEquip, 682},
};
inline constexpr Outfit kTora[] = {
    {"buster_mode", "Buster-Mode", "咻咻模式的虎", Source::PcEquip, 650},
    {"best_girl_fan", "Best Girl Fan", "穿着推荐异刃T泳装的虎", Source::PcEquip, 683},
    {"skullface_punk", "Skullface Punk", "嗷嗷模式的虎", Source::PcEquip, 686},
};
inline constexpr Outfit kMorag[] = {
    {"dress_uniform", "Dress Uniform", "穿着礼服的梅勒芙", Source::PcEquip, 651},
    {"scarlet_inquisitor", "Scarlet Inquisitor", "穿着深红礼服的梅勒芙", Source::PcEquip, 656},
    {"obligatory_leave", "Obligatory Leave", "无可奈何穿着泳装的梅勒芙", Source::PcEquip, 684},
};
inline constexpr Outfit kZeke[] = {
    {"embercake", "Embercake", "深红霸王形态的齐格", Source::PcEquip, 652},
    {"surfinator", "Surfinator", "穿着南国霸王泳装的齐格", Source::PcEquip, 685},
    {"shining_justice", "Shining Justice", "绚烂霸王形态的齐格", Source::PcEquip, 687},
};
inline constexpr Outfit kPyra[] = {
    {"disguised", "Disguised", "穿着带耳朵的斗篷的焰", Source::OrbEquip, 17407},
    {"mythra_style", "Mythra-Style", "像小光的焰", Source::OrbEquip, 17408},
    {"blue_sky", "Blue Sky", "苍穹的焰", Source::OrbEquip, 17413},
    {"pro_swimmer", "Pro Swimmer", "穿着竞赛泳装的焰", Source::OrbEquip, 17418},
    {"new_style", "New Style", "焰·新造型", Source::OrbEquip, 17427},
};
inline constexpr Outfit kMythra[] = {
    {"pyra_style", "Pyra-Style", "变成焰的色彩的光", Source::OrbEquip, 17409},
    {"carbon", "Carbon", "美丽的黑色光", Source::OrbEquip, 17414},
    {"radiant_beach", "Radiant Beach", "穿着耀眼泳装的光", Source::OrbEquip, 17419},
    {"massive_melee", "Massive Melee", "穿着多人战斗专用服装的光", Source::OrbEquip, 17425},
    {"new_style", "New Style", "光·新造型", Source::OrbEquip, 17428},
};
inline constexpr Outfit kDromarch[] = {
    {"savage", "Savage", "传统毛色的白虎", Source::OrbEquip, 17410},
    {"obsidian", "Obsidian", "毛色高雅的黑色白虎", Source::OrbEquip, 17415},
};
inline constexpr Outfit kBrighid[] = {
    {"crimson_orchid", "Crimson Orchid", "赤炎舞动的迦具土", Source::OrbEquip, 17411},
    {"jade_orchid", "Jade Orchid", "大慈大悲的绿炎迦具土", Source::OrbEquip, 17416},
    {"water_lily", "Water Lily", "穿着白蔷薇泳装的迦具土", Source::OrbEquip, 17420},
};
inline constexpr Outfit kPandoria[] = {
    {"mermaid_blue", "Mermaid-Blue", "人鱼蓝的彩歌", Source::OrbEquip, 17412},
    {"magical_pink", "Magical Pink", "魔幻粉的彩歌", Source::OrbEquip, 17417},
    {"beach_date", "Beach Date", "穿着浪漫泳装的彩歌", Source::OrbEquip, 17421},
};
inline constexpr Outfit kNiaBlade[] = {
    {"loyal_bellflower", "Loyal Bellflower", "穿着风铃草礼服的尼娅", Source::OrbEquip, 17422},
    {"sincere_primrose", "Sincere Primrose", "穿着樱草花礼服的尼娅", Source::OrbEquip, 17423},
    {"devoted_marigold", "Devoted Marigold", "穿着雏菊礼服的尼娅", Source::OrbEquip, 17424},
};
inline constexpr Outfit kPoppiAlpha[] = {
    {"cornflower", "Cornflower", "蓝色定制花JS", Source::HanaAssist, 60471},
    {"swim_lesson", "Swim Lesson", "穿着清凉泳装的花JS", Source::HanaAssist, 60472},
};
inline constexpr Outfit kPoppiQt[] = {
    {"antique_princess", "Antique Princess", "紫色定制花JK", Source::HanaAssist, 60473},
};
inline constexpr Outfit kPoppiQtPi[] = {
    {"nano_orange", "Nano Orange", "橙色定制花JD", Source::HanaAssist, 60474},
};

template <size_t N>
constexpr uint8_t count_of(const Outfit (&)[N]) {
    return static_cast<uint8_t>(N);
}

inline constexpr Character kCharacters[] = {
    {"wardrobe_rex", Kind::Driver, 1, "Rex", "莱克斯", kRex, count_of(kRex)},
    {"wardrobe_nia", Kind::Driver, 2, "Nia", "尼娅", kNia, count_of(kNia)},
    {"wardrobe_tora", Kind::Driver, 4, "Tora", "虎", kTora, count_of(kTora)},
    {"wardrobe_morag", Kind::Driver, 6, "Mòrag", "梅勒芙", kMorag, count_of(kMorag)},
    {"wardrobe_zeke", Kind::Driver, 3, "Zeke", "齐格", kZeke, count_of(kZeke)},
    {"wardrobe_pyra", Kind::Blade, 1001, "Pyra", "焰", kPyra, count_of(kPyra)},
    {"wardrobe_mythra", Kind::Blade, 1002, "Mythra", "光", kMythra, count_of(kMythra)},
    {"wardrobe_dromarch", Kind::Blade, 1004, "Dromarch", "白虎", kDromarch, count_of(kDromarch)},
    {"wardrobe_brighid", Kind::Blade, 1009, "Brighid", "迦具土", kBrighid, count_of(kBrighid)},
    {"wardrobe_pandoria", Kind::Blade, 1010, "Pandoria", "彩歌", kPandoria, count_of(kPandoria)},
    {"wardrobe_nia_blade", Kind::Blade, 1011, "Nia (Blade)", "尼娅（异刃）", kNiaBlade, count_of(kNiaBlade)},
    {"wardrobe_poppi_a", Kind::Blade, 1005, "Poppi α", "花JS", kPoppiAlpha, count_of(kPoppiAlpha)},
    {"wardrobe_poppi_qt", Kind::Blade, 1006, "Poppi QT", "花JK", kPoppiQt, count_of(kPoppiQt)},
    {"wardrobe_poppi_qtpi", Kind::Blade, 1007, "Poppi QTπ", "花JD", kPoppiQtPi, count_of(kPoppiQtPi)},
};
constexpr size_t kCharacterCount = sizeof(kCharacters) / sizeof(kCharacters[0]);

inline int find_character(Kind kind, uint32_t id) {
    for (size_t i = 0; i < kCharacterCount; ++i) {
        if (kCharacters[i].kind == kind && kCharacters[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

// ---- picks ---------------------------------------------------------------------------------------------------------

// One character's row as a small number: 0 = game, 1 = classic, 2 + n = outfit n. Also the F1 option index.
// A mod costume occupies a pick past the stock outfits: 2 + outfit_count + j (j indexes the caller's mod list).
constexpr uint8_t kPickGame = 0;
constexpr uint8_t kPickClassic = 1;
constexpr uint8_t kPickFirstOutfit = 2;

// Model paths a mod pack supplies for this character (e.g. "bl/bl150201"), in slot order. The caller owns the
// strings; the header only indexes them. Empty span = no mods, every helper reduces to the stock behaviour.
using Mods = std::span<const std::string_view>;

inline uint8_t option_count(const Character& ch, Mods mods = {}) {
    return static_cast<uint8_t>(kPickFirstOutfit + ch.outfit_count + mods.size());
}

// j >= 0 when pick addresses mod slot j, -1 otherwise.
inline int mod_slot(const Character& ch, Mods mods, uint8_t pick) {
    if (mods.empty()) return -1;
    const int j = static_cast<int>(pick) - static_cast<int>(kPickFirstOutfit + ch.outfit_count);
    return (j >= 0 && j < static_cast<int>(mods.size())) ? j : -1;
}

// An unknown or empty value reads as "game", so a hand-edited typo never changes a look. A mod slot is named by
// its model path, so the ini value round-trips what the F1 row stores.
inline uint8_t parse_pick(const Character& ch, std::string_view value, Mods mods = {}) {
    if (value == kValueClassic) return kPickClassic;
    for (uint8_t i = 0; i < ch.outfit_count; ++i) {
        if (value == ch.outfits[i].value) return static_cast<uint8_t>(kPickFirstOutfit + i);
    }
    for (size_t j = 0; j < mods.size(); ++j) {
        if (value == mods[j]) return static_cast<uint8_t>(kPickFirstOutfit + ch.outfit_count + j);
    }
    return kPickGame;
}

inline std::string_view pick_value(const Character& ch, uint8_t pick, Mods mods = {}) {
    if (pick == kPickClassic) return kValueClassic;
    if (pick >= kPickFirstOutfit && pick < kPickFirstOutfit + ch.outfit_count)
        return ch.outfits[pick - kPickFirstOutfit].value;
    if (const int j = mod_slot(ch, mods, pick); j >= 0) return mods[static_cast<size_t>(j)];
    return kValueGame;
}

// The pick that is actually in effect: none while the wardrobe is off or in Torna (Ira), whose cast is left stock.
inline uint8_t effective_pick(bool enabled, bool ira, uint8_t pick) {
    return (enabled && !ira) ? pick : kPickGame;
}

// What the outfit hook does for one call.
struct Override {
    enum class Action : uint8_t { Stock, Classic, Outfit, Mod } action = Action::Stock;
    const Outfit* outfit = nullptr;
    std::string_view model;  // Action::Mod: the model path the mod pack serves (e.g. "bl/bl150201")
};

inline Override decide(const Character& ch, uint8_t effective, Mods mods = {}) {
    Override o;
    if (effective == kPickClassic) {
        o.action = Override::Action::Classic;
    } else if (effective >= kPickFirstOutfit && effective < kPickFirstOutfit + ch.outfit_count) {
        o.action = Override::Action::Outfit;
        o.outfit = &ch.outfits[effective - kPickFirstOutfit];
    } else if (const int j = mod_slot(ch, mods, effective); j >= 0) {
        o.action = Override::Action::Mod;
        o.model = mods[static_cast<size_t>(j)];
    }
    return o;
}

// ---- refresh bookkeeping -------------------------------------------------------------------------------------------

// A character's model may need a reload when the pick in effect changes (a row change, or the master toggle).
inline bool needs_refresh(bool was_enabled, uint8_t was_pick, bool enabled, uint8_t pick) {
    return effective_pick(was_enabled, false, was_pick) != effective_pick(enabled, false, pick);
}

// Mòrag's Obligatory Leave swimsuit has a second model the game swaps in when asked for the alternate look
// (f_71003420d0: driver 6, flag set, "pc/pc110601" -> "pc/pc110602").
constexpr uint32_t kMoragDriverId = 6;
inline bool morag_alt_model(uint32_t driver_id, bool alt_flag, std::string_view model) {
    return driver_id == kMoragDriverId && alt_flag && model == "pc/pc110601";
}

}  // namespace xc2::wardrobe
