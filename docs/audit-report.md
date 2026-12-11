# 阶段 0 SDK 审计报告

每项写结论 + 证据（文件路径/命令输出/截图），不写猜测。审计结论回填《项目说明书-定型版》未确认项。

| # | 审计项 | 查法 | 结论 | 证据 |
|---|---|---|---|---|
| 1 | IPC 设施（RPMsg/Mailbox/中断） | SDK 搜 rpmsg/mailbox/virtio 驱动与 DTS 节点 | | |
| 2 | reserved-memory 全景与空闲区 | 读 AMP DTS + 板上 `cat /proc/iomem` | | |
| 3 | rootfs init 类型 | `/sbin/init` 指向、进程树、有无 systemctl | | |
| 4 | 看门狗归属 | DTS 节点 + `/dev/watchdog*` | | |
| 5 | SARADC 归属 | DTS 节点 + IIO 设备 | | |
| 6 | 板载 RS485 的 UART 与 DE 脚 | 原理图 | | |
| 7 | UART9 引脚冲突 | 原理图 + DTS pinctrl | | |
| 8 | 单核复位能力与副作用 | 读 boot_cpu 驱动源码 | | |
| 9 | 分区布局与可用空间 | `cat /proc/partitions`、`df -h` | | |
| 10 | U-Boot 回滚能力 | bootcount/altbootcmd/AVB 配置 | | |
| 11 | MQTT 库交叉编译 | VM 里编 Paho C 或 mosquitto 客户端试跑 | | |
| 12 | 构建依赖与全编译时长 | `./build.sh all` 记录 | | |
| 13 | SDK/Kernel/工具链版本 | 版本文件/编译输出 | | |

## IPC 路线决策

按审计结果选：路线 1 RPMsg / 路线 2 Mailbox+中断共享内存环 / 路线 3 轮询共享内存环（保底）。

- 选择：
- 理由：
