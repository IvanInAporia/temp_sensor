#pragma once

// Battery gauge for the single NiMH cell that feeds the boost converter.
//
// Arithmetic over millivolt readings, with whatever it has to remember held by
// the caller, so the curve is something the host tests can pin down rather
// than something only a bench discharge can check.
// Taking the readings is the BSP's job (BSP_Battery_ReadMv for the cell at
// rest, BSP_Battery_StopSagMonitor for its lowest under load). Only the
// arithmetic of the sag monitor's samples is here, so the tests can reach it.

#include <stdbool.h>
#include <stdint.h>

/* Tuya DP 3 (battery_state) is an enum with exactly these three values, in
 * this order. The wire values are the enum indices, so do not reorder.
 */
typedef enum {
    Battery_State_Low    = 0,
    Battery_State_Middle = 1,
    Battery_State_High   = 2,
} Battery_State;

/* State of charge, 0..100, from a cell voltage in millivolts.
 *
 * Clamps at both ends: anything at or above the full-charge anchor reads 100,
 * anything at or below the empty anchor reads 0. A reading of 0 mV (the BSP's
 * "could not measure") therefore reads 0 %, which is the safe direction -- it
 * cannot make a flat cell look charged.
 */
uint8_t Battery_PercentFromMv(uint16_t mv);

/* The three-level indicator the Tuya DP carries, from a percentage.
 *
 * Stateless. What keeps a level that sits on a threshold from alternating is
 * the percentage it is given: Battery_Gauge's, which only goes down.
 */
Battery_State Battery_StateFromPercent(uint8_t percent);

/* --- The sag: what the cell can still deliver -------------------------------
 *
 * A cell can have plenty of charge and still be unable to power a report: the
 * boost draws roughly constant power, and a cell whose path has too much
 * resistance collapses under it. How far a window pulls the cell down says
 * where that happens. See battery.c for the derivation.
 */

/* --- The sag monitor's samples -----------------------------------------------
 *
 * The sag monitor (BSP_Battery_StartSagMonitor) samples the cell from an
 * interrupt, as raw ADC pairs: the cell, then VREFINT right after it. The cell
 * voltage goes as cell / vrefint, so pairs are compared by that ratio and a
 * 3.3 V rail that sags with the cell cannot read it high. The arithmetic is
 * here rather than in the BSP so the host tests can pin it down.
 *
 * Two things are kept over a window:
 *
 *  - The lowest single pair (DP 101). On the scope this is one dip per
 *    window, about a millisecond long, to 0.4-0.5 V even on brand-new cells.
 *    The module rides it out.
 *  - The lowest point of a running average, where each pair counts for 1/128
 *    (DP 103, and what the gauge uses). At the monitor's pair every ~171 us
 *    that averages over ~22 ms: long against that dip, which moves it ~1/20
 *    of the way, and short against the module's busy time, so a cell that
 *    sags for a tenth of a second or more shows in full.
 */

/* One raw pair. vrefint 0 means none. */
typedef struct {
    uint16_t cell;
    uint16_t vrefint;
} Battery_AdcPair;

/* A running average of pairs, in 1/128ths of a count, so none of a pair's
 * weight is lost to rounding. vrefint 0 means none. */
typedef struct {
    uint32_t cell;
    uint32_t vrefint;
} Battery_AdcAverage;

/* What one window's samples came to so far. */
typedef struct {
    Battery_AdcPair    lowest;
    Battery_AdcAverage average;
    Battery_AdcAverage lowest_average;
} Battery_SagSamples;

void Battery_SagSamplesReset(Battery_SagSamples* samples);

/* One pair from the ADC, 10-bit counts. A pair whose VREFINT reads 0 is not a
 * reading, and is skipped. The first pair of a window starts the average, so
 * no window opens with a dip from 0. */
void Battery_SagSamplesAdd(Battery_SagSamples* samples, uint16_t cell_raw, uint16_t vrefint_raw);

/* The lowest single pair, and the lowest point of the average rounded back to
 * counts. Both {0, 0} until a pair has been added. */
Battery_AdcPair Battery_SagSamplesLowest(const Battery_SagSamples* samples);
Battery_AdcPair Battery_SagSamplesLowestAverage(const Battery_SagSamples* samples);

/* The resting voltage, in mV, below which this cell on this board could no
 * longer power a transmit burst -- its collapse voltage -- from one window:
 * the resting voltage just before it and the lowest the window pulled the cell
 * to. 0 when there is nothing to go on: no sag, a 0 for either reading, or a
 * resting reading above 2 V, which no AA gives -- so the result is at most
 * 2000 mV.
 *
 * A cell pulled to half its resting voltage or below is already past the most
 * it can deliver, and reads as collapsing at its resting voltage. Otherwise
 * the value reads at most 9 mV high between 1.05 and 1.35 V, never low.
 */
uint16_t Battery_CollapseMv(uint16_t rest_mv, uint16_t min_mv);

/* A running estimate of a cell's collapse voltage over its windows, which no
 * single window can raise.
 *
 * Each window is paired with the one before it, and only the lower of the two
 * -- the less alarming -- goes in: a lone deep window is never seen, while two
 * in a row are. So the trend starts with a cell's second window, from the lower
 * of its first two. After that each one is weighed at 1/4 and pulls it 15 mV at
 * most.
 *
 * The caller resets it when the cell changes. 0 mV means fewer than two windows
 * have been measured on this cell.
 */
