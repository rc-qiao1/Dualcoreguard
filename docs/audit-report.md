# DualCoreGuard — Stage 0 审计报告

**项目名称：** 基于 RK3568 AMP 的工业设备舱监测与实时保护终端
**项目代号：** DualCoreGuard
**审计阶段：** Stage 0 — 开发环境、系统基线与 AMP 基础设施确认
**审计日期：** 2026-12-13
**目标硬件：** 讯为 iTOP-RK3568（底板 V2.0），4GB RAM + 32GB eMMC
**目标系统：** Linux 4.19.232
**报告性质：** 阶段性技术审计记录。结论与原始输出放在同一文件；没有留存完整逐行回显的内容明确标为摘要，不以摘要冒充原始日志。

---

## 1. 审计结论总览

| # | 审计项目 | 结论 | 状态 |
|---:|---|---|---|
| 1 | 自编译整机镜像身份 | `update-selfbuild-20261211.img` SHA256 已复核一致 | 通过 |
| 2 | 板端系统启动 | 烧录后正常启动，运行 Linux 4.19.232 | 通过 |
| 3 | 用户空间初始化体系 | 使用 BusyBox init，非 systemd | 已确认 |
| 4 | 根分区空间 | 根分区可用空间约 27.6G（采集时） | 已确认 |
| 5 | Linux CPU 可见性 | 板端 `nproc` 为 3 | 已确认 |
| 6 | AMP CPU 状态 | `/sys/rk_amp/boot_cpu` 只读查询显示 AMP CPU on | 通过 |
| 7 | AMP CPU 控制路径 | `boot_cpu on/off` 经 SMC 请求安全固件执行 AMP CPU 配置 | 已确认 |
| 8 | reserved-memory 布局 | `amp-shmem`、`rpmsg`、`rpmsg-dma`、`mcu` 四区已确认 | 已确认 |
| 9 | Watchdog 设备注册 | `/dev/watchdog` 与 `/dev/watchdog0` 已注册 | 已确认 |
| 10 | SARADC IIO 注册 | `iio:device0` 对应 `fe720000.saradc` | 已确认 |
| 11 | HAL 交叉工具链 | `arm-none-eabi` GNU Arm Embedded Toolchain 10.2.1 | 已确认 |
| 12 | 底板 V2.0 RS485 接口 | RS485 复用 UART7（ttyS7），方向控制 GPIO 为 GPIO0_C6 | 已确认 |
| 13 | RPMsg reserved memory / Host | Linux 识别 RPMsg 区域，Rockchip RPMsg probe 成功 | 通过 |
| 14 | VirtIO / vring | vring0、vring1 初始化，RPMsg Host online | 通过 |
| 15 | 内核 RPMsg 配置 | RPMSG、RPMSG_CHAR、RPMSG_ROCKCHIP、RPMSG_VIRTIO、MAILBOX 已启用 | 通过 |
| 16 | Linux RPMsg endpoint | 未发现 `/dev/rpmsg*`，rpmsg devices 目录为空 | 未建立 |
| 17 | AMP SDK 通信软件基础 | SDK 含 OpenAMP、RPMsg-Lite 库及测试代码 | 具备基础 |
| 18 | RK3568 HAL 主程序接入 | 当前 `main()` 未调用 RPMsg 初始化/测试流程 | 尚未接入 |
| 19 | RPMsg 端到端收发 | 当前证据未证明 Linux 与 AMP 之间消息收发成功 | 未验证 |
| 20 | CPU3 HAL GPIO 执行及基线恢复 | LED9 闪烁验证通过；随后恢复自编译整机镜像 | 通过 |

### 1.1 总体结论

**AMP 硬件运行基础、Linux Host 基础设施及 CPU3 HAL 独立执行能力已得到验证；Linux↔AMP RPMsg 通信链路尚未打通。** IPC 路线正式定版为 RPMsg（Linux 侧 Rockchip RPMsg / VirtIO Host + AMP HAL 侧 RPMsg-Lite），共享内存环降为备选。Stage 0 不宣称 RPMsg 端到端通信已完成。

---

## 2. 自编译整机镜像基线

### 2.1 镜像信息

| 项目 | 内容 |
|---|---|
| 镜像文件 | `update-selfbuild-20261211.img` |
| 仓库相对路径 | `firmware/selfbuild/update-selfbuild-20261211.img`（镜像本身不入 Git，仅本地归档） |
| SHA256 | `E139BA9FD783F7A2CE2E403C5B2276F3D84BCF33B1171CBB1F1F85294EC996CF` |
| 商家镜像 SHA256 | `2F99C48D191D84FBE4FF7016A0BC2B66CAD668400DCA700FEBA0F612ACC63421` |
| 烧录验证日期 | 2026-12-13 |
| 文件哈希验证方式 | PowerShell `Get-FileHash -Algorithm SHA256`，与 VM 原件一致 |

