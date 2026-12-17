# PelicanBike

**UEFI 鹈鹕骑自行车 · Cartoon Pelican Riding a Bicycle — native x64 UEFI Shell application**

![PelicanBike UEFI 实机演示](docs/screenshots/uefi_play.gif)

> 上面这段 GIF 是在 QEMU + OVMF 里运行真实 UEFI 应用、通过 QMP 注入按键操作后逐帧抓取并合成的实机演示：隐藏提示 → 加速到 150% → 暂停 → 恢复 → 复位 → 显示提示。
>
> The GIF above was captured frame-by-frame from the real UEFI application running under QEMU + OVMF while a scripted QMP keyboard session played with it (hide help → speed up to 150% → pause → resume → reset → show help).

---

## 中文

### 简介

把 `index.html` 里的 SVG + CSS 卡通鹈鹕骑车动画，用**纯 C** 移植成一个原生 x64 UEFI Shell 应用：GOP 双缓冲、自研抗锯齿矢量光栅器、预渲染视差瓦片、逐帧骨骼与踩踏动画。不依赖 LVGL、外部图形库、JS 或任何图片/字体资源，整个应用只有一个约 410 KB 的 `.efi`。

- 仓库地址：<https://github.com/MikeWuPing/PelicanBike>
- 直接下载可运行 EFI：[Releases · v0.1.0.9](https://github.com/MikeWuPing/PelicanBike/releases/tag/v0.1.0.9)（附件 `PelicanBike.efi`，约 410 KB）
- 许可证：MIT

![1280x720 实机截图](docs/screenshots/uefi_1280x720_a.png)

### 功能特性

- 卡通鹈鹕：白色/浅黄身体、橙黄大嘴与喉囊、红围巾、头羽、双翅、双腿与蹼足，坐在坐垫上。
- 完整自行车：车架、前叉、弯把、坐垫、牙盘、飞轮、链条、曲柄、踏板、前后车轮（12 根辐条 + 胎纹 + 反光片）。
- 动画与原始 HTML 同源、同节奏：
  - 车轮绕轴心顺时针 1.0 s/圈，前后同步；
  - 踏板/曲柄 1.5 s/圈，左右相差 180°；
  - 双腿用两段骨骼 IK 实时求解，脚与踏板同组，不脱节；
  - 身体随踩踏上下起伏 4 个场景单位，头、双翅、围巾带相位滞后惯性；
  - 云、远山、近山、中景树屋、近草、路面标线、前景草丛共 7 层视差向左移动；
  - 路面标线速度 = 轮周长 / 1 s，与车轮纯滚动一致；链条亮节沿牙盘/飞轮节圆流动；
  - 后轮扬尘、地面柔和阴影、太阳光线旋转与日晕呼吸。
- 键盘交互：退出、暂停、调速、复位、隐藏提示。
- 版本水印：`APP_VERSION` 同时输出到串口并绘制在画面左上角。
- GOP 模式自适应：默认优先 16:9 的 `1280x720`，按列表回退并自动居中；`-m WxH` 可强制指定。

### 操作按键

| 按键 | 功能 |
|---|---|
| `ESC` / `Q` | 退出应用，恢复原 GOP 模式 |
| `Space` | 暂停 / 继续（顶部显示 `PAUSED  SPEED NNN%  -  SPACE TO RESUME`） |
| `+` / `=` | 加速（+25%，上限 200%，右上角显示 `SPEED NNN%`） |
| `-` / `_` | 减速（-25%，下限 25%） |
| `R` | 动画时间归零、速度恢复 100%、取消暂停 |
| `H` | 显示 / 隐藏底部按键提示（版本水印始终保留） |

### 构建

环境：EDK2 位于 `D:\Work\Code\edk2`，VS2019 Professional + Windows SDK 10.0.19041.0 已安装，QEMU 位于 `C:\Program Files\qemu`。无需重复安装。

```powershell
cd D:\Work\Code\PelicanBike
powershell -ExecutionPolicy Bypass -File tools\Build-Pelican.ps1
```

脚本会：

1. 运行 `tools/gen_art.py`，从 `docs/reference/index.html` 重新生成 `ArtData.c/.h`；
2. `VERSION.txt` 的 `BUILD` +1，生成 `Version.h`（版本串形如 `v0.1.0.9`）；
3. 清掉模块输出后调用 `edksetup.bat` + `build -p PelicanBikePkg/PelicanBikePkg.dsc -a X64 -t VS2019 -b DEBUG`；
4. 生成 `qemu_disk/` 与 `qemu_disk.img`，写入 `expected_version.txt`，并复制到 `dist\PelicanBike.efi`。

产物：

- `dist\PelicanBike.efi`（约 410 KB）
- `D:\Work\Code\edk2\Build\PelicanBikePkg\DEBUG_VS2019\X64\PelicanBike.efi`

### 运行

#### QEMU 无头自动化（推荐）

```powershell
# 默认 WHPX 加速，1280x720，QMP 截屏 + 串口版本断言
powershell -ExecutionPolicy Bypass -File tools\Run-PelicanQemu.ps1 -Script tools\test_full.txt

# 没有 WHPX 时退回 TCG（建议同时用 -m 800x480，约 20 fps）
powershell -ExecutionPolicy Bypass -File tools\Run-PelicanQemu.ps1 -Accel tcg -Script tools\test_basic.txt

# 打开 SDL 窗口人工观看（OVMF 自动启动）
powershell -ExecutionPolicy Bypass -File tools\Run-PelicanQemu.ps1 -Interactive

# 录制一段“试玩”GIF：隐藏提示、加速、暂停、恢复、复位、显示提示
python tools\record_play_gif.py --interval 0.05
```

`Run-PelicanQemu.ps1` 先检查 `qemu_disk\pelicanbike.efi` 和 `expected_version.txt` 存在，启动 OVMF（内置 UEFI Shell，执行 `startup.nsh`），通过 QMP 截屏/注入按键，最后用 `Check-Version.ps1` 断言串口 `APP_VERSION=` 与预期一致且没有 `[Pelican] ERROR`。

#### 真机 / 其他虚拟机

把 `dist\PelicanBike.efi` 放到 FAT32 U 盘，在 UEFI Shell 中执行：

```text
fs0:
PelicanBike.efi
```

可选参数 `-m WxH` 强制 GOP 模式：

```text
PelicanBike.efi -m 1280x720
PelicanBike.efi -m 1024x600
PelicanBike.efi -m 800x480
```

默认模式优先级：`1280x720 → 1024x600 → 960x640 → 800x480 → 1024x768 → 800x600 → 640x480 → 1280x800`，自动按 16:9 居中（多余区域填深色边）。退出时恢复原 GOP 模式并释放内存。

### 渲染与动画实现

#### 1. 显示列表

`tools/gen_art.py` 直接解析 `docs/reference/index.html` 的 SVG：

- 路径 `M/L/H/V/C/S/Q/T/Z` 自适应细分（容差 0.14 场景单位）；
- 圆、椭圆、圆角矩形离散为多边形；`transform` 链（translate/scale/rotate）烘焙进坐标；
- `<use>` 展开为普通图元，虚线（胎纹、牙盘齿、飞轮齿）按弧长切成独立短描边；
- `objectBoundingBox` 渐变换算成局部坐标的线性/径向渐变；
- 身体 `clip-path="url(#bodyClip)"` 在导出时用 Sutherland–Hodgman 裁剪，运行期无需裁剪栈；
- 链条两条弧线路径不进入显示列表，由 C 代码按牙盘 r=27、飞轮 r=18 实时构建并绘制流动亮节。

最终生成 161 个画笔、581 条命令、8039 个点、25 个列表（基础天空、路面、太阳、7 个瓦片、车轮、车手各部件）。`ArtData.c` 完全自动生成，不手改。

#### 2. 光栅器（Gfx.c）

- 画布为 `0xAARRGGBB`；场景缓冲不透明，瓦片缓冲使用直通 alpha（straight alpha）。
- 扫描线填充：4 条子扫描线 + 水平分数覆盖；nonzero 环绕，可直接把「圆角连接 + 端帽圆」的描边拆成四边形与圆并一次填充。
- 描边仅在转角 > 约 25° 时补圆盘连接，平滑曲线不补，显著减少边数。
- 线性/径向渐变逐像素求值，支持 1–4 个色标与透明度。
- 无 `libm`：自带 `GfxSin/GfxCos/GfxAtan2/GfxSqrt/GfxFloor` 多项式实现；MSVC 浮点所需的 `_fltused` 在 `Gfx.c` 中定义。

#### 3. 背景瓦片与视差

启动时把 7 个背景瓦片一次性光栅化到 ARGB 缓存，之后每帧只做位移 blit：

| 瓦片 | 场景宽度 | 速度（场景单位/秒） | 周期 |
|---|---:|---:|---:|
| 云朵 | 1400 | 17.5 | 80 s |
| 远山 | 1200 | 30 | 40 s |
| 近山 | 1200 | 46.15 | 26 s |
| 中景树/小屋/草地 | 1200 | 130 | ≈9.23 s |
| 近处草带/花 | 600 | 300 | 2 s |
| 路面标线/斑点 | 552.9203 | 552.9203 | 1 s（= 2π×88，与车轮纯滚动一致） |
| 前景草丛/花 | 700 | 700 | 1 s |

天空渐变、日晕、路面基底与路缘石预渲染成两块不透明缓存（`BaseBuf`、`RoadBuf`），每帧整块拷贝。太阳光线、日核、阴影、扬尘、链条、车手和 HUD 逐帧矢量绘制。

#### 4. 车手动画（Anim.c + Pelican.c）

- `θ = 2π·t / 1.5`；车轮角 `360°·t`；身体 `bob = -2·(1 - cos 2θ)`。
- 踏板：`BB + (±36·cosθ, ±36·sinθ)`；踝点 = 踏板 + `(0,-20)`。
- 双腿：大腿 112、小腿 118，余弦定理求膝，`GfxAtan2` 得大腿/小腿角度，膝盖始终朝前。
- 头部、双翅、围巾：`A1·sin(2θ-φ1) + A2·sin(θ-φ2)`，与 CSS 关键帧同公式。
- 全部部件共享每帧算出的 21 个仿射槽（`Xfs[XF_*]`），场景单位经统一缩放 `Scale = SceneW/1200` 映射到像素。

#### 5. 主循环（Main.c）

- 枚举 GOP 模式并挑选 16:9 友好模式；`PixelBgr888` 直接拷贝，`PixelRgb888` 移位，`PixelBitMask` 按掩码打包，`PixelBltOnly` 明确报错。
- 时间基准：启动时用 `gBS->Stall(100ms)` 标定 TSC，逐帧 `dt = ΔTSC / TscPerSec`，上限 0.25 s；动画时间按 `dt × Speed` 累加，帧率变化不影响动画速度。
- 30 fps 上限：渲染快于 33.3 ms 时用 `Stall` 补齐；慢于上限时连续渲染。
- 每秒输出 `stats frames=… fps=… anim_ms=… speed=… paused=…` 到串口，便于验证。

### 验证与性能

最终验证版本 **`v0.1.0.9`**（`expected_version.txt`、串口 `APP_VERSION=` 与画面水印一致）。

#### 串口日志摘录（WHPX，默认 1280×720，`tools/test_full.txt`）

```text
APP_VERSION=v0.1.0.9
[Pelican] GOP active: 1280x720 stride=1280 fmt=1 mode=10
[Pelican] scene=1280x720 at (0,0) scale=1067/1000
[Pelican] PELICANREADY version=v0.1.0.9 scene=1280x720 gop=1280x720
[Pelican] stats frames=31 fps=31 anim_ms=1000 speed=100 paused=0
[Pelican] stats frames=61 fps=30 anim_ms=2000 speed=100 paused=0
[Pelican] stats frames=91 fps=30 anim_ms=2501 speed=100 paused=1
[Pelican] key space paused=0
[Pelican] key plus speed=125
[Pelican] key minus speed=100
[Pelican] key minus speed=75
[Pelican] key reset anim=0 speed=100
[Pelican] key help show=0
[Pelican] key quit scan=0x17 uni=0x0
[Pelican] PELICAN_EXIT frames=174 anim_ms=633
[Pelican] GOP mode restored to 0
```

完整日志见 `docs/screenshots/final_serial.log`；试玩 GIF 的逐帧时间戳与按键记录见 `docs/screenshots/uefi_play_manifest.json`。

#### 性能

| 环境 | GOP 模式 | 场景分辨率 | 帧率 |
|---|---|---|---:|
| QEMU + WHPX（默认） | 1280×720 | 1280×720 | 30 fps（达到上限） |
| QEMU + WHPX | 1024×600 | 1024×576 | 30 fps（达到上限） |
| QEMU + TCG（无硬件加速） | 800×480 | 800×450 | 约 20–21 fps |
| QEMU + TCG | 1024×600 | 1024×576 | 约 8–13 fps |

#### 已覆盖的验证项

- `test_basic.txt`：自动启动、就绪门控、连续三帧截屏（背景/腿部/车轮推进）。
- `test_full.txt`：隐藏提示、连续 4 帧动画、暂停（`anim_ms` 冻结）、恢复、`+`/`-` 调速、`R` 复位、`H` 切换提示、`ESC` 退出、GOP 模式恢复。
- `test_mode720.txt` / `test_mode800.txt`：`-m 1280x720` 与 `-m 800x480` 模式覆盖。
- `record_play_gif.py`：QMP 自动“试玩”并录制 178 帧，合成 `docs/screenshots/uefi_play.gif`（720×405，20 fps，128 色，约 7 MB）。
- 每次运行均由 `Check-Version.ps1` 校验串口版本并检查无 `[Pelican] ERROR`。

### 目录结构

```text
PelicanBike/
├── PelicanBikePkg/
│   ├── PelicanBikePkg.dsc / .dec
│   ├── Application/PelicanBike/
│   │   ├── Main.c        GOP 模式选择、像素格式转换、Blt、按键、TSC 计时、HUD 版本
│   │   ├── Gfx.c / .h    抗锯齿扫描线光栅器（nonzero 环绕、圆头描边、渐变、ARGB 瓦片）
│   │   ├── Anim.c / .h   动画状态（踩踏角度、IK、起伏、惯性、链条、扬尘）
│   │   ├── Pelican.c/.h  瓦片缓存、视差合成、车手绘制、链条、阴影、HUD
│   │   ├── ArtData.c/.h  由 SVG 自动生成的显示列表（点、画笔、命令、瓦片元数据）
│   │   ├── Font8x8.c/.h  8x8 ASCII 点阵字体
│   │   └── PelicanBike.inf
│   └── Library/FixedDebugPrintErrorLevelLib/   串口日志常开
├── tools/
│   ├── gen_art.py        SVG → C 显示列表编译器
│   ├── Build-Pelican.ps1 版本号 +1、EDK2 构建、FAT 盘镜像、dist 输出
│   ├── Run-PelicanQemu.ps1 QEMU/OVMF 无头运行 + QMP 截屏 + 版本断言
│   ├── record_play_gif.py  QMP 自动试玩 + 逐帧录制
│   ├── qmp_drive.py      QMP 截屏 / sendkey 注入
│   └── Check-Version.ps1 串口版本与错误断言
├── firmware/             验证用 OVMF_CODE.fd / OVMF_VARS.fd + Shell.efi（BOOTX64.EFI）
├── docs/reference/       原始 HTML（ArtData 的生成来源）
├── docs/screenshots/     QEMU 实拍截图、试玩 GIF、串口日志
├── docs/covers/          推广题图（知乎 1200×675、微信 1080×460、微信方形 500×500）
├── dist/PelicanBike.efi  可直接拷贝运行的 EFI 应用
├── LICENSE               MIT
└── VERSION.txt           主版本 + 构建号
```

### 与 HTML 版本的差异

- UEFI 版没有 CSS；所有关键帧公式直接写进 `Anim.c`，动画时序与 HTML 完全一致。
- 浏览器里的 CSS 模糊（地面阴影）用径向渐变椭圆近似；半透明高光/阴影按相同的 RGBA 绘制。
- 新增了版本水印、按键提示、暂停、调速 HUD（ASCII 8×8 字体），以及 `-m` 模式参数和退出时恢复 GOP 模式。
- `docs/reference/index.html` 是原始网页版并作为 SVG 源；修改它后重新运行 `gen_art.py` 即可同步到 C 显示列表。

---

## English

### Overview

PelicanBike is a native x64 UEFI Shell application that renders the cartoon pelican-on-a-bicycle scene from the original HTML/SVG/CSS animation entirely in **pure C**: GOP double buffering, a self-contained anti-aliased vector rasterizer, pre-rendered parallax tiles and per-frame skeletal/pedaling animation. No LVGL, no external graphics library, no JavaScript, no image or font assets — just one ~410 KB `.efi`.

- Repository: <https://github.com/MikeWuPing/PelicanBike>
- Prebuilt EFI download: [Releases · v0.1.0.9](https://github.com/MikeWuPing/PelicanBike/releases/tag/v0.1.0.9) (`PelicanBike.efi`, ~410 KB)
- License: MIT

![UEFI 1280x720 screenshot](docs/screenshots/uefi_1280x720_a.png)

### Highlights

- Cartoon pelican: white/light-yellow body, big orange beak and throat pouch, red scarf, head crest, both wings, legs and webbed feet, seated on the saddle.
- Complete bicycle: frame, fork, swept handlebar, saddle, chainring, sprocket, chain, cranks, pedals, front/rear wheels (12 spokes + tread dashes + reflectors).
- Same timing and formulas as the original HTML animation:
  - wheels spin clockwise around their hubs at 1.0 s/rev, both in sync;
  - pedals/cranks rotate at 1.5 s/rev, 180° apart;
  - two-bone IK for both legs; each foot lives in the pedal's local frame, so it never separates;
  - body bobs 4 scene units with cadence; head, wings and scarf follow with phase-lagged inertia;
  - 7 parallax layers move left: clouds, far hills, near hills, mid-ground trees/cottage, near grass, road markings, foreground grass;
  - road markings travel at wheel circumference per second — pure rolling; chain links flow around the chainring/sprocket pitch circles;
  - dust puffs behind the rear wheel, soft ground shadow, rotating sun rays and breathing sun halo.
- Keyboard controls: quit, pause, speed up/down, reset, toggle help.
- Version watermark: `APP_VERSION` goes to the serial log and is drawn in the top-left corner.
- Adaptive GOP mode: prefers 16:9 `1280x720`, falls back through a preference list and letterboxes cleanly; `-m WxH` forces a mode.

### Controls

| Key | Action |
|---|---|
| `ESC` / `Q` | Quit and restore the original GOP mode |
| `Space` | Pause / resume (`PAUSED  SPEED NNN%  -  SPACE TO RESUME` banner) |
| `+` / `=` | Speed +25% (max 200%, top-right `SPEED NNN%` badge) |
| `-` / `_` | Speed -25% (min 25%) |
| `R` | Reset animation time, speed 100%, unpause |
| `H` | Toggle the bottom help hint (version badge always stays) |

### Build

Requirements: EDK2 at `D:\Work\Code\edk2`, Visual Studio 2019 Professional + Windows SDK 10.0.19041.0, QEMU at `C:\Program Files\qemu`. Nothing else needs to be installed.

```powershell
cd D:\Work\Code\PelicanBike
powershell -ExecutionPolicy Bypass -File tools\Build-Pelican.ps1
```

The script (1) runs `tools/gen_art.py` to regenerate `ArtData.c/.h` from `docs/reference/index.html`; (2) bumps `BUILD` in `VERSION.txt` and generates `Version.h`; (3) deletes the module output and runs `edksetup.bat` + `build -p PelicanBikePkg/PelicanBikePkg.dsc -a X64 -t VS2019 -b DEBUG`; (4) rebuilds `qemu_disk/`, `qemu_disk.img`, `expected_version.txt` and copies the EFI to `dist\PelicanBike.efi`.

### Run

```powershell
# Headless QEMU with WHPX, 1280x720, QMP screenshots + serial version assertion
powershell -ExecutionPolicy Bypass -File tools\Run-PelicanQemu.ps1 -Script tools\test_full.txt

# Without WHPX: fall back to TCG (use -m 800x480 for ~20 fps)
powershell -ExecutionPolicy Bypass -File tools\Run-PelicanQemu.ps1 -Accel tcg -Script tools\test_basic.txt

# Visible SDL window for manual watching
powershell -ExecutionPolicy Bypass -File tools\Run-PelicanQemu.ps1 -Interactive

# Record a scripted "played" gameplay GIF via QMP
python tools\record_play_gif.py --interval 0.05
```

On real hardware, copy `dist\PelicanBike.efi` to a FAT32 USB stick and run it from the UEFI Shell (`fs0:` then `PelicanBike.efi`). Optional `-m WxH` forces a GOP mode: `PelicanBike.efi -m 1280x720`. Default preference order: `1280x720 → 1024x600 → 960x640 → 800x480 → 1024x768 → 800x600 → 640x480 → 1280x800`, centered at 16:9 with dark letterbox bars. The original GOP mode is restored and all buffers are freed on exit.

### How it works

- **`tools/gen_art.py`** parses the SVG in `docs/reference/index.html` and emits a compact C display list: 161 paints, 581 commands, 8039 points, 25 lists (base sky, road, sun, 7 parallax tiles, wheel art, rider parts). It flattens Bézier paths, resolves `<use>`/transforms, splits dashed circles into arc-length dashes, converts `objectBoundingBox` gradients and clips the belly patch against the convex body outline at export time. The chain loop is built at runtime in C from the r=27 chainring and r=18 sprocket.
- **`Gfx.c/.h`** is a 4-subrow scanline rasterizer with nonzero winding and horizontal fractional coverage. Round-cap strokes are expanded into quads plus join discs (only at turns > ~25°); linear/radial paints are evaluated per pixel; tile canvases use straight alpha. No libm: `GfxSin/GfxCos/GfxAtan2/GfxSqrt/GfxFloor` are self-contained, and `int _fltused = 0x9875;` satisfies MSVC's freestanding float reference.
- **`Pelican.c/.h`** rasterizes the 7 background tiles once at startup into ARGB caches and blits them at the original HTML speeds. Sky+halo and road base/curb are cached as opaque strips. Sun, shadow, dust, chain, rider and HUD are drawn per frame from the display lists with 21 affine slots (`Xfs[XF_*]`).
- **`Anim.c/.h`** computes the exact HTML timing: `θ = 2π·t/1.5`, wheel `360°·t`, body `-2·(1-cos 2θ)`; pedal centers `BB ± 36·(cosθ, sinθ)`, ankle at pedal `+(0,-20)`, thigh 112, shin 118, hips near (500,332) / far (518,329); head/wing/scarf sinusoids use the same amplitudes and phase lags as the CSS keyframes.
- **`Main.c`** selects a GOP mode, handles Bgr888/Rgb888/BitMask formats, presents one full-screen `Blt` per frame, calibrates TSC with `gBS->Stall(100 ms)`, advances animation time by `dt × Speed` (clamped 0.25 s), caps at 30 fps, polls ConIn keys, prints `APP_VERSION=`/`PELICANREADY`/stats to the serial port, and restores the original GOP mode on exit.

### Verification and performance

Tested version: **`v0.1.0.9`** (`expected_version.txt`, serial `APP_VERSION=` and on-screen badge all match).

| Environment | GOP mode | Scene | Frame rate |
|---|---|---|---:|
| QEMU + WHPX (default) | 1280×720 | 1280×720 | 30 fps (capped) |
| QEMU + WHPX | 1024×600 | 1024×576 | 30 fps (capped) |
| QEMU + TCG (no HW accel) | 800×480 | 800×450 | ~20–21 fps |
| QEMU + TCG | 1024×600 | 1024×576 | ~8–13 fps |

The automated QMP tests (`test_basic.txt`, `test_full.txt`, `test_mode720.txt`, `test_mode800.txt`) cover boot, ready gating, multi-frame progression, pause/resume (with `anim_ms` frozen while paused), speed up/down, reset, help toggle, ESC exit and GOP mode restore. `record_play_gif.py` drives a scripted play session and captures 178 frames, assembled into `docs/screenshots/uefi_play.gif` (720×405, 20 fps, 128 colors, ~7 MB). Full serial evidence is in `docs/screenshots/final_serial.log` and `docs/screenshots/uefi_play_manifest.json`.

### Differences from the HTML version

- No CSS in UEFI: the keyframe formulas live in `Anim.c` with identical timing.
- The CSS blur on the ground shadow is approximated by a radial-gradient ellipse; translucent highlights/shadows use the same RGBA values.
- Added a version watermark, ASCII 8×8 HUD for help/pause/speed, the `-m WxH` argument and GOP mode restore on exit.
- `docs/reference/index.html` is the original web version and the SVG source for `gen_art.py`; edit it and re-run the generator to update the C display lists.

### License

MIT © 2026 MikeWuPing
