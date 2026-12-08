// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone translucent UE-style PBR tuning overlay (End hotkey) with external JSON presets & hot-reload.
#include "extras/pbr_overlay.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "nxrt/config.h"
#include "nxrt/extras.h"
#include "nxrt/log.h"

namespace nxrt::extras {
namespace {

constexpr const char* kTag = "pbr-ui";

// ---- External JSON presets & hot-reload ------------------------------------------------------------------------------------------
std::filesystem::path default_presets_dir() {
    static const std::filesystem::path dir = [] {
        const std::string save_dir = config_get_str("fs", "save_dir", "");
        if (!save_dir.empty()) {
            std::error_code ec;
            std::filesystem::path parent = std::filesystem::path(save_dir).parent_path();
            if (!parent.empty() && std::filesystem::exists(parent, ec)) {
                return parent / "pbr_presets";
            }
        }
        return std::filesystem::path("pbr_presets");
    }();
    return dir;
}

std::filesystem::path dir_config_path() {
    return default_presets_dir() / "preset_dir.txt";
}

std::string trim_copy(const std::string& in) {
    size_t a = 0;
    while (a < in.size() && std::isspace(static_cast<unsigned char>(in[a]))) ++a;
    size_t b = in.size();
    while (b > a && std::isspace(static_cast<unsigned char>(in[b - 1]))) --b;
    return in.substr(a, b - a);
}

std::string sanitize_preset_name(const char* raw) {
    if (!raw) return {};
    std::string s = trim_copy(raw);
    if (s.size() > 5 && s.compare(s.size() - 5, 5, ".json") == 0) s.resize(s.size() - 5);
    std::string clean;
    for (unsigned char uc : s) {
        if (std::isalnum(uc) || uc == '_' || uc == '-' || uc >= 0x80) clean.push_back(static_cast<char>(uc));
    }
    return clean;
}

bool parse_json_bool(const std::string& json, const char* key, bool& out) {
    const std::string pat = std::string("\"") + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (json.compare(pos, 4, "true") == 0) { out = true; return true; }
    if (json.compare(pos, 5, "false") == 0) { out = false; return true; }
    return false;
}

bool parse_json_int(const std::string& json, const char* key, int& out) {
    const std::string pat = std::string("\"") + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    ++pos;
    char* endp = nullptr;
    long v = std::strtol(json.c_str() + pos, &endp, 10);
    if (endp == json.c_str() + pos) return false;
    out = static_cast<int>(v);
    return true;
}

bool parse_json_float(const std::string& json, const char* key, float& out) {
    const std::string pat = std::string("\"") + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    ++pos;
    char* endp = nullptr;
    float v = std::strtof(json.c_str() + pos, &endp);
    if (endp == json.c_str() + pos) return false;
    out = v;
    return true;
}

PbrLightingLive clamped_pbr(PbrLightingLive s) {
    s.debug_view = std::clamp(s.debug_view, 0, 21);
    s.gtao_strength = std::clamp(s.gtao_strength, 0.0f, 2.0f);
    s.gtao_radius = std::clamp(s.gtao_radius, 0.2f, 4.0f);
    s.contact_shadows_strength = std::clamp(s.contact_shadows_strength, 0.0f, 1.0f);
    s.contact_shadows_length = std::clamp(s.contact_shadows_length, 0.02f, 0.25f);
    s.toon_protection = std::clamp(s.toon_protection, 0.0f, 1.0f);
    s.char_shadow_weight = std::clamp(s.char_shadow_weight, 0.0f, 1.0f);
    s.char_armor_spec = std::clamp(s.char_armor_spec, 0.5f, 2.0f);
    s.split_x = std::clamp(s.split_x, 0.0f, 1.0f);
    s.sun_azimuth = std::clamp(s.sun_azimuth, 0.0f, 6.2832f);
    s.sun_elevation = std::clamp(s.sun_elevation, 0.05f, 1.50f);
    s.ssgi_strength = std::clamp(s.ssgi_strength, 0.0f, 3.0f);
    s.ssgi_saturation = std::clamp(s.ssgi_saturation, 0.0f, 2.0f);
    s.ssr_strength = std::clamp(s.ssr_strength, 0.0f, 2.0f);
    s.ssr_max_roughness = std::clamp(s.ssr_max_roughness, 0.10f, 0.95f);
    s.ibl_strength = std::clamp(s.ibl_strength, 0.0f, 2.5f);
    s.wetness = std::clamp(s.wetness, 0.0f, 1.0f);
    s.skylight_strength = std::clamp(s.skylight_strength, 0.0f, 2.0f);
    s.shadow_contrast = std::clamp(s.shadow_contrast, 0.0f, 1.0f);
    s.atmo_strength = std::clamp(s.atmo_strength, 0.0f, 1.5f);
    s.atmo_density = std::clamp(s.atmo_density, 0.05f, 3.0f);
    s.atmo_sun_halo = std::clamp(s.atmo_sun_halo, 0.0f, 2.5f);
    s.atmo_start_dist = std::clamp(s.atmo_start_dist, 10.0f, 200.0f);
    s.grass_dist_scale = std::clamp(s.grass_dist_scale, 0.5f, 4.0f);
    s.world_lod_scale = std::clamp(s.world_lod_scale, 1.0f, 4.0f);
    s.shadow_dist_scale = std::clamp(s.shadow_dist_scale, 0.5f, 2.5f);
    s.csm_res_scale = std::clamp(s.csm_res_scale, 1.0f, 4.0f);
    s.shadow_soft_radius = std::clamp(s.shadow_soft_radius, 0.5f, 4.0f);
    s.csm_dist_scale = std::clamp(s.csm_dist_scale, 1.0f, 2.5f);
    s.csm_depth_bias = std::clamp(s.csm_depth_bias, 0.25f, 3.0f);
    s.csm_normal_bias = std::clamp(s.csm_normal_bias, 0.0f, 4.0f);
    s.csm_char_dist = std::clamp(s.csm_char_dist, 10.0f, 100.0f);
    s.csm_min_sun_pitch = std::clamp(s.csm_min_sun_pitch, 10.0f, 75.0f);
    s.sim_sun_azim_offset = std::clamp(s.sim_sun_azim_offset, -180.0f, 180.0f);
    s.sun_smooth_time = std::clamp(s.sun_smooth_time, 0.0f, 4.0f);
    s.cloud_shadow_speed = std::clamp(s.cloud_shadow_speed, 0.0f, 2.0f);
    s.cloud_shadow_strength = std::clamp(s.cloud_shadow_strength, 0.0f, 1.5f);
    s.cloud_shadow_scale = std::clamp(s.cloud_shadow_scale, 0.5f, 3.0f);
    s.point_light_pbr_strength = std::clamp(s.point_light_pbr_strength, 0.0f, 2.5f);
    s.moon_strength = std::clamp(s.moon_strength, 0.0f, 2.0f);
    s.relink_ao_tint = std::clamp(s.relink_ao_tint, 0.0f, 1.0f);
    s.relink_shadow_tint = std::clamp(s.relink_shadow_tint, 0.0f, 1.0f);
    s.relink_shadow_sat = std::clamp(s.relink_shadow_sat, 0.8f, 1.6f);
    s.relink_terminator_sss = std::clamp(s.relink_terminator_sss, 0.0f, 1.5f);
    s.relink_rim_strength = std::clamp(s.relink_rim_strength, 0.0f, 1.5f);
    s.relink_rim_width = std::clamp(s.relink_rim_width, 0.5f, 4.0f);
    s.relink_rough_floor = std::clamp(s.relink_rough_floor, 0.04f, 0.75f);
    s.relink_metal_boost = std::clamp(s.relink_metal_boost, 0.5f, 2.5f);
    s.relink_black_lift = std::clamp(s.relink_black_lift, 0.0f, 0.01f);
    s.relink_char_light_couple = std::clamp(s.relink_char_light_couple, 0.0f, 1.5f);
    s.macro_variation = std::clamp(s.macro_variation, 0.0f, 1.5f);
    s.micro_normal_strength = std::clamp(s.micro_normal_strength, 0.0f, 1.5f);
    s.delight_strength = std::clamp(s.delight_strength, 0.0f, 1.0f);
    s.ssgi_emissive_boost = std::clamp(s.ssgi_emissive_boost, 0.0f, 2.5f);
    s.atmo_height_fog = std::clamp(s.atmo_height_fog, 0.0f, 2.0f);
    s.crystal_refract_strength = std::clamp(s.crystal_refract_strength, 0.0f, 1.5f);
    s.volumetric_strength = std::clamp(s.volumetric_strength, 0.0f, 2.0f);
    s.volumetric_density = std::clamp(s.volumetric_density, 0.05f, 2.0f);
    s.volumetric_anisotropy = std::clamp(s.volumetric_anisotropy, 0.10f, 0.92f);
    s.volumetric_pt_boost = std::clamp(s.volumetric_pt_boost, 0.0f, 2.5f);
    s.volumetric_height_falloff = std::clamp(s.volumetric_height_falloff, 0.0f, 0.15f);
    s.toon_grad_strength = std::clamp(s.toon_grad_strength, 0.0f, 1.0f);
    s.toon_grad_day_override = std::clamp(s.toon_grad_day_override, -1.0f, 1.0f);
    s.hair_snn_strength = std::clamp(s.hair_snn_strength, 0.0f, 1.0f);
    s.hair_snn_rows_mode = std::clamp(s.hair_snn_rows_mode, 0, 2);
    s.eye_strength = std::clamp(s.eye_strength, 0.0f, 1.5f);
    s.eye_ssr_strength = std::clamp(s.eye_ssr_strength, 0.0f, 2.0f);
    s.eye_depth_strength = std::clamp(s.eye_depth_strength, 0.0f, 2.0f);
    s.eye_lid_strength = std::clamp(s.eye_lid_strength, 0.0f, 2.0f);
    s.eye_sky_strength = std::clamp(s.eye_sky_strength, 0.0f, 2.0f);
    s.eye_layer_strength = std::clamp(s.eye_layer_strength, 0.0f, 2.0f);
    s.eye_highlight_strength = std::clamp(s.eye_highlight_strength, 0.0f, 2.0f);
    return s;
}

bool read_preset_file(const std::filesystem::path& path, PbrLightingLive& out) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    const std::string text = ss.str();
    if (text.empty()) return false;