**时间说明：** 内核版本字符串中的构建时间显示为 2026 年 12 月 11 日，来自 VM 构建环境的系统时钟设置。该时间戳与商家镜像（2024-05-15 构建）的差异恰可区分自编译内核；镜像身份以文件 SHA256、烧录后实际启动版本及运行状态交叉确认。

### 2.2 烧录后板端信息

```text
Linux rk356x 4.19.232 #1 SMP Fri Dec 11 14:59:08 CST 2026 aarch64 GNU/Linux
```

`nproc` 输出为 3，`/proc/cpuinfo` 仅见 processor 0/1/2。

### 2.3 AMP CPU 状态

通过只读方式查询 `/sys/rk_amp/boot_cpu`（`echo status 0x300`）：

```text
[   64.171429] cpu[300] amp: cpu is on (2)
[   64.171494] cpu[300] status(1) is on
```

审计期间未执行 `boot_cpu on/off` 控制操作。源码审计（`kernel/drivers/soc/rockchip/rockchip_amp.c`）确认：`status` 经 `sip_smc_get_amp_info` 查询，`off`/`on` 经 `sip_smc_amp_config` 请求安全固件执行，即副核启停由安全固件中介，单核复位语义与副作用尚未闭环，实测开关操作暂不进行。

### 2.4 Reserved-memory 布局

DTS（`rk3568-amp.dtsi`）确认的四个区域：

| 区域 | 起始地址 | 大小 | 说明 |
|---|---|---|---|
| `amp-shmem` | `0x07800000` | 4 MiB | AMP 共享内存区域，no-map |
| `rpmsg` | `0x07C00000` | 4 MiB | RPMsg 通信区域，no-map |
| `rpmsg-dma` | `0x08000000` | 1 MiB | RPMsg DMA 预留内存，shared-dma-pool |
| `mcu` | `0x08200000` | 1 MiB | MCU 相关预留区域，no-map |

注：DTS 定义不证明实际访问与所有权；no-map 不等于已做 cache 同步。HAL 构建参数中 `SHMEM_BASE=0x07800000 / SHMEM_SIZE=0x00400000`、`LINUX_RPMSG_BASE=0x07c00000 / LINUX_RPMSG_SIZE=0x00500000` 与上述布局对应。

---

## 3. 板端系统基线与外设注册

- 用户空间初始化体系：BusyBox init（`/sbin/init -> ../bin/busybox`，PID 1 为 init），非 systemd。后续自启动须走 BusyBox init 脚本机制。
- 根分区：`/dev/root` 总量 28.5G，已用 36.4M，可用约 27.6G（采集时）。
- Watchdog：`/dev/watchdog`、`/dev/watchdog0` 已注册；功能未实测，不宣称硬件看门狗行为。
- SARADC：以 IIO 设备注册，`iio:device0` 对应 `fe720000.saradc`。
- TTY：`/dev/ttyFIQ0` 为 Linux 调试串口控制台；`/dev/ttyS7` 为板载 RS485；`/dev/ttyS8` 物理接口未确认，不使用。
- HAL 交叉工具链：GNU Arm Embedded Toolchain 10.2.1（10-2020-q4-major），`arm-none-eabi`。
- 底板 V2.0（丝印确认，原理图 `iTOP_RK3568_C_MAIN_V20_20260709.pdf`）：板载 RS485 = UART7_M1，方向控制 `RS485_DIR = GPIO0_C6`；UART9_TX/RX_M1 引至排针（J39，TTL 电平）供 v1 Modbus RTU 使用；工作 LED9 = GPIO0_B7，高电平点亮，PWM0 与之复用；USER_LED1 = GPIO3_D2（原理图存在，实物可用性未验证）。

---

## 4. RPMsg 基础设施审计

### 4.1 审计目标

区分三个层次：Linux 内核侧 RPMsg/VirtIO/Mailbox 基础设施是否初始化；AMP SDK 是否具备 OpenAMP/RPMsg-Lite 软件实现；RK3568 HAL 主程序是否实际接入 RPMsg 及端到端通信是否成功。Linux Host 初始化成功不等同于 Linux 与 AMP 已完成消息收发。

DTS 配置：`rpmsg@7c00000`，compatible `rockchip,rk3568-rpmsg`，mailbox 通道 0（rpmsg-rx）/ 3（rpmsg-tx），`rockchip,link-id = <0x03>`，`reg = <0x0 0x7c00000 0x0 0x20000>`。

### 4.2 板端原始输出

