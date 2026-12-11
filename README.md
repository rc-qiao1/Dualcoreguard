# DualCoreGuard

基于 RK3568 AMP 双系统的工业设备舱状态监测与实时保护终端（台架原型）。

把“实时保护”与“业务处理”拆到两个系统：CPU3 裸核跑 10ms 定周期监测、故障判断与保护切断，CPU0–2 Linux 跑自研驱动、数据落盘、MQTT 上报、配置管理与从核健康监测；核间链路按 SDK 审计选路，帧协议自研。

> 状态：设计定型，实施中。指标为目标值，实测后填入并保留测量方法与样本量。台架验证，未做真实部署，未经安全认证。

## 架构（占位，阶段 0 审计后补图）

```
Modbus RTU 从站 + GPIO 数字告警
        │ UART9 TTL（第一版）/ 板载 RS485（第二版）
CPU3 HAL 裸核：Modbus 轮询｜10ms 保护环｜故障状态机+锁定｜继电器切断（失电安全）+反馈｜心跳
        │ 核间链路（审计选路，帧协议统一）
Linux 内核：自研 platform + 字符驱动 /dev/amp_guard
CPU0–2 Linux 服务：epoll｜SQLite outbox｜MQTT｜配置管理｜从核健康监测｜结构化日志｜诊断包
        │ MQTT（应用层 ack）
PC 上位机：Mosquitto + 极简 Web 看板
```

## 目录

- `hal/` — CPU3 裸核固件（保护环、状态机、Modbus 主站）
- `kernel/` — Linux 驱动（platform + 字符设备）与 DTS 补丁
- `service/` — Linux 用户态服务（epoll、outbox、MQTT、配置、日志）
- `protocol/` — 核间帧协议公共头（两侧共用）
- `tools/` — PC 侧工具（Modbus 模拟从站、故障注入、诊断）
- `scripts/` — 一键编译/部署/测试脚本
- `docs/` — 设计文档、审计报告、实测数据
- `web/` — 极简 Web 看板

## 版本记录（阶段 0 填）

- SDK：
- Kernel：
- 工具链：
- 板卡：iTOP-3568（商业级 4+32）

## 构建与部署

待阶段 0 基线建立后填写（一键编译/部署脚本在 `scripts/`）。