    PbrLightingLive tmp = out;
    bool any = false;
    any |= parse_json_bool(text, "enabled", tmp.enabled);
    any |= parse_json_int(text, "debug_view", tmp.debug_view);
    any |= parse_json_bool(text, "gtao_enable", tmp.gtao_enable);
    any |= parse_json_float(text, "gtao_strength", tmp.gtao_strength);
    any |= parse_json_float(text, "gtao_radius", tmp.gtao_radius);
    any |= parse_json_bool(text, "contact_shadows_enable", tmp.contact_shadows_enable);
    any |= parse_json_bool(text, "contact_shadows_full_res", tmp.contact_shadows_full_res);
    any |= parse_json_float(text, "contact_shadows_strength", tmp.contact_shadows_strength);
    any |= parse_json_float(text, "contact_shadows_length", tmp.contact_shadows_length);
    any |= parse_json_float(text, "toon_protection", tmp.toon_protection);
    any |= parse_json_float(text, "char_shadow_weight", tmp.char_shadow_weight);
    any |= parse_json_float(text, "char_armor_spec", tmp.char_armor_spec);
    any |= parse_json_float(text, "split_x", tmp.split_x);
    any |= parse_json_float(text, "sun_azimuth", tmp.sun_azimuth);
    any |= parse_json_float(text, "sun_elevation", tmp.sun_elevation);
    any |= parse_json_bool(text, "ssgi_enable", tmp.ssgi_enable);
    any |= parse_json_float(text, "ssgi_strength", tmp.ssgi_strength);
    any |= parse_json_float(text, "ssgi_saturation", tmp.ssgi_saturation);
    any |= parse_json_bool(text, "temporal_denoise", tmp.temporal_denoise);
    any |= parse_json_bool(text, "temporal_motion_vectors", tmp.temporal_motion_vectors);
    any |= parse_json_bool(text, "ssr_enable", tmp.ssr_enable);
    any |= parse_json_float(text, "ssr_strength", tmp.ssr_strength);
    any |= parse_json_float(text, "ssr_max_roughness", tmp.ssr_max_roughness);
    any |= parse_json_bool(text, "auto_sun", tmp.auto_sun);
    any |= parse_json_bool(text, "ibl_enable", tmp.ibl_enable);
    any |= parse_json_float(text, "ibl_strength", tmp.ibl_strength);
    any |= parse_json_float(text, "wetness", tmp.wetness);
    any |= parse_json_bool(text, "skylight_enable", tmp.skylight_enable);
    any |= parse_json_float(text, "skylight_strength", tmp.skylight_strength);
    any |= parse_json_float(text, "shadow_contrast", tmp.shadow_contrast);
    any |= parse_json_bool(text, "atmo_enable", tmp.atmo_enable);
    any |= parse_json_float(text, "atmo_strength", tmp.atmo_strength);
    any |= parse_json_float(text, "atmo_density", tmp.atmo_density);
    any |= parse_json_float(text, "atmo_sun_halo", tmp.atmo_sun_halo);
    any |= parse_json_float(text, "atmo_start_dist", tmp.atmo_start_dist);
    any |= parse_json_bool(text, "lod_enable", tmp.lod_enable);
    any |= parse_json_float(text, "grass_dist_scale", tmp.grass_dist_scale);
    any |= parse_json_float(text, "world_lod_scale", tmp.world_lod_scale);
    any |= parse_json_bool(text, "shadow_dist_enable", tmp.shadow_dist_enable);
    any |= parse_json_float(text, "shadow_dist_scale", tmp.shadow_dist_scale);
    any |= parse_json_bool(text, "csm_enable", tmp.csm_enable);
    any |= parse_json_bool(text, "csm_d32_depth", tmp.csm_d32_depth);
    any |= parse_json_bool(text, "shadow_soft_filter", tmp.shadow_soft_filter);
    any |= parse_json_float(text, "shadow_soft_radius", tmp.shadow_soft_radius);
    any |= parse_json_float(text, "csm_res_scale", tmp.csm_res_scale);
    any |= parse_json_float(text, "csm_dist_scale", tmp.csm_dist_scale);
    any |= parse_json_float(text, "csm_depth_bias", tmp.csm_depth_bias);
    any |= parse_json_float(text, "csm_normal_bias", tmp.csm_normal_bias);
    any |= parse_json_float(text, "csm_char_dist", tmp.csm_char_dist);
    any |= parse_json_bool(text, "csm_true_sun_angle", tmp.csm_true_sun_angle);
    any |= parse_json_float(text, "csm_min_sun_pitch", tmp.csm_min_sun_pitch);
    any |= parse_json_bool(text, "sim_sun_arc", tmp.sim_sun_arc);
    any |= parse_json_float(text, "sim_sun_azim_offset", tmp.sim_sun_azim_offset);
    any |= parse_json_float(text, "sun_smooth_time", tmp.sun_smooth_time);
    any |= parse_json_bool(text, "cloud_shadow_override", tmp.cloud_shadow_override);
    any |= parse_json_float(text, "cloud_shadow_speed", tmp.cloud_shadow_speed);
    any |= parse_json_float(text, "cloud_shadow_strength", tmp.cloud_shadow_strength);
    any |= parse_json_float(text, "cloud_shadow_scale", tmp.cloud_shadow_scale);
    any |= parse_json_bool(text, "point_light_pbr_enable", tmp.point_light_pbr_enable);
    any |= parse_json_float(text, "point_light_pbr_strength", tmp.point_light_pbr_strength);
    any |= parse_json_bool(text, "moon_enable", tmp.moon_enable);
    any |= parse_json_float(text, "moon_strength", tmp.moon_strength);
    any |= parse_json_bool(text, "relink_mode", tmp.relink_mode);
    any |= parse_json_float(text, "relink_ao_tint", tmp.relink_ao_tint);
    any |= parse_json_float(text, "relink_shadow_tint", tmp.relink_shadow_tint);
    any |= parse_json_float(text, "relink_shadow_sat", tmp.relink_shadow_sat);
    any |= parse_json_float(text, "relink_terminator_sss", tmp.relink_terminator_sss);
    any |= parse_json_float(text, "relink_rim_strength", tmp.relink_rim_strength);
    any |= parse_json_float(text, "relink_rim_width", tmp.relink_rim_width);
    any |= parse_json_float(text, "relink_rough_floor", tmp.relink_rough_floor);
    any |= parse_json_float(text, "relink_metal_boost", tmp.relink_metal_boost);
    any |= parse_json_float(text, "relink_black_lift", tmp.relink_black_lift);
    any |= parse_json_float(text, "relink_char_light_couple", tmp.relink_char_light_couple);
    any |= parse_json_bool(text, "world_detail_enable", tmp.world_detail_enable);
    any |= parse_json_float(text, "macro_variation", tmp.macro_variation);
    any |= parse_json_float(text, "micro_normal_strength", tmp.micro_normal_strength);
    any |= parse_json_float(text, "delight_strength", tmp.delight_strength);
    any |= parse_json_float(text, "ssgi_emissive_boost", tmp.ssgi_emissive_boost);
    any |= parse_json_float(text, "atmo_height_fog", tmp.atmo_height_fog);
    any |= parse_json_float(text, "crystal_refract_strength", tmp.crystal_refract_strength);
    any |= parse_json_bool(text, "volumetric_enable", tmp.volumetric_enable);
    any |= parse_json_float(text, "volumetric_strength", tmp.volumetric_strength);
    any |= parse_json_float(text, "volumetric_density", tmp.volumetric_density);
    any |= parse_json_float(text, "volumetric_anisotropy", tmp.volumetric_anisotropy);
    any |= parse_json_float(text, "volumetric_pt_boost", tmp.volumetric_pt_boost);
    any |= parse_json_float(text, "volumetric_height_falloff", tmp.volumetric_height_falloff);
    any |= parse_json_bool(text, "toon_grad_enable", tmp.toon_grad_enable);
    any |= parse_json_float(text, "toon_grad_strength", tmp.toon_grad_strength);
    any |= parse_json_bool(text, "toon_grad_dlc", tmp.toon_grad_dlc);
    any |= parse_json_bool(text, "toon_grad_albedo", tmp.toon_grad_albedo);
    any |= parse_json_float(text, "toon_grad_day_override", tmp.toon_grad_day_override);
    any |= parse_json_bool(text, "hair_snn_enable", tmp.hair_snn_enable);
    any |= parse_json_float(text, "hair_snn_strength", tmp.hair_snn_strength);
    any |= parse_json_int(text, "hair_snn_rows_mode", tmp.hair_snn_rows_mode);
    any |= parse_json_bool(text, "eye_enable", tmp.eye_enable);
    any |= parse_json_float(text, "eye_strength", tmp.eye_strength);
    any |= parse_json_float(text, "eye_ssr_strength", tmp.eye_ssr_strength);
    any |= parse_json_float(text, "eye_depth_strength", tmp.eye_depth_strength);
    any |= parse_json_float(text, "eye_lid_strength", tmp.eye_lid_strength);
    any |= parse_json_float(text, "eye_sky_strength", tmp.eye_sky_strength);
    any |= parse_json_float(text, "eye_layer_strength", tmp.eye_layer_strength);
    any |= parse_json_float(text, "eye_highlight_strength", tmp.eye_highlight_strength);
    any |= parse_json_bool(text, "flags_hist", tmp.flags_hist);
    if (!any) return false;
    out = clamped_pbr(tmp);
    return true;
}

bool write_preset_file(const std::filesystem::path& path, const PbrLightingLive& s) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    const std::filesystem::path tmp = path.string() + ".tmp";
    FILE* f = std::fopen(tmp.string().c_str(), "w");
    if (!f) return false;
    std::fprintf(f,
        "{\n"
        "  \"enabled\": %s,\n"
        "  \"debug_view\": %d,\n"
        "  \"gtao_enable\": %s,\n"
        "  \"gtao_strength\": %.3f,\n"
        "  \"gtao_radius\": %.3f,\n"
        "  \"contact_shadows_enable\": %s,\n"
        "  \"contact_shadows_full_res\": %s,\n"
        "  \"contact_shadows_strength\": %.3f,\n"
        "  \"contact_shadows_length\": %.3f,\n"
        "  \"toon_protection\": %.3f,\n"
        "  \"char_shadow_weight\": %.3f,\n"
        "  \"char_armor_spec\": %.3f,\n"
        "  \"split_x\": %.3f,\n"
        "  \"sun_azimuth\": %.3f,\n"
        "  \"sun_elevation\": %.3f,\n"
        "  \"ssgi_enable\": %s,\n"
        "  \"ssgi_strength\": %.3f,\n"
        "  \"ssgi_saturation\": %.3f,\n"
        "  \"temporal_denoise\": %s,\n"
        "  \"temporal_motion_vectors\": %s,\n"
        "  \"ssr_enable\": %s,\n"
        "  \"ssr_strength\": %.3f,\n"
        "  \"ssr_max_roughness\": %.3f,\n"
        "  \"auto_sun\": %s,\n"
        "  \"ibl_enable\": %s,\n"
        "  \"ibl_strength\": %.3f,\n"
        "  \"wetness\": %.3f,\n"
        "  \"skylight_enable\": %s,\n"
        "  \"skylight_strength\": %.3f,\n"
        "  \"shadow_contrast\": %.3f,\n"
        "  \"atmo_enable\": %s,\n"
        "  \"atmo_strength\": %.3f,\n"
        "  \"atmo_density\": %.3f,\n"
        "  \"atmo_sun_halo\": %.3f,\n"
        "  \"atmo_start_dist\": %.1f,\n"
        "  \"lod_enable\": %s,\n"
        "  \"grass_dist_scale\": %.3f,\n"
        "  \"world_lod_scale\": %.3f,\n"
        "  \"shadow_dist_enable\": %s,\n"
        "  \"shadow_dist_scale\": %.3f,\n"
        "  \"csm_enable\": %s,\n"
        "  \"csm_d32_depth\": %s,\n"
        "  \"shadow_soft_filter\": %s,\n"
        "  \"shadow_soft_radius\": %.2f,\n"
        "  \"csm_res_scale\": %.3f,\n"
        "  \"csm_dist_scale\": %.3f,\n"
        "  \"csm_depth_bias\": %.3f,\n"
        "  \"csm_normal_bias\": %.3f,\n"
        "  \"csm_char_dist\": %.1f,\n"
        "  \"csm_true_sun_angle\": %s,\n"
        "  \"csm_min_sun_pitch\": %.1f,\n"
        "  \"sim_sun_arc\": %s,\n"
        "  \"sim_sun_azim_offset\": %.1f,\n"
        "  \"sun_smooth_time\": %.2f,\n"
        "  \"cloud_shadow_override\": %s,\n"
        "  \"cloud_shadow_speed\": %.2f,\n"
        "  \"cloud_shadow_strength\": %.2f,\n"
        "  \"cloud_shadow_scale\": %.2f,\n"
        "  \"point_light_pbr_enable\": %s,\n"
        "  \"point_light_pbr_strength\": %.3f,\n"
        "  \"moon_enable\": %s,\n"
        "  \"moon_strength\": %.3f,\n"
        "  \"relink_mode\": %s,\n"
        "  \"relink_ao_tint\": %.3f,\n"
        "  \"relink_shadow_tint\": %.3f,\n"
        "  \"relink_shadow_sat\": %.3f,\n"
        "  \"relink_terminator_sss\": %.3f,\n"
        "  \"relink_rim_strength\": %.3f,\n"
        "  \"relink_rim_width\": %.3f,\n"
        "  \"relink_rough_floor\": %.3f,\n"
        "  \"relink_metal_boost\": %.3f,\n"
        "  \"relink_black_lift\": %.4f,\n"
        "  \"relink_char_light_couple\": %.3f,\n"
        "  \"world_detail_enable\": %s,\n"
        "  \"macro_variation\": %.3f,\n"
        "  \"micro_normal_strength\": %.3f,\n"
        "  \"delight_strength\": %.3f,\n"
        "  \"ssgi_emissive_boost\": %.3f,\n"
        "  \"atmo_height_fog\": %.3f,\n"
        "  \"crystal_refract_strength\": %.3f,\n"
        "  \"volumetric_enable\": %s,\n"
        "  \"volumetric_strength\": %.3f,\n"
        "  \"volumetric_density\": %.3f,\n"
        "  \"volumetric_anisotropy\": %.3f,\n"
        "  \"volumetric_pt_boost\": %.3f,\n"
        "  \"volumetric_height_falloff\": %.4f,\n"
        "  \"toon_grad_enable\": %s,\n"
        "  \"toon_grad_strength\": %.3f,\n"
        "  \"toon_grad_dlc\": %s,\n"
        "  \"toon_grad_albedo\": %s,\n"
        "  \"toon_grad_day_override\": %.3f,\n"
        "  \"hair_snn_enable\": %s,\n"
        "  \"hair_snn_strength\": %.3f,\n"
        "  \"hair_snn_rows_mode\": %d,\n"
        "  \"eye_enable\": %s,\n"
        "  \"eye_strength\": %.3f,\n"
        "  \"eye_ssr_strength\": %.3f,\n"
        "  \"eye_depth_strength\": %.3f,\n"
        "  \"eye_lid_strength\": %.3f,\n"
        "  \"eye_sky_strength\": %.3f,\n"
        "  \"eye_layer_strength\": %.3f,\n"
        "  \"eye_highlight_strength\": %.3f,\n"
        "  \"flags_hist\": %s\n"
        "}\n",
        s.enabled ? "true" : "false", s.debug_view,
        s.gtao_enable ? "true" : "false", s.gtao_strength, s.gtao_radius,
        s.contact_shadows_enable ? "true" : "false", s.contact_shadows_full_res ? "true" : "false",
        s.contact_shadows_strength, s.contact_shadows_length,
        s.toon_protection, s.char_shadow_weight, s.char_armor_spec,
        s.split_x, s.sun_azimuth, s.sun_elevation,
        s.ssgi_enable ? "true" : "false", s.ssgi_strength, s.ssgi_saturation,
        s.temporal_denoise ? "true" : "false",
        s.temporal_motion_vectors ? "true" : "false",
        s.ssr_enable ? "true" : "false", s.ssr_strength, s.ssr_max_roughness,
        s.auto_sun ? "true" : "false",
        s.ibl_enable ? "true" : "false", s.ibl_strength, s.wetness,
        s.skylight_enable ? "true" : "false", s.skylight_strength, s.shadow_contrast,
        s.atmo_enable ? "true" : "false", s.atmo_strength, s.atmo_density, s.atmo_sun_halo,
        s.atmo_start_dist,
        s.lod_enable ? "true" : "false", s.grass_dist_scale, s.world_lod_scale,
        s.shadow_dist_enable ? "true" : "false", s.shadow_dist_scale,
        s.csm_enable ? "true" : "false", s.csm_d32_depth ? "true" : "false",
        s.shadow_soft_filter ? "true" : "false", s.shadow_soft_radius,
        s.csm_res_scale, s.csm_dist_scale,
        s.csm_depth_bias, s.csm_normal_bias,
        s.csm_char_dist,
        s.csm_true_sun_angle ? "true" : "false", s.csm_min_sun_pitch,
        s.sim_sun_arc ? "true" : "false", s.sim_sun_azim_offset,
        s.sun_smooth_time,
        s.cloud_shadow_override ? "true" : "false",
        s.cloud_shadow_speed, s.cloud_shadow_strength, s.cloud_shadow_scale,
        s.point_light_pbr_enable ? "true" : "false", s.point_light_pbr_strength,
        s.moon_enable ? "true" : "false", s.moon_strength,
        s.relink_mode ? "true" : "false",
        s.relink_ao_tint, s.relink_shadow_tint, s.relink_shadow_sat,
        s.relink_terminator_sss, s.relink_rim_strength, s.relink_rim_width,
        s.relink_rough_floor, s.relink_metal_boost,
        s.relink_black_lift, s.relink_char_light_couple,
        s.world_detail_enable ? "true" : "false",
        s.macro_variation, s.micro_normal_strength, s.delight_strength,
        s.ssgi_emissive_boost, s.atmo_height_fog, s.crystal_refract_strength,
        s.volumetric_enable ? "true" : "false",
        s.volumetric_strength, s.volumetric_density, s.volumetric_anisotropy,
        s.volumetric_pt_boost, s.volumetric_height_falloff,
        s.toon_grad_enable ? "true" : "false", s.toon_grad_strength, s.toon_grad_dlc ? "true" : "false",
        s.toon_grad_albedo ? "true" : "false", s.toon_grad_day_override,
        s.hair_snn_enable ? "true" : "false", s.hair_snn_strength, s.hair_snn_rows_mode,
        s.eye_enable ? "true" : "false", s.eye_strength,
        s.eye_ssr_strength, s.eye_depth_strength, s.eye_lid_strength, s.eye_sky_strength,
        s.eye_layer_strength, s.eye_highlight_strength,
        s.flags_hist ? "true" : "false");
    std::fclose(f);
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(path, ec);
        std::filesystem::rename(tmp, path, ec);
    }
    return !ec;
}

