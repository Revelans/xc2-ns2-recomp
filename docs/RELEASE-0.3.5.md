# XC2 NS2 Recomp v0.3.5

> **Built out of love. Please support the official release and the future of the Xenoblade series.**

## Which file do I download?

| file | what it is | do I need it? |
|---|---|---|
| `XC2-package-dist-0.3.5.zip` | full player package: `0.3.5` launcher, updated `xc2_rt.dll`, `xc2_setup.py`, full toolchain | **yes** — new installs, manual upgrades, or `v0.2.2+` one-click **About → Updates** |
| `xc2-launcher-0.3.5-src.zip` | launcher source code | no |

*(Exact SHA-256 checksums are in `SHA256SUMS.txt` on the release page.)*

---

## From the community

Many thanks to the contributors who submitted PRs for gameplay features, Steam Link integration, and rendering correctness:

- **On-the-fly Driver/Blade leader switching & automatic save backups (Recommended)** ([#135](https://github.com/weile10000/xc2-ns2-recomp/pull/135), by **@Revelans**)  
  Adds field and mid-battle Driver/Blade leader switching (`F6`/`F7`, gamepad `LB+ABXY`, keyboard `[`/`]` and `;`/`'`, plus an `LB`-hold portrait diamond HUD), alongside automatic pre-commit save backups.
  - **Leader-switching gameplay is OFF by default** (`[xc2] party_switch = false`): turn it on live anytime under **`F1 → Gameplay`** (kept off by default so `LB+South` moonjump-style binds are unaffected).
  - **Automatic save backups are ON by default** (`[fs] save_backups = true`): backs up before any save commit changes account or device saves (retains the latest 10 backups plus 1 per day for the last 7 play days; toggle live under **`F1 → Gameplay`**).
  - **Backup location**: **`save_backups\<YYYY-MM-DD_HH-MM-SS>\` next to your `save\` folder** (alongside `save\`, never inside it, with a `HOW TO RESTORE.txt` beside the dated folders — copy a dated folder's contents over `save\` to restore).
- **Direct Steam Link launch on Windows** ([#150](https://github.com/weile10000/xc2-ns2-recomp/pull/150), by **@Dokman**)  
  Lets the launcher start XC2 directly when launched through Steam Link on Windows. Add `xc2-launcher.exe` to Steam as a non-Steam game and set Launch Options to **`--play`** (double dash; or **`--play --safe-mode`** to start without mods) — the launcher auto-minimizes, starts the game immediately, and exits cleanly when the game closes.
- **Ignore secondary offscreen 3D views in `native_res` hooks** ([#170](https://github.com/weile10000/xc2-ns2-recomp/pull/170), by **@gettbitgirl**)  
  Secondary offscreen 3D render targets (such as Poppi's Chapter 2 introduction preview and Blade / Poppiswap menu previews) previously passed through `rt_rebuild` and overwrote `GameViewportInfo` with their preview dimensions, triggering wrong `nvn_present` cropping, unintended letterboxing, and direct-to-swapchain DLSS overrides that blacked out the screen. Guards `set_game_viewport_info` and all `native_res` / DLSS hooks by the engine's own view-slot index (`ctx+0x1d54 == 0` for the main display) and per-view object match rather than fragile resolution thresholds, keeping both sub-720p displays and 4K-scaled offscreen previews working cleanly without blackouts.

---

## Controls, prompts & mouse camera

- **Keyboard & mouse icons and factory default scheme** ([#134](https://github.com/weile10000/xc2-ns2-recomp/issues/134)): Made keyboard/mouse the factory default prompt scheme with separate menu/field binding contexts, mouse-button confirm/cancel icons, dynamic stick/d-pad/digit labels, mouse-wheel prompts and tap handling, automatic switching to gamepad prompts on pad pickup, and a fix for a per-frame QTE atlas repaint regression (was 9 fps).
- **Merc Assault Special badge** ([#132](https://github.com/weile10000/xc2-ns2-recomp/issues/132)): Redrew the Merc Assault Special prompt badge so it follows the active Switch / Xbox / PlayStation / Keyboard style.
- **Confirm/cancel swap for non-Switch controllers** ([#146](https://github.com/weile10000/xc2-ns2-recomp/issues/146)): Added `[prompts] confirm = south|east` so PlayStation and Xbox pad prompts match East/South confirm preferences.
- **Framerate-independent mouse camera** ([#69](https://github.com/weile10000/xc2-ns2-recomp/issues/69)): Normalized mouse camera turn speed against the running frame clock so sensitivity stays consistent at 30, 60, and 120 fps as well as below 30 fps.

---

## Display, rendering & runtime

- **Ultrawide 21:9 minimap alignment fix** ([#169](https://github.com/weile10000/xc2-ns2-recomp/issues/169)): Stopped rescaling already-16:9-space UI sub-viewports/scissors by the ultrawide X factor, fixing the displaced, horizontally squashed minimap terrain and icons in 21:9 (both the corner minimap and L3 expanded map now align cleanly inside the 16:9 UI area).
- **AMD on-demand VAMM chunking re-enabled by default** ([#162](https://github.com/weile10000/xc2-ns2-recomp/issues/162), [#163](https://github.com/weile10000/xc2-ns2-recomp/issues/163)): Raised `kMirrorCaptureOverlap` to 12 MiB so 4K NV12 video buffers stay inside a single mirror chunk and added a read-only SSBO staging fallback, eliminating the 4K AV1 DLC film flicker on RX 6800 XT and re-enabling `pool_chunk_unviewed` automatically for AMD and other non-NVIDIA GPUs.
- **Character hair & skin highlight black slits fix** ([#115](https://github.com/weile10000/xc2-ns2-recomp/issues/115)): Kept rectangular power-of-two LUT render targets (`512x256` toon ramps) at 1× scale so non-integer scaling no longer leaves the rightmost column black.
- **Exposure & auto-exposure fixes** ([#113](https://github.com/weile10000/xc2-ns2-recomp/issues/113), [#149](https://github.com/weile10000/xc2-ns2-recomp/issues/149), [#168](https://github.com/weile10000/xc2-ns2-recomp/issues/168)): Preserved the manual-exposure back-buffer flag across environment updates and added zero-stall readback of 1×1 CPU-accessible color render targets (fixing pitch-black / blown-out auto-exposure on unified-memory targets).
- **Reflex / Anti-Lag crash guard** ([#128](https://github.com/weile10000/xc2-ns2-recomp/issues/128)): Guarded NVIDIA Reflex and AMD Anti-Lag calls against swapchain recreation races and `device_lost`.
- **Shader progress moved to the window title bar** ([#161](https://github.com/weile10000/xc2-ns2-recomp/issues/161)): The bottom-of-screen `Preparing shaders (N left)` notice now defaults off (`[nvn] compile_note = false`), and `[nvn] compile_note_title` (default on) displays progress in the window title bar and restores the game name once finished.
- **Diagnostics & media cleanup**: Removed the false-alarm `eos_unhandled.txt` thread dump on normal film teardown and fixed crash-report install-root resolution across the `app/` + `tools/` layout.

---

## Installing / upgrading

- **From `v0.3.x` (recommended)**: Open the launcher → **About → Check now → Install update** (or extract `XC2-package-dist-0.3.5.zip` over the existing install folder). User data (`save/`, `save_backups/`, `mods/`, `nxrt.ini`, `shader_cache/`) is preserved. If a step needs updating, **Play** will offer **Finish upgrade**.
- **Clean install**: Extract `XC2-package-dist-0.3.5.zip` into a new empty folder, run `xc2-launcher.exe`, select your own retail 3.0.1 dump, and click **Set up**.
- **From `v0.2.x`**: A clean install is recommended; use **Play → Import saves** to bring over your saves.

---

## Known issues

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

# XC2 NS2 重编译 v0.3.5

> **始于热爱，请支持正版，为了《异度神剑》系列的未来。**

## 我该下哪个文件？

| 文件 | 是什么 | 需要吗 |
|---|---|---|
| `XC2-package-dist-0.3.5.zip` | 完整玩家包：`0.3.5` 启动器、新版 `xc2_rt.dll`、`xc2_setup.py` 与完整工具链 | **要** —— 全新安装、手动覆盖升级，或 `v0.2.2+` 启动器内一键更新 |
| `xc2-launcher-0.3.5-src.zip` | 启动器源码 | 不用 |

*（精确 SHA-256 校验值见发布页的 `SHA256SUMS.txt`。）*

---

## 社区贡献（PR）

感谢各位社区贡献者在玩法扩展、串流体验与画面稳定性上提交的高质量 PR：

- **实时切换领队御刃者/异刃与存档自动备份（推荐体验）**（[#135](https://github.com/weile10000/xc2-ns2-recomp/pull/135)，感谢 **@Revelans**）  
  支持在跑图与战斗中实时切换操作领队与主战异刃（`F6`/`F7`、手柄 `LB+ABXY`、键盘 `[`/`]` 与 `;`/`'`，按住 `LB` 可呼出菱形头像面板），同时加入存档前自动备份保护机制。
  - **领队切换玩法默认关闭**（`[xc2] party_switch = false`）：可在游戏内 **`F1 → 玩法（Gameplay）`** 随时实时开启体验（默认关闭是为了避免影响 `LB+南键` 跳跃等常见绑定习惯）。
  - **自动存档备份默认开启**（`[fs] save_backups = true`）：每次游戏写入并变更账号/设备存档前自动备份一次（默认保留最近 10 份，外加最近 7 个游玩日每天 1 份，可在 **`F1 → 玩法（Gameplay）`** 实时开关）。
  - **自动存档备份位置：位于 `save` 文件夹同级目录下的 `save_backups\<YYYY-MM-DD_HH-MM-SS>\`**（与 `save` 文件夹并列存放、不混入 `save` 内；同目录下附带 `HOW TO RESTORE.txt` 说明，需要回档时将对应日期文件夹里的全部内容复制覆盖回 `save` 文件夹即可）。
- **Windows 端 Steam Link 直接启动支持**（[#150](https://github.com/weile10000/xc2-ns2-recomp/pull/150)，感谢 **@Dokman**）  
  支持在 Windows 上通过 Steam Link 串流直接启动游戏。将 `xc2-launcher.exe` 作为非 Steam 游戏添加到 Steam 库后，在快捷方式「启动选项」填写 **`--play`**（注意是**双短横线**；如需无 Mod 安全模式则填 **`--play --safe-mode`**），启动后启动器会自动最小化并直接拉起游戏，游戏正常退出时自动关闭启动器。
- **在 `native_res` 与 DLSS 钩子中精确过滤离屏副视图**（[#170](https://github.com/weile10000/xc2-ns2-recomp/pull/170)，感谢 **@gettbitgirl**）  
  第二章花初登场动画及异刃/花JS 菜单预览等离屏 3D 副视图此前也会经过 `rt_rebuild` 并覆盖主视图的 `GameViewportInfo` 尺寸，进而在 `nvn_present` / `nvn_replay` 中触发错误裁剪、异常黑边及直出 DLSS 覆盖导致画面黑屏。本次改为直接依据引擎自身的视图槽位索引（`ctx+0x1d54 == 0` 主视图）与视图对象指针精准守卫 `set_game_viewport_info` 及全部 `native_res` 钩子，而非依赖脆弱的分辨率阈值，既兼容低于 720p 的显示输出，也确保 4K 缩放后的离屏预览视图不再干扰主画面。

---

## 按键提示与键鼠操控

- **键鼠图标与出厂默认方案**（[#134](https://github.com/weile10000/xc2-ns2-recomp/issues/134)）：将键鼠设为出厂默认提示方案，支持菜单/跑图分场景独立绑定、鼠标确认/取消图标、摇杆/十字键/数字键动态标签、鼠标滚轮提示与单格触发、拿起手柄自动切回手柄提示，以及修复键盘模式下 QTE 图集每帧重绘掉到 9 fps 的问题。
- **佣兵团 Special 徽章随提示风格切换**（[#132](https://github.com/weile10000/xc2-ns2-recomp/issues/132)）：按 Switch / Xbox / PlayStation / 键鼠风格重绘佣兵团必杀徽章，不再写死为 Switch X 图标。
- **非任天堂手柄确认/取消键互换**（[#146](https://github.com/weile10000/xc2-ns2-recomp/issues/146)）：新增 `[prompts] confirm = south|east`，让 PS / Xbox 手柄提示图标与你的确认键习惯一致。
- **鼠标视角灵敏度帧率无关化**（[#69](https://github.com/weile10000/xc2-ns2-recomp/issues/69)）：按实际运行的帧时钟归一化鼠标转向速度，在 30 / 60 / 120 fps 及低于 30 fps 时保持一致手感。

---

## 显示、渲染与运行时修复

- **超宽屏 21:9 小地图错位与压扁修复**（[#169](https://github.com/weile10000/xc2-ns2-recomp/issues/169)）：修正了超宽屏重映射时对已在 16:9 空间内的 UI 子视口/裁剪区二次乘以横向缩放因子的问题；21:9 下右上角小地图与 L3 展开地图现已完整居中对齐且保持正圆。
- **AMD 显卡按需 VAMM 分块恢复默认开启 & 4K AV1 影片闪屏修复**（[#162](https://github.com/weile10000/xc2-ns2-recomp/issues/162)、[#163](https://github.com/weile10000/xc2-ns2-recomp/issues/163)）：将镜像捕获重叠区扩至 12 MiB 并补充只读 SSBO 暂存回退，在 RX 6800 XT 上验证 4K AV1 DLC 影片无闪屏后，AMD 等非 NVIDIA 显卡默认恢复自动开启 `pool_chunk_unviewed`。
- **角色头发/皮肤高光黑条修复**（[#115](https://github.com/weile10000/xc2-ns2-recomp/issues/115)）：将矩形 2 的幂次 LUT 渲染目标（如 `512×256` 卡通光照查找表）保持 1× 缩放，消除非整数缩放导致最右列发黑的问题。
- **曝光与自动曝光异常修复**（[#113](https://github.com/weile10000/xc2-ns2-recomp/issues/113)、[#149](https://github.com/weile10000/xc2-ns2-recomp/issues/149)、[#168](https://github.com/weile10000/xc2-ns2-recomp/issues/168)）：环境切换时保留手动曝光后备缓冲标志，并增加 `1×1` CPU 可读颜色渲染目标的无停顿回读，修复全黑或过曝问题。
- **Reflex / Anti-Lag 设备丢失防护**（[#128](https://github.com/weile10000/xc2-ns2-recomp/issues/128)）：在交换链重建与 `device_lost` 期间保护 NVIDIA Reflex 与 AMD Anti-Lag 调用，防止驱动内卡死。
- **着色器准备进度移入窗口标题栏**（[#161](https://github.com/weile10000/xc2-ns2-recomp/issues/161)）：画面底部 `Preparing shaders (N left)` 提示改为默认关闭（`[nvn] compile_note = false`），默认改用 `[nvn] compile_note_title = true` 在窗口标题栏显示队列剩余数并在完成后恢复游戏名称。
- **诊断与媒体清理**：移除影片正常结束（EOS）时误报的 `eos_unhandled.txt` 线程转储；修复崩溃报告工具在 `app/` + `tools/` 安装布局下的根目录解析。

---

## 安装与升级

- **从 `v0.3.x` 升级（推荐）**：启动器内 **关于 → 立即检查 → 安装更新**（或直接用 `XC2-package-dist-0.3.5.zip` 覆盖解压到原目录）。存档、`save_backups/`、Mod、`nxrt.ini` 与着色器缓存均会保留；若需要补跑更新步骤，**「游玩」** 按钮会提示 **「完成升级」**。
- **全新安装**：将 `XC2-package-dist-0.3.5.zip` 解压到新的空文件夹，运行 `xc2-launcher.exe`，选择你自己的 3.0.1 正版镜像后点击 **「开始配置」**。
- **从 `v0.2.x` 升级**：建议全新安装，再通过 **游玩 → 导入存档** 迁移进度。

---

## 已知问题

- **NVIDIA DLSS 黑线**（[#74](https://github.com/weile10000/xc2-ns2-recomp/issues/74)）——由 NVIDIA App 的 DLSS 模型覆盖引起，请为本程序清除覆盖设置。
- **90 / 120 fps 仍为实验性支持**（[#85](https://github.com/weile10000/xc2-ns2-recomp/issues/85)）——60 fps（含/不含帧生成）仍是主要测试与推荐档位。
- **支持平台**——以原生 **Windows 11 x64** 为主要目标，**Windows 10 x64** 与 **Linux / SteamOS（Proton / Wine）** 为尽力支持。

---

## 致谢与法律声明

- **社区**——感谢所有提交 PR、日志、报错与复测反馈的玩家和开发者。
- **上游与参考项目**——**[nxrecomp](https://github.com/drakolordx7/nxrecomp)**、`Goldoire/fefw-recomp` *（原仓库已下线，派生副本保留于 `third_party/fefw-recomp/`）*、**Ryujinx**（MIT）、**[@capibawa](https://github.com/capibawa)**（`nxnative`）、**[AksharDP/xc2-recomp](https://github.com/AksharDP/xc2-recomp)**、**[Lichii](https://github.com/zortos293/Lichii)**。第三方库保留各自许可证，详见 `licenses/` 与 `THIRD_PARTY_NOTICES.md`。
- **许可证**——**GPL-3.0-or-later**。本项目不授予任何任天堂游戏代码或资源的权利。
- **法律声明**——本项目为独立的非商业同人技术项目，与任天堂或 MONOLITH SOFT 无任何关联、赞助或背书关系。*Xenoblade Chronicles*、*Xenoblade Chronicles 2*、*Nintendo Switch* 与 *Nintendo Switch 2* 为任天堂商标。
