# Review notes — settled items

Things that have already been checked and found **correct, intentional, or harmless**.
Recorded here so they don't get re-raised on every review pass.

Open defects are deliberately **not** listed here — this file is only the "stop looking at
this" list.

| | |
|---|---|
| Design | temp_sensor v2 (EasyEDA Pro) |
| Reviewed against | `P1.schdoc` sha256[:12] `f78c8ce3b915` (schematic V2.1), `PCB1.pcbdoc` sha256[:12] `1248ff5ffc24` (V2.1 board, 58 × 40 mm) |
| Last updated | 2026-11-26, second pass (V2.1 board: full sweep in §8; see also §1.1, §3.3, §4.3, §6.2, §7.1, §8.1, §10.3) |

Datasheet summaries referenced below live in [`../docs/`](../docs/).

**The board was redone for schematic V2.1 on 2026-11-26** (`5f6ea5a80409`): 46 components,
19 nets, 58 × 40 mm where V2.0 was 40 × 40 mm. The cell now sits on the board along the bottom
edge (§10). Four blocks moved without being re-laid out, so what was settled inside each one
on V2.0 still holds:

| Block | Moved by (x, y) mm |
|---|---|
| Boost: U1, L1, C1, C3, C10–C14, R1, R2 | +0.778, +9.224 |
| Module and switch: U2, U5, C6, C7, J4 | +15.338, +0.022 |
| MCU: U4, C2, C4, C5 | +16.889, −0.255 |
| Sensor tab: U3, C9, and the notch | +17.499, 0 |

Coordinates below are for the V2.1 board unless a line names `8a2e19924876`, which is the
V2.0 board in the field.

Since the 2026-11-24 review the schematic changed in two places only: `TP_vBatt` is now
called `batt`, and a new test point `batt_filt` sits on the PA6 node (§6.5).

**Second pass, same day: `f78c8ce3b915` / `1248ff5ffc24`.** Four things changed after the
first sweep, and the whole sweep was run again:

- C17 (10 µF) was added at the load switch's input (§4.3). The board has 47 components.
- The two buttons are now surface-mount (`reset`, `wifi`; §6.2, §8.1).
- The top ground pour no longer runs under the + contact, and the silkscreen carries `+`
  and `-` marks (§10.3).
- R6 moved to the other side of the `wifi` button (§5.1). C8, the `program` header, the
  `batt` and `batt_filt` test points and one mounting hole moved by 1 mm or less.

A number quoted below for `5f6ea5a80409` was measured again on `1248ff5ffc24` and is the
same, unless the line gives a new one.

`1248ff5ffc24` is the board as ordered. The sweep was first run on a copy that differed in
one ground via, which then moved from (27.043, 19.453) to (25.099, 18.666), next to C17's
ground pad. Every other piece of copper is identical, and connectivity, clearances, edges,
holes and the keep-out were run again after the move. U2 also gained a 3D model, which is
only for the render and is not the exact part.

---

## 1. Tooling caveats

### 1.1 `eda_review_export.py` reports false airwires — the board IS fully routed

**The script cannot see copper fill regions.** Its own record table says so:

> `Region      filled polygon; almost always footprint art -> counted only`

It builds copper islands from **tracks, vias and pads only**. Any net routed with a fill
region is reported as unrouted. On this board that produces four bogus flags:

```
- net $1N30: pads sit on 3 separate copper islands -- 2 connection(s) still unrouted
- net $1N61: 3 pads but no copper -- unrouted
- net +3V3:  pads sit on 8 separate copper islands -- 7 connection(s) still unrouted
- net adc_batt: pads sit on 4 separate copper islands -- 3 connection(s) still unrouted
```

All four are routed with net-assigned `Region` fills:

| Layer | Net | Pads covered |
|---|---|---|
| TOP | `$1N61` (SW node) | L1.2, U1.6, U1.7 |
| TOP | `ADC_BATT` | L1.1, C1.2, C11.2, C12.2 |
| TOP | `+3V3` | U1.3, U1.4, C3.2, C13.2, C14.2, C10.2, R2.2 (no longer U5.1, see §4.3) |
| TOP | `$1N30` | U2.8, C6.2, C7.2 |
| TOP | `$1N30` | U5.6 |

Re-running connectivity with fills folded into the island graph (tracks + vias + pads +
fills, width-aware contact) gives **one island per net, 0 airwires**. There are no copper
arcs, so nothing else is being missed. Re-verified on `5f6ea5a80409`: all 19 nets, 0
airwires, 0 overlaps between different nets, and the same four nets still produce the four
bogus flags. The same on `1248ff5ffc24`.

Fold the two solid **pours** in as copper as well, not just the `Region` fills. Without them
`power_GNDREF` fragments into many islands, all false.

**Correction (2026-11-26): the file does hold the poured copper.** Earlier revisions of this
note said pours are exported as outlines only. The `Polygon` records are the outlines, but
each piece of copper the pour actually produced is also there, as a `Region` record with
`POLYGON=<index of the Polygon record>`. Its vertices are `MVX<i>`/`MVY<i>` and its holes are
`H<h>VX<i>`/`H<h>VY<i>`, in units of 1/10000 mil. The V2.0 file has them too. On
`1248ff5ffc24` the top pour is 10 pieces and the bottom pour is 1 (8 and 1 on
`5f6ea5a80409`), and every piece is tied to ground by at least one via. The export script
still reads only the outlines.

`C9.1` reaches GND through a top stub to a via at (55.291, 33.048) and then the bottom
layer; it is *not* pour-fed, because the sensor tab is outside both pours (§3.3).

The failure mode is asymmetric: the script exempts pour-carrying nets from the island
check, so it can only ever produce *false airwires*, never a false "routed". Treat its
`## FLAGS` airwire lines as advisory and confirm against EasyEDA's own DRC.

### 1.2 The cross-check report needs matching file stems

`P1.schdoc` / `PCB1.pcbdoc` don't share a stem, so the script skips
`<stem>.xcheck.txt`. Copy both to a common stem in a scratch directory to get it:

