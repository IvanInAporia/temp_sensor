# Report policy and Wi-Fi window: done

The items and hardware checks of [todo.md](../todo.md) that are done, moved here as they
were when ticked off. What the firmware does now is in
[firmware_design.md](../firmware_design.md); this is the record of how it got there, and
usually doesn't need to be read. The numbers are the ones todo.md uses, so the checks
still open there point to the items here.

Item 3 was dropped on 2026-10-11; item 2's 4 h report covers it. Item 6 came out of the
kitchen board's silence on 2026-11-11 and was done the same day, together with item 5.
Items 7 and 8 came out of re-pairing taking several presses, and were done on 2026-11-12.

---

## 1a. Back off after failed windows

- [x] Done

**Problem.** A window that never reaches the cloud leaves the report uncommitted, so the
next cycle tries again five minutes later. The same happens after boot until the first
report gets through. If the router is down, each attempt keeps the module powered for about
29 s (about 4 s to alive, then the 25 s `WIFI_CLOUD_TIMEOUT_MS`), roughly 10 % of the time
at tens of mA. That empties the cell in about 3–4 days.

**Design.** Retry twice, then pause for 2 h. If the router is still down after three tries,
it is likely to stay down for a while.
- Keep two values: a count of failed report windows in a row, and the earliest time the
  next report window may open.