#### B1：RPMsg、VirtIO、vring、Mailbox 初始化日志

```bash
dmesg | grep -iE 'rpmsg|virtio|vring|mailbox'
```

```text
[    0.000000] OF: reserved mem: initialized node rpmsg-dma@8000000, compatible id shared-dma-pool
[    0.361407] platform 7c00000.rpmsg: assigned reserved memory node rpmsg-dma@8000000
[    1.464830] rockchip-rpmsg 7c00000.rpmsg: rockchip rpmsg platform probe.
[    1.464876] rockchip-rpmsg 7c00000.rpmsg: assigned reserved memory node rpmsg-dma@8000000
[    1.464888] rockchip-rpmsg 7c00000.rpmsg: rpdev vdev0: vring0 0x7c00000, vring1 0x7c08000
[    1.465554] virtio_rpmsg_bus virtio0: rpmsg host is online
root@rk356x:/#
```

#### B2：内核启动参数（序列号已脱敏）

```bash
cat /proc/cmdline
```

```text
storagemedia=emmc androidboot.storagemedia=emmc androidboot.mode=normal  androidboot.verifiedbootstate=orange androidboot.serialno=<REDACTED>  rw rootwait earlycon=uart8250,mmio32,0xfe660000 console=ttyFIQ0 root=PARTUUID=614e0000-0000 androidboot.fwver=spl-v1.13,bl31-v1.44,uboot-b7b35050af-12/11/2026
root@rk356x:/#
```

#### B3：RPMsg 设备节点与总线设备

```bash
ls -l /dev/rpmsg* /sys/bus/rpmsg/devices/ /sys/bus/virtio/devices/
```

```text
ls: /dev/rpmsg*: No such file or directory
/sys/bus/rpmsg/devices/:
total 0

/sys/bus/virtio/devices/:
total 0
lrwxrwxrwx    1 root     root             0 Apr 15 00:28 virtio0 -> ../../../devices/platform/7c00000.rpmsg/virtio0
root@rk356x:/#
```

结论：VirtIO 设备 `virtio0` 存在；无 `/dev/rpmsg*`，rpmsg devices 为空，endpoint 尚未创建。

#### B4：RPMsg 驱动注册

```bash
ls -l /sys/bus/rpmsg/drivers/
```

```text
total 0
drwxr-xr-x    2 root     root             0 Apr 15 00:28 rpmsg_chrdev
root@rk356x:/#
/bin/list-iodomain.sh version: V1.0.1
    install io command first!!!
```

注：`list-iodomain.sh` 输出为附带终端输出，不属于 `ls` 结果。驱动注册不等于 endpoint 已创建。

#### B5：内核配置

```bash
zcat /proc/config.gz | grep -iE 'RPMSG|VIRTIO|MAILBOX'
```

```text
CONFIG_BLK_MQ_VIRTIO=y
# CONFIG_VIRTIO_BLK is not set
# CONFIG_SCSI_VIRTIO is not set
# CONFIG_VIRTIO_NET is not set
# CONFIG_RPMSG_TTY is not set
# CONFIG_VIRTIO_CONSOLE is not set
# CONFIG_HW_RANDOM_VIRTIO is not set
# CONFIG_DRM_VIRTIO_GPU is not set
CONFIG_VIRTIO=y
CONFIG_VIRTIO_MENU=y
# CONFIG_VIRTIO_PCI is not set
# CONFIG_VIRTIO_BALLOON is not set
# CONFIG_VIRTIO_INPUT is not set
CONFIG_MAILBOX=y
# CONFIG_MAILBOX_TEST is not set
# Rpmsg drivers
CONFIG_RPMSG=y
CONFIG_RPMSG_CHAR=y
# CONFIG_RPMSG_QCOM_GLINK_RPM is not set
CONFIG_RPMSG_ROCKCHIP=y
# CONFIG_RPMSG_ROCKCHIP_TEST is not set
CONFIG_RPMSG_VIRTIO=y
# CONFIG_CRYPTO_DEV_VIRTIO is not set
root@rk356x:/#
```

### 4.3 Ubuntu VM 与 SDK 工程审计

#### B6：VM 环境与工程路径

```bash
cd /home/topeet/Linux_SourceCode/AMP/rk356x_amp && uname -a && pwd && git status --short
```

```text
Linux ubuntu 5.4.0-150-generic #167~18.04.1-Ubuntu SMP Wed May 24 00:51:42 UTC 2023 x86_64 x86_64 x86_64 GNU/Linux
/home/topeet/Linux_SourceCode/AMP/rk356x_amp
fatal: 不是一个 git 仓库（或者直至挂载点 /home/topeet 的任何父目录）
停止在文件系统边界（未设置 GIT_DISCOVERY_ACROSS_FILESYSTEM）。
```