struct PresetState {
    std::mutex mu;
    bool dir_inited = false;
    std::filesystem::path current_dir;
    char dir_buf[260] = {};
    bool have_mtime = false;
    std::filesystem::file_time_type last_mtime{};
    std::chrono::steady_clock::time_point last_poll{};
    std::string status_msg;
    bool status_err = false;
    std::vector<std::string> cached_files;
    double last_scan_s = -1e9;
    float bg_alpha = 0.72f;
    char save_name[64] = "my_preset";
};

PresetState& pst() {
    static PresetState s;
    return s;
}

void ensure_dir_init(PresetState& ps) {
    if (ps.dir_inited) return;
    ps.dir_inited = true;
    ps.current_dir = default_presets_dir();
    std::ifstream ifs(dir_config_path());
    if (ifs) {
        std::string line;
        if (std::getline(ifs, line)) {
            line = trim_copy(line);
            if (!line.empty()) ps.current_dir = std::filesystem::path(line);
        }
    }
    std::snprintf(ps.dir_buf, sizeof ps.dir_buf, "%s", ps.current_dir.string().c_str());
}

std::filesystem::path get_current_presets_dir() {
    PresetState& ps = pst();
    std::lock_guard<std::mutex> lk(ps.mu);
    ensure_dir_init(ps);
    return ps.current_dir;
}

void set_current_presets_dir(const std::filesystem::path& p) {
    PresetState& ps = pst();
    {
        std::lock_guard<std::mutex> lk(ps.mu);
        ps.dir_inited = true;
        ps.current_dir = p;
        ps.have_mtime = false;
        std::snprintf(ps.dir_buf, sizeof ps.dir_buf, "%s", p.string().c_str());
    }
    std::error_code ec;
    std::filesystem::create_directories(p, ec);
    std::filesystem::create_directories(dir_config_path().parent_path(), ec);
    std::ofstream ofs(dir_config_path(), std::ios::trunc);
    if (ofs) ofs << p.string() << "\n";
}

std::filesystem::path active_preset_path() {
    return get_current_presets_dir() / "active.json";
}

void sync_active_json(const PbrLightingLive& s) {
    const std::filesystem::path p = active_preset_path();
    if (write_preset_file(p, s)) {
        std::error_code ec;
        auto mt = std::filesystem::last_write_time(p, ec);
        if (!ec) {
            std::lock_guard<std::mutex> lk(pst().mu);
            pst().last_mtime = mt;
            pst().have_mtime = true;
        }
    }
}

void refresh_preset_list(bool force) {
    const double now_s = ImGui::GetTime();
    PresetState& ps = pst();
    if (!force && now_s - ps.last_scan_s < 1.5) return;
    ps.last_scan_s = now_s;
    ps.cached_files.clear();
    std::error_code ec;
    const std::filesystem::path dir = get_current_presets_dir();
    if (!std::filesystem::exists(dir, ec)) return;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const std::filesystem::path fp = entry.path();
        if (fp.extension() != ".json") continue;
        const std::string stem = fp.stem().string();
        if (stem == "active") continue;
        ps.cached_files.push_back(stem);
    }
    std::sort(ps.cached_files.begin(), ps.cached_files.end());
}

PbrLightingLive make_vivid_preset() {
    PbrLightingLive s;
    s.enabled = true;
    s.relink_mode = false;
    s.auto_sun = true;
    s.ibl_enable = true;
    s.ibl_strength = 1.25f;
    s.wetness = 0.25f;
    s.skylight_enable = true;
    s.skylight_strength = 0.90f;
    s.shadow_contrast = 0.50f;
    s.atmo_enable = true;
    s.atmo_strength = 0.48f;
    s.atmo_density = 0.75f;
    s.atmo_sun_halo = 0.95f;
    s.atmo_start_dist = 60.0f;
    s.lod_enable = true;
    s.grass_dist_scale = 1.80f;
    s.world_lod_scale = 2.50f;
    s.shadow_dist_enable = true;
    s.ssgi_enable = true;
    s.ssgi_strength = 1.65f;
    s.ssgi_saturation = 1.30f;
    s.ssr_enable = true;
    s.ssr_strength = 1.25f;
    s.ssr_max_roughness = 0.65f;
    s.gtao_enable = true;
    s.gtao_strength = 1.05f;
    s.gtao_radius = 1.50f;
    s.contact_shadows_enable = true;
    s.contact_shadows_strength = 0.75f;
    s.toon_protection = 0.75f;
    return s;
}

PbrLightingLive make_soft_preset() {
    PbrLightingLive s;
    s.enabled = true;
    s.relink_mode = false;
    s.auto_sun = true;
    s.ibl_enable = true;
    s.ibl_strength = 0.70f;
    s.wetness = 0.10f;
    s.skylight_enable = true;
    s.skylight_strength = 0.50f;
    s.shadow_contrast = 0.25f;
    s.atmo_enable = true;
    s.atmo_strength = 0.35f;
    s.atmo_density = 0.55f;
    s.atmo_sun_halo = 0.60f;
    s.ssgi_enable = true;
    s.ssgi_strength = 0.90f;
    s.ssgi_saturation = 1.05f;
    s.ssr_enable = true;
    s.ssr_strength = 0.70f;
    s.ssr_max_roughness = 0.45f;
    s.gtao_enable = true;
    s.gtao_strength = 0.75f;
    s.gtao_radius = 1.10f;
    s.contact_shadows_enable = true;
    s.contact_shadows_strength = 0.55f;
    s.toon_protection = 0.85f;
    return s;
}

PbrLightingLive make_relink_preset() {
    PbrLightingLive s;
    s.enabled = true;
    s.relink_mode = true;
    s.auto_sun = true;
    s.gtao_enable = true;
    s.gtao_strength = 0.45f;
    s.gtao_radius = 0.75f;
    s.contact_shadows_enable = true;
    s.contact_shadows_strength = 0.45f;
    s.contact_shadows_length = 0.06f;
    s.toon_protection = 0.85f;
    s.ssgi_enable = true;
    s.ssgi_strength = 0.60f;
    s.ssgi_saturation = 1.15f;
    s.ssr_enable = true;
    s.ssr_strength = 0.75f;
    s.ssr_max_roughness = 0.45f;
    s.ibl_enable = true;
    s.ibl_strength = 0.85f;
    s.wetness = 0.0f;
    s.skylight_enable = true;
    s.skylight_strength = 0.35f;
    s.shadow_contrast = 0.15f;
    s.atmo_enable = true;
    s.atmo_strength = 0.22f;
    s.atmo_density = 0.65f;
    s.atmo_sun_halo = 0.55f;
    s.atmo_start_dist = 70.0f;
    s.relink_ao_tint = 0.65f;
    s.relink_shadow_tint = 0.45f;
    s.relink_shadow_sat = 1.18f;
    s.relink_terminator_sss = 0.55f;
    s.relink_rim_strength = 0.60f;
    s.relink_rim_width = 2.0f;
    s.relink_rough_floor = 0.38f;
    s.relink_metal_boost = 1.40f;
    s.relink_black_lift = 0.0f;
    s.relink_char_light_couple = 0.75f;
    return s;
}

