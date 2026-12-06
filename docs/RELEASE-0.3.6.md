# XC2 NS2 Recomp v0.3.6

> **Built out of love. Please support the official release and the future of the Xenoblade series.**

## Which file do I download?

| file | what it is | do I need it? |
|---|---|---|
| `XC2-package-dist-0.3.6.zip` | full player package: `0.3.6` launcher, updated `xc2_rt.dll`, `xc2_setup.py`, full toolchain | **yes** — new installs, manual upgrades, or `v0.2.2+` one-click **About → Updates** |
| `xc2-launcher-0.3.6-src.zip` | launcher source code | no |

*(Exact SHA-256 checksums are in `SHA256SUMS.txt` on the release page.)*

---

## From the community

Many thanks to **@gettbitgirl** for contributing three major PRs since `v0.3.5` across NVN replay performance, GPU memory mirror eviction, and launcher self-contained downloads:

- **NVN query report batching, clock-sweep pool mirror & present-ordered `frames_in_flight = 2` on NVIDIA** ([#194](https://github.com/weile10000/xc2-ns2-recomp/pull/194), by **@gettbitgirl**)  
  Batches query copies/resets outside render passes (`report_from_query` / `nvn_replay`), replaces full-scan pool-mirror eviction with a bounded clock-sweep (cutting sweep scans by ~86% and eliminating ~45 MiB active-page re-upload spikes), and adds `present_timeline` ordering so NVIDIA GPUs default to `frames_in_flight = 2` (you can override back to `[gfx] frames_in_flight = 1` in `nxrt.ini` if needed).
- **NVN replay, import dispatch & libc HLE CPU overhead reductions** ([#192](https://github.com/weile10000/xc2-ns2-recomp/pull/192), by **@gettbitgirl**)  
  Caches per-command-buffer dynamic state and pipeline/set-0 bindings across render passes, expands the program-layout cache to 1024 entries, combines import lookup into `import_resolve_named`, and installs native host HLE overrides for `memset`, `memcpy`, `memmove`, `memcmp`, and `strlen`.
- **Native Rust HTTP & ZIP in the launcher** ([#191](https://github.com/weile10000/xc2-ns2-recomp/pull/191), by **@gettbitgirl**)  
  Replaces external `curl.exe` and `tar.exe` calls with native Rust HTTP (`ureq`) and ZIP handling for launcher updates, Streamline downloads, and mod imports.

---

## Performance & GPU memory

- **Dedicated VMA texture pool** (`[gfx] vma_tex_pool`): Places streamed sampled-only scenery textures in a dedicated 64 MiB-block VMA pool so area transitions stop fragmenting render-target memory on 6–8 GB GPUs.
- **Early texture preparation & off-pass pre-upload enabled by default** (`[nvn] tex_prep_early_kb = 64`, `[nvn] tex_preupload = true`): Mid-sized textures from 64 KiB are prepared on registration and uploaded at submission start outside render passes, noticeably reducing entry hitches (e.g. Torigoth / post-CG transitions). Both keys remain configurable in `nxrt.ini`.

---

## Rendering, gameplay & media fixes

- **High-resolution separable hexagonal DoF bokeh fix** ([#195](https://github.com/weile10000/xc2-ns2-recomp/issues/195)): Scaled the separable hexagonal blur step size cleanly at high render resolutions, removing grid dot-matrix artifacts and oversized bokeh disks.
- **Party-switch Pyra/Mythra active form sync** ([#181](https://github.com/weile10000/xc2-ns2-recomp/issues/181)): Kept Rex's active Pyra/Mythra state synchronized during `[xc2] party_switch` blade cycling so switching forms no longer makes the Blade list disappear.
- **Manual-exposure lock flag fix** ([#185](https://github.com/weile10000/xc2-ns2-recomp/issues/185)): Only preserves the manual-exposure lock flag while the game is actively locking exposure (e.g. inside *Tiger! Tiger!*), preventing blown-out lighting after teleporting back outdoors.
- **Prompt style persistence & film playback fixes** ([#182](https://github.com/weile10000/xc2-ns2-recomp/issues/182), [#179](https://github.com/weile10000/xc2-ns2-recomp/issues/179)): Fixed a 12-vs-16 row `G::key_labels` overrun that reset the saved prompt style on startup; fixed film end-of-stream delivery when the player holds every audio frame, rebuilt film decoder queues cleanly on `Flush`, and documented `[media] movies = skip` accurately as a diagnostic switch.

---

## Setup, launcher & voice subtitle packs

- **Non-ASCII install path linking fix** ([#154](https://github.com/weile10000/xc2-ns2-recomp/issues/154)): Writes `objects.rsp` in UTF-8 so `zig` links cleanly when the install path contains Chinese, Japanese, Korean, or other non-ASCII characters.
- **Preserve baseline defaults when editing settings before setup**: Changing launcher Settings before first-time setup finishes now initializes `nxrt.ini` with the `render_quality = native` and `lock_render_size = 1` defaults instead of creating a bare file.
- **Voice subtitle wrapping & pack metadata**: Subtitle cards and the bottom bar now wrap long lines cleanly up to `[xc2] voice_max_lines` (default 3) instead of truncating at 56 units, pace battle vocalisations under `voice_density = full`, and read `meta.display_name` from packs while grouping language variants beside their base language.

---

## Installing / upgrading

- **From `v0.3.x` (recommended)**: Open the launcher → **About → Check now → Install update** (or extract `XC2-package-dist-0.3.6.zip` over the existing install folder). User data (`save/`, `save_backups/`, `mods/`, `nxrt.ini`, `shader_cache/`) is preserved. If a step needs updating, **Play** will offer **Finish upgrade**.
- **Clean install**: Extract `XC2-package-dist-0.3.6.zip` into a new empty folder, run `xc2-launcher.exe`, select your own retail 3.0.1 dump, and click **Set up**.
- **From `v0.2.x`**: A clean install is recommended; use **Play → Import saves** to bring over your saves.

---

## Known issues

- **NVIDIA `frames_in_flight = 2` default** — `v0.3.6` defaults NVIDIA GPUs to `frames_in_flight = 2` via `present_timeline` ([#194](https://github.com/weile10000/xc2-ns2-recomp/pull/194)). If you experience instability or high-fps (`>120 fps`) load-save races on your NVIDIA setup, set `[gfx] frames_in_flight = 1` in `nxrt.ini`.
- **NVIDIA DLSS black lines** ([#74](https://github.com/weile10000/xc2-ns2-recomp/issues/74)) — caused by NVIDIA App's DLSS model override; clear the override for this executable.
- **90 / 120 fps is experimental** ([#85](https://github.com/weile10000/xc2-ns2-recomp/issues/85)) — 60 fps (with or without frame generation) remains the primary tested target.
- **Supported platforms** — native **Windows 11 x64** is the primary target; **Windows 10 x64** and **Linux / SteamOS (Proton / Wine)** are best-effort.

---

## Credits & legal notice

- **Community** — thank you to everyone submitting PRs, crash reports, logs, and retests.
- **Upstream & references** — **[nxrecomp](https://github.com/drakolordx7/nxrecomp)**, `Goldoire/fefw-recomp` *(upstream removed; vendored fork kept in `third_party/fefw-recomp/`)*, **Ryujinx** (MIT), **[@capibawa](https://github.com/capibawa)** (`nxnative`), **[AksharDP/xc2-recomp](https://github.com/AksharDP/xc2-recomp)**, **[Lichii](https://github.com/zortos293/Lichii)**. Third-party libraries keep their own licences — see `licenses/` and `THIRD_PARTY_NOTICES.md`.
- **Licence** — **GPL-3.0-or-later**. Nothing here grants any rights to Nintendo's game code or assets.
- **Legal** — an independent, non-commercial fan project. Not affiliated with, sponsored by, or endorsed by Nintendo or MONOLITH SOFT. *Xenoblade Chronicles*, *Xenoblade Chronicles 2*, *Nintendo Switch* and *Nintendo Switch 2* are trademarks of Nintendo.

---

# XC2 NS2 重编译 v0.3.6

> **始于热爱，请支持正版，为了《异度神剑》系列的未来。**

## 我该下哪个文件？

| 文件 | 是什么 | 需要吗 |
|---|---|---|
| `XC2-package-dist-0.3.6.zip` | 完整玩家包：`0.3.6` 启动器、新版 `xc2_rt.dll`、`xc2_setup.py` 与完整工具链 | **要** —— 全新安装、手动覆盖升级，或 `v0.2.2+` 启动器内一键更新 |
| `xc2-launcher-0.3.6-src.zip` | 启动器源码 | 不用 |

*（精确 SHA-256 校验值见发布页的 `SHA256SUMS.txt`。）*

---

## 社区贡献（PR）

感谢 **@gettbitgirl** 在 `v0.3.5` 之后连续提交三项高质量 PR，大幅提升了 NVN 回放性能、显存镜像回收效率与启动器原生更新体验：

- **NVN 查询回写合批、Clock-Sweep 池镜像回收与 NVIDIA `present_timeline` 帧并发优化**（[#194](https://github.com/weile10000/xc2-ns2-recomp/pull/194)，感谢 **@gettbitgirl**）  
  将查询拷贝与重置合批到渲染通道之外执行（`report_from_query` / `nvn_replay`），将池镜像全表扫描淘汰替换为有界 Clock-Sweep 回收（实测扫页量下降约 86%、消除约 45 MiB 活跃页误逐重传尖峰），并加入 `present_timeline` 同步使 NVIDIA 显卡默认启用 `frames_in_flight = 2`（如遇个别环境异常，可在 `nxrt.ini` 中改回 `[gfx] frames_in_flight = 1`）。
- **NVN 回放、导入派发与 libc HLE CPU 开销削减**（[#192](https://github.com/weile10000/xc2-ns2-recomp/pull/192)，感谢 **@gettbitgirl**）  
  为命令缓冲缓存动态状态与跨 RenderPass 管线 / set-0 绑定、将 Program Layout 缓存扩容至 1024、合并导入表查找为 `import_resolve_named`，并为 `memset` / `memcpy` / `memmove` / `memcmp` / `strlen` 安装原生宿主机 HLE 加速。
- **启动器改用原生 Rust HTTP 与 ZIP 实现下载解压**（[#191](https://github.com/weile10000/xc2-ns2-recomp/pull/191)，感谢 **@gettbitgirl**）  
  使用 Rust 原生 `ureq` 与 ZIP 库取代对外部 `curl.exe` 和 `tar.exe` 的调用，覆盖版本更新、Streamline 组件下载与 Mod 导入流程。

---

## 性能与显存管理

- **流式纹理专用 VMA 显存池**（`[gfx] vma_tex_pool`）：将流式只读采样贴图放入独立的 64 MiB 块 `VmaPool`，减少换区时对渲染目标显存的碎片化影响（尤其利好 6–8 GB 显存显卡）。
- **中等纹理提前准备与通道外预上传默认开启**（`[nvn] tex_prep_early_kb = 64`、`[nvn] tex_preupload = true`）：64 KiB 及以上纹理在注册时即准备，并在提交起始阶段于渲染通道外预上传，显著降低进城及过场切换卡顿（两项开关均可在 `nxrt.ini` 中手动覆写）。

---

## 画面、玩法与播片修复

- **高分辨率六边形散景 DoF 点阵与膨胀修复**（[#195](https://github.com/weile10000/xc2-ns2-recomp/issues/195)）：按渲染分辨率缩放可分离六边形模糊步长，消除高分辨率下的点阵伪影与散景光斑过大问题。
- **领队切换模式下光 / 焰形态同步与异刃列表修复**（[#181](https://github.com/weile10000/xc2-ns2-recomp/issues/181)）：在开启 `[xc2] party_switch` 切换异刃时同步更新莱克斯的当前光/焰形态，修复切换后异刃列表消失的问题。
- **手动曝光锁定标志残留修复**（[#185](https://github.com/weile10000/xc2-ns2-recomp/issues/185)）：仅在游戏仍处于主动锁曝光期间（如《Tiger! Tiger!》小游戏内）保留手动曝光标志，修复传送回室外后画面持续过曝的问题。
- **按键提示风格持久化与播片状态重置修复**（[#182](https://github.com/weile10000/xc2-ns2-recomp/issues/182)、[#179](https://github.com/weile10000/xc2-ns2-recomp/issues/179)）：修复 `G::key_labels` 越界覆盖导致启动后按键风格复位的问题；修复音频帧全部被播放器持有时电影结束标志丢失、补齐 `Flush` 解码队列重建，并明确标注 `[media] movies = skip` 仅作诊断开关。

---

## 安装、启动器与语音字幕包

- **含中文/日文/非 ASCII 路径安装链接失败修复**（[#154](https://github.com/weile10000/xc2-ns2-recomp/issues/154)）：将 `objects.rsp` 以 UTF-8 编码写入，解决安装目录含非 ASCII 字符时 `zig` 链接报错的问题。
- **安装前修改设置保留默认画质基准**：首次配置完成前在启动器设置页修改选项时，现会基于 `render_quality = native` 与 `lock_render_size = 1` 等默认基准创建 `nxrt.ini`，避免生成缺少默认超分/锁分辨率项的空配置。
- **语音字幕长句自动换行与字幕包元数据展示**：战斗字幕卡片与底部字幕栏现按 `[xc2] voice_max_lines`（默认 3 行）自动换行而非在 56 字符处截断，并在 `voice_density = full` 下对战斗喊声做分角色限频；启动器优先读取字幕包的 `meta.display_name` 并将语言变体排在对应主语言旁。

---

## 安装与升级

- **从 `v0.3.x` 升级（推荐）**：启动器内 **关于 → 立即检查 → 安装更新**（或直接用 `XC2-package-dist-0.3.6.zip` 覆盖解压到原目录）。存档、`save_backups/`、Mod、`nxrt.ini` 与着色器缓存均会保留；若需要补跑更新步骤，**「游玩」** 按钮会提示 **「完成升级」**。
- **全新安装**：将 `XC2-package-dist-0.3.6.zip` 解压到新的空文件夹，运行 `xc2-launcher.exe`，选择你自己的 3.0.1 正版镜像后点击 **「开始配置」**。
- **从 `v0.2.x` 升级**：建议全新安装，再通过 **游玩 → 导入存档** 迁移进度。

---

## 已知问题

- **NVIDIA 默认 `frames_in_flight = 2`** —— `v0.3.6` 借助 `present_timeline` 在 N 卡上默认启用 `frames_in_flight = 2`（[#194](https://github.com/weile10000/xc2-ns2-recomp/pull/194)）；若在特定驱动或高帧率（`>120 fps`）频繁读档下遇到异常，可在 `nxrt.ini` 中手动设回 `[gfx] frames_in_flight = 1`。
- **NVIDIA DLSS 黑线**（[#74](https://github.com/weile10000/xc2-ns2-recomp/issues/74)）——由 NVIDIA App 的 DLSS 模型覆盖引起，请为本程序清除覆盖设置。
- **90 / 120 fps 仍为实验性支持**（[#85](https://github.com/weile10000/xc2-ns2-recomp/issues/85)）——60 fps（含/不含帧生成）仍是主要测试与推荐档位。
- **支持平台**——以原生 **Windows 11 x64** 为主要目标，**Windows 10 x64** 与 **Linux / SteamOS（Proton / Wine）** 为尽力支持。

---

## 致谢与法律声明

- **社区**——感谢所有提交 PR、日志、报错与复测反馈的玩家和开发者。
- **上游与参考项目**——**[nxrecomp](https://github.com/drakolordx7/nxrecomp)**、`Goldoire/fefw-recomp` *（原仓库已下线，派生副本保留于 `third_party/fefw-recomp/`）*、**Ryujinx**（MIT）、**[@capibawa](https://github.com/capibawa)**（`nxnative`）、**[AksharDP/xc2-recomp](https://github.com/AksharDP/xc2-recomp)**、**[Lichii](https://github.com/zortos293/Lichii)**。第三方库保留各自许可证，详见 `licenses/` 与 `THIRD_PARTY_NOTICES.md`。
- **许可证**——**GPL-3.0-or-later**。本项目不授予任何任天堂游戏代码或资源的权利。
- **法律声明**——本项目为独立的非商业同人技术项目，与任天堂或 MONOLITH SOFT 无任何关联、赞助或背书关系。*Xenoblade Chronicles*、*Xenoblade Chronicles 2*、*Nintendo Switch* 与 *Nintendo Switch 2* 为任天堂商标。