结论：VM 为 Ubuntu 18.04；SDK 根目录由 Android Repo 管理（含 `.repo`），非普通 Git 仓库，不应在根目录 `git init`。

#### B7：SDK 目录结构（摘要）

工程包含 `device/ docs/ hal/ kernel/ kernel-rt/ prebuilts/ .repo/ rkbin/ rockdev/ rt-thread/ tools/ u-boot/`。本节为摘要，未保留完整逐行回显。

#### B8：OpenAMP 与 RPMsg-Lite 源码（摘要）

- OpenAMP：`hal/middleware/OpenAMP/open-amp/lib/include/openamp/`（rpmsg.h、rpmsg_virtio.h）及实现；`hal/middleware/OpenAMP/openamp.c:122` 调用 `rpmsg_init_vdev(...)`。
- RPMsg-Lite：`hal/middleware/rpmsg-lite/lib/include/`（rpmsg_lite.h、rpmsg_queue.h、rpmsg_ns.h 等），实现位于 `lib/rpmsg_lite/`，含 RK3568 平台初始化目录。
- 已识别 API：`rpmsg_lite_master_init()`、`rpmsg_lite_remote_init()`、`rpmsg_lite_create_ept()`、`rpmsg_lite_send()`、`rpmsg_lite_is_link_up()`。

源码存在不等于当前主程序已执行通信流程。本节为源码检索摘要。

#### B9：RK3568 HAL 主程序（摘要）

- `hal/project/rk3568/src/main.c` 的 `main()` 执行 `HAL_Init()`、`BSP_Init()`、`HAL_GIC_Init()` 与 UART 初始化后进入 WFI 循环，未调用 RPMsg 初始化/测试流程。
- `hal/project/rk3568/src/test_demo.c` 存在 RPMsg-Lite 测试代码（endpoint 创建、消息发送、master/remote 初始化），但无调用者。
- `middleware_conf.h:29` 声明 `void rpmsg_init(void);`，声明不等于调用；RK3308 工程中的 `rpmsg_init()` 调用与 RK3568 无关。
- `TestDemo.map` 中存在 RPMsg-Lite 符号，仅说明参与链接，不证明运行时执行。

本节为源码审计摘要。

### 4.4 RPMsg 定版结论

| 层次 | 当前状态 | 证据 |
|---|---|---|
| Linux reserved-memory | 已初始化 | B1 |
| Rockchip RPMsg Host | 已 probe | B1 |
| VirtIO / vring | 已初始化 | B1 |
| Linux RPMsg 内核配置 | 已启用 | B5 |
| Linux RPMsg 字符驱动 | 驱动目录已注册 | B4 |
| Linux RPMsg endpoint | 尚未建立 | B3 |
| AMP SDK OpenAMP / RPMsg-Lite | 源码存在 | B8 |
| RK3568 HAL 主程序 RPMsg 接入 | 尚未接入 | B9 |
| Linux 与 AMP 端到端收发 | 尚未验证 | 无成功收发证据 |

**定版结论：项目采用 RPMsg 作为 Linux 与 AMP CPU 间 IPC 路线；Stage 0 不宣称端到端通信已打通。** 后续需完成角色分配、资源表配置、HAL 侧 RPMsg-Lite 初始化接入、endpoint 与命名服务、双向收发及异常恢复验证。

---

## 5. CPU3 HAL GPIO / LED9 执行验证

### 5.1 验证目标

验证 AMP CPU3 能独立执行 HAL 固件 GPIO 控制逻辑，以板载 LED9（GPIO0_B7）的实际闪烁为物理证据。

### 5.2 源码修改

修改文件：

```text
hal/project/rk3568/src/main.c
hal/project/rk3568/src/topeet_demo/test_gpio.c
```

- `main.c`：`//gpio_test();` 改为 `gpio_test();`。
- `topeet_demo/test_gpio.c`：`HAL_DelayMs(1000);` 改为 `HAL_DelayMs(250); //250ms`。
- 修改前备份：`main.c.bak-20261213`、`topeet_demo/test_gpio.c.bak-20261213`。

注：`gpio_test()` 为非返回循环，仅作演示验证，不作为后续保护环结构。

### 5.3 构建命令

```bash
make clean && make -j4 CUR_CPU=3 FIRMWARE_CPU_BASE=0x02800000 DRAM_SIZE=0x00800000 SHMEM_BASE=0x07800000 SHMEM_SIZE=0x00400000 LINUX_RPMSG_BASE=0x07c00000 LINUX_RPMSG_SIZE=0x00500000
```

### 5.4 构建产物