typedef struct {
    uint16_t quarter_mv;
    uint16_t last_mv;    /* the previous window's collapse voltage, 0 for none */
} Battery_SagTrend;

void     Battery_SagTrendReset(Battery_SagTrend* trend);
/* collapse_mv as Battery_CollapseMv returns it; 0 is ignored. */
void     Battery_SagTrendAdd(Battery_SagTrend* trend, uint16_t collapse_mv);
uint16_t Battery_SagTrendMv(const Battery_SagTrend* trend);

/* State of charge, 0..100, of what the cell can still deliver to a report.
 *
 * Battery_PercentFromMv with the 0 % point moved up to 50 mV above the collapse
 * voltage, and the rest of the curve stretched back over the scale -- so a
 * full cell still reads 100, and 0 % arrives while reports still get out. A
 * collapse voltage of 0 (not known) or low enough to leave the 0 % point where
 * it was gives Battery_PercentFromMv unchanged.
 */
uint8_t Battery_UsablePercentFromMv(uint16_t rest_mv, uint16_t collapse_mv);

/* Whether a cell with this collapse voltage sags far more than a healthy one:
 * probably old or damaged, or held by a poor contact. False for 0.
 */
bool Battery_IsDamaged(uint16_t collapse_mv);

/* --- The gauge: what the app shows -------------------------------------------
 *
 * One resting reading is a single 10-bit conversion of the cell and one of
 * VREFINT. A count of either is ~3.3 mV, which the plateau of the curve turns
 * into 3-4 %: in the November 2026 logs the percentage moved up on a quarter
 * of all reports, by up to 7 %, while the cell fell 1-3 mV a day. Temperature
 * and the time since the last window had no part in it.
 *
 * So the gauge takes the resting reading of every cycle, not only of the ones
 * that report, and:
 *
 *  - averages them. Each one weighs 1/16, about 80 minutes at a cycle every
 *    five, which takes the +-1 count down to a few tenths of a millivolt;
 *  - only lets the percentage go down, and latches the damaged flag, until the
 *    cell changes;
 *  - gives a new cell its first 8 readings (40 minutes) to settle. Those are
 *    averaged plainly and the percentage and the flag follow them both ways:
 *    a cell still being seated reads low, and that must not be what stays.
 *
 * The cell changes at a power-on, which leaves no gauge to restore
 * (Battery_GaugeRestore), or -- the 3.3 V rail's capacitors can carry the
 * sleeping MCU through a quick swap -- when two readings in a row come in
 * 30 mV or more above the average. The largest rise the logs show on a cell in
 * use is 7 mV.
 */
typedef struct {
    uint16_t rest_x16; /* the averaged resting voltage, in 1/16 mV; 0 for none */
    uint8_t  readings; /* on this cell, counted as far as the first one past settling */
    uint8_t  rises;    /* readings in a row far above the average */
    uint8_t  percent;  /* DP 4 */
    bool     damaged;  /* DP 102 */
} Battery_Gauge;

/* A cell nothing is known about yet: no reading, 0 %, not damaged. */
void Battery_GaugeReset(Battery_Gauge* gauge);

/* One cycle's resting reading. Returns true when it showed the cell was
 * swapped: the gauge has then started over from this reading, and whatever the
 * caller holds about the old cell -- its sag trend, its minimums -- goes too.
 *
 * A reading of 0 (the BSP could not measure) or above 2 V (a bad reference
 * read: no AA rests there) is not a reading, and changes nothing. The first of
 * two that say "new cell" is kept out of the average as well: one alone is
 * more likely a bad read.
 */
bool Battery_GaugeAddRest(Battery_Gauge* gauge, uint16_t rest_mv);

/* The averaged resting voltage, rounded to mV. 0 before the first reading. */
uint16_t Battery_GaugeRestMv(const Battery_Gauge* gauge);

/* Work out what to show, once per cycle after Battery_GaugeAddRest:
 * Battery_UsablePercentFromMv of the averaged resting voltage and
 * Battery_IsDamaged, for the collapse voltage the sag trend gives (0 for not
 * known). While the cell settles they are taken as they come. After that the
 * percentage only goes down and the flag only comes on.
 */
void Battery_GaugeUpdate(Battery_Gauge* gauge, uint16_t collapse_mv);

uint8_t Battery_GaugePercent(const Battery_Gauge* gauge);
bool    Battery_GaugeIsDamaged(const Battery_Gauge* gauge);

/* Into one retained word, and back out of it, so a reset that keeps the power
 * on -- the Reset button, the watchdog, flashing -- keeps what the app shows.
 * Battery_GaugeRestore returns false for a word that holds no gauge, which is
 * what a power-on leaves, and resets the gauge: a new cell. A cell restored
 * while still settling gets the 8 readings again.
 */
uint32_t Battery_GaugeStore(const Battery_Gauge* gauge);
bool     Battery_GaugeRestore(uint32_t word, Battery_Gauge* gauge);
