# DualCoreGuard 验证记录 2026-12-18

## 帧协议 (stage2-ipc)
status 1Hz、config ack result=0、坏CRC丢弃、missed=0

## 驱动 (stage3)
cat /dev/amp_guard 读状态，echo 写阈值，poll/ioctl 用户态测试通过

## 服务 (stage4-service)
epoll+结构化日志+SQLite outbox+MQTT发布+HTTP dashboard+自启动
MQTT订阅收到 guard/status 每秒消息

## 长跑
HAL/驱动30min missed=0 seq 23->1912
服务25min死于SIGPIPE，修复 ff8e6d5，重跑中
