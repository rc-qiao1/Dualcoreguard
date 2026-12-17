# Measurements

## Protection-loop processing phase (2026-12-17)
Method: at each 10ms tick, GuardState_Step reads TIMER3 CURRENT_VALUE
(24MHz down-counter, load 240000); phase = 240000 - current, converted
to microseconds. Phase is the delay from tick interrupt to protection
processing start. Statistics accumulated in firmware, printed in the
1s heartbeat line.

| Condition | Samples | min | max | avg | missed |
|---|---|---|---|---|---|
| Linux idle | 8120 | 2us | 12us | 4us | 0 |
| Linux 3-core busy loop | 16800 total | 2us | 12us | 3us | 0 |

Linux full load did not change bare-core phase or missed count.
DHT11 non-blocking sampling was active during both runs.

## DHT11 decoupling (2026-12-17)
Blocking read: missed +1 per 2s sample (20ms start signal).
Non-blocking Start/Finish split scheduled by tick: missed stayed 0.

## Fault response
Key injection to FAULT_LATCHED transition occurs in the same tick as
debounced key detection (log tick identical); buzzer/LED output in
the same processing pass. Key sampling period 5 ticks, 3-sample
debounce, so worst-case key-to-alarm latency is bounded by
(5*3 + 1) ticks = 160ms by design; temperature path latency is
bounded by the 2s DHT11 sample period.
