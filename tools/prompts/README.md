# prompts/ — the prompt atlas and the binding resolver, offline

Two instruments from the keyboard/mouse work (issue #134, #146): both answer "the game shows the wrong badge"
without starting the game, and both were written because a wrong badge has two completely different causes.

| file | what |
|---|---|
| `dump_wilay.cpp` | decodes a `.wilay` prompt atlas (LAHD container, BC7 or BC3, Tegra block-linear) into a contact sheet PNG with a red cell grid |
| `controls_probe.cpp` | parses a real `controls.ini` with the runtime's own parser and prints what each prompt resolves to |
| `build.ps1` | builds both into `build\tools` |

Start with `controls_probe`: if the resolver already picks the wrong input, the atlas is fine and repainting it
changes nothing. Only when the bindings are right and the picture is still wrong is the atlas the suspect.

## build

```
pwsh tools\prompts\build.ps1                  # both, into build\tools
pwsh tools\prompts\build.ps1 -Only dump_wilay
```

`clang-cl` has to be on PATH (Visual Studio Build Tools + LLVM), the same toolchain `tools\build\*.ps1` use;
`$env:XC2_ENV` is honoured, so a machine that keeps that in a script needs nothing else. `dump_wilay` compiles
straight from the checkout. `controls_probe` links the runtime (`nxrt_gfx.lib`, `nxrt.lib`, `SDL3-static.lib`),
so `third_party/fefw-recomp/build/runtime-gfx` must have been configured once — `docs/BUILD.md` has the two
cmake lines that do it — and the build refreshes those two targets before it links (`-NoRuntime` skips it).

That refresh is not housekeeping. The probe reports the parser it **linked**: against a runtime built the day
before, the factory defaults came out as `parse failed: line 51: section header without ']'` because that build
predated the branch that lets `[ = set_a_1` be a binding instead of a section header. The bindings were fine; the
answer was a day old. With the libs current the same file reads 45 bindings, 38 in `[bindings.all]` and 7 in
`[bindings.menu]`.

## dump_wilay

```
dump_wilay <file> <w> <h> <bc7|bc3> <data_off> <out.png> [switch2] [scale]
```

The four atlases the prompts are painted into, with the numbers the tool needs:

| atlas | size | blocks | data |
|---|---|---|---|
| `/menu/image/button.wilay` | 512x256 | BC7 | 0x1000, 32 cells of 64 |
| `/menu/image/font_icon.wilay` | 384x192 | BC3 | 48 px cells |
| `mnu032_button_icon.wilay` (QTE) | 576x144 | BC3 | 144 px cells |
| `mnu032_button_push_main.wilay` | 192x160 | BC3 | the pressed-key art |

```
pwsh tools\prompts\build.ps1 -Only dump_wilay
build\tools\dump_wilay.exe work\oracle\wilay\button.wilay 512 256 bc7 0x1000 work\button_sheet.png 0 2
```

Extract the `.wilay` out of the archive first (`python tools/analysis/ard_get.py --name button.wilay`).
`<data_off>` is where the first block sits: the container opens with a `LAHD` header, and for `button.wilay`
that header is 0x1000 bytes. For another atlas it is `file size - blocks x 16` while the file holds one level.

`[switch2]` stays 0. The atlases in this game are tiled in the **Switch 1** GOB order even on Switch 2
hardware; the wrong order does not fail, it turns the sheet into diagonal streaks, which is what makes the
mistake expensive to find in game.

## controls_probe

```
build\tools\controls_probe.exe "<install>\controls.ini"
```

It prints the binding count per context (`all play alt map menu inspect`), the input behind a handful of
actions in the context that matters, whether a d-pad axis is drawn as a wheel, and which input a badge shows
(`kLabelMouseFirst`, the same preference the prompt painter uses).

Point it at an **installed** `controls.ini`: the `controls.ini` at the repository root is the shipped default
and carries no `[bindings.*]` section at all (those come from the factory text in `xc2/src/xc2_boot.cpp`), so
it reports zero bindings by design. To check the factory text itself, cut it out of that file (between
`R"INI(` and `)INI";`) and pass that.

A sanity check that says the whole chain is current: on the factory text it prints **45 bindings**, `dpad_left`
in the menu context resolving to `A`, both d-pad axes as `WHEEL`, and the badges as `Mouse1` (confirm) and
`Mouse3` (cancel).

The wheel question is the one that keeps coming back. `[bindings.menu]` may bind `WheelUp` to `dpad_up` **and**
`dpad_left` at once, so the same notch scrolls vertically in one widget and horizontally in the next; the probe
shows which axis the prompt is drawn for.
