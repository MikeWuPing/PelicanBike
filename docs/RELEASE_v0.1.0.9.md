# PelicanBike v0.1.0.9

原生 x64 UEFI Shell 卡通鹈鹕骑自行车动画应用 —— 纯 C、GOP 双缓冲、自研抗锯齿矢量光栅器，不依赖 LVGL / 外部图形库 / 图片资源。

## 下载

- **`PelicanBike.efi`**（本 Release 附件，约 410 KB，x64 UEFI Application）

## 直接运行

1. 把 `PelicanBike.efi` 复制到 FAT32 U 盘（任意目录）。
2. 目标机器/虚拟机从 UEFI 启动，进入 UEFI Shell。
3. 执行：

```text
fs0:
PelicanBike.efi
```

可选参数 `-m WxH` 强制 GOP 模式（默认优先 1280x720）：

```text
PelicanBike.efi -m 1280x720
PelicanBike.efi -m 1024x600
PelicanBike.efi -m 800x480
```

## 按键

| 按键 | 功能 |
|---|---|
| `ESC` / `Q` | 退出并恢复原 GOP 模式 |
| `Space` | 暂停 / 继续 |
| `+` / `=` | 加速（每次 +25%，上限 200%） |
| `-` / `_` | 减速（每次 -25%，下限 25%） |
| `R` | 复位时间与速度 |
| `H` | 显示 / 隐藏底部按键提示 |

## 特性

- 7 层视差背景：云、远山、近山、中景树屋、近草、路面标线、前景草丛。
- 车轮绕轴心同步旋转，双腿 IK 与踏板严格同步，身体起伏、头/翅/围巾惯性、链条流动、扬尘与阴影。
- 30 fps 上限（WHPX / 真机），自适应 GOP 模式与像素格式，退出恢复原模式。
- 版本水印 `v0.1.0.9` 同时输出到串口并绘制在画面左上角。

## 验证环境

- QEMU 10.2 + OVMF（WHPX）：1280x720 @ 30 fps
- QEMU + TCG：800x480 约 20 fps
- 完整源码、构建脚本、双语 README 与试玩 GIF：<https://github.com/MikeWuPing/PelicanBike>

## English

Native x64 UEFI Shell app rendering the cartoon pelican-on-a-bicycle scene in pure C (GOP double buffering, custom anti-aliased vector rasterizer, no external graphics libraries). Download `PelicanBike.efi`, copy it to a FAT32 USB stick, run `PelicanBike.efi` from the UEFI Shell. Optional `-m WxH` forces a GOP mode. Controls: ESC/Q quit, Space pause, +/- speed, R reset, H toggle help. Tested at 1280x720 @ 30 fps under QEMU + WHPX.