```sh
cp P1.schdoc /tmp/x/temp_sensor.schdoc && cp PCB1.pcbdoc /tmp/x/temp_sensor.pcbdoc
python eda_review_export.py /tmp/x
```

Result for `f78c8ce3b915` against `1248ff5ffc24`: **19 of 19 schematic nets have an identical
pad set on the PCB.**
The only component delta is `U3: no pad for pin 9`, which is intentional — see §3.2.

### 1.3 The `## DESIGN RULES` section is NOT EasyEDA's live rule set — don't check against it

The `.pcbdoc` is an **Altium-dialect export**, and its `DXPRule` records do not carry the
rules EasyEDA actually enforces. The export writes:

```
RULEKIND=Clearance  NAME=copperThickness1oz  GAP=7mil  GENERICCLEARANCE=7mil
```

identically on all three rule packs (1 oz, 2 oz, other) — which looks like a hardcoded
default in EasyEDA's Altium exporter, not anything derived from the design. **The real
clearance is 6 mil.** Checking copper against the exported 7 mil manufactures false
violations; this has already happened once.

The authoritative source is the `.epro2` backup. It is a zip; `temp_sensor.epru` inside it
is plain JSON records separated by `||`:

```json
{"type":"RULE","id":"[\"RULE\",\"SAFE\",\"safeClearance\"]"}
{"ruleState":"DEFAULT","ruleContext":{"safeSpacing":[{"content":[
  [6],[6,6],[6,6,6],[6,6,6,6],[6,6,6,6,6],[6,6,6,6,6,6],[6,6,6,6,6,6,6],
  [10,10,10,10,10,10,10,10],            <- board-outline row
  [6,6,6,6,6,6,6,10,6], ...
  [11.8,...,10,11.8,...],               <- hole row
]}]}}
```

Every copper-object pair — track-to-track, track-to-via, pad-to-anything — is **6 mil**.

**The values are mils even though the record says `"unit":"mm"`** (that field is the display
preference). Two independent confirmations:

- `viaSize`: `defRadius 12.0079`, `defInner 6.0039` — the board's vias are exactly
  `DIAMETER=24mil` (r=12) and `HOLESIZE=12mil` (r=6).
- `trackWidth`: `stroDef 10` → 0.254 mm, the dominant track width on this board.

The matrix also cross-validates against the export's *other* rules, which did survive
translation: the 10 mil row matches `BoardOutlineClearance GENERICCLEARANCE=10mil`, and the
11.8 mil row matches `otherClearance holeClearance:11.8`. Only the generic clearance is
wrong.

`ruleState: "DEFAULT"` means clearance was never customised — it is EasyEDA's stock 6 mil.

**Settled consequence:** a full pairwise clearance sweep of `1248ff5ffc24` (tracks, vias,
pads, net-assigned fills and the poured copper) finds **0 violations of the 6 mil rule**. The
three tightest pairs are:

| Gap | Pair | Layer |
|---|---|---|
| **7.23 mil** | `U5.1` pad (`+3V3`) ↔ GND track | TOP |
| 7.48 mil | `U5.2` pad (GND) ↔ `+3V3` track | TOP |
| 7.53 mil | `U1.2` pad (`$1N51`, FB) ↔ `+3V3` fill | TOP |

The 6.21 mil spot at `U4.11` on the V2.0 board is gone. The poured copper keeps 10 mil
(0.254 mm) from pads of other nets.

---

## 2. Cosmetic artifacts that are not defects

### 2.1 Duplicate case-variant net objects in the PCB — not an issue, DRC is clean

The PCB net table holds 25 nets where the schematic has 19 (24 and 18 on the V2.0 board).
Six exist twice, differing only in case:

`+3v3`/`+3V3` · `adc_batt`/`ADC_BATT` · `power_GNDREF`/`POWER_GNDREF` ·
`uC_reset`/`UC_RESET` · `Wifi_Tx`/`WIFI_TX` · `Wifi_Rx`/`WIFI_RX`

**Every one of the 123 pads sits on one net object of the pair**; the other carries routing
primitives only. Counts for revision `1b172970e7c4` (**bold** = the pad-owning object):

| Net pair | pads | tracks | vias | fills / pours |
|---|---|---|---|---|
| **`adc_batt`** / `ADC_BATT` | **10** / 0 | 8 / 11 | 1 / 0 | – / 1 fill |
| `+3v3` / **`+3V3`** | 0 / **20** | 15 / 28 | – | – / 1 fill |
| `power_GNDREF` / **`POWER_GNDREF`** | 0 / **30** | 21 / 11 | 12 / 79 | – / 2 pours |
| **`uC_reset`** / `UC_RESET` | **4** / 0 | 7 / 3 | – | – |
| **`Wifi_Tx`** / `WIFI_TX` | **3** / 0 | 2 / 8 | – | – |
| **`Wifi_Rx`** / `WIFI_RX` | **3** / 0 | 3 / 15 | – | – |

**Which object owns the pads is not stable across revisions.** For `+3v3` and
`power_GNDREF` it flipped to the uppercase object in this revision (it was lowercase
before); the other four pairs are unchanged. This is cosmetic churn, not a regression — the
cross-check compares nets by their *pad set*, not by name, so it still reports 18/18 and
merely notes `same pads, different name`. Don't chase it.

The copper is galvanically one island per net, DRC passes, and the board is correct.

**Re-importing the schematic will not clear this, and that is expected.** "Update PCB from
schematic" only re-nets *pads*, because EasyEDA owns those through the footprints. It never
touches user-drawn tracks, vias, fills or pours, and it won't drop a net object that still
has copper attached — so the duplicates are self-sustaining. Don't keep re-importing to try
to fix it.