PbrLightingLive make_relink_daylight_preset() {
    PbrLightingLive s = make_relink_preset();
    s.gtao_strength = 0.40f;
    s.ssgi_strength = 0.70f;
    s.ssgi_saturation = 1.20f;
    s.ibl_strength = 0.95f;
    s.atmo_strength = 0.32f;
    s.atmo_sun_halo = 0.75f;
    s.relink_ao_tint = 0.75f;
    s.relink_shadow_tint = 0.55f;
    s.relink_shadow_sat = 1.24f;
    s.relink_terminator_sss = 0.68f;
    s.relink_rim_strength = 0.78f;
    s.relink_black_lift = 0.001f;
    return s;
}

// ---- UE-style compact widgets ----------------------------------------------------------------------------------------------------
bool ue_toggle(const char* id, const char* label, bool* v) {
    const float s = std::max(0.75f, ImGui::GetFontSize() / 16.0f);
    ImGui::PushID(id);
    const float orig_x = ImGui::GetCursorPosX();
    const float full_w = ImGui::GetContentRegionAvail().x;
    const float sw_w = 34.0f * s;
    const float sw_h = 17.0f * s;
    const float row_h = std::max(ImGui::GetFrameHeight(), sw_h + 2.0f * s);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::SetCursorPosX(orig_x + full_w - sw_w);

    const ImVec2 btn_p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##pill", ImVec2(sw_w, row_h));
    const bool clicked = ImGui::IsItemClicked(0);
    const bool hovered = ImGui::IsItemHovered();
    if (clicked) *v = !*v;

    const ImVec2 sw_pos(btn_p.x, btn_p.y + (row_h - sw_h) * 0.5f);
    const ImU32 track_col = *v
        ? (hovered ? IM_COL32(68, 214, 248, 240) : IM_COL32(42, 186, 224, 225))
        : (hovered ? IM_COL32(62, 72, 90, 220) : IM_COL32(42, 48, 62, 200));
    dl->AddRectFilled(sw_pos, ImVec2(sw_pos.x + sw_w, sw_pos.y + sw_h), track_col, sw_h * 0.5f);
    dl->AddRect(sw_pos, ImVec2(sw_pos.x + sw_w, sw_pos.y + sw_h), IM_COL32(150, 210, 235, 70), sw_h * 0.5f, 0, 1.0f);
    const float r = (sw_h - 4.0f * s) * 0.5f;
    const float kx = *v ? (sw_pos.x + sw_w - r - 2.0f * s) : (sw_pos.x + r + 2.0f * s);
    const float ky = sw_pos.y + sw_h * 0.5f;
    dl->AddCircleFilled(ImVec2(kx, ky), r, IM_COL32(245, 249, 255, 245));

    ImGui::PopID();
    return clicked;
}

bool ue_slider(const char* id, const char* label, float* v, float vmin, float vmax, float vdef, const char* fmt) {
    const float s = std::max(0.75f, ImGui::GetFontSize() / 16.0f);
    ImGui::PushID(id);
    const float orig_x = ImGui::GetCursorPosX();
    const float full_w = ImGui::GetContentRegionAvail().x;
    const float label_w = std::min(126.0f * s, full_w * 0.44f);
    const float slider_w = std::max(80.0f * s, full_w - label_w - 6.0f * s);

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::SetCursorPosX(orig_x + full_w - slider_w);
    ImGui::SetNextItemWidth(slider_w);

    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 4.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 10.0f * s);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.11f, 0.15f, 0.22f, 0.85f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.15f, 0.21f, 0.30f, 0.92f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.18f, 0.25f, 0.36f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4(0.30f, 0.78f, 0.96f, 0.95f));
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(0.50f, 0.88f, 1.00f, 1.00f));

    bool changed = ImGui::SliderFloat("##s", v, vmin, vmax, fmt, ImGuiSliderFlags_AlwaysClamp);
    // Subtle accent fill under the track up to the knob
    if (vmax > vmin && !ImGui::GetCurrentContext()->ActiveIdIsJustActivated) {
        const ImVec2 rmin = ImGui::GetItemRectMin();
        const ImVec2 rmax = ImGui::GetItemRectMax();
        const float t = std::clamp((*v - vmin) / (vmax - vmin), 0.0f, 1.0f);
        if (t > 0.01f) {
            ImGui::GetWindowDrawList()->AddRectFilled(
                ImVec2(rmin.x + 1.0f, rmax.y - 2.5f * s),
                ImVec2(rmin.x + (rmax.x - rmin.x - 2.0f) * t, rmax.y - 1.0f),
                IM_COL32(72, 200, 245, 190), 1.5f);
        }
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        *v = vdef;
        changed = true;
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("默认: %.2f | 右键恢复默认 · Ctrl+点击直接输入", vdef);
    }

    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(3);
    ImGui::PopID();
    return changed;
}

}  // namespace

void pbr_overlay_tick_hotreload() {
    PresetState& ps = pst();
    const auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lk(ps.mu);
        if (ps.last_poll.time_since_epoch().count() != 0 &&
            std::chrono::duration_cast<std::chrono::milliseconds>(now - ps.last_poll).count() < 500) {
            return;
        }
        ps.last_poll = now;
    }

    const std::filesystem::path p = active_preset_path();
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) return;
    const auto mt = std::filesystem::last_write_time(p, ec);
    if (ec) return;

    bool should_load = false;
    {
        std::lock_guard<std::mutex> lk(ps.mu);
        if (!ps.have_mtime || mt != ps.last_mtime) {
            ps.last_mtime = mt;
            ps.have_mtime = true;
            should_load = true;
        }
    }
    if (!should_load) return;

    PbrLightingLive cur = pbr_lighting_live();
    if (read_preset_file(p, cur)) {
        set_pbr_lighting_live(cur);
        NXLOG_I(kTag, "hot-reloaded PBR settings from %s", p.string().c_str());
    }
}