| 文件 | 大小 | SHA256 |
|---|---:|---|
| `TestDemo.elf` | 438132 bytes | `75c974cc35fe7d1ed266fac6e27c7765e32bf3f2ce6bef1b2f9cd9ade8f0e313` |
| `TestDemo.bin` | 71472 bytes | `9886f126952460179050766fe8ae4bec165b4d96fb6af7a51c68ef5bf8c816f6` |
| `amp.img` | 76288 bytes | `780e20c6ae7259ce1dc4e6526d745e1e193f8328955f87ec6614f7496cd0b977` |

FIT 检查：loadables = `amp3`，load address `0x02800000`，payload 71472 bytes，payload SHA256 与 `TestDemo.bin` 一致。

### 5.5 RKDevTool 烧录记录

RKDevTool v3.15，仅勾选 AMP 分区：

```text
测试设备开始
测试设备成功
开始下载amp...
正在下载 amp...(100%)
下载完成
```

### 5.6 实际硬件验证

烧录后 LED9 持续闪烁，翻转间隔 250ms（完整闪烁周期约 500ms），与测试程序预期一致，证明 CPU3 HAL 固件实际执行了 GPIO0_B7 控制逻辑。证据文件：`evidence/stage0/20261213_LED9_GPIO0B7_250ms_AMP_CPU3_Blink.mp4`。

**结论：CPU3 HAL 固件独立执行及 GPIO 外设控制验证通过；该验证不代表 RPMsg 通信已建立。**

---

## 6. 整机基线恢复

GPIO 测试后重新烧录自编译整机镜像 `update-selfbuild-20261211.img`，恢复后复验：内核 4.19.232 正常启动，`nproc` 为 3，AMP CPU 状态 on（输出见 2.3）。当前运行基线不是临时 GPIO 测试镜像。

---

## 7. 证据文件组织

```text
DualCoreGuard/
├── docs/
│   └── audit-report.md
└── evidence/
    └── stage0/
        ├── 20261213_LED9_GPIO0B7_250ms_AMP_CPU3_Blink.mp4
        └── 其他 Stage 0 截图（平铺存放）
```

B1–B6 保留原始输出；B7–B9 为摘要并已如实标注。固件镜像不入 Git，仅记录指纹。

---

## 8. Stage 0 最终结论

**Stage 0：基础环境与 AMP 独立执行验证完成。尚未完成：Linux↔AMP RPMsg 端到端通信、双串口同框（待 CH340 到货）、UART9/SPI0 例程复现。**

后续按阶段推进：HAL 保护子系统（10ms 保护环、故障状态机、继电器切断）与 RPMsg 链路接入；RPMsg 接入完成前不宣称核间通信打通。

---

**报告版本：** Stage 0 Audit Report
**日期：** 2026-12-13
**项目：** DualCoreGuard

## 9. 2026-12-14 节点 D 与 EXT4 修复

### 9.1 双串口同框验收

双串口同框验证通过：
- Linux 调试串口：COM9，`nproc` 输出为 3。
- AMP HAL 串口：COM7，成功输出 `CPU(3) Initial OK!`，证明 CPU3 HAL 程序正常启动。
- 双串口接线、串口输出及运行状态已通过同框截图留证：`evidence/stage0/dual-serial-milestone2.png`。

此前 Windows 曾发生 `MULTIPLE_IRP_COMPLETE_REQUESTS (0x44)` 蓝屏，排查确认与串口驱动冲突有关。卸载旧驱动并安装 WCH 官方驱动后，CH340 串口恢复稳定，未再出现该问题。

### 9.2 EXT4 文件系统修复

此前根文件系统 EXT4 检查错误计数达到 84，存在文件系统异常。经确认 Linux 正常关机后，使用 SHA256 已核验的自编译整机镜像 `update-selfbuild-20261211.img`，通过 RKDevTool v3.15 整体重刷恢复系统。

重刷后连续两次正常启动：
- 根分区 `/dev/mmcblk0p5` 成功挂载并重新挂载。
- 两次启动日志均未发现 `EXT4-fs error`。
- 系统正常进入 Shell。

第二次启动原始日志归档：`evidence/stage0/boot-after-reflash.log`。

限制说明：启动日志显示 `Will skip fsck`，因此本次结论是连续两次启动及 EXT4 挂载日志验收通过，不代表执行过完整 fsck 检查。

遗留日志：`findmnt: command not found`、`PCIe Link Fail`。本次未处理上述非本次修复目标问题。

### 9.3 关机纪律

开发板断电前，Linux 侧必须先执行：

`sync; poweroff`

等待 Linux 输出 `reboot: Power down`，确认 Linux 已正常关机后再断开电源。HAL CPU3 裸机程序可能仍在运行，不将 Linux 关机等同于 CPU3 已停止；未经确认不得擅自执行 CPU3 停止或复位操作。

