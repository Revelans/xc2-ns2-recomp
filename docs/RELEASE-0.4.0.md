# XC2 NS2 Recomp v0.4.0 — Rekindle the Flame & Light

> **Built out of love. Please support the official release and the future of the Xenoblade series.**

## Which file do I download?

| file | what it is | do I need it? |
|---|---|---|
| `XC2-package-dist-0.4.0.zip` | full player package: `0.4.0` launcher, updated `xc2_rt.dll`, `xc2_setup.py`, full toolchain | **yes** — new installs, manual upgrades, or `v0.2.2+` one-click **About → Updates** |
| `xc2-launcher-0.4.0-src.zip` | launcher source code | no |

*(Exact SHA-256 checksums are in `SHA256SUMS.txt` on the release page.)*

---

In Japanese and Chinese, Pyra and Mythra's names literally mean "Flame" (焰) and "Light" (光). With the new PBR and volumetric lighting pipeline, v0.4.0 is about bringing real light and warmth back to Alrest.

## From the community

Since `v0.3.6`, `v0.4.0` marks our largest community-shaped leap since `v0.3.0` — spanning nearly a hundred commits across rendering, live customization, draw distance, display scaling, and Proton compatibility. A heartfelt thank-you to every contributor whose PRs, research, and testing brought these systems together:

- **World-object LOD & NPC spawn distance scaling** ([#217](https://github.com/weile10000/xc2-ns2-recomp/pull/217), by **@MoFan13**)  
  Scales model, prop, and `ScnObjMap` LOD distances (with a 360 m smart cap) alongside NPC, crowd, and field-entity spawn/despawn distances via the live `[xc2] draw_distance` switch in **F1 → Gameplay** (with town NPC pool guarding).
- **Live Wardrobe & automatic Switch 1 → Switch 2 costume mod repair** ([#212](https://github.com/weile10000/xc2-ns2-recomp/pull/212), by **@Revelans**)  
  Adds a live **Wardrobe** in **F1 → Gameplay** for 14 built-in party characters (including Master Driver Rex, Mòrag hair-up, and safe live Pyra/Mythra form switching), plus a zero-config `wardrobe/` drop-in folder that mounts Switch 1 and Switch 2 costume mods as virtual slots and automatically repairs `.wismt` SPCH shaders and `wimdo`/SAR1 headers so temporal upscalers keep motion vectors.
- **Live output resolution, ultrawide & render-quality switching** ([#213](https://github.com/weile10000/xc2-ns2-recomp/pull/213) & [#215](https://github.com/weile10000/xc2-ns2-recomp/pull/215), by **@UrsineBear**)  
  Enables hot-switching output resolutions, ultrawide aspect ratios, and render quality in **F1 → Graphics / Display** without restarting, and resolves Path B → Path A 720p locks, 3D black screens, spatial-upscale compute compile stalls, and Path B DLSS thrashing during live round trips.
- **Bundled prebuilt Zig 0.17 CRT for Wine / Proton linking** ([#176](https://github.com/weile10000/xc2-ns2-recomp/pull/176), by **@gettbitgirl**)  
  Prebuilds and ships Zig's MinGW-w64 CRT and Windows import libraries (with a link self-check) inside the portable package so Linux / SteamOS Wine & Proton installs compile and link cleanly without hitting Zig's cache file lock.

---

## What's new in v0.4.0

### 1. Experimental PBR Lighting & Volumetric World Pipeline ([#218](https://github.com/weile10000/xc2-ns2-recomp/pull/218))

> **Experimental & opt-in (off by default):** Stock rendering remains untouched until you turn it on. Enable either or both switches anytime in **F1 → Graphics** (`[pbr] lighting` and `[pbr] world`).

**Why we built it:** The original 2017 Switch 1 renderer made heavy lighting compromises—flat ambient shading, no real indirect bounce or local light shadows, and simplified atmospheric depth. Because static recompilation gives us direct access to XC2's native deferred G-Buffer and engine light/camera state, `v0.4.0` introduces an opt-in Vulkan compute PBR and volumetric lighting pipeline that brings richer light, bounce, and atmosphere to Alrest while staying faithful to the game's anime art direction.

**Key technical pillars:**
- **Native G-Buffer Capture & Compute Lighting (`[pbr] lighting`)**: Captures albedo, normals, depth, material flags, and native `gtVelocity` motion vectors; runs SSGI (with emissive bounce), screen-space reflections (SSR), XeGTAO, and 24-step contact shadows with motion-vector temporal denoising.
- **Local Lights & Anime Art Preservation**: Reads Top-8 deferred point/spot lights with per-pixel shadows directly from the game's light manager, and shades characters through XC2's own toon gradient ramp alongside dedicated eye and hair passes.
- **Restored Cascaded Shadows (CSM) & Grass (`[pbr] world`)**: Upgrades cascaded shadow maps to D32 2048 with full-resolution 12-tap `SunShadowMask` filtering and unlocks true solar elevation angles and cloud-shadow shaping—bringing back the crisp, grounded terrain and architecture shadows (including long morning/evening casts) that the original Switch release had to scale back for performance—paired with the World Detail Pack (macro terrain variation, micro-normals, height fog) and expanded procedural grass streaming.
- **3D Froxel Volumetric Lighting (`160×90×64` RGBA16F)**: Runs dedicated volume injection and front-to-back raymarch integration compute passes driven by both CSM cascades 0–2 and Top-8 local point/spot lights (with unjittered 2-tap light halos), daytime occlusion-aware contrast, golden-hour scattering gain, and motion-vector temporal reprojection—delivering crisp morning/evening god-rays, valley haze, and warm lantern/torch light scatter at 60 fps without flicker.
- **Opt-In & Live Tuning**: Off by default (100% stock rendering); toggle live in **F1 → Graphics** and press **`End`** for the 5-tab look-dev tuner, A/B split comparison, and JSON presets (verified in a 617 s multi-region live playtest at ~59–60 fps with zero errors alongside draw distance and wardrobe).

> **Inspiration & attribution:** Warm thanks to **[Skyrim Community Shaders](https://github.com/doodlum/skyrim-community-shaders)** for architectural inspiration and look-dev ideas. Aside from the six-line multi-bounce AO approximation (from Jimenez et al. 2016, following Community Shaders' `MultiBounceAO`), the entire PBR and volumetric pipeline is implemented independently from scratch for XC2.

Many of the sliders and debug toggles inside the `End` panel are experimental—some may cause visual glitches or have no effect in certain scenes or configurations. Feedback, presets, and PBR pull requests are very welcome as we shape our own Alrest together!

### 2. Live Wardrobe & Drop-In Costume Mod Slots ([#212](https://github.com/weile10000/xc2-ns2-recomp/pull/212))

- **Live In-Game Switching**: Toggle `[xc2] wardrobe` in **F1 → Gameplay** to swap outfits for 14 party characters in real time—including Master Driver Rex, Mòrag (Hair Up), and safe live Mythra/Pyra switching without breaking the Aegis slot or party leader.
- **Zero-Config `wardrobe/` Folder**: Drop unmodified Switch 1 or Switch 2 costume mod folders into `wardrobe/<Name>/` beside `mods/` (any Rare, DLC, or NG+ Blade/Driver automatically gets a row). Switch 1 `.wismt` packages are automatically patched with 3.0.1 shaders using unclaimed-first tie-breaking so DLSS/FSR/TAAU motion vectors remain intact. See `docs/MODS.md` for details.

### 3. Extended World Draw Distance & NPC Spawn Range ([#217](https://github.com/weile10000/xc2-ns2-recomp/pull/217))

- **One-Toggle LOD & NPC Boost**: Enable **Extended draw distance (LOD / NPCs)** in **F1 → Gameplay** (`[xc2] draw_distance`, off by default) to scale world-object/prop LOD (`3.0×` with 360 m smart cap), procedural grass radii, and NPC/crowd spawn distances (`2.0×` with town pool guard) live without restarting.

### 4. Live Output Resolution, Ultrawide & Render-Quality Switching ([#213](https://github.com/weile10000/xc2-ns2-recomp/pull/213), [#215](https://github.com/weile10000/xc2-ns2-recomp/pull/215))

- **Hot-Switch Display & Quality**: Change output resolution, ultrawide aspect ratio (`16:9`, `16:10`, `21:9`, `24:10`, `32:9`), and render quality live in **F1**, with debounced **Auto** resolution tracking on window resize, automatic unmaximize before resizing, and display-centered window repositioning.

### 5. Cutscene Decoder Selector, Launcher Quick-Overview & Fixes

- **Cutscene Hardware Decode Backend Selector ([#206](https://github.com/weile10000/xc2-ns2-recomp/issues/206))**: Exposed `[media] hwdec_backend` (`auto` / `vulkan` / `cuda` / `d3d11va`) directly in Launcher **Settings → Picture** and **F1 → Graphics**, so NVIDIA users seeing corrupted flashback or cutscene video can switch cleanly to **CUDA / NVDEC** without hand-editing `nxrt.ini`.
- **Play Page Quick-Overview (`WHATSNEW.txt`)**: Added a compact **What's new in 0.4.0** button right beside **Play / Ready** to open a single-glance summary of new features and hotkeys.
- **Fixes & Improvements**:
  - **Navigator search box input ([#211](https://github.com/weile10000/xc2-ns2-recomp/issues/211))**: Kept `SDL_EVENT_TEXT_INPUT` active while the **F4** destination picker is open.
  - **FSR 3 DLL path compatibility ([#214](https://github.com/weile10000/xc2-ns2-recomp/issues/214))**: `[upscale] fsr_dll` now accepts the folder path configured by the launcher as well as a direct DLL path.
  - **Setup & shader tools**: Skipped headless shader prefill when the cache is already complete ([#205](https://github.com/weile10000/xc2-ns2-recomp/issues/205)), tolerated locked `status.json` writes ([#202](https://github.com/weile10000/xc2-ns2-recomp/issues/202)), added `xbc1` v3 (`zstd`) support to shader cache tools, and clarified that the launcher's game language setting switches text only ([#198](https://github.com/weile10000/xc2-ns2-recomp/issues/198)).

---

## Installing / upgrading

- **From `v0.3.x` (recommended)**: Open the launcher → **About → Check now → Install update** (or extract `XC2-package-dist-0.4.0.zip` over the existing install folder). User data (`save/`, `save_backups/`, `mods/`, `wardrobe/`, `nxrt.ini`, `shader_cache/`) is preserved. If a step needs updating, **Play** will offer **Finish upgrade**.
- **Clean install**: Extract `XC2-package-dist-0.4.0.zip` into a new empty folder, run `xc2-launcher.exe`, select your own retail 3.0.1 dump, and click **Set up**.
- **From `v0.2.x`**: A clean install is recommended; use **Play → Import saves** to bring over your saves.

---

## Known issues

- **Experimental PBR pipeline is opt-in (off by default)** — Toggle `[pbr] lighting` / `[pbr] world` in **F1 → Graphics** if you would like to test it; if you notice scene-specific lighting or shadow artifacts, please report them with logs and screenshots.
- **Procedural grass draw-distance ceiling (~60–70 m)** — While world-object LOD, props, and NPCs now scale far into the distance, procedural grass still hits a hard engine ceiling around ~60–70 m. We ruled out instance-pool capacity, frame budget, seam-distance overrides, and fade-UBO scaling (extending the fade table caused black flashing and was reverted); the bottleneck sits inside the engine's fixed-size `MpfAuto` streaming window (four hardcoded 1,536-byte sub-regions, 7,680 bytes total, with fixed 40-cell / 60 m grid limits). Pushing grass further will require rewriting that streaming window—contributions are very welcome!
- **First-minute cold shader/pool hitch on fresh install** — On the first minute of a clean install, expect one brief ~350 ms frame hitch while pipelines and memory pools finish importing; steady-state gameplay is unaffected.
- **NVIDIA flashback / cutscene video corruption ([#206](https://github.com/weile10000/xc2-ns2-recomp/issues/206))** — Caused by FFmpeg Vulkan Video on certain NVIDIA driver combinations. Switch **Cutscene hwdec backend** to **CUDA / NVDEC** in Launcher **Settings → Picture** (or **F1 → Graphics**) and restart the game.
- **NVIDIA `frames_in_flight = 2` default** — Introduced in `v0.3.6` via `present_timeline` ([#194](https://github.com/weile10000/xc2-ns2-recomp/pull/194)). If you experience instability or high-fps (`>120 fps`) load-save races on your NVIDIA setup, set `[gfx] frames_in_flight = 1` in `nxrt.ini`.
- **NVIDIA DLSS black lines ([#74](https://github.com/weile10000/xc2-ns2-recomp/issues/74))** — Caused by NVIDIA App's DLSS model override; clear the override for this executable.
- **90 / 120 fps is experimental ([#85](https://github.com/weile10000/xc2-ns2-recomp/issues/85))** — 60 fps (with or without frame generation) remains the primary tested target.
- **Supported platforms** — Native **Windows 11 x64** is the primary target; **Windows 10 x64** and **Linux / SteamOS (Proton / Wine)** are best-effort.

---

## Credits & legal notice

- **Community** — Thank you to **@MoFan13**, **@Revelans**, **@UrsineBear**, **@gettbitgirl**, and everyone submitting PRs, crash reports, logs, and retests.
- **Upstream & references** — **[nxrecomp](https://github.com/drakolordx7/nxrecomp)**, `Goldoire/fefw-recomp` *(upstream removed; vendored fork kept in `third_party/fefw-recomp/`)*, **Ryujinx** (MIT), **[@capibawa](https://github.com/capibawa)** (`nxnative`), **[AksharDP/xc2-recomp](https://github.com/AksharDP/xc2-recomp)**, **[Lichii](https://github.com/zortos293/Lichii)**, and **[Skyrim Community Shaders](https://github.com/doodlum/skyrim-community-shaders)** *(architectural inspiration; 6-line multi-bounce AO approximation from Jimenez et al. 2016, GPL-3.0)*. Third-party libraries keep their own licences — see `licenses/` and `THIRD_PARTY_NOTICES.md`.
- **Licence** — **GPL-3.0-or-later**. Nothing here grants any rights to Nintendo's game code or assets.
- **Legal** — An independent, non-commercial fan project. Not affiliated with, sponsored by, or endorsed by Nintendo or MONOLITH SOFT. *Xenoblade Chronicles*, *Xenoblade Chronicles 2*, *Nintendo Switch* and *Nintendo Switch 2* are trademarks of Nintendo.

---

# XC2 NS2 重编译 v0.4.0 —— 找回你的焰与光

> **始于热爱，请支持正版，为了《异度神剑》系列的未来。**

## 我该下哪个文件？

| 文件 | 是什么 | 需要吗 |
|---|---|---|
| `XC2-package-dist-0.4.0.zip` | 完整玩家包：`0.4.0` 启动器、新版 `xc2_rt.dll`、`xc2_setup.py` 与完整工具链 | **要** —— 全新安装、手动覆盖升级，或 `v0.2.2+` 启动器内一键更新 |
| `xc2-launcher-0.4.0-src.zip` | 启动器源码 | 不用 |

*（精确 SHA-256 校验值见发布页的 `SHA256SUMS.txt`。）*

---

在日文与中文里，焰与光的名字原本就意味着「火焰」与「光芒」。借助全新的 PBR 与体积光照管线，v0.4.0 希望能为幽界重新找回真实的光与温度。

## 社区贡献（PR）

自 `v0.3.6` 以来，`v0.4.0` 是继 `v0.3.0` 后跨度最大的一次大版本跃迁——凝聚了近百次提交，覆盖实验性 PBR 光照管线、实时衣橱与服装 Mod 自动修复、世界视距扩展、实时分辨率与超宽屏切换，以及 Proton 构建兼容。诚挚感谢每一位提交 PR、参与排查与实机复测的开发者和玩家：

- **世界物体 LOD 与 NPC 刷新距离扩展**（[#217](https://github.com/weile10000/xc2-ns2-recomp/pull/217)，感谢 **@MoFan13**）  
  通过 **F1 → 玩法** 中的 `[xc2] draw_distance` 开关实时扩展建筑、地形道具与 `ScnObjMap` 的 LOD 距离（含 360 米防过载上限），并同步拉远 NPC、人群与场地实体的生成/消失距离（含城镇 NPC 池保护）。
- **实时衣橱与 Switch 1 → Switch 2 服装 Mod 自动修复**（[#212](https://github.com/weile10000/xc2-ns2-recomp/pull/212)，感谢 **@Revelans**）  
  在 **F1 → 玩法** 新增支持 14 位队伍角色的实时 **衣橱（Wardrobe）**（含天之圣杯御刃者莱克斯、梅勒芙盘发造型，以及不破坏队伍状态的光/焰实时换装），并支持零配置 `wardrobe/` 目录直接放入未修改的 NS1/NS2 服装 Mod，自动完成 `.wismt` SPCH 着色器移植与 `wimdo`/SAR1 头同步，让时域超分继续保留运动矢量。
- **实时输出分辨率、超宽屏与渲染画质热切换**（[#213](https://github.com/weile10000/xc2-ns2-recomp/pull/213)、[#215](https://github.com/weile10000/xc2-ns2-recomp/pull/215)，感谢 **@UrsineBear**）  
  支持在 **F1 → 画面 / 显示** 中无需重启实时切换输出分辨率、超宽屏比例与渲染画质档位，并彻底修复了动态切换回 16:9 时的 720p 锁死、3D 黑屏、空间放大计算着色器编译卡顿以及 DLSS 抖动重建问题。
- **内置预编译 Zig 0.17 CRT 支持 Wine / Proton 链接**（[#176](https://github.com/weile10000/xc2-ns2-recomp/pull/176)，感谢 **@gettbitgirl**）  
  在发布包中预编译并附带 Zig 的 MinGW-w64 CRT 与 Windows 导入库（带打包自检），使 Linux / SteamOS 下的 Wine / Proton 环境能够绕开 Zig 缓存文件锁稳定完成编译与链接。

---

## v0.4.0 核心更新

### 1. 实验性 PBR 光照与体积世界渲染管线（[#218](https://github.com/weile10000/xc2-ns2-recomp/pull/218)）

> **实验性功能，默认关闭：** 不开启时画面与原版渲染完全一致。可在游戏内随时打开 **F1 → 画面**，按需勾选「PBR 光照增强」与「世界视距 / 草地 / 阴影」。

**为什么要接入它：** 原版 2017 年 Switch 1 渲染管线在机能约束下做了大量光照妥协——环境光偏平、缺少间接光反弹与局部光源阴影，大气纵深也较为克制。得益于静态重编译能够直接读取游戏原生的延迟渲染 G-Buffer 与光照/相机内存状态，`v0.4.0` 在不改变《异度神剑 2》二次元美术基调的前提下，加入了一套可选的 Vulkan 计算 PBR 与体积光照管线，让幽界重新拥有真实的通透光影与层次感。

**核心技术要点：**
- **原生 G-Buffer 捕获与计算光照（`[pbr] lighting`）**：直接捕获反照率、法线、深度、材质标记与原生 `gtVelocity` 运动矢量，完成 SSGI 全局光照（含自发光反弹）、SSR 屏幕空间反射、XeGTAO 环境光遮蔽、24 步接触阴影以及基于运动矢量的时域降噪。
- **局部光源联动与二次元风格保留**：从游戏光源管理器直读 Top-8 延迟点光/聚光灯并补齐逐像素阴影；角色侧直接采样游戏自身的卡通渐变图（Toon Gradient Ramp），配合独立的次世代眼部与发丝渲染通道，避免出现油腻塑料感。
- **找回完整级联阴影（CSM）与草地流送（`[pbr] world`）**：将级联阴影（CSM）升级至 D32 2048 精度并接入全分辨率 12 采样 `SunShadowMask` 滤波，解锁真实太阳高度角与云影整形——把当年受限于主机机能而被缩水的真实地形/建筑投影与晨昏长影重新还给幽界；同时叠加世界细节增强（地形宏观变化、微观法线、高度雾与核心水晶微折射）及程序化草地子块流送。
- **3D Froxel 体积光照管线（`160×90×64` RGBA16F）**：通过独立的三维体素注入与由近及远光线积分计算着色器，同时接入太阳 CSM 0–2 级联阴影与 Top-8 局部点/聚光灯（无抖动双采样光晕），结合日间遮挡感知对比度、晨昏黄金时刻散射增益与基于运动矢量的时域重投影——在保持 60 fps 流畅与无闪烁的前提下，还原晨昏丁达尔光束、山谷雾气层次与夜间火把/城镇灯火的空气散射质感。
- **默认关闭、随时调参**：按 **`End`** 键（或在 **F1 → 画面** 点「打开 End 调参面板」）可呼出 5 标签页半透明调参面板，支持滑块微调、诊断视图、A/B 分屏对比与 JSON 预设。在开启 PBR 双开关 + 扩展视距 + 衣橱的 617 秒多区域实机长跑中稳定 59–60 fps、零错误通过。

> **思路来源与致谢：** 感谢 **[上古卷轴 5：Skyrim Community Shaders](https://github.com/doodlum/skyrim-community-shaders)** 项目为我们提供的架构思路与 Look-Dev 灵感。除 6 行 Multi-Bounce AO 近似公式同源参考自 Jimenez 等人 2016 年论文（遵循 CS 的 `MultiBounceAO` 写法，见 `THIRD_PARTY_NOTICES.md`）外，其余整套 PBR 与体积光照管线均为面向 XC2 独立从零实现。

此外，`End` 调参面板中的不少调试开关仍属实验性质，开启后可能引发图形异常，或在特定场景与其他原因下尚未生效。非常欢迎广大玩家提出 PBR 相关的建议、分享预设或直接提交 PR，一起打造属于自己的异度世界！

### 2. 实时衣橱与零配置服装 Mod 槽位（[#212](https://github.com/weile10000/xc2-ns2-recomp/pull/212)）

- **游戏内实时换装**：在 **F1 → 玩法** 打开 `[xc2] wardrobe`，即可实时切换 14 位主角与常用异刃外观（含天之圣杯御刃者莱克斯、梅勒芙盘发造型，以及不破坏圣杯槽位与领队状态的光/焰实时换装）。
- **零配置 `wardrobe/` 槽位**：在 `mods/` 同级新建 `wardrobe/` 目录，直接放入 NS1 或 NS2 服装 Mod 文件夹（稀有、二周目或 DLC 角色会自动在衣橱末尾追加对应行）。放入的 NS1 `.wismt` 会自动完成 3.0.1 着色器移植与未占用优先对齐，避免角色重影或超分失效。详见 `docs/MODS.md`。

### 3. 扩展世界视距与 NPC 刷新距离（[#217](https://github.com/weile10000/xc2-ns2-recomp/pull/217)）

- **一键拉远视距**：在 **F1 → 玩法** 开启 **高画质视距增强（LOD / NPC）**（`[xc2] draw_distance`，默认关闭），实时提升地形/建筑/道具 LOD 距离（`3.0×` 含 360 米上限）、程序化草地半径以及 NPC/人群刷新距离（`2.0×` 含城镇池保护）。

### 4. 实时分辨率、超宽屏与画质热切换（[#213](https://github.com/weile10000/xc2-ns2-recomp/pull/213)、[#215](https://github.com/weile10000/xc2-ns2-recomp/pull/215)）

- **无需重启热切换**：在 **F1 → 画面 / 显示** 中随时切换输出分辨率、超宽屏比例（`16:9`、`16:10`、`21:9`、`24:10`、`32:9`）与渲染画质；「自动」分辨率支持防抖跟随窗口缩放，调整窗口尺寸时自动退出最大化并居中对齐显示器工作区。

### 5. 播片硬解选择器、启动器更新速览与多项修复

- **过场视频硬解后端选择（[#206](https://github.com/weile10000/xc2-ns2-recomp/issues/206)）**：将 `[media] hwdec_backend`（`auto` / `vulkan` / `cuda` / `d3d11va`）正式接入启动器 **设置 → 画面** 与游戏内 **F1 → 画面**。遭遇回忆/过场花屏的 N 卡玩家无需再手动改 `nxrt.ini`，直接切为 **CUDA / NVDEC** 重启即可。
- **游玩页「v0.4.0 速览」按钮（`WHATSNEW.txt`）**：在 **游玩 / 就绪** 旁新增精简速览按钮，一键打开一页看清的新特性与快捷键小抄。
- **修复与细节改进**：
  - **F4 导航搜索框文本输入修复（[#211](https://github.com/weile10000/xc2-ns2-recomp/issues/211)）**：打开 F4 目的地选择器期间保持 `SDL_EVENT_TEXT_INPUT` 激活。
  - **FSR 3 DLL 路径兼容（[#214](https://github.com/weile10000/xc2-ns2-recomp/issues/214)）**：`[upscale] fsr_dll` 现兼容启动器写入的目录路径与直接 DLL 路径。
  - **安装与工具链**：着色器缓存已完整时跳过无头预填充（[#205](https://github.com/weile10000/xc2-ns2-recomp/issues/205)）、兼容 `status.json` 偶发文件锁（[#202](https://github.com/weile10000/xc2-ns2-recomp/issues/202)）、着色器缓存工具新增 `xbc1` v3（`zstd`）支持，并明确标注启动器游戏语言设置仅切换文字语言（[#198](https://github.com/weile10000/xc2-ns2-recomp/issues/198)）。

---

## 安装与升级

- **从 `v0.3.x` 升级（推荐）**：启动器内 **关于 → 立即检查 → 安装更新**（或直接用 `XC2-package-dist-0.4.0.zip` 覆盖解压到原目录）。存档、`save_backups/`、Mod、`wardrobe/`、`nxrt.ini` 与着色器缓存均会保留；若需要补跑更新步骤，**「游玩」** 按钮会提示 **「完成升级」**。
- **全新安装**：将 `XC2-package-dist-0.4.0.zip` 解压到新的空文件夹，运行 `xc2-launcher.exe`，选择你自己的 3.0.1 正版镜像后点击 **「开始构建」**。
- **从 `v0.2.x` 升级**：建议全新安装，再通过 **游玩 → 导入存档** 迁移进度。

---

## 已知问题

- **实验性 PBR 管线默认关闭** —— 如需体验请在 **F1 → 画面** 中手动开启；若在特定场景遇到光影或阴影瑕疵，欢迎附日志与截图反馈。
- **程序化草地加载距离上限（约 60–70 米）** —— 目前建筑、地形道具与 NPC 视距已大幅拉远，但程序化草地的最远边界仍停留在约 60–70 米。我们已依次排除了实例池容量、帧预算、流送距离覆写以及淡出 UBO 范围（直接拉大淡出表会引发黑屏闪烁，已回退）；最终瓶颈卡在引擎原生的固定尺寸 `MpfAuto` 流送窗口（总计 7,680 字节、按硬编码立即数 1,536 分为 4 段，以及固定的 40 格 / 60 米网格上限）。要进一步突破草地远景需要重构这套流送窗口，非常欢迎对引擎逆向感兴趣的开发者一起攻克！
- **全新安装首次运行前 1 分钟冷缓存卡顿** —— 全新安装首分钟内会有一次约 350 ms 的单帧管线与显存池导入卡顿，进入稳态游玩后即消失。
- **N 卡回忆/过场花屏（[#206](https://github.com/weile10000/xc2-ns2-recomp/issues/206)）** —— 由特定 N 卡驱动下 FFmpeg Vulkan Video 解码异常引起，请在启动器 **设置 → 画面** 或游戏内 **F1 → 画面** 将 **过场视频硬解后端** 切换为 **CUDA / NVDEC** 后重启游戏。
- **NVIDIA 默认 `frames_in_flight = 2`** —— 自 `v0.3.6` 起借助 `present_timeline` 在 N 卡上默认启用 `frames_in_flight = 2`（[#194](https://github.com/weile10000/xc2-ns2-recomp/pull/194)）；若在特定驱动或高帧率（`>120 fps`）频繁读档下遇到异常，可在 `nxrt.ini` 中手动设回 `[gfx] frames_in_flight = 1`。
- **NVIDIA DLSS 黑线（[#74](https://github.com/weile10000/xc2-ns2-recomp/issues/74)）** —— 由 NVIDIA App 的 DLSS 模型覆盖引起，请为本程序清除覆盖设置。
- **90 / 120 fps 仍为实验性支持（[#85](https://github.com/weile10000/xc2-ns2-recomp/issues/85)）** —— 60 fps（含/不含帧生成）仍是主要测试与推荐档位。
- **支持平台** —— 以原生 **Windows 11 x64** 为主要目标，**Windows 10 x64** 与 **Linux / SteamOS（Proton / Wine）** 为尽力支持。

---

## 致谢与法律声明

- **社区** —— 感谢 **@MoFan13**、**@Revelans**、**@UrsineBear**、**@gettbitgirl** 以及所有提交 PR、日志、报错与复测反馈的玩家和开发者。
- **上游与参考项目** —— **[nxrecomp](https://github.com/drakolordx7/nxrecomp)**、`Goldoire/fefw-recomp` *（原仓库已下线，派生副本保留于 `third_party/fefw-recomp/`）*、**Ryujinx**（MIT）、**[@capibawa](https://github.com/capibawa)**（`nxnative`）、**[AksharDP/xc2-recomp](https://github.com/AksharDP/xc2-recomp)**、**[Lichii](https://github.com/zortos293/Lichii)** 与 **[Skyrim Community Shaders](https://github.com/doodlum/skyrim-community-shaders)** *（架构思路灵感；6 行 Multi-Bounce AO 近似公式出自 Jimenez et al. 2016，GPL-3.0）*。第三方库保留各自许可证，详见 `licenses/` 与 `THIRD_PARTY_NOTICES.md`。
- **许可证** —— **GPL-3.0-or-later**。本项目不授予任何任天堂游戏代码或资源的权利。
- **法律声明** —— 本项目为独立的非商业同人技术项目，与任天堂或 MONOLITH SOFT 无任何关联、赞助或背书关系。*Xenoblade Chronicles*、*Xenoblade Chronicles 2*、*Nintendo Switch* 与 *Nintendo Switch 2* 为任天堂商标。
