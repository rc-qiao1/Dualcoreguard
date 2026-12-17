# Stage2 RPMsg link-up verified 2026-12-17

## Result
- Cold boot HAL: IPC link_up=1 at tick=11, ept 0x3003 announced rpmsg-ap3-ch0, protection loop missed=0
- Linux: channel rpmsg-ap3-ch0 addr 0x3003 created at 1.81s, reproduced twice
- Bidirectional echo: Linux rpmsg_test probe dst=0x3003, send hello-hal ret=0, rx echo len=9 data=hello-hal
- amp.img sha256 (debug prints removed): 6795329aee284329d6e64489510849dfa3a5bd85f6024cedf9c2e66674a9915e

## Root cause
Linux rpmsg probe first mailbox kick was missed before HAL mailbox enable completed, and Linux never retries. HAL waited forever in link_state=0, announce returned RL_NOT_READY.

## Fix
HAL guard_ipc non-blocking poll; until link_up, self-trigger A2B mailbox every 10 ticks: CMD 0xFE780020=3 then DAT 0xFE780024=0x524D5347 (order matters, CMD first).
Also: IRQ222 amp-irqs + route, PCLK_MAILBOX claim, platform_notify peer channel, defRouteAff CPU0.

## Notes
- IROUTER222=0x300 (aff1=3) was always correct; GICD_IROUTER offset 0x6000.
- Board networking for module transfer: direct cable PC 192.168.1.2 / board 192.168.1.4, wget from Windows http.server (no sshd on board).
- Remaining stage2: frame protocol, heartbeat/status/fault/config frames, ack/retry.