### 9.4 TIMER3 10ms tick 选型

保护环硬件定时器资源正式选定 TIMER3，目标周期为 10ms。

选型依据：
1. 官方 `test_demo` 使用 `g_timer[cpu_id]` 的定时器资源组织惯例。
2. 系统 tick 使用独立 SYS_TIMER，不与 TIMER3 冲突。
3. TIMER3 输入时钟按 24MHz 计算，10ms 对应 240000 个计数。

重要待核实项：`TIMER_USER_DEFINED` 模式的重装载语义尚未通过源码确认。官方 `timer_test()` 中断路径使用 `TIMER_FREE_RUNNING` 配合 `HAL_TIMER_Start_IT`。编写保护环前，必须检查 `hal_timer.c` 中两种模式的计数、重装载及中断行为，确认哪种模式能够实现计数到零自动重装载并产生周期中断，再确定实际使用模式。

本次仅完成 TIMER3 资源选型，不代表 10ms 周期中断已完成代码实现或硬件验证。

---

## 10. 2026-12-16 节点 F：TIMER3 10ms tick 与 Linux 共存

### 10.1 结论与验收证据

CPU3 HAL 裸机 TIMER3 10ms 周期 tick 与 CPU0–2 Linux 共存验证通过。

- 正式验收：HAL COM7 输出 `GuardTick: TIMER3 started, period=10ms`，tick 从 100 步进到 9100，`missed=0`；Linux COM9 正常进入 shell，`nproc` 输出 3；LED9 闪烁经目击确认。
- 时钟证据：Linux 执行 `grep clk_timer3 /sys/kernel/debug/clk/clk_summary`，输出 `clk_timer3 1 1 0 24000000 0 0 50000`，即 prepare/enable count 均为 1，时钟频率 24MHz。
- 删除诊断延时 `HAL_DelayMs(8000)` 后只烧 amp 分区短验：tick 立即启动并运行到 3400，`missed=0`；Linux `nproc=3`；LED9 闪烁经目击确认。
- 双串口证据摘录：`evidence/stage1/nodeF-dual-serial-20261216.log`。

### 10.2 实现

- 代码：`hal/project/rk3568/src/guard_tick.c`、`guard_tick.h`、`main.c`。
- TIMER3 使用 `TIMER_FREE_RUNNING`，24MHz 时钟下 `HAL_TIMER_SetCount(TIMER3, 240000)` 对应名义 10ms；`TIMER_USER_DEFINED` 不自动重装载，不用于周期 tick。
- ISR 只清 TIMER3 中断、结束 GIC 中断并递增 `volatile uint32_t g_tick`，不在中断上下文打印。
- 主循环按 `delta = g_tick - last_tick` 消费 tick；`delta > 1` 时 `missed += delta - 1`。LED9 每 50 tick 翻转，每 100 tick 输出一次统计。
- `TIMERn_INTSTATUS` 在 RK3568 TRM 中标为 RO，但 SDK HAL、Linux Rockchip timer 驱动及同族 RK3288 TRM 均支持写 1 清除；本项目按实现与板端运行行为采用写 1 清除，并将 TRM 标注视为文档冲突，不声称 RK3568 TRM 明文规定 W1C。

### 10.3 四处修改与根因链

1. **HAL GIC Distributor 归属（源码与板端证实）**：`main.c` 中 `.cpuAff` 从 `CPU_GET_AFFINITY(3, 0)` 改为 `CPU_GET_AFFINITY(0, 0)`。原配置使 CPU3 HAL 执行 `GIC_DistInit()`，禁用并重配全部 SPI 且将其路由到 CPU3；当时 tick 可运行，但 Linux 在约 0.615s 处停滞。改后 HAL 不再初始化 Distributor，Linux 恢复启动。
2. **amp-irqs 登记 IRQ144（源码证实）**：`rk3568-amp.dtsi` 的 `amp-irqs` 原先没有 TIMER3 的 GIC INTID 144，新增 `GIC_AMP_IRQ_CFG_ROUTE(144, 0xd0, CPU_GET_AFFINITY(3, 0))`，使 Linux GIC 初始化时按 AMP IRQ 保护其优先级与 CPU3 路由。单独此项不足以恢复 tick。
3. **gic_dist_config ENABLE/ACTIVE 保护（源码证实，修复保留）**：Linux `gic_dist_config()` 的 priority 循环已有 AMP 保护，但 ENABLE/ACTIVE 批量 clear 原先没有跳过 AMP IRQ；补 mask 排除 `rockchip_amp_need_init_amp_irq()` 返回的 IRQ。单独此项未恢复 tick，其在最终配置中的独立必要性未做单变量板端证明。
4. **CLK_TIMER3 时钟认领（板端证实）**：`CLK_TIMER3` 是独立时钟门，父时钟为 `xin24m`；原 DTS 无节点认领它，`rockchip-amp` 节点 clocks 列表包含 `CLK_TIMER4/5` 但缺 `CLK_TIMER3`。在 clocks 列表加入 `<&cru CLK_TIMER3>` 后，仅烧 boot 分区即恢复 tick 与 LED，且 Linux 保持 `nproc=3`；`clk_summary` 显示 enable count 为 1。因此时钟未认领是 tick 消失的板端证实根因。