If it ever needs cleaning up (it doesn't for function): select all copper on the wrong-cased
net, reassign the net **from the dropdown** in Properties, then re-run the update so the now-
empty net object is dropped. Typing a name that differs only in case is what creates a second
net object in the first place.

### 2.2 `N copper primitives had no net in the file` (40 in `1248ff5ffc24`, was 54, 52, 36, 40)

Exporter note, not a design problem — it recovers the net from what the copper physically
touches. Related to the fill-region handling in §1.1. On `1248ff5ffc24` all 40 are tracks,
and every one touches copper that has a net.

---

## 3. Sensor — HDC3020 (U3)

### 3.1 Pin configuration matches the datasheet

| Pin | Wiring | Why it's right |
|---|---|---|
| ADDR (2), ADDR1 (7) | both → GND | 7-bit address **0x44**. Datasheet: must be tied directly to GND or VDD, never floating. |
| RESET (6) | → VDD | Datasheet §7.1: tying nRESET to VDD when unused is preferred, avoids EMI-induced glitches. |
| ALERT (3) | **floating** | Datasheet §7.1 explicitly requires ALERT to be left floating when unused. This is correct, not a missed connection. |
| VDD (5) | +3v3, C9 100 nF adjacent | 1.62–5.5 V range; C9 is the recommended local X7R bypass. |

### 3.2 Thermal pad deliberately absent from the footprint

`DFN-8_L2.5-W2.5-P0.50-BL-EP` has 8 pads, no EP land — hence the `U3: no pad for pin 9`
cross-check delta. Datasheet §7.2 note 5 and §2: the thermal pad *may* be left unsoldered,
and doing so is preferred "to minimize thermal mass ... or to measure ambient temperature",
which is this design's job. Intentional.

### 3.3 Thermal isolation is correctly implemented

Verified geometrically against the pour outlines:

- Board outline has a routing notch at x 46.041–51.092, y **30.195**–40.0, putting U3 on a
  peninsula x 51.092–58.0 fed by a 6.9 mm neck. The tab and notch moved with the sensor by
  +17.499 mm in x on the V2.1 board; the y values are V2.0's.
- **Both the top and bottom GND pours are excluded from the sensor tab.** Both pour outlines
  step in to `y ≤ 30.195` for `x > 46.5`, and on `5f6ea5a80409` the poured copper itself
  (§1.1) has **0 mm²** inside the tab on either layer. Matches datasheet §7.2 rule 2
  ("eliminate copper layers below the device") and rule 3 (slots/cutout).
- The tab is fed by discrete traces, not by plane copper.
- C9 is the only component adjacent to U3, per §7.2 rule 1 ("ideally the only onboard
  component close to the device is the supply bypass capacitor").

**Correction (2026-09-05):** an earlier revision of this note claimed the tab is fed by
"four discrete traces only (SDA, SCL, +3V3, GND)". That undercounts.

**Re-measured on `5f6ea5a80409` (2026-11-26): the same six traces as on `8a2e19924876`,
17.499 mm further right.** Copper crossing y = 30.195 mm, x 51–58:

| Layer | Net | Width | Crosses at x |
|---|---|---|---|
| TOP | SDA | 0.200 mm | 52.282 |
| TOP | SCL | 0.200 mm | 53.251 |
| TOP | +3V3 | 0.400 mm | 56.005 |
| BOTTOM | GND | 0.320 mm | 52.282 |
| BOTTOM | GND | 0.450 mm | 55.291 |
| BOTTOM | GND | 0.500 mm | 56.411 |

Total **2.070 mm** of copper through the neck (TOP 0.800 + BOTTOM 1.270), down from ~2.3 mm.
Copper still runs under the package body: **0.944 mm on BOTTOM** (two GND segments, 0.320 mm
wide, down from a single 0.45 mm run of ~1.3 mm) plus 2.500 mm on TOP, which is unavoidable
since the pads are there.

Only the pour exclusion is settled. The neck copper inventory is **not** settled and is
tracked as an open nit, not here — but it moved in the right direction.

### 3.4 I2C pull-ups R3 / R5 = 10 kΩ — settled, do not change again

Changed from 1 kΩ to **10 kΩ** in revision `c60022f58cd2`. Both bounds are satisfied with
margin, so this is closed:

- **Lower bound:** R_min = (3.3 − 0.4) / 3 mA = **967 Ω**, set by the HDC3020's V_OL spec
  (0.4 V at I_OL = 3 mA). The old 1 kΩ met this with essentially no margin; 10 kΩ draws only
  0.29 mA, a 10× margin on the sink current.
- **Rise time:** bus capacitance is ~15–20 pF (HDC3020 4.5 pF max + STM32 ~5 pF + ~1.5 pF
  of trace — 36 mm of 0.2 mm line over a 1.5 mm dielectric is only ~0.4 pF/cm + pads).
  t_r = 0.847·R·C ≈ **169 ns** at 10 kΩ / 20 pF — inside Fast mode's 300 ns and far inside
  Standard mode's 1000 ns. 10 kΩ is the practical ceiling here; don't go higher.
- **Power is a non-argument.** At one sample every few seconds the pull-up energy is ~165 nA
  average at 1 kΩ vs ~17 nA at 10 kΩ — both invisible next to the TPS61021A's 17 µA
  quiescent draw on VOUT.
- **Leakage offset:** (0.5 µA + 0.05 µA) × 10 kΩ = 5.5 mV against a 2.31 V V_IH. Irrelevant.

Anything from ~1 kΩ to 10 kΩ works electrically; 10 kΩ was chosen partly to consolidate the
BOM (§6.4). No reason to revisit.

---

## 4. Boost converter — TPS61021A (U1)

### 4.1 Feedback network is deliberate, don't "correct" it

- R2 = 634 kΩ (top) / R1 = 200 kΩ (bottom) → V_OUT = 0.795 × (1 + 634/200) = **3.31 V**.
- R_bottom 200 kΩ is under the datasheet's 400 kΩ ceiling (§8.1).
- **C10 = 50 pF is not an arbitrary value.** C = 1/(2π·f·R_top) = 1/(2π·5000·634k) =
  **50.2 pF**, i.e. the 5 kHz feedforward zero the datasheet specifies for
  C_OUT(eff) > 40 µF (§8.2). C_OUT here is 114 µF nominal, so the 5 kHz case is the right
  one — not the 50 kHz / 10 pF case from the 3.3 V reference design.

### 4.2 Capacitor selection is in range

- **C_OUT:** C13 + C14 (47 µF) + C3 + C5 + C17 (10 µF) = 124 µF nominal. Recommended window
  is 10–200 µF effective for I_OUT > 0.3 A; comfortably inside after DC-bias derating. C17
  was added on 2026-11-26 for the load switch (§4.3); the 5 kHz feedforward case of §4.1
  still applies.
- **C_IN:** C11 + C12 (47 µF) + C1 + C16 (10 µF) on `adc_batt`, 114 µF nominal.
  Recommendation is 10 µF minimum. **Changed in V2.1:** C16 was added to sit at U1.8 (§4.3),
  and C15 (100 nF) left this net for the battery-sense filter (§6.5).
- **L1** 470 nH is the datasheet reference value (0.2–1.3 µH allowed); 12 A Isat / 9 mΩ is
  heavily over-specified for this load, which is fine.

### 4.3 Power-path copper is adequate — the thin traces are not the current path

- BT1.1 → L1.1 is 5.8 mm of **1.5 mm** track into the `ADC_BATT` fill, about 2 mΩ.
  Worst-case inductor current is ~1.2 A DC at V_IN 1.2 V with a Wi-Fi TX burst. The return
  from BT2 is pour all the way: both BT2 pads sit solid in the top pour, with no thermal
  relief.
- SW and VOUT are **fill regions**, not traces.
- `+3V3` from the boost to the load switch (U5.1) is **21.5 mm of 0.5 mm track**, about
  22 mΩ. On V2.0, U5.1 sat on the VOUT fill. At the module's 0.4 A peaks that is under 10 mV,
  next to about 90 mΩ in the switch itself.
- **C17 (10 µF 0402, the same part as C1) sits at the switch's input** since
  `1248ff5ffc24`: C17.2 is 1.52 mm from U5.1 (pad centres) on a 0.5 mm stub off that track,
  and C17.1 goes straight into the top pour, with a ground via 0.96 mm away. The datasheet
  asks for an input capacitor close to VIN; before C17 the nearest one was 14 mm away.
- Wi-Fi rail (`$1N30`), U5.6 → U2.8, is 6.0 mm of 0.6 mm track plus two fills.
- The 0.254 mm track on `adc_batt` is the feed to R7 and the `batt` test point. U1.8 is fed
  through 0.45 mm.
  **VIN (pin 8) is the IC supply pin, not the power path** — the inductor carries the load
  current.
- Output loop: C3 (10 µF 0402) sits **1.27 mm** from U1's VOUT pads, so the high-di/dt loop
  is short. The 1206 bulk caps sitting further out is not a problem.

The V2.0 board's one open nit here is closed. There, U1.8 reached the bulk caps through
~5 mm of 0.254 mm trace with no local ceramic. **V2.1 adds C16 (10 µF 0402, the same part
as C1), and the board places it at the pin:** C16.2 is 1.30 mm from U1.8 (pad centres),
joined by 1.1 mm of 0.45 mm track, and C16.1 returns to U1's ground pad through the top
pour.

---

## 5. Load switch — TPS22919 (U5)

### 5.1 The ON pull-down (R6) is optional — it is now fitted, and that is fine either way

**Superseded 2026-09-20.** Earlier revisions of this note said "do not add a pull-down
resistor". **R6 (10 kΩ, 0603, C98220) was added on `Wifi_On` in `fa324c6c4f47`** and is
present on the V2.1 board at (35.656, 19.890), on the `Wifi_On` track between U5 and U4
(it was at (23.977, 19.788), next to U5, until C17 took that place). Leave it.

The original reasoning still stands — the TPS22919 has an internal **smart pull-down** on the
ON pin that holds it low while the driver is high-impedance, and STM32 I/Os are analog inputs
during and after reset, so the internal pull-down already covers the float-through-reset case.
R6 is therefore redundant, not wrong.

It is also free in the only place that matters. R6 draws **0 A while the Wi-Fi is off**
(PA4 low) and 3.3 V / 10 kΩ = **330 µA only while PA4 is high** — i.e. only while the T3-3S
is already drawing 50–350 mA. Against the boost's 17 µA quiescent draw and the 3.97 µA burnt
continuously by the R1/R2 feedback divider, it changes nothing in the sleep budget.

So: **don't add a second one, and don't remove this one.** Both states are defensible; the
board is built with it.

### 5.2 QOD (5) is tied to VOUT — required, do not open it again. NC (4) is unconnected

**Superseded 2026-11-24.** Earlier revisions of this note called an unconnected QOD
"intentional". The field run showed that was wrong.

With QOD open, nothing discharges the module rail once the switch opens, and the datasheet
says so itself (§8.3.3: "the output will remain floating after the switch is disabled"). The
firmware parks the UART pins as analog, so the module's own leakage is the only drain. On the
V2.0 boards the T3-3S then failed to start in the first window after about an hour or more
of idle (diagnostics `m=ff`, nothing readable from the module), and the retry 5 min later
worked. The kitchen board failed 26 of 27 such windows. A scope probe on the rail hides the
fault, because its 1 MΩ drains the rail.

**Schematic V2.1 ties U5.5 (QOD) to the VOUT net.** This is one of the three connections the
datasheet lists (pin table and §8.3.3: QOD shorted to VOUT, internal 24 Ω typical). Fall time
is about 0.4 ms at 10 µF. On V2.0 boards the same thing is a solder bridge across pins 5–6.
It was fitted on the kitchen board on 2026-11-16 and the bedroom board on 2026-11-17, and
every long-idle window went through first try afterwards (kitchen 10 of 10 by 11-18).

One consequence: with the switch off, anything that feeds the rail now drives 24 Ω to
ground. The firmware must keep PA2/PA3 parked whenever the rail is off (it does; the boot
case was fixed in 933a6ff).

NC (4) is unconnected, as the datasheet intends.

---

## 6. MCU — STM32L010F4P6 (U4)

### 6.1 Every alternate function is legal for TSSOP20

| Signal | Pins | AF |
|---|---|---|
| I2C1 SCL / SDA | PA9 / PA10 | AF1 / AF1 |
| **LPUART1 TX / RX** | PA2 / PA3 | **AF6 / AF6** |
| SWDIO / SWCLK | PA13 / PA14 | AF0 |

Checked against the TSSOP20 signal-availability table. PA8 is not bonded on this package,
so PA9 is the only MCO pin — not used here.

**Correction (2026-09-22): the Wi-Fi UART is LPUART1, not USART2.** Earlier revisions of this
note recorded USART2 (AF4), because that was the obvious reading of the schematic before any
firmware existed. The `temp_sensor_STM32L010F4` CubeMX project assigns **LPUART1** (AF6) to the
same two pins. **Both are legal on PA2/PA3 and the board does not care** — the copper is
identical either way — so this is not a defect in either place.

LPUART1 is the better choice here and should not be "corrected" back:

- **It can sit armed in Stop mode for 0.01 µA.** Both peripherals do start-bit wakeup from
  Stop, but the datasheet's Stop-mode adder table lists LPUART1 at 0.01 µA and does not list
  USART2 at all. In run mode the two are a wash (8.3 vs 8.5 µA/MHz in Range 1), so Stop is
  the whole argument.
- The Tuya MCU SDK in [`../tuya/`](../tuya/) needs a byte-level RX interrupt that stays armed
  ([`protocol.c`](../tuya/protocol.c), porting notes: "it is recommended not to turn off the
  serial port interrupt … the interrupt will cause the serial port packet to be lost"). The
  module talks whenever it likes, so the MCU has to be listening for the whole time the Wi-Fi
  rail is up — being able to do that from Stop rather than Sleep is worth real current.
- **Caveat:** none of that is free today. LPUART1 is clocked from PCLK1 in the current CubeMX
  project, and PCLK1 stops in Stop mode, so the wakeup path is unavailable until the LPUART1
  kernel clock is moved to HSI16. There is no LSE on this board (§9), so LSE is not an option.

USART2 remains available on the same pins as a fallback if LPUART1 ever proves awkward.

### 6.2 Reset and boot circuitry is per datasheet

- **NRST:** C8 100 nF to ground plus the Reset button. Datasheet §13.3 asks for exactly the
  100 nF cap and nothing else. **No external pull-up or reset IC is needed** — the pin has a
  permanent internal pull-up and the device has POR/PDR/BOR.
- **BOOT0 (PB9, pin 1):** R4 10 kΩ pull-down for normal Flash boot. Input-only pin, correct.
  R4 moved from 0402 to **0603** in revision `c60022f58cd2` (see §6.4); clearances re-checked
  — 0.215 mm to C8, 0.503 mm to the U4 pin-1 pad, both well over the 6 mil rule.
- **Wifi button on PA7:** switch to GND relying on the internal pull-up (25–65 kΩ). Adequate;
  debounce is a firmware concern.
- **Both buttons are CAX-TS3425UA-3x4x3.7-260LB (LCSC C55072384) since `f78c8ce3b915`**,
  a 4-pin surface-mount tactile switch. Its drawing ties pins 1–2 together and pins 3–4
  together, with the contact between the two pairs. `reset` uses pins 2 (NRST) and 4
  (ground); `wifi` uses pins 1 (PA7) and 3 (ground). Each takes one pin from each pair, so
  both are wired correctly. The other two pins of each switch have no net on purpose (§9).

### 6.3 VDDA and VDD share the +3v3 rail

Required — the datasheet mandates they come from the same source within 300 mV, and there is
no separate VSSA pin on TSSOP20 (VSSA is internally bonded to VSS, pin 15).

### 6.4 R3 / R4 / R5 / R6 are deliberately the same part

All **four** are now **YAGEO RC0603FR-0710KL, 10 kΩ ±1% 0603, LCSC C98220**. R3/R5 are the
I2C pull-ups (§3.4), R4 is the BOOT0 pull-down (§6.2) and **R6 is the `Wifi_On` pull-down
(§5.1, added 2026-09-20)**; they share a value and a footprint purely to cut a line from the
BOM and a reel from assembly. The 0402→0603 change on R4 and the 1 kΩ→10 kΩ change on R3/R5
are the same decision, not two unrelated edits. Don't "optimise" one of them back to a
different part — one reel now covers four placements.

### 6.5 Battery sense filter: R7 10 kΩ + C15 100 nF into PA6 (V2.1)

`adc_batt` → R7 → PA6, with C15 from PA6 to ground. U1's EN and VIN and the `batt` test
point (called `TP_vBatt` until `d6b094fbf620`) stay on the unfiltered net, so a scope on
`batt` shows the raw cell voltage and the ADC does not. Time constant 1 ms (corner 159 Hz).

A second test point, `batt_filt`, sits on the PA6 node. It shows what the ADC sees. Whatever
is connected to it loads the 10 kΩ source: a 1 MΩ probe pulls the reading down by 1 % (about
13 mV), a 10 MΩ one by 0.1 %. Don't leave anything on it during a run whose battery numbers
matter.

**The 10 kΩ source is not a problem for the ADC — don't flag it.** C15 sits at the pin, and
it is about 12,000 times the ADC's sampling capacitor (about 8 pF):

- One sample moves the pin by less than 0.1 mV.
- With the sag monitor running (about 23,000 samples a second on this channel), the average
  current through R7 is at most ~0.24 µA, which is ~2.4 mV.
- PA6 leakage of ±50 nA across R7 is 0.5 mV.

The V2.1 board places C15 at the pin: C15.2 is 2.40 mm from U4.12 (pad centres), joined by
1.6 mm of 0.254 mm track. R7 sits at the battery end, 24 mm of track away, with two vias and
a 1.8 mm hop on the bottom. That is the right way round. The long track is on the capacitor's
side of R7, so what it picks up is shunted by C15.

R7 also limits the current into PA6's protection diodes when a cell is in and VDD is not up,
or the cell is reversed (about 0.13 mA).

**What it changes in the firmware's readings** (firmware_design.md §5, the sag monitor):

- **DP 103 and the gauge: no change.** They use the lowest point of a ~22 ms average, and a
  1 ms filter in front of it changes that negligibly. The damaged flag (DP 102) follows.
- **DP 101 changes meaning.** It was the lowest single reading; on V2.1 it is roughly the
  lowest 1 ms average. It always lies between the raw minimum and DP 103, so it can never
  show less than DP 103 does.
  - A sag that lasts through a transmit burst (tens of ms) reads in full.
  - Dips much shorter than 1 ms are averaged. Estimates: the bursts to 0.8 V on every other
    sample pair read about 1.0 V, and a 1 ms dip to 0.40 V from 1.34 V reads about 0.75 V.
  - DP 101 from a V2.1 board does not compare with DP 101 from a V2.0 board, or with a scope
    minimum on `batt`.
- **Field data behind "still enough"** (cloud logs to 2026-11-24, V2.0 boards, no filter):
  - On the poor holders of 2026-11-06/07, the raw minimum read mostly 380–410 mV while
    DP 103 read mostly 570–1050 mV, on four boards.
  - Since the holders were fixed, no board has sent a DP 101 at all (every raw minimum
    ≥ 1000 mV) and DP 103 has not gone below 1254 mV on any of the six.
  - So a bad cell or path shows as hundreds of millivolts even in the 22 ms average.

---

## 7. Wi-Fi module — T3-3S (U2)

### 7.1 Antenna keep-out — no copper of any kind, pours included

The keep-out `Region` is declared at x 25.689–33.689, y 28.418–40.418 (8.00 × 12.00 mm) and
belongs to the U2 footprint, so it moves with the module. Re-verified on `5f6ea5a80409`:
**no track, via, pad or net-assigned fill intersects it — 0 hits.** The poured copper (§1.1)
has **0 mm²** inside it on both layers; each pour stops at the keep-out's edge. The nearest
other copper is a GND via 0.57 mm away.

The paragraph below is history. It was written before the poured copper was found in the
file.

**Correction (2026-09-05):** an earlier revision of this note claimed the tests also showed
"no copper on either the top or bottom pour". That claim was unsound — both pour *outlines*
span the keep-out (the keep-out centre is inside both), and pours are exported as outlines
only, so the file records nothing about whether the pour was actually subtracted there.
EasyEDA does honour a keep-out `Region` when it pours, but **that can only be confirmed in
EasyEDA's own DRC / plot preview**, never from the `.pcbdoc`. Same blind spot as §1.1.

### 7.2 CEN is header-driven, not MCU-driven

`J4.3 → U2.3 (CEN)` with no MCU connection. The module has an internal pull-up on CEN, so it
runs by default; the module is power-gated by U5 instead of being held in reset. Intentional
topology.

### 7.3 Unused module pins

NC (1), ADC (2), P48 (4), P24 (5), P32 (6), P34 (7), P19 (10), TX1 (11), RX1 (12), P36 (13),
P18 (14) are all left open by design.

### 7.4 UART crossover is correct as of `c60022f58cd2` — do not "fix" it back

The MCU↔module UART was **wired straight through (TX→TX, RX→RX) in the previous revision**
and could never have linked. It was corrected in `c60022f58cd2`. Current, correct wiring:

| Net | Members | Direction |
|---|---|---|
| `Wifi_Rx` | J5.1, **U2.16 = TX0**, U4.9 = PA3 (LPUART1_RX / USART2_RX) | module → MCU |
| `Wifi_Tx` | J5.2, **U2.15 = RX0**, U4.8 = PA2 (LPUART1_TX / USART2_TX) | MCU → module |

Net names are **MCU-centric**: `Wifi_Rx` is the MCU's receive line and therefore lands on the
module's *transmit* pin. That looks like a crossed net name at a glance and has already been
"corrected" once in the wrong direction. The rule to check against is the pin function, not
the net name — `U4.9`/`PA3` must sit with `U2.16`/`TX0`.

J5 pins 1 and 2 swapped with this change, so **any bench notes or jumper harness made before
`c60022f58cd2` are now wrong.** J5 carries no pin labels on silkscreen (only the designator);
pin 1 is identifiable solely by its square pad — confirmed in copper on `8a2e19924876`
(J5.1 is `RECTANGLE`, J5.2/J5.3 are `ROUND`).

**Re-confirmed correct on `fa324c6c4f47` (2026-09-20)** against the TSSOP20 pinout in
[`../docs/microcontroller/stm32l010f4-tssop20.md`](../docs/microcontroller/stm32l010f4-tssop20.md):
pin 8 = PA2 = TX sits on `Wifi_Tx` with U2.15/RX0, and pin 9 = PA3 = RX sits on `Wifi_Rx`
with U2.16/TX0. PA2 is TX and PA3 is RX on **both** USART2 (AF4) and LPUART1 (AF6), so the
crossover check is unaffected by which peripheral the firmware picks (§6.1).

`P1.sch.txt` was regenerated on 2026-11-26 from schematic V2.1 (`f78c8ce3b915`) and shows the
correct wiring. Its header carries the sha of the `.schdoc` it came from; if that no longer
matches the `.schdoc`, regenerate it before reading it. A stale copy once showed the old
straight-through wiring.

---

## 8. Fabrication / DFM — swept clean on `1248ff5ffc24` (2026-11-26)

The sweep of 2026-09-20 (V2.0 board, `8a2e19924876`) was run again on the V2.1 board, this
time with the poured copper included (§1.1): first on `5f6ea5a80409`, then on
`1248ff5ffc24`, which the table shows. All of this **passed** and does not need re-running
unless the board changes:

| Check | Rule | Result |
|---|---|---|
| Copper-to-copper clearance | 6 mil (§1.3) | **0 violations**; tightest 7.23 mil |
| Copper-to-board-edge | 10 mil | **0 violations**; pours 0.264 mm, everything else ≥ 0.49 mm |
| Plated hole to copper of other nets | 11.8 mil | **0 violations**; tightest 0.362 mm |
| Mounting holes (3 × 2.4 mm, unplated) to copper | — | 0.254 mm to the GND pours; no signal copper within 2.5 mm of a hole centre |
| Connectivity, fills+pours folded in | — | **0 airwires**, 19/19 nets one island, 0 shorts |
| Schematic ↔ PCB pad sets | — | **19/19 identical**; only delta `U3` pin 9 (§3.2) |
| Silkscreen lines on solderable copper | — | **none** |
| Designators on silkscreen | — | all 47 present; `U2`'s lies on the module overhang, off the board |
| Cell polarity on silkscreen | — | `+` by BT1 and `-` by BT2, 3 mm tall, outside the cell's outline (§10.3) |
| Pin-1 marker on THT connectors | — | present in copper (square pad) on J4, J5, program |
| Header labels against nets | — | J4 `3v3`/`gnd`/`EN`, J5 `gnd`/`tx`/`rx`, program `gnd`/`dio`/`clk`/`rst` all sit beside the right pin |
| Via annular ring | 0.13 mm | 104 vias, 0.305 mm drill / 0.610 mm pad → **0.152 mm** |
| THT annular ring | 0.13 mm | **0.300–0.350 mm** |
| Narrowest track | fab min | **0.200 mm** (SDA/SCL) |
| Via tenting | — | all 104 tented (mask expansion −1000 mil) |
| Stackup | — | 1 oz outer, 1.51 mm core → 1.6 mm finished |

### 8.1 Footprints were checked against the datasheets — they are right

| Part | Board land | Datasheet | Verdict |
|---|---|---|---|
| U1 TPS61021A DSG0008A | 0.249 × 0.521 mm, 0.5 pitch, rows 1.9 mm; EP 1.600 × 0.899 | 0.25 × 0.55, 0.5 pitch, rows 1.9; thermal land 0.9 × 1.6 | **exact match**; EP tied to GND as the datasheet requires |
| U3 HDC3020 DEF0008A | 0.701 × 0.249 mm, 0.5 pitch, rows 2.4 mm, no EP land | 0.6 × 0.25, span 2.3 mm | IPC-style land with outward fillets rather than TI's minimal span — **fine**, and the missing EP land is deliberate (§3.2) |
| U4 STM32L010F4P6 TSSOP-20 | 0.363 × 1.742 mm, 0.65 pitch, rows 5.74 mm | body 6.5 × 4.4, lead span 6.4 | standard IPC land, **fine** |
| BT1, BT2 MY-AA-03 | 3.96 × 5.10 and 3.96 × 2.33 mm, 11.61 mm between centres | drawing TER-161 | **exact match** (§10.2); paste opening = pad |
| U5 TPS22919 SC-70-6 | 0.599 × 0.419 mm, 0.65 pitch, rows 1.9 mm | DCK | **fine** |
| `reset`, `wifi` CAX-TS3425UA | 1.30 × 0.70 mm, centres 4.50 × 2.15 mm | lands 0.8 × 0.7 at 4.4 × 2.1; leads 4.7 ± 0.2 tip to tip, body 4.2 × 3.4 | land runs 0.55 mm past the lead tip and 0.5 mm under the body — **fine**; pin numbering matches the drawing (§6.2) |
| U2 T3-3S | 2.2 × 1.1 mm pads, 2.0 mm pitch, rows 15.002 mm | body 16 ± 0.35 × 24 ± 0.35 mm | castellated land, 0.6 mm of pad outside the module edge for the fillet — **fine** (but see §8.2) |
| L1 MWSA0518S | 2.499 × 1.900 mm, 4.1 mm apart | 5.2 × 5.4 body | **fine** |

Component body outlines live on **MECHANICAL7** and are trustworthy — U4 measures exactly
6.50 × 4.40 mm, U1 2.00 × 2.00, U3 2.50 × 2.50, C11 1.60 × 3.20. Use that layer, not the
silkscreen, when checking mechanical fit.

### 8.2 U2 overhangs the board edge by 7.00 mm — verified, flagged, not settled

The T3-3S body (MECHANICAL7 on `5f6ea5a80409`: x 21.689–37.689, y **23.018–47.018**) runs
past the board's top edge at y = 40.000 by **7.02 mm**, as on the V2.0 board. All 16 pads are on the board (y 24.518–38.518), so
this is electrically fine and looks deliberate — hanging the antenna end off the carrier board
is the standard way to keep it away from ground copper, and Tuya asks for 15 mm of clearance
to metal.

**This is recorded as verified-and-intentional, not as a defect** — but it is *not* a
"stop looking" item, because it constrains every board house:

- the panel needs ≥ 7 mm of clearance or a rail cutout on that edge;
- the board cannot sit flat on a conveyor during assembly;
- the module is cantilevered on its solder joints — handle the assembled boards by the PCB.

Tell the assembler about it explicitly when placing an order.

### 8.3 Decoupling placement is good

Distance from each supply pin to its nearest bypass cap on the same net, pad centre to pad
centre, on `1248ff5ffc24`:

| Pin | Nearest cap | Distance |
|---|---|---|
| U4.16 VDD | C2 100 nF | 1.83 mm |
| U4.5 VDDA | C4 100 nF | 1.69 mm |
| U1.3/U1.4 VOUT | C3 10 µF | 1.28 mm |
| U3.5 VDD | C9 100 nF | 1.33 mm |
| U2.8 VBAT | C7 100 nF | 2.24 mm |
| U1.8 VIN | C16 10 µF | 1.30 mm |
| U4.12 PA6 (battery sense) | C15 100 nF | 2.40 mm |
| U5.1 VIN (load switch) | C17 10 µF | 1.52 mm |

On the V2.0 board the U1.8 row was the one exception: C1 at 5.39 mm, with nothing closer.
C16 closes it (§4.3). C17 was added on `1248ff5ffc24`; before it, U5.1 had no capacitor
within 14 mm.

---

## 9. Summary of intentionally unconnected pins

Do not flag these as missed connections:

| Part | Pins | Reason |
|---|---|---|
| U3 HDC3020 | ALERT (3) | Datasheet **requires** floating when unused |
| U3 HDC3020 | EP (9) | No land in footprint — minimises thermal mass, §3.2 |
| U5 TPS22919 | NC (4) | No function. **QOD (5) is no longer on this list:** it must be tied to VOUT (§5.2) |
| U2 T3-3S | 1, 2, 4, 5, 6, 7, 10, 11, 12, 13, 14 | Unused peripherals |
| U4 STM32 | PC14, PC15, PA0, PA1, PB1 | No LSE crystal, no external HSE clock, spare I/O |
| `reset` | 1, 3 | Pin 1 is the same contact as pin 2 inside the switch, pin 3 the same as pin 4 (§6.2) |
| `wifi` | 2, 4 | Pin 2 is the same contact as pin 1, pin 4 the same as pin 3 |

---

## 10. Battery contacts — MY-AA-03 (BT1, BT2), schematic V2.1

V2.1 removes the JST connector `SC1` and puts the AA cell on the board, between two MYOUNG
MY-AA-03 spring contacts (LCSC C19184098, drawing TER-161 in
[`../docs/manifest.json`](../docs/manifest.json)). The same part is used at both ends.

### 10.1 Both pads of a contact are on one net — correct

BT1.1 and BT1.2 are on `adc_batt` (cell +). BT2.1 and BT2.2 are on ground. Each contact is
one stamped piece of steel with two solder feet, so its two pads are the same node. This is
not a duplicated pin or a shorted part.

### 10.2 The footprint matches the manufacturer's drawing

`BAT-SMD_MY-AA-03`, read from the 2026-11-23 `.epro2` backup:

| | Footprint | Drawing |
|---|---|---|
| Pad 1 (large) | 3.96 × 5.10 mm | 3.96 × 5.10 mm |
| Pad 2 (small) | 3.96 × 2.33 mm | 3.96 × 2.33 mm |
| Pad centres | 11.61 mm apart | 15.57 mm over both pads = 11.61 mm between centres |

The part is surface-mount only. Nothing goes through the board.

### 10.3 The contacts are placed as the drawing asks (board `1248ff5ffc24`)

How the part sits, read from the drawing's side and front views at high zoom:

- The upright stands over the **small** pad (2). A tab 2.35 mm wide, cut from the base of the
  upright, is what solders to that pad.
- The foot runs from the upright towards the middle of the cell and ends in a tongue
  5.08 mm wide and 4.30 mm long. The tongue solders to the **large** pad (1).
- Between the two, the foot is stepped up by about 0.25 mm, one thickness of the steel. It
  is 6.35 mm wide there and does not rest on the board.
- The face of the dimple is level with the inner edge of the small pad, to about 0.1 mm. So
  the drawing's `L` (48.30 mm for AA, between the inner edges of the two small pads) is the
  free gap between the two dimples. An AA is 49.2–50.5 mm long, so each spring gives
  0.4–1.1 mm.

On the board:

| | Board | Drawing |
|---|---|---|
| Small pads, inner edge to inner edge | 48.348 mm (x 4.699 and 53.047) | 48.30 mm |
| Footprint origins | BT1 (8.524, 4.080) rot 0, BT2 (49.222, 4.080) rot 180, 40.698 mm apart | — |
| Small pads outward, large pads under the cell | yes, both | yes |
| Copper span | x 0.739–57.007, 0.74 mm inside each board edge | — |

- BT1 is the + end (`adc_batt`), BT2 the − end (ground). The silkscreen says so since
  `1248ff5ffc24`: a `+` at (0.52, 8.31) and a `-` at (55.29, 7.55), each 3 mm tall. Both are
  beside the uprights, outside the cell's outline, so they stay readable with a cell in.
- **No ground copper on the top layer under the + contact.** The top pour's outline now
  leaves out the corner x < 17.65, y < 8.47, and the poured copper has 0 mm² under BT1. The
  nearest top-layer ground is 1.34 mm from BT1.1 and 3.22 mm from BT1.2. The only top copper
  there is BT1's own net. The bottom pour is unchanged under it. BT2 sits in the top pour,
  which is its own net.
- The cell's axis is at y = 4.08 mm, 9.75 ± 0.3 mm above the board. An AA is 14.5 mm across
  at most, so in plan it covers y −3.17 to 11.33: **it overhangs the bottom edge of the board
  by 3.2 mm**, and its underside is about 2.5 mm above the board on the axis.
- Nothing under the cell is taller than an 0402. C5, C15 and the edge of L1 are under its
  rim, where the cell is more than 5 mm above the board.
- **One of the three mounting holes, at (29.000, 4.488), is under the cell**, 0.4 mm off its
  axis. Whatever goes through it has to stay under the 2.5 mm.
- The `program` header's nearest pin (ground) is 9.65 mm from the cell's axis. A 2.54 mm
  connector housing on it clears a 14.5 mm cell by about 1.1 mm (0.3 mm before the header
  moved on `1248ff5ffc24`).
- The `wifi` button is 3.7 mm tall and its body starts 2.8 mm from the cell's outline. The
  `reset` button is 14 mm from it.
- The cell is 17 mm or more from the antenna keep-out, and more from the antenna itself on
  the overhang. The T3-3S wants 15 mm to metal (§8.2).
- Nothing holds the cell sideways except the two dimples. The enclosure cradle does that.

### 10.4 No reverse-polarity protection — known and decided, not a missed part

The contacts are symmetric, so a cell fits either way round. Reversed, it conducts through L1
and the body diode of U1's low-side switch, limited only by the cell. R7 protects PA6
(§6.5), but U1 would not survive.

The plan since 2026-11-22 is that the enclosure keys the + end and no part is added to the
board. The silkscreen marks the polarity for a bare board (§10.3). The proposal was a collar with a hole about 6 mm across in front of the + contact.
A series FET would work against the design: path resistance is what limits it (the boost
collapses at 2·√(P·R)), and one cell gives a FET little gate drive.

Don't re-raise it as a schematic defect. Do check that the enclosure really keys the cell.