- After a failure, add 1 to the count. If the count is below 3, the next window may open
  5 min later (the next cycle at today's period). At 3 or more, it may open 2 h later.
- The count stops going up at 3 and resets only on a success. So when the 2 h runs out, the
  device tries once, and if that fails it pauses again. A long outage costs one window
  every 2 h, about 12 a day.
- While waiting, keep measuring and keep caching DPs, but open no report window.
- The 5 min gap between retries is a time, not "the next cycle". Item 4 would otherwise
  shrink it to 1–2 min, which is too short to wait out a router that is rebooting.
- Compare times with unsigned subtraction, like `WaitForNextCycle`.
  `BSP_GetTimeMs()` wraps after about 49.7 days.
- The same rules cover the retries after boot (today they repeat every cycle until the
  first report gets through).
- The Wi-Fi button still always opens a window, but it is not a "retry now": it puts the
  module into pairing mode. A pairing window that reaches the cloud counts as a success.
- The way to retry now is the board's **Reset** button (NRST). Both values live in RAM, so
  after a reset the device reports on its first cycle.

**Where.** [`temp_sensor_main.c`](../../temp_sensor_main/temp_sensor_main.c) (`RunWifiWindow`
has to return whether the window succeeded). Add tests in
[`temp_sensor_main_test.cpp`](../../libs/test/temp_sensor_main_test/temp_sensor_main_test.cpp):
- retries 5 min apart, then a 2 h pause
- one failure after the pause starts another pause
- a success resets both values
- the same rules after boot
- the button opens a window during a pause

## 1b. Leave an unpaired module unpowered until the button is pressed

- [x] Done

**Problem.** A device that was never paired, or was removed in the app, still opens a
report window on every cycle and waits out the full cloud timeout.

**What the protocol gives us.** The module's first network-status report (cmd 0x03) says
whether it is paired. `SMART_CONFIG_STATE` (0x00), `AP_STATE` (0x01) and
`SMART_AND_AP_STATE` (0x06) mean it is unpaired and in pairing mode. In the simulator
capture (`temp_sensor_provision_with_mcu_simulation.txt`), an unpaired module reported
`AP_STATE` about 3 s after its first heartbeat.

**Design.**
- Add `Tuya_IsUnpaired()` (or return the state) next to `Tuya_IsAlive()` in
  [`tuya_link.c`](../../libs/src/tuya_link/tuya_link.c).
- If a report window (not a pairing window) comes alive in a pairing state, power off right
  away and set an `unpaired` flag in RAM. While the flag is set, open no report windows at
  all, including the "keep reporting until the first one lands" retries after boot. Keep
  measuring and caching so a pairing window has current values to push.
- Clear the flag only when a pairing window reaches the cloud.
- After a battery swap (MCU reset) the device learns the state again with one short window
  of about 4 s. No EEPROM needed.

**Changed 2026-11-11 (item 6):** the flag is gone. A window that finds the module unpaired
now starts the backoff's 2 h pause, without spending a quick retry, and the device checks
back at the end of every pause. A latch that only Reset or a pairing could clear was one
of the three ways the kitchen board could have gone silent on 11-11.

**Check on hardware:** the state an unfinished pairing window leaves, in
[Hardware and manual checks](../todo.md#hardware-and-manual-checks).

---

## 2. Limit how often temperature reports go out, and report at least every 4 h

- [x] Done 2026-11-07. Three changes from the plan below, agreed before implementing:
  - Any window that reaches the cloud commits this cycle's reading, pairing windows
    included, unless the sensor read failed. A pairing window pushes the current reading
    too, and without the commit the app could show a value up to ~1 °C off for up to 4 h.
  - The time since the last report stops growing at 4 h (like `ReportBackoffOver`), so it
    can't wrap. This replaces the comment about the 49.7-day wrap.
  - Numbers kept at 1.0 °C / 30 min after replaying the week's cloud logs: front board
    84 → ≈44 reports a day, kitchen 12 → 10, office 16 → 15 (firmware_design.md §4).
    A 60 min hold-off would have given the front ≈34. Retune after the post-flash count.

**Problem.** Two opposite problems, both about the time since the last report.
- *Too many.* Reporting whenever the temperature moves 0.3 °C keeps the reading within
  0.3 °C, but the number of reports per day has no limit. A heating/cooling cycle that
  swings 0.5–1 °C every 20–40 min can cross 0.3 °C several times per cycle, which adds up
  to 100+ reports a day. How many actually go out is one of the
  [Hardware and manual checks](../todo.md#hardware-and-manual-checks).
- *Too few.* A room that holds within 0.3 °C (little ventilation, say) sends nothing for
  hours, or at all. The app can't tell a steady room from a dead device, and the battery
  state never goes out either.

**Design.** Three rules, all measured against the last committed report (its value and its
time):
- change ≥ 1.0 °C → report now
- change ≥ 0.3 °C → report only if at least 30 min have passed since the last committed
  report
- 4 h or more since the last committed report → report, whatever the change

The first two cap small-change reports at 48 a day while big changes still arrive within one
or two samples. When the hold-off ends, the current filtered value goes out, so the 0.3 °C
error bound still holds after it.

The third rule (the "quiet-room report") reverses the "no heartbeat" decision from the
2026-10-10 review:
- It costs at most 6 reports a day (about 3 mAh), and only in a steady room, where the
  device otherwise sends almost nothing. A room that keeps changing never goes 4 h without
  a report, so it adds nothing there. The Eneloop run logged 6–10 reports a day, so in that
  room it would only fill the long quiet gaps.
- It is an ordinary report. It sends the current filtered value and commits it, which
  restarts the 4 h and moves the 0.3 °C reference. The backoff (1a) and the unpaired flag
  (1b) apply to it with no special case. During a router outage, a steady room now pays the
  same ~12 failed windows a day a busy room already does; 1c makes each one cheaper.
- It needs a good sensor reading, like any report. This comes for free with the rule
  living in `ReportPolicy_Update()`, which a failed read never calls. A dead sensor goes
  silent instead of re-sending old values, so no new log entry for more than about 4 h
  means something is wrong.
- The app shows the device offline between windows, so the cloud log is the only sign of
  life. Checked: the log does show repeated values, so a report with an unchanged value
  is visible there.
- It carries the battery state, so a low battery reaches the app within about 4 h. That
  replaces item 3.
- Don't call it "heartbeat" in code. That already means the Tuya protocol's cmd 0x00 in
  `tuya_link` and the docs.
- Considered, not doing: sending only the DPs that changed (or just temperature) on a
  quiet-room report. It saves nothing. The module asks for every DP itself (cmd 0x08) twice
  per window, and `all_data_update()` answers with all four, so all four go out anyway.
  The three skipped frames are about 15 bytes each, tens of ms against a window of about
  15 s that is mostly boot and association. Answering the module's queries with fewer
  DPs too would go against what the SDK expects, for under 1% of a window.

**Time.** Use the schedule time 1a uses (`next_cycle_ms`), for both the decision and the
commit, not `BSP_GetTimeMs()`. A cycle starts a few ms after its slot, by a different few
each time, so clock time would push the 30 min hold-off to the next cycle about half the
time. Use unsigned subtraction, as everywhere else. After 49.7 days without a commit (only
during a long outage) the elapsed time wraps, which at worst delays one report. Say so in a
comment.

**Where.** [`report_policy.h`](../../libs/src/report/report_policy.h) /
[`report_policy.c`](../../libs/src/report/report_policy.c):
- Add `REPORT_TEMP_DELTA_FAST_C10` (10), `REPORT_HOLDOFF_MS` (30 min) and
  `REPORT_MAX_SILENCE_MS` (4 h).
- `ReportPolicy_Update()` needs the current time. `ReportPolicy_ReportSent()` stores the
  commit time.
- Rewrite the header's "two rules" comment and the `REPORT_TEMP_DELTA_C10` comment (which
  says it is also the knob for how stale the app may get).
- Reword every "no heartbeat" reason: `report_policy.c` (first report after boot),
  `temp_sensor_main.c` (the commit in `RunWifiWindow`), and
  [`firmware_design.md`](../firmware_design.md) sections 1 and 4. The code those comments
  explain stays as it is; only the reason changes. A dropped report would now be repaired
  within 4 h rather than never, which is still too late, and without the first report after
  boot a new device would stay invisible for 4 h.

Add tests in [`report_policy_test.cpp`](../../libs/test/report_policy_test/report_policy_test.cpp):
the fast path, a small change held back, a small change released after the hold-off, a sawtooth
input capped at one report per hold-off, the first report after boot (never held back), a
steady input reporting once every 4 h, and any report restarting the 4 h.
`SaysNothingWhileTheTemperatureHolds` feeds 100 samples (more than 8 h at 5 min), so it has to
stay under 4 h, and its "No heartbeat" section heading has to go. In
[`temp_sensor_main_test.cpp`](../../libs/test/temp_sensor_main_test/temp_sensor_main_test.cpp):
reword the comment on `ADroppedReportIsRetriedOnTheNextCycle`, and add a steady room opening a
report window after 4 h and a failing sensor never opening one.

## 3. Report a battery-state drop once (dropped)

- [x] Dropped 2026-10-11

**Why dropped.** The problem was that battery state only went out with a temperature report,
so a device in a steady room might never tell the app the battery is low. Item 2's 4 h report
now sends it at least every 4 h, which is soon enough for a low-battery warning.

Without the drop alert, the latch and the 3-cycle confirmation have nothing to protect. They
existed so each alert fired exactly once and a single 0 mV reading couldn't latch Low until
the next reset. The reported state stays a fresh reading on every report, and one bad reading
is corrected by the next report. The "no battery hysteresis" item in firmware_design.md
section 9 stays as it is.

## 5. Synchronous DP report: commit on the module's ack and power off right away

- [x] Done 2026-11-11, in firmware_design.md §4 "Delivered means the module said so". Two
  changes from the design below. **One** synchronous report, not four: the SDK's notes
  (protocol.h, item 14) allow no second before the first is answered, and the module takes
  up to 5 s. So the temperature goes last and its answer covers the plain reports sent
  ahead of it. And the fallback is learned once per run: a module that has never answered
  gets the old rule and isn't asked again until a reset; one that has answered before
  and then doesn't is a failed window. The ack wait is 6 s, past the module's own 5 s.
- [x] Corrected 2026-11-18: **one frame with every DP**, sent as the synchronous report.
  The answer turned out to cover only the frame it is for. In the cloud logs of
  11-12..18 about one report in 40–50 arrived as the temperature alone, and the
  firmware had cleared DP 104 and the battery minimums as sent. Tuya's protocol
  allows several DPs per 0x22 frame. See firmware_design.md §4. On the bench on
  2026-11-18 the module answered it and the cloud logged every DP (check 5); a day's
  run is still to come.

**Why.** Today a report counts as sent as soon as the cloud is connected, followed by a
fixed 2 s `WIFI_DRAIN_MS`. With synchronous reporting (cmd 0x22, module answers 0x23 with
the result), "sent" means the module confirmed delivery. The window can also power off as
soon as the ack arrives instead of waiting the fixed 2 s.

**Design.**
- Enable `MCU_DP_UPLOAD_SYN` in [`tuya/protocol.h`](../../tuya/protocol.h). Implement
  `get_upload_syn_result()` in [`tuya/protocol.c`](../../tuya/protocol.c), which currently
  hits an `#error` placeholder, so it sets a flag that `tuya_link` can read.
- Use the `mcu_dp_*_update_syn()` variants only for the cycle's explicit push. Leave the
  answers to the module's own status queries (`all_data_update`) asynchronous. The capture
  shows the module asking once at 0x03 and again at 0x04, so the data may already be
  delivered by then; the sync push is what confirms it.
- The SDK sends one 0x22 frame per DP, so wait for all four acks (or at least temperature's).
  Use a short timeout; if it runs out, fall back to today's behavior (commit on
  cloud-connected).
- `RunWifiWindow` commits only on a successful ack, then powers off.

**Check on hardware:** whether module firmware 3.0.93 answers 0x22 at all, in
[Hardware and manual checks](#hardware-and-manual-checks).

## 6. No state that only the Reset button clears

- [x] Done 2026-11-11

**Why.** On 2026-11-11 every board lost the cloud from about 00:35 to 07:50 (a
house-wide outage). The others came back by themselves within their 2 h pause. The
kitchen board made contact once at about 07:53 (an offline event in the Tuya log with no
online and no DPs), then nothing until its Reset button was pressed at 16:42, when it
reported at once. Its firmware predates item 2, so part of the silence may simply have
been a steady room. But the firmware had three states that only a reset clears, and the
cloud log can't say which, if any, it was in:
- the unpaired latch (item 1b), set by one unpaired answer from the module,
- an I2C bus left busy, after which every read fails and no report is ever due,
- a hang or HardFault: no watchdog, and both fault handlers spun forever.

**Done.**
- Unpaired is re-checked every 2 h (item 1b's note).
- A failed sensor read resets the I2C controller and clocks out a sensor holding SDA
  (`BSP_Sensor_RecoverBus`). So does every boot.
- An IWDG watchdog (18–40 s depending on LSI). It is fed by `Tuya_WaitUntil` and through
  the sleep in 10 s Stops, and only when time really passed. `HardFault_Handler` and
  `Error_Handler` reset the board instead of spinning, and mark the reset as a fault.
- DP 104 `diagnostics`, a line of text that says what happened since the last delivered
  report: why the board restarted, cycles run, failed windows, what state the module was
  in, and failed sensor reads. Kept in the RTC backup registers, so the report after the
  Reset button says what came before it.
- `tools/tuya_logs` shows DP 104 as the `diag` column.

**Checks on hardware:** item 6, in [Hardware and manual checks](../todo.md#hardware-and-manual-checks).

---

## 7. Make sure the module heard the pairing command

- [x] Done 2026-11-12

**Why.** Re-pairing a board often took several presses of the Wi-Fi button, and holding
it for a second or much longer didn't help. The button was checked first. It already
wakes the MCU from an EXTI edge, and a press is confirmed by the level on waking and
50 ms later, which a held press always passes. The holes it does have (a press while
the MCU is awake in a window, a bounce edge in the tens of µs before Stop) don't explain
a long hold failing. The pairing window's reset command (`0x04`) did: it went out once
and nobody checked. A module that missed it carried on to its old network, and the
window closed as if it had paired.

**Done.**
- The window waits up to 2 s for the module's answer to the command and sends it again
  if none comes, up to three times in all.
- DP 104 gains a `p` field after a pairing window: how many there were since the last
  report, how far the last one got (`n` never alive, `x` never answered, `i` answered but
  never pairing, `t` pairing but ran out, `k` pairing then cloud), and how many commands it
  sent. Kept in a fourth RTC backup register (BKP3R), so it survives a Reset press between
  attempts.
- The button handling was left alone at first. Item 8 changed it the same day, once the
  first board flashed with this showed presses going missing.

**Checks on hardware:** item 7, in [Hardware and manual checks](../todo.md#hardware-and-manual-checks).

---

## 8. Don't lose presses made while the board is awake; 0x05 is unpaired

- [x] Done 2026-11-12

**Why.** The first board flashed with item 7 paired, but only after about four presses.
Its DP 104, pushed by the pairing window, read `r=pin c=3 w=2 u=0 m=05 s=0` with no `p`:
- `c=3` with one pairing window means no other press ever ran a cycle. So they were made
  while the board was awake, or lost at the wake check, or during the pairing window
  itself.
- `m=05` is `WIFI_LOW_POWER`. The module had no network and had stopped offering pairing.
  The firmware didn't know the state, so it treated it as a router outage: two full ~29 s
  report windows after the flash, both counted in `w` rather than `u`. A press made in
  either would have been latched, ignored by the sleep after it, and thrown away by the
  50 ms level check five minutes later.

**Done.**
- 0x05 counts as unpaired (`Tuya_IsUnpaired`): a window that finds it ends in ~4 s and the
  device checks back every 2 h. It doesn't count as "pairing" for DP 104's `p` field.
- The button is debounced by the BSP on the 1 ms SysTick (`button_debounce.h`): a press is
  20 ms down without a break, and a held or stuck button is one press. A falling edge wakes
  the MCU from Stop and restarts the count. `BSP_McuSleep` then stays awake until it is
  decided, and only a confirmed press ends a sleep early.
- The last look before Stop is made with interrupts masked, so an edge in that gap ends
  the WFI instead of being handled and forgotten.
- A press during a report window opens a pairing window as soon as that window closes. A
  press during a pairing window is dropped: it was most likely the same person pressing
  again for lack of feedback.
- A press during the 2 s boot delay counts, and so does a button held through the reset.
  **The quick way to re-pair is to hold the Wi-Fi button, press and let go of Reset, then
  let go of the Wi-Fi button:** the first cycle pairs instead of reporting. The debounce
  count starts at zero for that. It used to start full, which ignored a button held at
  power-up.
- The application's own 50 ms check is gone (`BSP_Wifi_TakeButtonPress` replaces
  `BSP_Wifi_TakeButtonEvent` and `BSP_Wifi_ButtonIsPressed`).

**Checks on hardware:** item 8, in [Hardware and manual checks](../todo.md#hardware-and-manual-checks).

---

## Hardware and manual checks

The checks that are done. The open ones are in
[todo.md](../todo.md#hardware-and-manual-checks).

### 5: does module firmware 3.0.93 answer 0x22?

- [x] Done 2026-11-21: yes, the one frame with every DP too. Steps 1 and 2 on the office
  bench (11-18), step 3 on all six boards on 1.1.1 (11-20 to 11-21, below).

**A one-DP 0x22: yes.** The cloud logs settle it. A run whose module never answered would
stop sending 0x22 after its first window, but the doubled `temp_current` row that only the
0x22 builds produce kept appearing days into a run, on kitchen, bedroom, front and office.
DP 104 never read `m=04`, so no answer was a refusal either.

**Still to check: the one frame with every DP (2026-11-18).** Before flashing it to the
boards, on the bench:
1. Capture one report window's UART (logic analyser on PA2/PA3), or time the module's
   rail on the scope. The 0x22 frame now carries every DP (`55 AA 03 22 00 2A ...`, 42 data
   bytes for a usual report). A 0x23 should come back (`55 AA vv 23 00 01 01 cs`, `01`
   taken, `00` refused), and the rail drops right after it, with no 2 s tail.
2. In the cloud log (`tools/tuya_logs`), that window shows every DP it sent: 103, 1, 2,
   3, 4, 102, and 104 after a reset.
3. Run it for a day. No report should arrive as the temperature alone, and none should be
   missing its first DPs.

**On the office board, 2026-11-18** (flashed ~17:50, reports at 17:52, 18:01 and 18:04):
- Steps 1 and 2 pass. The first window of each run (the reflash, then two Reset presses)
  cut the module's supply 2.0 s after power-up, about 0.25 s after the push, instead of
  holding it 6 s. The next reports read `w=0`, so each answer was "taken": a refusal is
  a failed window. The cloud logged every DP of a report with one timestamp; the old
  build's were spread over ~120 ms with the temperature last.
- The UART was sampled at 3.2 kHz, too slow to read the bytes, but the frame lengths and
  their order fit. First the product info answer, then two ~74 ms frames: the 0x22, and
  the plain answer to the module's status query. Then a short frame from the module, and
  the supply is cut.
- Left for the field run: an ordinary report (DP 103, no DP 104), and step 3.

**On all six boards, 2026-11-20 08:13 to 11-21 14:28** (1.1.1, 197 reports, from the cloud
logs):
- All 186 ordinary reports carried 103, 1, 2, 3, 4 and 102 with one timestamp. None arrived
  as the temperature alone. In the week before, 16 of 420 on bedroom, office and front did.
- The 11 reports after a reset carried 104 and every DP but 103. That is by design: the
  first window after a reset has no minimum to send (firmware_design.md, DP 103).
- 16 reports were logged twice, about 100 ms apart, each copy whole and with the same
  values. Most likely the two frames seen on the bench, the 0x22 and the plain answer to
  the module's status query. Harmless.
- One refusal: kitchen's first report after its flash (11-20 11:22) reached the cloud, but
  the next report read `w=1 m=04`. Not seen again in 196 reports. It stays under Open in
  notes/field_run_status.txt. Garden's and roof's refusals before they were paired again
  are another matter: their DP list predates DP 104.

What else it could do:
- **No 0x23:** the first window of a run stays up about 6 s after the push, and later
  windows send plainly, with the 2 s tail. Reports still arrive (the plain answer to the
  module's status query carries them), but unconfirmed, as before item 5.
- **0x23 with `00` on a healthy network:** every report counts as failed, and the board
  retries twice and pauses 2 h, over and over, while the cloud may have the data anyway.
  Don't flash the boards with it. Look at the frame first.

### Sag monitor: DP 101 against the scope

- [x] Done 2026-11-03. With the office Eneloop resting at 1.286 V (DMM), DP 101 read 945 mV and
  the scope's minimum was 961 mV: 16 mV low, so it catches the dips. The gap is within the
  minimum's noise bias plus the scope's DC accuracy. Caveat: DP 101 belongs to the window
  before the one that sends it, so make sure the scope captured that window.

The sag monitor (firmware_design.md section 5) reports the lowest cell voltage under load
as DP 101, one report late. First add the DP on the Tuya platform: ID 101, Value, report
only, 0..3300, step 1, scale 0, unit mV. Without it the cloud drops the value.

Then scope the board input through one window and compare its minimum with the DP 101
the next report carries. The scope showed 0.96 V on the office Eneloop at 1.30 V.
- **Within a few tens of mV:** the monitor catches the dips, and its numbers can be used
  for a loaded-voltage battery gauge.
- **Well above the scope:** the dips are shorter than the ~86 µs a result takes. Drop
  the oversampling for the monitor, or move to DMA.
- **Well below the scope:** suspect noise. A minimum over tens of thousands of samples also
  finds the deepest noise spike and the boost's input ripple. Compare with the scope's
  bandwidth limit off.

### The MCU version in the cloud (2026-11-20)

- [x] Done 2026-11-20: the office board read 1.1.1 in the cloud after its first report on
  1.1.1, at 08:36. The cause was the module being powered off too soon. The drain stays at
  10 s; no shorter value was tried, as it is only spent once per reset. The steps below are
  kept for the record.

The cloud went on showing MCU version 1.0.0 for a board running 1.1.0. Firmware 1.1.1
keeps the module on for 10 s in the first window after a reset, on the guess that the
module was being powered off before it could send the version (firmware_design.md section
7, "The firmware version").

- Flash 1.1.1 on the office board and let it report once. That first window should last
  about 10 s longer than the others: in the cloud log, the gap between `online` and the
  DPs stays a second, and the module stays reachable a little longer.
- Read the cloud's record: the app's device update page, or the firmware endpoint
  (`/v2.0/cloud/thing/{id}/firmware`, the "MCU Module" entry).
- **It says 1.1.1:** the cause is confirmed. Then find how short the drain can be: halve
  WIFI_VERSION_DRAIN_MS, bump the version, flash, read again.
- **It still says 1.0.0:** try 30 s once. If that fails too, remove the board in the app
  and pair it again. If only pairing updates the record, drop the drain: it buys nothing.