void pbr_overlay_draw(bool* open, uint32_t viewport_w, uint32_t viewport_h, float fps) {
    if (open && !*open) return;

    const float s = std::max(0.75f, ImGui::GetFontSize() / 16.0f);
    const float W = static_cast<float>(std::max(1u, viewport_w));
    const float H = static_cast<float>(std::max(1u, viewport_h));
    const float win_w = std::clamp(W * 0.21f, 320.0f * s, 450.0f * s);
    const float win_h = std::min(H - 48.0f * s, 820.0f * s);

    ImGui::SetNextWindowPos(ImVec2(W - win_w - 16.0f * s, 24.0f * s), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(290.0f * s, 260.0f * s), ImVec2(560.0f * s, H - 24.0f * s));

    PresetState& ps = pst();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(11.0f * s, 9.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f * s, 5.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f * s, 3.0f * s));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.035f, 0.052f, 0.085f, ps.bg_alpha));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.34f, 0.78f, 0.98f, 0.42f));
    ImGui::PushStyleColor(ImGuiCol_TitleBg, ImVec4(0.045f, 0.075f, 0.125f, std::min(0.95f, ps.bg_alpha + 0.15f)));
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, ImVec4(0.055f, 0.105f, 0.175f, std::min(0.96f, ps.bg_alpha + 0.18f)));
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.11f, 0.22f, 0.34f, 0.55f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.18f, 0.36f, 0.52f, 0.72f));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.22f, 0.46f, 0.66f, 0.85f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.21f, 0.32f, 0.78f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.40f, 0.58f, 0.90f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.26f, 0.54f, 0.76f, 0.95f));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(0.35f, 0.85f, 1.0f, 1.0f));

    bool keep_open = open ? *open : true;
    const ImGuiWindowFlags wflags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse;
    if (ImGui::Begin("PBR 实时调光插件  [End]###pbr_tuner_overlay", &keep_open, wflags)) {
        PbrLightingLive pbr = pbr_lighting_live();
        const PbrDiagSnapshot diag = pbr_diag_snapshot();
        bool changed = false;

        // Compact status strip
        const char* cam_name = diag.cam_source == 2 ? "GfInfo" : diag.cam_source == 1 ? "UBO" : "Fallback";
        ImGui::TextColored(pbr.enabled ? ImVec4(0.35f, 0.92f, 0.75f, 1.0f) : ImVec4(0.65f, 0.68f, 0.74f, 1.0f),
                           "%s", pbr.enabled ? "● 运行中" : "○ 已暂停");
        ImGui::SameLine();
        ImGui::TextDisabled("| %ux%u | %.0ffps | Cam:%s | %s",
                            diag.scene_w ? diag.scene_w : viewport_w,
                            diag.scene_h ? diag.scene_h : viewport_h,
                            fps, cam_name,
                            diag.last_skip[0] ? diag.last_skip : "-");

        // Pinned top quick-controls
        if (ue_toggle("m_enable", "PBR 渲染管线总开关", &pbr.enabled)) changed = true;
        ue_slider("m_alpha", "面板背景不透明度", &ps.bg_alpha, 0.25f, 0.95f, 0.72f, "%.2f");
        if (ue_slider("m_split", "A/B 对比分屏线", &pbr.split_x, 0.0f, 1.0f, 1.0f, "%.2f")) changed = true;

        {
            const float bw = (ImGui::GetContentRegionAvail().x - 12.0f * s) / 3.0f;
            if (ImGui::Button("全原版 (0%)", ImVec2(bw, 0))) { pbr.split_x = 0.0f; changed = true; }
            ImGui::SameLine();
            if (ImGui::Button("对半 (50%)", ImVec2(bw, 0))) { pbr.split_x = 0.5f; changed = true; }
            ImGui::SameLine();
            if (ImGui::Button("全增强 (100%)", ImVec2(bw, 0))) { pbr.split_x = 1.0f; changed = true; }
        }
        if (ImGui::Button("一键导出 20 层全量诊断图包 [Shift+F12]", ImVec2(-1.0f, 0.0f))) {
            pbr_request_diag_pack();
        }
        {
            std::string done_dir;
            if (pbr_diag_pack_tick(false, nullptr, &done_dir) == false && !done_dir.empty()) {
                ImGui::TextDisabled("最近导出: %s", done_dir.c_str());
            }
        }

        static constexpr const char* kDbgItems[] = {
            "0  最终合成 (Final)",
            "1  Albedo 漫反射 (t8)",
            "2  视空间法线 (t10)",
            "3  粗糙度 (1 - Gloss)",
            "4  金属度 (t9.R)",
            "5  材质分类 (MatID)",
            "6  XeGTAO 遮蔽",
            "7  屏幕接触阴影",
            "8  线性深度",
            "9  SSGI 间接反弹光",
            "10 SSR 屏幕反射",
            "11 Sky IBL + 探针色卡",
            "12 大气散射与空气透视",
            "13 灰模校准 (Clay)",
            "14 全光源诊断 (Lights)",
            "15 阴影遮罩 (ShadowMask)",
            "16 点光源 PBR 贡献 (PtLight PBR)",
            "17 CSM 3D 对齐 (CSM Align)",
            "18 体积光柱 (Volumetric Froxel)",
            "19 官方卡通渐变 (ToonGrad)",
            "20 材质 flags 三合一 (Etc.a / &7 / toon 行)",
            "21 眼睛识别 (Eye mask)"
        };
        {
            const float orig_x = ImGui::GetCursorPosX();
            const float full_w = ImGui::GetContentRegionAvail().x;
            const float label_w = std::min(126.0f * s, full_w * 0.44f);
            const float combo_w = std::max(80.0f * s, full_w - label_w - 6.0f * s);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("调试切片视图");
            ImGui::SameLine(0.0f, 0.0f);
            ImGui::SetCursorPosX(orig_x + full_w - combo_w);
            ImGui::SetNextItemWidth(combo_w);
            if (ImGui::Combo("##dbg_view", &pbr.debug_view, kDbgItems, IM_ARRAYSIZE(kDbgItems))) {
                changed = true;
            }
        }

        ImGui::Separator();

        // Scrollable detail sections
        const float footer_h = ImGui::GetFrameHeightWithSpacing() + 4.0f * s;
        if (ImGui::BeginChild("##pbr_scroll", ImVec2(0.0f, -footer_h), ImGuiChildFlags_None)) {
            if (ImGui::CollapsingHeader("Relink 二次元风格化 (Look-Dev)", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("rl_on", "启用 Relink 风格化", &pbr.relink_mode)) changed = true;
                ImGui::TextDisabled("共用底座计算，仅切换合成层为厚涂冷阴影/暖交界/脆金属");
                if (pbr.relink_mode) {
                    if (ue_slider("rl_ao_tint", "Tinted GTAO 冷色偏", &pbr.relink_ao_tint, 0.0f, 1.0f, 0.65f, "%.2f")) changed = true;
                    if (ue_slider("rl_sh_tint", "暗部天光色相偏移", &pbr.relink_shadow_tint, 0.0f, 1.0f, 0.45f, "%.2f")) changed = true;
                    if (ue_slider("rl_sh_sat", "暗部饱和度补偿", &pbr.relink_shadow_sat, 0.80f, 1.60f, 1.18f, "%.2f")) changed = true;
                    if (ue_slider("rl_term_sss", "角色交界线暖 SSS", &pbr.relink_terminator_sss, 0.0f, 1.50f, 0.55f, "%.2f")) changed = true;
                    if (ue_slider("rl_rim_str", "角色深度边缘光强度", &pbr.relink_rim_strength, 0.0f, 1.50f, 0.60f, "%.2f")) changed = true;
                    if (ue_slider("rl_rim_w", "边缘光基准宽度", &pbr.relink_rim_width, 0.5f, 4.0f, 2.0f, "%.1f px")) changed = true;
                    if (ue_slider("rl_rough_fl", "非金属粗糙度下限", &pbr.relink_rough_floor, 0.04f, 0.75f, 0.38f, "%.2f")) changed = true;
                    if (ue_slider("rl_metal", "脆金属镜面/IBL 增益", &pbr.relink_metal_boost, 0.50f, 2.50f, 1.40f, "%.2f")) changed = true;
                    if (ue_slider("rl_black", "插画空气感黑位抬升", &pbr.relink_black_lift, 0.0f, 0.010f, 0.0f, "%.4f")) changed = true;
                    if (ue_slider("rl_char_cpl", "角色光影环境融入 (阴影/夜色/二分)", &pbr.relink_char_light_couple, 0.0f, 1.50f, 0.75f, "%.2f")) changed = true;
                }
            }

            if (ImGui::CollapsingHeader("官方卡通渐变 (XC2 ToonGrad)", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("tg_on", "启用官方卡通渐变表", &pbr.toon_grad_enable)) changed = true;
                if (pbr_toon_grad_available()) {
                    ImGui::TextDisabled("已加载官方 toon_grad 512x256（日/夜/DLC 四表，来自本机 romfs 的 bf2 归档）");
                } else {
                    ImGui::TextDisabled("未加载：romfs 里没有可解析的 bf2 归档（见日志 xc2.toon_grad）");
                }
                if (pbr.toon_grad_enable) {
                    if (ue_slider("tg_str", "渐变强度（替换手搓二分光影）", &pbr.toon_grad_strength, 0.0f, 1.0f, 0.60f, "%.2f")) changed = true;
                    if (ue_toggle("tg_dlc", "使用 DLC 渐变表 (toon_dlc_grad)", &pbr.toon_grad_dlc)) changed = true;
                    if (ue_toggle("tg_albedo", "官方位置：只乘反照率(漫反射)（实验）", &pbr.toon_grad_albedo)) changed = true;
                    if (ue_slider("tg_dayw", "日/夜表覆盖 (-1 = 跟随引擎太阳权重)", &pbr.toon_grad_day_override, -1.0f, 1.0f, -1.0f, "%.2f")) changed = true;
                    ImGui::TextDisabled("行号 = G-Buffer Etc.B 的 toon id，u = N·L 映射；强度 1.0 为官方乘算色");
                    ImGui::TextDisabled("覆盖 0 = 强制夜表、1 = 强制日表（只换表，不改周围光照；用于夜表观感 A/B）");
                }
            }

            if (ImGui::CollapsingHeader("发丝 SNN 抗锯齿 (XC3 Hair Filter)", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("hsnn_on", "启用发丝 SNN（水平对称最近邻模糊）", &pbr.hair_snn_enable)) changed = true;
                if (pbr.hair_snn_enable) {
                    if (ue_slider("hsnn_str", "SNN 强度（0 = 关，1 = 全模糊）", &pbr.hair_snn_strength, 0.0f, 1.0f, 0.60f, "%.2f")) changed = true;
                    static const char* kHairRowItems[] = {
                        "安全行：仅无材质碰撞的 9 行",
                        "主角团：+ Pyra(4) / Rex(6) / Mythra(122)",
                        "全部发丝行（含碰撞风险，用于对比）"};
                    if (ImGui::Combo("##hair_rows", &pbr.hair_snn_rows_mode, kHairRowItems, IM_ARRAYSIZE(kHairRowItems))) changed = true;
                    ImGui::TextDisabled("作用在场景底色上，4.5e 发丝天使环高光仍然锐利；关掉即恢复原样");
                }
            }

            if (ImGui::CollapsingHeader("角色眼部着色 4.5d (XC3 Layer Stand-in)", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("eye_on", "启用眼部多层近似（角膜 IBL / 双高光 / 虹膜焦散）", &pbr.eye_enable)) changed = true;
                if (pbr.eye_enable) {
                    if (ue_slider("eye_str", "眼部强度（0 = 关，1 = 默认，1.5 = 夸张）", &pbr.eye_strength, 0.0f, 1.5f, 1.0f, "%.2f")) changed = true;
                    ImGui::TextDisabled("识别条件：G-Buffer toon 行 == 1 且 MatID == 2；调试视图 21 可看命中像素");
                    ImGui::TextDisabled("XC3 对应层：eye5(PBR 虹膜) / eye2_subs2(眼白) / add_eye2(加色) / eye_hi6(高光)");
                    if (ue_slider("eye_layer", "瞳孔 / 虹膜层次（加深 limbal + 瞳孔）", &pbr.eye_layer_strength, 0.0f, 2.0f, 0.70f, "%.2f")) changed = true;
                    if (ue_slider("eye_hl", "高光强度（catchlight）", &pbr.eye_highlight_strength, 0.0f, 2.0f, 1.00f, "%.2f")) changed = true;
                    if (ue_slider("eye_ssr", "环境反射（引擎环境光 + 局部 GI，低值）", &pbr.eye_ssr_strength, 0.0f, 2.0f, 0.15f, "%.2f")) changed = true;
                    if (ue_slider("eye_sky", "天空反光（叠加在环境反射上）", &pbr.eye_sky_strength, 0.0f, 2.0f, 0.20f, "%.2f")) changed = true;
                    if (ue_slider("eye_depth", "虹膜折射 / limbal 边缘", &pbr.eye_depth_strength, 0.0f, 2.0f, 0.60f, "%.2f")) changed = true;
                    if (ue_slider("eye_lid", "眼睑阴影 / 眼白暖 SSS", &pbr.eye_lid_strength, 0.0f, 2.0f, 0.50f, "%.2f")) changed = true;
                }
            }

            if (ImGui::CollapsingHeader("材质 flags 诊断 (MatID 证据)", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("fh_on", "采集 G-Buffer Etc.a 直方图 (每 2 s 一次)", &pbr.flags_hist)) changed = true;
                ImGui::TextDisabled("只读观测：把 Etc 目标拷回 CPU 统计，不改画面；结果写 pbr_diag.json");
                if (!diag.etc_hist_valid) {
                    ImGui::TextDisabled("还没有样本：打开开关后等 1–2 秒（需 G-Buffer 已捕获）");
                } else {
                    const double total = (diag.etc_hist_w && diag.etc_hist_h)
                        ? static_cast<double>(diag.etc_hist_w) * static_cast<double>(diag.etc_hist_h)
                        : 1.0;
                    ImGui::Text("%ux%u 第 %u 帧样本", diag.etc_hist_w, diag.etc_hist_h, diag.etc_hist_frames);
                    ImGui::Text("flags&3: 0=%.1f%% 1=%.1f%% 2=%.1f%% 3=%.1f%%",
                                100.0 * diag.etc_matid_hist[0] / total, 100.0 * diag.etc_matid_hist[1] / total,
                                100.0 * diag.etc_matid_hist[2] / total, 100.0 * diag.etc_matid_hist[3] / total);
                    ImGui::Text("flags&7: %.1f/%.1f/%.1f/%.1f/%.1f/%.1f/%.1f/%.1f%%",
                                100.0 * diag.etc_a7_hist[0] / total, 100.0 * diag.etc_a7_hist[1] / total,
                                100.0 * diag.etc_a7_hist[2] / total, 100.0 * diag.etc_a7_hist[3] / total,
                                100.0 * diag.etc_a7_hist[4] / total, 100.0 * diag.etc_a7_hist[5] / total,
                                100.0 * diag.etc_a7_hist[6] / total, 100.0 * diag.etc_a7_hist[7] / total);
                    if (diag.etc_pair_count > 0) {
                        ImGui::Text("最多的一对: flags=0x%02X / toon 行 %u (%.1f%%)",
                                    diag.etc_pair_a[0], diag.etc_pair_b[0], 100.0 * diag.etc_pair_n[0] / total);
                    }
                    ImGui::TextDisabled("最高 Etc.a 值见 pbr_diag.json 的 etc_a_top / etc_a_hist；成对表见 etc_pairs；调试视图 20 可看三合一着色");
                }
            }

            if (ImGui::CollapsingHeader("大世界质感包 (World Detail)", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("wd_on", "启用大世界质感包总开关", &pbr.world_detail_enable)) changed = true;
                ImGui::TextDisabled("0 资产侵入增强：地形破平铺、15m 微法线、温和去死光、发光体 SSGI 与水晶折射");
                if (pbr.world_detail_enable) {
                    if (ue_slider("wd_macro", "地形宏观噪声 (破草地/岩石平铺)", &pbr.macro_variation, 0.0f, 1.50f, 0.55f, "%.2f")) changed = true;
                    if (ue_slider("wd_micro", "15m 近景程序化微法线 (石头/墙面)", &pbr.micro_normal_strength, 0.0f, 1.50f, 0.50f, "%.2f")) changed = true;
                    if (ue_slider("wd_delight", "温和去烘焙死光 (防叠 GTAO 压黑)", &pbr.delight_strength, 0.0f, 1.00f, 0.40f, "%.2f")) changed = true;
                    if (ue_slider("wd_em_gi", "自发光 SSGI 反弹提权 (荧光树/灯/水晶)", &pbr.ssgi_emissive_boost, 0.0f, 2.50f, 0.85f, "%.2f")) changed = true;
                    if (ue_slider("wd_hfog", "世界高度雾 & 太阳米氏光晕增强", &pbr.atmo_height_fog, 0.0f, 2.00f, 0.55f, "%.2f")) changed = true;
                    if (ue_slider("wd_crystal", "核心水晶/以太结晶 菲涅尔微折射", &pbr.crystal_refract_strength, 0.0f, 1.50f, 0.75f, "%.2f")) changed = true;
                }
            }

            if (ImGui::CollapsingHeader("Sky IBL 天光反射 & 湿润", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("auto_sun", "自动追踪天空与太阳方向", &pbr.auto_sun)) changed = true;
                if (ue_toggle("sim_sun_arc", "模拟真实昼夜太阳轨迹 (按时钟东升西落)", &pbr.sim_sun_arc)) changed = true;
                if (pbr.sim_sun_arc) {
                    if (ue_slider("sim_sun_azim", "太阳轨迹方位偏移", &pbr.sim_sun_azim_offset, -180.0f, 180.0f, 0.0f, "%.0f°")) changed = true;
                }
                if (ue_slider("sun_smooth_time", "太阳/云影平滑时间", &pbr.sun_smooth_time, 0.0f, 4.0f, 1.2f, "%.2f s")) changed = true;
                if (ue_toggle("cloud_shw_ovr", "自然化云影流速与柔化 (原生云影)", &pbr.cloud_shadow_override)) changed = true;
                if (pbr.cloud_shadow_override) {
                    if (ue_slider("cloud_shw_spd", "云影飘动速度倍率", &pbr.cloud_shadow_speed, 0.0f, 2.0f, 0.25f, "%.2fx")) changed = true;
                    if (ue_slider("cloud_shw_str", "云影压暗浓度倍率", &pbr.cloud_shadow_strength, 0.0f, 1.5f, 0.60f, "%.2fx")) changed = true;
                    if (ue_slider("cloud_shw_scl", "云影云团尺度倍率", &pbr.cloud_shadow_scale, 0.5f, 3.0f, 1.50f, "%.2fx")) changed = true;
                }
                {
                    const PbrLightSnapshot ls = pbr_light_snapshot();
                    if (ls.valid) {
                        const float horiz = std::hypot(ls.sun_dir_ws[0], ls.sun_dir_ws[2]);
                        const float pitch = std::atan2(ls.sun_dir_ws[1], horiz) * 57.2957795f;
                        const float azim = std::atan2(ls.sun_dir_ws[2], ls.sun_dir_ws[0]) * 57.2957795f;
                        const char* sun_label = ls.sun_simulated
                            ? (ls.sun_active ? "模拟昼夜太阳" : "模拟昼夜月亮")
                            : (ls.sun_active ? "太阳/主光" : "无直射太阳(洞穴/室内)");
                        if (ls.has_time_of_day) {
                            const int tod_mins = static_cast<int>(ls.time_of_day * 1440.0f) % 1440;
                            ImGui::TextColored(ls.sun_active ? ImVec4(1.0f, 0.88f, 0.45f, 1.0f) : ImVec4(0.62f, 0.72f, 0.90f, 1.0f),
                                               "引擎实景光源: %s (%02d:%02d) | 仰角 %.0f° 方位 %.0f°",
                                               sun_label, tod_mins / 60, tod_mins % 60, pitch, azim);
                        } else {
                            ImGui::TextColored(ls.sun_active ? ImVec4(1.0f, 0.88f, 0.45f, 1.0f) : ImVec4(0.62f, 0.72f, 0.90f, 1.0f),
                                               "引擎实景光源: %s | 仰角 %.0f° 方位 %.0f°",
                                               sun_label, pitch, azim);
                        }
                        ImGui::TextDisabled("主光 RGB(%.2f,%.2f,%.2f)×%.2f (直射权重 %.0f%%) | 环境 RGB(%.2f,%.2f,%.2f)",
                                            ls.sun_color[0], ls.sun_color[1], ls.sun_color[2], ls.sun_intensity,
                                            ls.sun_weight * 100.0f,
                                            ls.ambient_color[0], ls.ambient_color[1], ls.ambient_color[2]);
                        ImGui::TextDisabled("动态点光源: Top %u / 可见 %u / 总计 %u%s",
                                            ls.point_light_count, ls.visible_point_lights, ls.total_point_lights,
                                            ls.has_secondary_dir ? " | 含副方向光" : "");
                        if (ls.has_secondary_dir) {
                            const float sec_horiz = std::hypot(ls.sec_dir_ws[0], ls.sec_dir_ws[2]);
                            const float sec_pitch = std::atan2(ls.sec_dir_ws[1], sec_horiz) * 57.2957795f;
                            const float sec_azim = std::atan2(ls.sec_dir_ws[2], ls.sec_dir_ws[0]) * 57.2957795f;
                            ImGui::TextDisabled("副方向光: 仰角 %.0f° 方位 %.0f° | RGB(%.2f,%.2f,%.2f)",
                                                sec_pitch, sec_azim,
                                                ls.sec_color[0], ls.sec_color[1], ls.sec_color[2]);
                        }
                    } else {
                        ImGui::TextDisabled("引擎实景光源: 等待主渲染帧采样...");
                    }
                }
                if (ue_toggle("ibl_on", "启用 Sky IBL 天光高光", &pbr.ibl_enable)) changed = true;
                if (pbr.ibl_enable) {
                    if (ue_slider("ibl_str", "天光反射强度", &pbr.ibl_strength, 0.0f, 2.5f, 0.85f, "%.2f")) changed = true;
                    if (ue_slider("wetness", "路面/岩石湿润度", &pbr.wetness, 0.0f, 1.0f, 0.15f, "%.2f")) changed = true;
                }
                if (ue_toggle("pt_pbr_on", "动态点光源 PBR 局部高光/补光 (Top-8)", &pbr.point_light_pbr_enable)) changed = true;
                if (pbr.point_light_pbr_enable) {
                    if (ue_slider("pt_pbr_str", "点光源 PBR 强度", &pbr.point_light_pbr_strength, 0.0f, 2.5f, 0.85f, "%.2f")) changed = true;
                }
                if (ue_toggle("moon_on", "启用野外夜间月光 (火把优先/野外兜底)", &pbr.moon_enable)) changed = true;
                if (pbr.moon_enable) {
                    if (ue_slider("moon_str", "月光与月影强度", &pbr.moon_strength, 0.0f, 2.0f, 0.75f, "%.2f")) changed = true;
                }
            }

            if (ImGui::CollapsingHeader("Skylighting 反差 & 大气散射", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("sky_on", "启用 Skylighting 反差", &pbr.skylight_enable)) changed = true;
                if (pbr.skylight_enable) {
                    if (ue_slider("sky_str", "天光立体反差强度", &pbr.skylight_strength, 0.0f, 2.0f, 0.65f, "%.2f")) changed = true;
                    if (ue_slider("shd_con", "暗部微对比度", &pbr.shadow_contrast, 0.0f, 1.0f, 0.35f, "%.2f")) changed = true;
                }
                if (ue_toggle("atmo_on", "启用大气散射与透视", &pbr.atmo_enable)) changed = true;
                if (pbr.atmo_enable) {
                    if (ue_slider("atmo_str", "散射混合强度", &pbr.atmo_strength, 0.0f, 1.5f, 0.45f, "%.2f")) changed = true;
                    if (ue_slider("atmo_den", "空气雾浓度", &pbr.atmo_density, 0.05f, 3.0f, 0.65f, "%.2f")) changed = true;
                    if (ue_slider("atmo_start", "起雾起始距离", &pbr.atmo_start_dist, 10.0f, 200.0f, 55.0f, "%.0f m")) changed = true;
                    if (ue_slider("atmo_halo", "太阳 Mie 光晕", &pbr.atmo_sun_halo, 0.0f, 2.5f, 0.75f, "%.2f")) changed = true;
                }
            }

            if (ImGui::CollapsingHeader("真 3D 体积光柱 (Froxel)", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("vol_on", "启用 3D Froxel 体积光柱", &pbr.volumetric_enable)) changed = true;
                if (pbr.volumetric_enable) {
                    if (ue_slider("vol_str", "体积光柱强度", &pbr.volumetric_strength, 0.0f, 2.0f, 0.65f, "%.2f")) changed = true;
                    if (ue_slider("vol_den", "散射介质密度", &pbr.volumetric_density, 0.05f, 2.0f, 0.55f, "%.2f")) changed = true;
                    if (ue_slider("vol_g", "前向各向异性 (Mie g)", &pbr.volumetric_anisotropy, 0.10f, 0.92f, 0.72f, "%.2f")) changed = true;
                    if (ue_slider("vol_pt", "点光源体积光晕", &pbr.volumetric_pt_boost, 0.0f, 2.5f, 0.85f, "%.2f")) changed = true;
                    if (ue_slider("vol_h", "低谷高度衰减率", &pbr.volumetric_height_falloff, 0.0f, 0.15f, 0.035f, "%.3f")) changed = true;
                }
            }

            if (ImGui::CollapsingHeader("世界细节 & LOD (实时)", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("lod_on", "LOD 增强总开关", &pbr.lod_enable)) changed = true;
                ImGui::TextDisabled("独立于 PBR 开关，可随时一键对比原版");
                if (pbr.lod_enable) {
                    if (ue_slider("grass_dist", "草地/植被视距", &pbr.grass_dist_scale, 0.50f, 4.00f, 1.60f, "%.2fx")) changed = true;
                    if (ue_slider("world_lod", "地图/模型 LOD 距离", &pbr.world_lod_scale, 1.00f, 4.00f, 2.00f, "%.2fx")) changed = true;
                }
                if (ue_toggle("shd_dist_on", "阴影缓存距离调节", &pbr.shadow_dist_enable)) changed = true;
                if (pbr.shadow_dist_enable) {
                    if (ue_slider("shd_dist", "阴影距离倍率", &pbr.shadow_dist_scale, 0.50f, 2.50f, 1.00f, "%.2fx")) changed = true;
                }
                ImGui::TextDisabled("注: 16x 各向异性过滤已在 F1 菜单默认开启");
            }

            if (ImGui::CollapsingHeader("级联阴影 CSM 升级 (实时)", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("csm_on", "启用 CSM 高清阴影升级", &pbr.csm_enable)) changed = true;
                ImGui::TextDisabled("独立于 PBR 开关；实时重建 Shadow Map 与级联距离");
                if (pbr.csm_enable) {
                    if (ue_slider("csm_res", "Shadow Map 分辨率倍率", &pbr.csm_res_scale, 1.0f, 4.0f, 2.0f, "%.1fx")) changed = true;
                    if (ue_toggle("csm_d32", "32-bit 浮点阴影深度 (D16→D32)", &pbr.csm_d32_depth)) changed = true;
                    ImGui::TextDisabled("切换 D16/D32 于下次阴影贴图重建（或微调分辨率倍率）生效");
                    if (ue_toggle("shw_soft_on", "SunShadowMask 双边软阴影滤波 (全分辨率)", &pbr.shadow_soft_filter)) changed = true;
                    if (pbr.shadow_soft_filter) {
                        if (ue_slider("shw_soft_rad", "软阴影滤波半径", &pbr.shadow_soft_radius, 0.5f, 4.0f, 1.75f, "%.2f px")) changed = true;
                    }
                    if (ue_slider("csm_char", "角色阴影聚焦距离", &pbr.csm_char_dist, 10.0f, 100.0f, 25.0f, "%.0f m")) changed = true;
                    if (ue_toggle("csm_true_sun", "真实太阳阴影角度 (解锁早晚长影)", &pbr.csm_true_sun_angle)) changed = true;
                    if (pbr.csm_true_sun_angle) {
                        if (ue_slider("csm_min_pitch", "阴影最低仰角 (越小影越长)", &pbr.csm_min_sun_pitch, 10.0f, 75.0f, 18.0f, "%.0f°")) changed = true;
                    }
                    if (ue_slider("csm_dist", "场景级联切换距离", &pbr.csm_dist_scale, 1.00f, 2.50f, 1.50f, "%.2fx")) changed = true;
                    if (ue_slider("csm_dbias", "Depth Bias 倍率", &pbr.csm_depth_bias, 0.25f, 3.00f, 1.00f, "%.2fx")) changed = true;
                    if (ue_slider("csm_nbias", "Slope/Normal 偏移 Bias", &pbr.csm_normal_bias, 0.00f, 4.00f, 1.25f, "%.2f")) changed = true;
                    ImGui::TextDisabled("聚焦距离越小人物影越锐利 (原版100m→推荐20-30m) · 2x=2048² / 4x=4096²");
                }
            }

            if (ImGui::CollapsingHeader("SSGI 全局光照 (间接光反弹)", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("ssgi_on", "启用 SSGI 反弹", &pbr.ssgi_enable)) changed = true;
                if (pbr.ssgi_enable) {
                    if (ue_slider("ssgi_str", "间接光强度", &pbr.ssgi_strength, 0.0f, 3.0f, 1.0f, "%.2f")) changed = true;
                    if (ue_slider("ssgi_sat", "反光色彩饱和度", &pbr.ssgi_saturation, 0.0f, 2.0f, 1.15f, "%.2f")) changed = true;
                }
            }

            if (ImGui::CollapsingHeader("SSR 屏幕空间反射", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("ssr_on", "启用 SSR 反射", &pbr.ssr_enable)) changed = true;
                if (pbr.ssr_enable) {
                    if (ue_slider("ssr_str", "反射强度", &pbr.ssr_strength, 0.0f, 2.0f, 0.85f, "%.2f")) changed = true;
                    if (ue_slider("ssr_r", "最大粗糙度阈值", &pbr.ssr_max_roughness, 0.10f, 0.95f, 0.55f, "%.2f")) changed = true;
                }
            }

            if (ImGui::CollapsingHeader("XeGTAO 环境光遮蔽", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("gtao_on", "启用 XeGTAO", &pbr.gtao_enable)) changed = true;
                if (pbr.gtao_enable) {
                    if (ue_slider("gtao_str", "AO 压暗强度", &pbr.gtao_strength, 0.0f, 2.0f, 0.85f, "%.2f")) changed = true;
                    if (ue_slider("gtao_rad", "采样半径", &pbr.gtao_radius, 0.2f, 4.0f, 1.2f, "%.1f m")) changed = true;
                }
            }

            if (ImGui::CollapsingHeader("屏幕空间接触阴影")) {
                if (ue_toggle("cs_on", "启用接触阴影", &pbr.contact_shadows_enable)) changed = true;
                if (pbr.contact_shadows_enable) {
                    if (ue_toggle("cs_full_res", "全分辨率接触阴影 (关闭则半分辨率省性能)", &pbr.contact_shadows_full_res)) changed = true;
                    if (ue_slider("cs_str", "阴影强度", &pbr.contact_shadows_strength, 0.0f, 1.0f, 0.65f, "%.2f")) changed = true;
                    if (ue_slider("cs_len", "射线步进长度", &pbr.contact_shadows_length, 0.02f, 0.25f, 0.08f, "%.2f")) changed = true;
                    if (ue_slider("cs_az", "测试太阳方位角", &pbr.sun_azimuth, 0.0f, 6.28f, 0.65f, "%.2f")) changed = true;
                    if (ue_slider("cs_el", "测试太阳仰角", &pbr.sun_elevation, 0.05f, 1.50f, 0.70f, "%.2f")) changed = true;
                }
            }

            if (ImGui::CollapsingHeader("降噪与二次元保护", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ue_toggle("temp_on", "时域降噪 (Temporal)", &pbr.temporal_denoise)) changed = true;
                if (pbr.temporal_denoise) {
                    if (ue_toggle("temp_mv", "动态运动矢量重投影 (gtVelocity)", &pbr.temporal_motion_vectors)) changed = true;
                }
                if (ue_slider("toon_prot", "面部/肤色卡通保护 (MatID=2)", &pbr.toon_protection, 0.0f, 1.0f, 0.75f, "%.2f")) changed = true;
                if (ue_slider("char_shw_w", "角色服饰/脚底接触影权重", &pbr.char_shadow_weight, 0.0f, 1.0f, 0.70f, "%.2f")) changed = true;
                if (ue_slider("char_arm_sp", "角色金属护甲/武器高光增益", &pbr.char_armor_spec, 0.5f, 2.0f, 1.25f, "%.2fx")) changed = true;
            }

            if (ImGui::CollapsingHeader("外置预设与热重载 (Presets)", ImGuiTreeNodeFlags_DefaultOpen)) {
                get_current_presets_dir();  // ensures ps.dir_buf initialized

                // 1) Custom folder selector
                ImGui::TextDisabled("预设文件夹：");
                const float btn_apply_w = 46.0f * s;
                const float btn_def_w = 46.0f * s;
                ImGui::SetNextItemWidth(std::max(100.0f * s, ImGui::GetContentRegionAvail().x - btn_apply_w - btn_def_w - 12.0f * s));
                const bool enter_dir = ImGui::InputText("##preset_dir", ps.dir_buf, sizeof ps.dir_buf, ImGuiInputTextFlags_EnterReturnsTrue);
                ImGui::SameLine();
                if ((ImGui::Button("应用##dir", ImVec2(btn_apply_w, 0)) || enter_dir)) {
                    const std::string trimmed = trim_copy(ps.dir_buf);
                    if (!trimmed.empty()) {
                        set_current_presets_dir(std::filesystem::path(trimmed));
                        refresh_preset_list(true);
                        ps.status_err = false;
                        ps.status_msg = "已切换预设目录: " + trimmed;
                    }
                }
                ImGui::SameLine();
                if (ImGui::Button("默认##dir", ImVec2(btn_def_w, 0))) {
                    const std::filesystem::path defd = default_presets_dir();
                    set_current_presets_dir(defd);
                    refresh_preset_list(true);
                    ps.status_err = false;
                    ps.status_msg = "已恢复默认预设目录";
                }

                // 2) Built-in quick presets
                const float pbw = (ImGui::GetContentRegionAvail().x - 12.0f * s) / 3.0f;
                if (ImGui::Button("标准默认", ImVec2(pbw, 0))) {
                    PbrLightingLive def;
                    def.enabled = true;
                    pbr = def;
                    changed = true;
                    ps.status_err = false;
                    ps.status_msg = "已切回默认参数";
                }
                ImGui::SameLine();
                if (ImGui::Button("通透光影+", ImVec2(pbw, 0))) {
                    pbr = make_vivid_preset();
                    changed = true;
                    ps.status_err = false;
                    ps.status_msg = "已应用「通透光影+」";
                }
                ImGui::SameLine();
                if (ImGui::Button("柔和写实", ImVec2(pbw, 0))) {
                    pbr = make_soft_preset();
                    changed = true;
                    ps.status_err = false;
                    ps.status_msg = "已应用「柔和写实」";
                }
                const float rbw = (ImGui::GetContentRegionAvail().x - 6.0f * s) / 2.0f;
                if (ImGui::Button("Relink 二次元", ImVec2(rbw, 0))) {
                    pbr = make_relink_preset();
                    changed = true;
                    ps.status_err = false;
                    ps.status_msg = "已应用「Relink 二次元」风格化预设";
                }
                ImGui::SameLine();
                if (ImGui::Button("Relink 清透日光", ImVec2(rbw, 0))) {
                    pbr = make_relink_daylight_preset();
                    changed = true;
                    ps.status_err = false;
                    ps.status_msg = "已应用「Relink 清透日光」预设";
                }

                // 3) Save & Load by preset name
                const float btn_sl_w = 48.0f * s;
                ImGui::SetNextItemWidth(std::max(90.0f * s, ImGui::GetContentRegionAvail().x - btn_sl_w * 2.0f - 12.0f * s));
                ImGui::InputTextWithHint("##preset_name", "预设名 (如 gormott_day)", ps.save_name, sizeof ps.save_name);
                ImGui::SameLine();
                if (ImGui::Button("保存##p", ImVec2(btn_sl_w, 0))) {
                    const std::string clean = sanitize_preset_name(ps.save_name);
                    if (clean.empty()) {
                        ps.status_err = true;
                        ps.status_msg = "请输入有效预设名称";
                    } else {
                        const std::filesystem::path dst = get_current_presets_dir() / (clean + ".json");
                        if (write_preset_file(dst, pbr)) {
                            std::snprintf(ps.save_name, sizeof ps.save_name, "%s", clean.c_str());
                            ps.status_err = false;
                            ps.status_msg = "已保存 " + clean + ".json";
                            refresh_preset_list(true);
                        } else {
                            ps.status_err = true;
                            ps.status_msg = "保存失败: " + dst.string();
                        }
                    }
                }
                ImGui::SameLine();
                if (ImGui::Button("加载##p", ImVec2(btn_sl_w, 0))) {
                    const std::string clean = sanitize_preset_name(ps.save_name);
                    if (clean.empty()) {
                        ps.status_err = true;
                        ps.status_msg = "请输入或点选要加载的预设名";
                    } else {
                        const std::filesystem::path src = get_current_presets_dir() / (clean + ".json");
                        PbrLightingLive loaded = pbr;
                        if (read_preset_file(src, loaded)) {
                            pbr = loaded;
                            changed = true;
                            ps.status_err = false;
                            ps.status_msg = "已加载 " + clean + ".json";
                        } else {
                            ps.status_err = true;
                            ps.status_msg = "找不到或读取失败: " + clean + ".json";
                        }
                    }
                }

                // 4) Folder preset list + Refresh + active.json export
                refresh_preset_list(false);
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("目录内预设 (%zu)：", ps.cached_files.size());
                ImGui::SameLine();
                if (ImGui::SmallButton("刷新目录")) refresh_preset_list(true);

                if (ps.cached_files.empty()) {
                    ImGui::TextDisabled("  (当前文件夹暂无 .json 预设，输入名称点「保存」即可)");
                } else {
                    const float avail_x = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
                    for (size_t i = 0; i < ps.cached_files.size(); ++i) {
                        const std::string& name = ps.cached_files[i];
                        if (i > 0) {
                            const float next_w = ImGui::CalcTextSize(name.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * s;
                            if (ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetScrollX() + next_w < avail_x) {
                                ImGui::SameLine();
                            }
                        }
                        if (ImGui::SmallButton(name.c_str())) {
                            PbrLightingLive loaded = pbr;
                            if (read_preset_file(get_current_presets_dir() / (name + ".json"), loaded)) {
                                pbr = loaded;
                                changed = true;
                                std::snprintf(ps.save_name, sizeof ps.save_name, "%s", name.c_str());
                                ps.status_err = false;
                                ps.status_msg = "已加载 " + name + ".json";
                            }
                        }
                    }
                }

                if (ImGui::Button("导出当前到 active.json (供外部热编辑)", ImVec2(-1.0f, 0))) {
                    sync_active_json(pbr);
                    ps.status_err = false;
                    ps.status_msg = "已写入 active.json (修改即实时生效)";
                }

                if (!ps.status_msg.empty()) {
                    ImGui::TextColored(ps.status_err ? ImVec4(1.0f, 0.55f, 0.35f, 1.0f) : ImVec4(0.45f, 0.88f, 1.0f, 1.0f),
                                       "%s", ps.status_msg.c_str());
                }
            }
        }
        ImGui::EndChild();

        ImGui::Separator();
        ImGui::TextDisabled("右键滑块重置 · Ctrl+点击输数字 · 手柄/镜头可用 · End 收起");

        if (changed) {
            pbr = clamped_pbr(pbr);
            set_pbr_lighting_live(pbr);
        }
    }
    ImGui::End();

    ImGui::PopStyleColor(11);
    ImGui::PopStyleVar(4);

    if (open) *open = keep_open;
}

