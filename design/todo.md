# Report policy and Wi-Fi window: todo

Agreed 2026-10-10 from a review of the temperature processing and the decision of when to
transmit. Battery life comes first, but the app should still show an accurate reading
promptly.

**Cost model behind every item.** One report costs about 0.5 mAh at the cell (estimated
from the Eneloop field run), so a charge holds roughly 4,000 reports. Reports per day set
the battery life almost by themselves. A sensor reading costs tens of thousands of times
less than a report.

Each item is meant to be one session. When an item is done, update
[`firmware_design.md`](firmware_design.md) (sections 4, 9 and 10 cover most of this) and
move it to [`archive/todo_done.md`](archive/todo_done.md). That file is the record of the
done items and usually doesn't need to be read.

Suggested order: 1c, then 4.

The checks that need the board, the Tuya app or the MCU simulator are collected in
[Hardware and manual checks](#hardware-and-manual-checks) at the end, to do once the code
changes are in.

---

## 1c. Detect router-down early with staged deadlines

- [ ] Done

**Problem.** "Router down" and "still associating" look the same to the MCU: the module
reports 0x02 (`WIFI_NOT_CONNECTED`) and stays there. The protocol has no "access point not
found" state, so the only way to detect a down router is to stop waiting sooner.

**Design.** Replace the single cloud wait with one deadline per step, each starting when the
previous step finished:

| Stage | Waits for | Proposed timeout |
|---|---|---|
| Alive | any status report | 8 s from power-on |
| Router | 0x03 `WIFI_CONNECTED` | 10 s from alive |
| Cloud | 0x04 `WIFI_CONN_CLOUD` | 8 s from router |

With these numbers, a down router gives up about 14 s after power-on instead of 29 s, and a
down internet connection about 22 s after.

**These timeouts are guesses.** Implement with them; the cold-boot timing in
[Hardware and manual checks](#hardware-and-manual-checks) sets the final values. Until then,
a timeout that is too short shows up as report windows failing on a working network.

## 4. Take readings every 1–2 min instead of 5 (after item 2)

- [ ] Done

**Why.** A reading costs tens of thousands of times less than a report. Faster readings cut
the delay before a real change is reported from up to about 10 min (one period plus one for
the median filter to confirm it) to about 2–4 min. **This depends on item 2.** Without the
hold-off, faster readings catch more heating/cooling swings and send more reports.

**Where.**
- `CYCLE_PERIOD_MS` in [`temp_sensor_main.c`](../temp_sensor_main/temp_sensor_main.c).
- Rewrite the comment on `WIFI_PAIRING_TIMEOUT_MS`. It says the 3-minute pairing window
  stays under the cycle period, which stops being true. The rescheduling in
  `WaitForNextCycle` already handles a window longer than the period; add a test that pins
  this down.
- `kCyclePeriodMs` in `temp_sensor_main_test.cpp` and any test that assumes 5 min.
- Any time-based constants from items 1a and 2 must not be counted in cycles.

**Optional.** The HDC3020's 15 ms conversion wait is a busy `HAL_Delay`
(`BSP_DelayMs` in [`bsp_stm32.c`](../temp_sensor_STM32L010F4/Core/Src/bsp_stm32.c)). At a
1-min period, an idle wait (WFI) or a stop-mode wait would save a little more. Low priority.

---

## Hardware and manual checks

Do these once the code changes they check are in. Each needs the board, the Tuya app or the Tuya
MCU simulator, so they are batched here rather than interrupting the items. Each says what
to change if the result is wrong.

### 1b: the state an unfinished pairing window leaves

- [ ] Done

Also in firmware_design.md section 10. Not reporting while unpaired relies on the state the
module reports on the boot after a pairing window nobody finished:
- **No previous network.** A module in anti-misoperation mode (`CONFIG_MODE_SPECIAL`) should
  come back in a pairing state, 0x00/0x01/0x06, not 0x02. If it reports 0x02, the unpaired
  flag never sets and the device gets the backoff instead: about 12 full windows a day
  rather than none.
- **Previously paired.** The module must come back on its old network. The pairing window
  cuts power at about the moment the module would restore it. Tuya says a power cycle
  restores it too; if 3.0.93 doesn't, a stray press silences the device until it is paired
  again.

### 1c: cold-boot timing of a paired module

- [ ] Done

The staged timeouts are guesses. The only data is the first-pairing capture: about 3 s from
first heartbeat to first status, 5.4 s from 0x02 to 0x03 and 3.7 s from 0x03 to 0x04. A
**cold boot of an already-paired module** with this firmware hasn't been timed
(firmware_design.md section 10). Log the timestamps of each state change over 10–20 cold
boots and set each timeout to about 2× the worst value seen.

### 2: reports per day in the Tuya app history

- [ ] Done

**Before: done 2026-11-07**, from the Tuya cloud log (`tools/tuya_logs`). Over the full days
11-02 to 11-06 the old firmware sent: front 78–105 reports a day, kitchen 4–17, office 10–28.
At the front board's rate the battery budget gives a cell about 6 weeks. Replaying that week
through item 2's rules gives about 44, 10 and 15 a day.

**After:** flash item 2 and fetch the logs again after a few days (the free tier keeps 7
days). Expect no more than 48 small-change reports a day, no gap longer than about 4 h while
the sensor reads, and counts near the replayed ones. If the front board stays well above 44,
the room moves faster than the interpolated replay assumed; the hold-off
(`REPORT_HOLDOFF_MS`) is the knob.

### 6: the platform, the Reset button and the watchdog

- [ ] Done

1. **Add DP 104 on the platform** before flashing: ID 104, identifier `diagnostics`,
   String, report only, max length 40. Without it the cloud drops the DP and nothing else
   changes. Then fetch the logs: the first report after flashing should carry
   `r=pin c=1 ...` or `r=sw c=1 ...`, depending on how the debugger resets.
2. **The backup registers survive the Reset button.** Let a board run an hour, press
   Reset, fetch the logs: expect `r=pin` with `c` around 12, not 1. If `c=1`, the
   registers are being cleared at boot and the record is useless after a reset. Check
   `HAL_RCCEx_PeriphCLKConfig`'s RTC domain reset first.
3. **Sleep current unchanged.** The 10 s Stop chunks should add tens of nA to the ~120 µA
   at the cell. The module plays no part in this: it is off during sleep, and the chunks
   and the watchdog live in `BSP_McuSleep` and `BSP_Init`. So a sleep-only build like the
   11-03 one, with the module never powered, measures exactly what changed. That build
   must sleep through `BSP_McuSleep`, not call `HAL_PWR_EnterSTOPMode` directly, or the
   watchdog resets it every ~28 s. If the current moved by more than a few µA, look at
   what `SystemClock_Config` waits on after each wake.
4. **The watchdog fires.** In a scratch build only, add `while (1) {}` after the third
   cycle. The board should reset within 20–40 s and the next report read `r=wdg`.
5. **The bus recovery.** Briefly short SDA to ground with a jumper during a cycle. Expect
   the next DP 104 to show `s=1` and readings to resume on the next cycle.

### 7: what re-pairing looks like in DP 104

- [ ] Done

Needs item 6's DP 104 on the platform. Re-pair a board the way that used to take several
presses, counting the presses, then fetch the logs after its next report. Each press that
opened a window shows up in a `p` field, in the report after it:
- **`k1` the first time:** the missing command was the problem, and it no longer goes
  missing.
- **`k2` or `k3`:** commands were going missing, and the resend made up for it. Worth a
  UART capture (PA2/PA3) to see why.
- **`x3`:** the module never answers `0x04` at all. Then the resends cost 6 s of waiting
  and two extra restarts at the start of each pairing window, and can come out.
  Capture the UART to see whether it pairs anyway (`t`/`k` would say so).
- **`i1`:** the module takes the command and goes back to its network anyway. That's the
  module's side, not the MCU's. Look at anti-misoperation mode before anything else.
- **`t1` on attempts that seemed to fail:** the module was pairing and the phone didn't
  finish. Look at the app side, Bluetooth, and whether 3 minutes is enough.
- **`n0`:** the module didn't boot. Look at the cell and DP 101/103.
- **Fewer windows counted than presses:** presses are being lost before a window opens.
  A press while a pairing window is already open is dropped by design, so count only the
  presses made after the last window ended (a pairing window lasts up to 3 min, or about
  10 s after the device reaches the cloud). Any others lost are the button: a press during
  a report window, or the bounce race. On 2026-11-12 three of about four presses opened no
  window, which is what item 8 is for. If it happens again after item 8, see check 8.

### 8: the button on the board

- [ ] Done

The debounce itself is host-tested. The board side isn't: the SysTick step, the edge
restarting the count, staying awake to settle it, and the masked Stop entry. A CubeIDE
build regenerates the makefiles, and the new header needs no new source folder.
1. **Held through Reset.** Hold the Wi-Fi button, press and let go of Reset, let go of
   the Wi-Fi button. The first window, about 2 s later, should be the pairing window: its
   push carries `r=pin c=1 ...`, and no report window comes before it. Then reset without
   touching the Wi-Fi button. The first window must be a report, not pairing. If it's
   pairing, PA7 reads "pressed" for too long before `MX_GPIO_Init`.
2. **One press, one window, whenever it's made.** Press Reset, wait about 5 s, then press
   the Wi-Fi button once. The first cycle's report window is open then, and pairing should
   follow straight after it. The report after that reads `p=1k...`. Repeat with a press
   in the middle of a report window you can see (scope the Wi-Fi rail, PA4).
3. **A quick tap counts.** Tap as briefly as you can, several times, a minute or more
   apart. Each should open a window (count them in DP 104's `p=` against your taps).
4. **Sleep current unchanged.** Run the sleep-only build (item 6, check 3). The settling
   loop runs only after an edge, so with nobody touching the button the ~120 µA at the
   cell shouldn't move. If it does, an edge is firing on its own, which is the pull-up
   picking up noise. To see it, toggle PA5 (`BSP_Spare_Set`) in the EXTI callback in a
   scratch build.
5. **A stuck button costs nothing.** Hold the button down through two cycles: one pairing
   window, then normal cycles with full sleeps, and the same sleep current.

### Gauge under load and DP 102 (battery_damaged)

- [ ] Done

The battery percentage now moves its 0 % point up to just above the cell's collapse
voltage, and DP 102 flags a cell that sags far more than a healthy one (firmware_design.md
section 5). First add the DPs on the Tuya platform:
- ID 102, identifier battery_damaged, Bool, report only.
- ID 103, identifier battery_avg_min_voltage, Value, report only, 0..3300, step 1, scale 0,
  unit mV.

**Calibrate from DP 103 first.** Since 2026-11-06 the gauge goes by the averaged minimum
(DP 103), not the lowest single reading (DP 101). Every threshold was set from the single
reading: 1210 mV damaged, the 50 mV margin, and the healthy reference of 945 mV. On the
scope, a brand-new cell's single reading sagged further than the failed cell's (a 0.49 V
spike, with bursts to ~0.8 V; 0.40 V on a brand-new Duracell). So:
- Collect a few days of DP 101 and DP 103 side by side on a brand-new or known-good cell,
  and on the failed Eneloop if it is still around.
- Set DAMAGED_COLLAPSE_MV and COLLAPSE_MARGIN_MV from where the cells fall on DP 103. If
  they don't separate, drop DP 102.
- If the brand-new cell's DP 103 still reads damaged, the averaging time is too short for
  the bursts (SAG_AVERAGE_SHIFT), or the supply path really is that bad. In that case,
  measure the holder (below). This already happened once: at 1/8 (~1.4 ms), a brand-new
  Duracell read 470-750 mV and damaged from its second report, so the weight is now 1/128
  (~22 ms). The 470 mV readings fit a dip ~2-3 ms long at 0.40 V, not the ~1 ms seen on the
  scope; if the next DP 103 values are still low, check how long that dip really lasts.

Then check, one report late each time:
- **Healthy office Eneloop:** about 63 % at 1.286 V, DP 102 false. This assumed 945 mV
  and is to be redone with DP 103.
- **The failed Eneloop on the office board:** 0 % and Low from the third report after it
  goes in, DP 102 true. A window counts only once the next one confirms it.
- **The supply path:** on 2026-11-06 a brand-new cell dipped as far as the failed one. With
  the scope on the cell's own ends (C1) and on the board's input (C2) through one window,
  the gap between them during the bursts is the holder and its leads. Also find out what
  changed on the office board since October, when the same board read 0.96 V.
- **The failed Eneloop recharged:** DP 102 should still be true if its resistance stays
  high, even though its DP 101 looks like a healthy cell's. If it reads false, its
  resistance was high only because it was nearly flat.
- **A freshly charged healthy cell:** 100 %, which the old curve never showed.
- **Variation between windows:** a few days of DP 101 on one cell. The trend's 60 mV step
  limit assumes about ±20 mV; set it to about three times what DP 101 shows.
- **Front board:** the Duracell in its holder. If a healthy cell trips DP 102 there, the
  holder accounts for the sag, and DP 102 is flagging the holder rather than the cell.

### The gauge that only goes down (2026-11-20)

- [ ] Done

The percentage is now an average of every cycle's resting reading and only goes down until
the cell is changed; DP 102 stays on once set (firmware_design.md section 5, "What the app
shows"). Nothing changes on the Tuya platform. The host tests cover the arithmetic; these
are the parts only a board can show.

- **After flashing:** the first report can show a wrong percentage once, if the old
  firmware's diagnostic record left something in the fourth retained word. The second
  report should be right. To skip it, take the cell out for ten seconds after flashing.
- **A week of logs** (`tools\tuya_logs`): no board's percentage should go up between two
  reports, and none should cross a level and come back. If one goes up without `r=por` in
  the `diag` column near it, look at the resting voltage there: a rise of 30 mV on two
  cycles running was taken for a new cell (NEW_CELL_RISE_MV in battery.c).
- **Up-moves next to `r=por`:** a power-on nobody caused is a contact that let go, and the
  gauge starts over each time. Fix the holder; don't raise the threshold.
- **The Reset button:** press it on a board that has been running for an hour. The report
  after it should show the same percentage, not a higher one, with `r=pin` in `diag`.
- **A slow swap** (cell out for ten seconds, a charged one in): 100 % on the first report,
  `r=por`.
- **A quick swap** (under about four seconds, a used cell for a charged one): the MCU may
  ride through it, with no `r=por`. The percentage should still jump to the new cell's
  within two cycles, ten minutes. If it stays at the old cell's, the two cells were less
  than 30 mV apart at rest.
- **The first 40 minutes of a new cell:** the percentage may move up as well as down. After
  that it should not.
- **A healthy cell after a week:** compare the last percentage with the day's readings in
  the log of a board still on the old firmware, if there is one. The gauge should sit at
  most 2 % under their median. More than that means the readings are noisier than the
  November logs showed: lengthen the average (GAUGE_FILTER_SHIFT 4 → 5, about 2.7 h).
- **DP 102 on a board with a poor holder:** it now stays on, with the percentage at 0, until
  the cell is taken out and put back. If that happens on a healthy cell more than once,
  DAMAGED_COLLAPSE_MV needs setting from DP 103 (the item above) before this is livable.