DTS 两项修改的 patch：`kernel/patches/rk3568-amp.dtsi.patch`。GIC 修改的 patch：`kernel/patches/irq-gic-common.c.patch`。HAL `.cpuAff` 修改直接见仓库内 `main.c`。

### 10.4 排除项与未证实项

- “IRQ144 ENABLE 无人写”已排除：`HAL_GIC_Enable()` 调用 `GIC_EnableIRQ()`，源码明确写 GICD ISENABLER。
- 8 秒延时使能无效，已排除单纯初始化时序问题；该诊断延时已删除并完成短验。
- 不存在 watchdog 重启循环；约 27 秒周期是人工断电后重测。
- interrupt storm 仅为推断，未证实，不作为结论。
- Linux 在 Distributor 被 HAL 全量重配后的精确停滞机理未做 GIC 寄存器回读；已证实的是 HAL 源码行为与板端现象的对应关系。

### 10.5 镜像指纹

- boot.img（CLK_TIMER3 认领版，只烧 boot 分区）SHA256：`ae20a91af96f981dbe18644db7c5e10ce322e644a0dcb7772bf7a3aaf24582e3`
- amp.img（删除 8 秒诊断延时版，只烧 amp 分区）SHA256：`009661aa4181919fda57321dcb3f61a4e9ba0b27bc0ee46fbed017a77aa023a1`
- 镜像文件不入 Git，仅在 `firmware/checksums/SHA256SUMS.txt` 记录指纹。

构建注意：SDK 的 `./build.sh hal 3` 打印 `Running build_hal succeeded.` 后仍返回非零状态，`./build.sh hal 3 && ./build.sh ampimg` 会短路后一条命令；本节点实际采用两条命令分开执行。
---

## 11. 2026-12-16 节点 G：故障状态机与锁定语义

### 11.1 结论与验收证据

CPU3 HAL 保护环上的三状态故障状态机（NORMAL / WARNING / FAULT_LATCHED）板端验证通过。本节点使用确定性模拟注入时间线，不宣称真实传感器或真实故障检测完成。

- tick=500：`state NORMAL->WARNING reason=warning_injected (simulated)`，LED9 由慢闪转快闪。
- tick=1000：`state WARNING->FAULT_LATCHED reason=fault_injected (simulated)`，LED9 常亮。
- tick=1500：故障仍在时人工清除，输出 `clear rejected: fault still present (simulated)`。
- tick=1600：故障消失，输出 `fault cleared but state remains FAULT_LATCHED (simulated)`，LED9 仍常亮，证明锁定不自动恢复。
- tick=2000：故障已消失时人工清除，输出 `clear accepted: FAULT_LATCHED->NORMAL (simulated)`，LED9 恢复慢闪。
- tick 运行到 2200，全程 `missed=0`；Linux 正常进入 shell，`nproc` 输出 3。
- 证据摘录：`evidence/stage1/nodeG-state-machine-20261216.log`。

### 11.2 实现

- 代码仅修改 `hal/project/rk3568/src/guard_tick.c`；`main.c` 与 TIMER3 ISR 未改。ISR 仍只清中断、结束 GIC 中断并递增 tick，状态机在主循环逐拍执行。
- 每拍顺序固定为：采样模拟输入 -> 处理清除请求 -> 状态迁移 -> LED 输出。故障优先级高于预警。
- WARNING 在预警消失后可回 NORMAL；FAULT_LATCHED 不因故障消失退出，只有当前无故障且收到人工清除请求才回 NORMAL。清除逻辑独立为 `Guard_RequestClear()`，后续 Linux 经 RPMsg 下发人工确认时只替换调用方，双条件语义不变。
- 清除事件用一次性标志保证 tick=1500 与 tick=2000 各触发一次；主循环即使跨过多个 tick 也逐拍推进状态机，避免跳过清除事件。
- LED9 全部用 tick 计数驱动，不使用延时：NORMAL 每 50 tick 翻转，WARNING 每 10 tick 翻转，FAULT_LATCHED 常亮；状态切换时以进入该状态的 tick 重置相位。
- 日志仅在状态变化、清除拒绝/接受及故障消失仍锁定时输出，并明确标注 `(simulated)`。