namespace {

struct DiagPackStep {
    const char* filename;
    int view;
    float split_x;
};

constexpr DiagPackStep kDiagPackSteps[] = {
    {"00_vanilla.png", 0, 0.0f},
    {"01_final.png", 0, 1.0f},
    {"02_albedo.png", 1, 1.0f},
    {"03_normal.png", 2, 1.0f},
    {"04_roughness.png", 3, 1.0f},
    {"05_metalness.png", 4, 1.0f},
    {"06_matid.png", 5, 1.0f},
    {"07_gtao.png", 6, 1.0f},
    {"08_contact_shadow.png", 7, 1.0f},
    {"09_linear_depth.png", 8, 1.0f},
    {"10_ssgi.png", 9, 1.0f},
    {"11_ssr.png", 10, 1.0f},
    {"12_sky_ibl.png", 11, 1.0f},
    {"13_atmo.png", 12, 1.0f},
    {"14_clay.png", 13, 1.0f},
    {"15_lights.png", 14, 1.0f},
    {"16_shadow_mask.png", 15, 1.0f},
    {"17_ptlight_pbr.png", 16, 1.0f},
    {"18_csm_align.png", 17, 1.0f},
    {"19_volumetric.png", 18, 1.0f},
};

struct DiagPackState {
    std::mutex mu;
    bool pending_start = false;
    bool active = false;
    bool armed = false;
    int step = 0;
    std::filesystem::path out_dir;
    PbrLightingLive saved_cfg{};
    std::string last_done_dir;
};

DiagPackState& dp_state() {
    static DiagPackState s;
    return s;
}

std::string json_escape_str(const char* raw) {
    if (!raw) return "";
    std::string out;
    for (const char* p = raw; *p; ++p) {
        const unsigned char ch = static_cast<unsigned char>(*p);
        if (ch == '"' || ch == '\\') {
            out.push_back('\\');
            out.push_back(static_cast<char>(ch));
        } else if (ch >= 0x20 && ch < 0x7f) {
            out.push_back(static_cast<char>(ch));
        }
    }
    return out;
}

void write_diag_pack_meta(const std::filesystem::path& dir, const char* ts_str,
                          const PbrLightingLive& cfg, const PbrLightSnapshot& ls,
                          const PbrDiagSnapshot& diag) {
    const std::filesystem::path p = dir / "meta.json";
    FILE* f = std::fopen(p.string().c_str(), "w");
    if (!f) return;
    const uint32_t n_pts = (std::min)(ls.point_light_count, PbrLightSnapshot::kMaxPointLights);
    std::fprintf(f,
        "{\n"
        "  \"timestamp\": \"%s\",\n"
        "  \"pbr_settings\": {\n"
        "    \"enabled\": %s,\n"
        "    \"debug_view\": %d,\n"
        "    \"split_x\": %.3f,\n"
        "    \"relink_mode\": %s,\n"
        "    \"relink_char_light_couple\": %.3f,\n"
        "    \"toon_protection\": %.3f,\n"
        "    \"char_shadow_weight\": %.3f,\n"
        "    \"char_armor_spec\": %.3f,\n"
        "    \"csm_enable\": %s,\n"
        "    \"csm_d32_depth\": %s,\n"
        "    \"shadow_soft_filter\": %s,\n"
        "    \"shadow_soft_radius\": %.2f,\n"
        "    \"csm_res_scale\": %.2f,\n"
        "    \"csm_char_dist\": %.1f,\n"
        "    \"csm_true_sun_angle\": %s,\n"
        "    \"csm_min_sun_pitch\": %.1f,\n"
        "    \"sim_sun_arc\": %s,\n"
        "    \"sim_sun_azim_offset\": %.1f,\n"
        "    \"sun_smooth_time\": %.2f,\n"
        "    \"cloud_shadow_override\": %s,\n"
        "    \"cloud_shadow_speed\": %.2f,\n"
        "    \"cloud_shadow_strength\": %.2f,\n"
        "    \"cloud_shadow_scale\": %.2f,\n"
        "    \"gtao_strength\": %.3f,\n"
        "    \"contact_shadows_full_res\": %s,\n"
        "    \"contact_shadows_strength\": %.3f,\n"
        "    \"ssgi_strength\": %.3f,\n"
        "    \"ssr_strength\": %.3f,\n"
        "    \"ibl_strength\": %.3f,\n"
        "    \"skylight_strength\": %.3f,\n"
        "    \"shadow_contrast\": %.3f,\n"
        "    \"point_light_pbr_strength\": %.3f,\n"
        "    \"moon_enable\": %s,\n"
        "    \"moon_strength\": %.3f,\n"
        "    \"world_detail_enable\": %s,\n"
        "    \"temporal_motion_vectors\": %s,\n"
        "    \"macro_variation\": %.3f,\n"
        "    \"micro_normal_strength\": %.3f,\n"
        "    \"delight_strength\": %.3f,\n"
        "    \"ssgi_emissive_boost\": %.3f,\n"
        "    \"atmo_height_fog\": %.3f,\n"
        "    \"crystal_refract_strength\": %.3f,\n"
        "    \"volumetric_enable\": %s,\n"
        "    \"volumetric_strength\": %.3f,\n"
        "    \"volumetric_density\": %.3f,\n"
        "    \"volumetric_anisotropy\": %.3f,\n"
        "    \"volumetric_pt_boost\": %.3f,\n"
        "    \"volumetric_height_falloff\": %.4f\n"
        "  },\n"
        "  \"light_snapshot\": {\n"
        "    \"valid\": %s,\n"
        "    \"sun_active\": %s,\n"
        "    \"sun_weight\": %.3f,\n"
        "    \"has_time_of_day\": %s,\n"
        "    \"time_of_day\": %.4f,\n"
        "    \"sun_simulated\": %s,\n"
        "    \"sun_dir_ws\": [%.4f, %.4f, %.4f],\n"
        "    \"sun_color\": [%.3f, %.3f, %.3f],\n"
        "    \"sun_intensity\": %.3f,\n"
        "    \"ambient_color\": [%.3f, %.3f, %.3f],\n"
        "    \"char_dir_ws\": [%.4f, %.4f, %.4f],\n"
        "    \"has_secondary_dir\": %s,\n"
        "    \"sec_dir_ws\": [%.4f, %.4f, %.4f],\n"
        "    \"sec_color\": [%.3f, %.3f, %.3f],\n"
        "    \"total_point_lights\": %u,\n"
        "    \"visible_point_lights\": %u,\n"
        "    \"point_light_count\": %u,\n"
        "    \"point_lights\": [\n",
        ts_str,
        cfg.enabled ? "true" : "false", cfg.debug_view, cfg.split_x,
        cfg.relink_mode ? "true" : "false", cfg.relink_char_light_couple,
        cfg.toon_protection, cfg.char_shadow_weight, cfg.char_armor_spec,
        cfg.csm_enable ? "true" : "false", cfg.csm_d32_depth ? "true" : "false",
        cfg.shadow_soft_filter ? "true" : "false", cfg.shadow_soft_radius,
        cfg.csm_res_scale, cfg.csm_char_dist,
        cfg.csm_true_sun_angle ? "true" : "false", cfg.csm_min_sun_pitch,
        cfg.sim_sun_arc ? "true" : "false", cfg.sim_sun_azim_offset, cfg.sun_smooth_time,
        cfg.cloud_shadow_override ? "true" : "false",
        cfg.cloud_shadow_speed, cfg.cloud_shadow_strength, cfg.cloud_shadow_scale,
        cfg.gtao_strength, cfg.contact_shadows_full_res ? "true" : "false", cfg.contact_shadows_strength, cfg.ssgi_strength,
        cfg.ssr_strength, cfg.ibl_strength, cfg.skylight_strength,
        cfg.shadow_contrast, cfg.point_light_pbr_strength,
        cfg.moon_enable ? "true" : "false", cfg.moon_strength,
        cfg.world_detail_enable ? "true" : "false",
        cfg.temporal_motion_vectors ? "true" : "false",
        cfg.macro_variation, cfg.micro_normal_strength, cfg.delight_strength,
        cfg.ssgi_emissive_boost, cfg.atmo_height_fog, cfg.crystal_refract_strength,
        cfg.volumetric_enable ? "true" : "false",
        cfg.volumetric_strength, cfg.volumetric_density, cfg.volumetric_anisotropy,
        cfg.volumetric_pt_boost, cfg.volumetric_height_falloff,
        ls.valid ? "true" : "false", ls.sun_active ? "true" : "false", ls.sun_weight,
        ls.has_time_of_day ? "true" : "false", ls.time_of_day,
        ls.sun_simulated ? "true" : "false",
        ls.sun_dir_ws[0], ls.sun_dir_ws[1], ls.sun_dir_ws[2],
        ls.sun_color[0], ls.sun_color[1], ls.sun_color[2], ls.sun_intensity,
        ls.ambient_color[0], ls.ambient_color[1], ls.ambient_color[2],
        ls.char_dir_ws[0], ls.char_dir_ws[1], ls.char_dir_ws[2],
        ls.has_secondary_dir ? "true" : "false",
        ls.sec_dir_ws[0], ls.sec_dir_ws[1], ls.sec_dir_ws[2],
        ls.sec_color[0], ls.sec_color[1], ls.sec_color[2],
        ls.total_point_lights, ls.visible_point_lights, n_pts);
    for (uint32_t i = 0; i < n_pts; ++i) {
        const auto& pt = ls.point_lights[i];
        std::fprintf(f,
            "      {\"pos_ws\": [%.3f, %.3f, %.3f], \"radius\": %.2f, \"color\": [%.3f, %.3f, %.3f], \"intensity\": %.3f}%s\n",
            pt.pos_ws[0], pt.pos_ws[1], pt.pos_ws[2], pt.radius,
            pt.color[0], pt.color[1], pt.color[2], pt.intensity,
            (i + 1 < n_pts) ? "," : "");
    }
    std::fprintf(f,
        "    ]\n"
        "  },\n"
        "  \"diag_snapshot\": {\n"
        "    \"scene_w\": %u,\n"
        "    \"scene_h\": %u,\n"
        "    \"gbuf_w\": %u,\n"
        "    \"gbuf_h\": %u,\n"
        "    \"cam_source\": %d,\n"
        "    \"capture_trigger\": \"%s\",\n"
        "    \"tonemap_hash\": \"%s\",\n"
        "    \"last_skip\": \"%s\"\n"
        "  }\n"
        "}\n",
        diag.scene_w, diag.scene_h, diag.gbuf_w, diag.gbuf_h, diag.cam_source,
        json_escape_str(diag.capture_trigger).c_str(),
        json_escape_str(diag.tonemap_hash).c_str(),
        json_escape_str(diag.last_skip).c_str());
    std::fclose(f);
}

}  // namespace

