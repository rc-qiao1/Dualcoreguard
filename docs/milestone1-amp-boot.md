# 小里程碑 1：三核 Linux + 一核裸机，第一次同框

日期：2026-12-11
硬件：讯为 iTOP-3568（RK3568，4+32）
目标：把出厂 Android 烧成 AMP 双系统（3Linux + 1HAL），验证 CPU3 已被裸机占用。

## 过程

1. Ubuntu 18.04 VM（4 线程 / 8GB）中解包 AMP SDK `rk356x_amp`，内核 4.19.232。
2. `./build.sh all` 全编译成功，自编译 `rockdev/update.img` 128M，
   SHA256 `e139ba9fd783f7a2ce2e403c5b2276f3d84bcf33b1171cbb1f1f85294ec996cf`（2026-12-11 15:11 生成，默认 3Linux+1HAL 配置）。
3. 先烧商家提供的 HAL 现成镜像（update.img，127MB）隔离变量：
   RKDevTool 整体升级，拨码开关向下切 OTG，音量+ 进 Loader，下载固件成功。
4. 商家串口线 + MobaXterm 串口终端进入 Linux root shell 取证。

## 证据

- `/proc/cpuinfo` 只有 processor 0、1、2，Hardware: Rockchip RK3568 EVB1 DDR4 V10 Board
- `nproc` 输出 3
- `uname -a`：Linux rk356x 4.19.232 #1 SMP Wed May 15 10:29:17 CST 2024 aarch64 GNU/Linux
- `/sys/rk_amp/boot_cpu` 接口存在
- `echo status 0x300 > /sys/rk_amp/boot_cpu` 后 dmesg：
  `cpu[300] amp: cpu is on (2)` / `cpu[300] status(1) is on`，CPU3 裸核在运行
- `/proc/cmdline`：console=ttyFIQ0，earlycon=uart8250,mmio32,0xfe660000，
  root=PARTUUID=614e0000-0000，fwver spl-v1.13 / bl31-v1.44 / uboot 2024-05-15
- 板子 LED 与终端已拍照留证

## 说明

- 本次烧的是商家镜像，证明烧写流程与双系统启动；自编译镜像待下一步烧写验证 SDK 构建链。
- 只查了 boot_cpu 的 status，未试 on/off（单核复位语义待阶段 0 审计）。
- HAL 侧串口（uart4）打印待 CH340 到货后双串口同屏验证（小里程碑 2）。
- dmesg 中 PCIe Link Fail 为未接 PCIe 设备时的正常现象。

## 下一步

烧自编译镜像验证 → 复现 HAL 例程（GPIO LED / PWM / UART9 / SPI0）→ 13 项 SDK 审计 → IPC 路线决策。