### 11.3 镜像指纹

- amp.img（节点 G 状态机版，只烧 amp 分区）SHA256：`44e87c7730f7281e257804e0f9f599338a2d3490136001ddee273f5241dfa9fb`
- `guard_tick.c` SHA256：`375dc11f4f8cbf5fb132eb3f99733c2cf58b2598c9442336fad57e5bb24a4fb6`
- 镜像文件不入 Git，仅在 `firmware/checksums/SHA256SUMS.txt` 记录指纹。

## 12. Node H: DHT11 real sensor + SARADC keys (2026-12-17)

Route change: J39 is unpopulated SMT pads on the baseboard backside and USB
Host VBUS is hard-wired to VCC5V0_SYS (V2.0 schematic p.3), so relay/fan
load cut-off was dropped. Execution is alarm output + fault latch; no
load cut-off, contact feedback, or de-energized-safe claim.

- DHT11 on J40 DATA=GPIO3_A2 (10K pull-up, schematic p.18), bit-banged
  one-wire in guard_dht11.c. DTS disables wireless_bluetooth to release
  BT wake GPIO3_A2. Read every 200 ticks (2s); >=25C warning,
  >=28C fault latch, 3 consecutive read failures = sensor_offline.
  Verified: humidity 25%->91%, temperature 20C->28C by hand warming,
  NORMAL->WARNING at tick 6200, WARNING->FAULT_LATCHED
  reason=over_temperature at tick 12400. Each read blocks ~20ms start
  signal, missed ticks +1 per read (recorded, optimization pending).
- HOME/BACK keys on SARADC_VIN0 (schematic ADC 457/683, p.15), polled
  every 5 ticks with 3-sample debounce. CLK_SARADC/PCLK_SARADC claimed
  in rockchip_amp clocks. HOME injects key fault, BACK requests manual
  clear. Verified: clear accepted at tick 4980, clear rejected while
  temperature=28C at tick 13980.
- Images: boot fac26238a07b2d0f6931594723d875f39d193e42642fce40f0b7c3e9ebf8895e,
  amp 3f0dc6843f9856278feda6262436b81058b362448751e496fe2d59b98b490799.

### Node H3 buzzer (2026-12-17)
Buzzer B1 HS-0636-5V-32R passive, GPIO3_B5/PWM10_M0 = PWM2 channel 2
(base 0xfe6f0020), 2kHz, 10% duty, GUARD_BUZZER_ENABLE switch.
CLK_PWM2/PCLK_PWM2 claimed in rockchip_amp. FAULT_LATCHED beeps 3x100ms,
WARNING 1x. Verified by ear at tick 7705, volume acceptable in library.
First build aborted in HAL_PWM_Enable because GuardBuzzer_Init call was
missing (zero handle); fixed and re-verified.
Images: boot ed188abeede24618c84311457da6ea99ef1ab8f18e207f5a39f6e8630e64075d,
amp e5746fb840f4b8b3e7c81d51a47f86128ccb2c2765c7aa26376c93319337cc7d.
Note: CH340 0x44 BSOD recurred 2026-12-17 15:45 on board power-up with
serial sessions open; power board first, open COM7/COM9 after boot.

### DHT11 non-blocking + heartbeat (2026-12-17)
DHT11 read split into GuardDHT11_Start (pull DATA low, return) and
GuardDHT11_Finish (release + read 40 bits) scheduled 3 ticks later,
so the 20ms start signal no longer blocks the 10ms protection loop.
Measured: missed stayed 0 through tick 2436 with DHT11 samples every
~203 ticks, versus +1 missed per sample before. Heartbeat line every
100 ticks: heartbeat count, tick, state, missed.
Amp image bdc98d8859cc4c34be40d68f88296955875a565e192285b5c8355702e5af3734.

### Modbus RTU master skeleton (2026-12-17)
Onboard RS485/UART7 (TX GPIO3_C4, RX GPIO3_C5, M1, DIR GPIO0_C6)
claimed for HAL: Linux uart7 disabled in rk3568-amp.dtsi, SCLK/PCLK
UART7 added to rockchip_amp clocks, IRQ155 added to amp-irqs and
HAL routing table. Master polls slave1 FC03 addr0 qty2 at 9600 every
1s; RX ISR ring buffer, CRC16 check, exception handling, 300ms
timeout, 3 consecutive failures -> modbus_offline FAULT_LATCHED.
Verified without adapter: timeout counting and offline latch,
missed=0, phase max 10us. Real slave response pending USB-RS485
adapter arrival.
