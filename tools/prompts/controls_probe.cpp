// Parse a real controls.ini with the runtime's own parser and report what each prompt would resolve to:
// the binding behind an action, whether a d-pad axis is drawn as a wheel, and which input a badge shows.
//
//   controls_probe <controls.ini>
//
// This is the offline answer to "the game shows the wrong badge": the atlas may be painted correctly and the
// bindings still resolve to something else. It reads the same Settings the game reads (parse_settings) and the
// same resolver the prompts use (input_for_act / input_for_button), so a disagreement here is a real one.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "play/play_types.h"
#include "play/prompt_resolve.h"

using namespace nxrt::play;

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: probe <controls.ini>\n"); return 2; }
    std::ifstream f(argv[1], std::ios::binary);
    if (!f) { std::fprintf(stderr, "cannot open %s\n", argv[1]); return 1; }
    std::stringstream ss; ss << f.rdbuf();
    Settings s;
    std::string err;
    std::vector<std::string> warn;
    if (!parse_settings(ss.str(), &s, &err, &warn)) { std::printf("parse failed: %s\n", err.c_str()); return 1; }
    std::printf("bindings: %zu\n", s.bindings.size());
    for (const auto& w : warn) std::printf("  warn: %s\n", w.c_str());
    int per_ctx[6] = {0,0,0,0,0,0};
    for (const Binding& b : s.bindings) per_ctx[static_cast<int>(b.ctx)]++;
    std::printf("by ctx: all=%d play=%d alt=%d map=%d menu=%d inspect=%d\n", per_ctx[0], per_ctx[1], per_ctx[2], per_ctx[3], per_ctx[4], per_ctx[5]);

    struct Row { const char* what; Act act; Ctx ctx; };
    const Row rows[] = {
        {"dpad_left  (menu ctx)", Act::DpadLeft, Ctx::Menu},
        {"dpad_right (menu ctx)", Act::DpadRight, Ctx::Menu},
        {"move_left  (play ctx)", Act::MoveLeft, Ctx::Play},
        {"lock-on    (play ctx)", Act::BtnR, Ctx::Play},
        {"cancel     (menu ctx)", Act::BtnB, Ctx::Menu},
    };
    for (const Row& r : rows) {
        InputId id;
        if (input_for_act(s, r.ctx, r.act, &id)) std::printf("  %-24s -> %s\n", r.what, input_name(id).c_str());
        else std::printf("  %-24s -> (none)\n", r.what);
    }
    std::printf("\n-- axis prompts --\n");
    for (int i = 2; i < 4; ++i) {
        static const Act pairs[2][2] = {{Act::DpadLeft, Act::DpadRight}, {Act::DpadUp, Act::DpadDown}};
        const bool w = act_has_wheel_binding(s, Ctx::Menu, pairs[i - 2][0]) || act_has_wheel_binding(s, Ctx::Menu, pairs[i - 2][1]);
        std::printf("  axis %d (%s) -> %s\n", i, i == 2 ? "d-pad horizontal" : "d-pad vertical", w ? "WHEEL" : "(keys)");
    }

    std::printf("\n-- prompt labels (what the badges show) --\n");
    for (int i = 0; i < 2; ++i) {
        InputId id;
        const Btn b = (i == 0) ? Btn::A : Btn::B;
        if (input_for_button(s, Ctx::Menu, b, &id, kLabelMouseFirst))
            std::printf("  label %s -> %s\n", i == 0 ? "A (confirm)" : "B (cancel)", input_name(id).c_str());
        else
            std::printf("  label %s -> (none)\n", i == 0 ? "A (confirm)" : "B (cancel)");
    }

    std::printf("\n-- every binding for btn_b / dpad_left --\n");
    for (const Binding& b : s.bindings) {
        if (b.act != Act::BtnB && b.act != Act::DpadLeft && b.act != Act::DpadRight && b.act != Act::DpadUp &&
            b.act != Act::DpadDown) continue;
        std::printf("  act=%-10s ctx=%-8s in=%s (kind=%d code=%d)\n",
                    act_info(b.act).name, ctx_name(b.ctx), input_name(b.in).c_str(),
                    static_cast<int>(b.in.kind), b.in.code);
    }
    return 0;
}