void pbr_request_diag_pack() {
    DiagPackState& dp = dp_state();
    std::lock_guard<std::mutex> lk(dp.mu);
    if (!dp.active) dp.pending_start = true;
}

bool pbr_diag_pack_active() {
    DiagPackState& dp = dp_state();
    std::lock_guard<std::mutex> lk(dp.mu);
    return dp.active || dp.pending_start;
}

bool pbr_diag_pack_tick(bool capture_busy, std::string* out_shot_path, std::string* out_done_dir) {
    DiagPackState& dp = dp_state();
    std::lock_guard<std::mutex> lk(dp.mu);
    if (!dp.active && !dp.pending_start) {
        if (out_done_dir && !dp.last_done_dir.empty()) *out_done_dir = dp.last_done_dir;
        return false;
    }
    if (capture_busy) return true;

    if (!dp.active && dp.pending_start) {
        dp.pending_start = false;
        dp.active = true;
        dp.armed = true;
        dp.step = 0;
        dp.saved_cfg = pbr_lighting_live();

        const std::time_t t = std::time(nullptr);
        std::tm tmv{};
        localtime_s(&tmv, &t);
        char ts[32];
        std::snprintf(ts, sizeof ts, "%04d%02d%02d-%02d%02d%02d",
                      tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                      tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
        dp.out_dir = std::filesystem::path("shots_pbr") / ts;
        std::error_code ec;
        std::filesystem::create_directories(dp.out_dir, ec);

        write_diag_pack_meta(dp.out_dir, ts, dp.saved_cfg, pbr_light_snapshot(), pbr_diag_snapshot());

        PbrLightingLive step_cfg = dp.saved_cfg;
        step_cfg.enabled = true;
        step_cfg.debug_view = kDiagPackSteps[0].view;
        step_cfg.split_x = kDiagPackSteps[0].split_x;
        set_pbr_lighting_live(step_cfg);
        return true;
    }

    if (dp.active && dp.armed) {
        constexpr int kCount = static_cast<int>(sizeof(kDiagPackSteps) / sizeof(kDiagPackSteps[0]));
        if (out_shot_path && dp.step >= 0 && dp.step < kCount) {
            *out_shot_path = (dp.out_dir / kDiagPackSteps[dp.step].filename).string();
        }
        ++dp.step;
        if (dp.step < kCount) {
            PbrLightingLive step_cfg = dp.saved_cfg;
            step_cfg.enabled = true;
            step_cfg.debug_view = kDiagPackSteps[dp.step].view;
            step_cfg.split_x = kDiagPackSteps[dp.step].split_x;
            set_pbr_lighting_live(step_cfg);
        } else {
            set_pbr_lighting_live(dp.saved_cfg);
            dp.active = false;
            dp.armed = false;
            dp.last_done_dir = dp.out_dir.string();
            if (out_done_dir) *out_done_dir = dp.last_done_dir;
            NXLOG_I("pbr-pack", "diagnostic pack exported (%d layers + meta.json) -> %s",
                    kCount, dp.last_done_dir.c_str());
        }
        return true;
    }
    return false;
}

}  // namespace nxrt::extras
