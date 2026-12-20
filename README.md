# DualCoreGuard

基于 RK3568 AMP 的工业设备舱监测与实时保护终端（台架原型，未真实部署，未经安全认证）。

CPU3 HAL 裸核跑 10ms 保护环：DHT11 温湿度、Modbus RTU 主站（板载 RS485/UART7）、故障状态机+锁存、LED9+蜂鸣器告警、HOME/BACK 按键故障注入与手动清除。CPU0-2 Linux：自研字符驱动 /dev/amp_guard（read/write/poll/ioctl）、epoll 服务、SQLite outbox、MQTT 上报、HTTP dashboard。核间 RPMsg + 自研帧协议（magic/type/seq/len/payload/CRC16，config ack 与超时重发）。

## 已验证

- AMP 双系统启动：Linux nproc=3 + CPU3 HAL，10ms tick missed=0
- DHT11 非阻塞采样、温度阈值告警/锁存、蜂鸣器分级告警
- Modbus RTU 主站：真从机响应验证，方向延时修复
- RPMsg link-up 与双向 echo（stage2-ipc tag）
- 帧协议：status 1Hz 上报、config 下发改阈值、ack、坏 CRC 丢弃
- /dev/amp_guard 驱动与用户态 poll/ioctl 测试
- 服务：结构化日志、SQLite outbox、MQTT 发布、HTTP dashboard (8080)

## 目录

- hal/ CPU3 裸核固件
- kernel/ Linux RPMsg client 与 amp_guard 驱动
- app/ 用户态服务与测试程序
- docs/ 阶段证据文档

## 板卡与环境

iTOP-RK3568 4GB+32GB，底板 V2.0；kernel 4.19.232；HAL 工具链 GNU Arm Embedded 10.2.1。


## 构建
HAL: ./build.sh hal 3 && ./build.sh ampimg，烧 amp 分区
Kernel: ./build.sh kernel，烧 boot 分区
驱动/服务: VM ~/rpmsgtest 交叉编译，wget 传板

## 架构
DHT11/Modbus/按键 -> CPU3 HAL 10ms保护环 -> RPMsg帧协议 -> /dev/amp_guard -> epoll服务 -> MQTT/dashboard/SQLite
