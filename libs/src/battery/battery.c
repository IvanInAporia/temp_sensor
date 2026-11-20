#include "battery.h"

/* Discharge curve for one NiMH AA at the load this board actually presents.
 *
 * ***Apart from the full anchor, these numbers are a datasheet-shaped estimate,
 * not bench data.*** They put
 * the curve in the right place and give the gauge a shape to interpolate along;
 * a discharge run on the real board should replace them, and the table is laid
 * out as anchors precisely so that is an edit and not a rewrite.
 *
 * Two things about NiMH drive the shape:
 *
 *  - The plateau is almost flat. Roughly 70 % of the capacity sits between
 *    1.30 V and 1.24 V, so 60 mV has to stretch over most of the scale and the
 *    anchors are packed tightly there. Voltage is a poor gauge for this
 *    chemistry and the middle of this table is the least trustworthy part of
 *    it; that is the chemistry, not the code.
 *  - The cell is measured almost unloaded. Average draw between reports is
 *    microamps, so these are near open-circuit values. They do not apply to a
 *    reading taken while the Wi-Fi module is powered -- see BSP_Battery_ReadMv.
 *
 * The full anchor is field data, not datasheet: a charged cell settles there
 * once its surface charge has gone. Three cells -- two Eneloops and a Duracell
 * -- all read 1.32 V on a DMM after resting a few days off the charger, and
 * 1322 to 1335 mV on this ADC. Straight off the charger a cell reads up to
 * 1.40 V for a few hours; that is the same full cell, so it reads 100 too. At
 * the 1.40 V the anchor used to be, the gauge never showed 100 % at all.
 *
 * The empty anchor is 1.10 V, which is where the cell is done, NOT where the
 * board stops working: the TPS61021A boosts from 0.5 V, so the MCU keeps
 * running well past 0 %. That is deliberate. A gauge that read 0 % only once
 * the firmware was about to die would never get a last report out. A cell
 * whose sag stops the reports earlier moves its own 0 % point up -- see
 * Battery_UsablePercentFromMv.
 */
typedef struct {
    uint16_t mv;
    uint8_t  percent;
} BatteryAnchor;

static const BatteryAnchor kCurve[] = {
    { 1320u, 100u }, /* full, rested: see above */
    { 1290u,  70u },
    { 1265u,  50u }, /* middle of the plateau */
    { 1240u,  30u },
    { 1200u,  15u },
    { 1150u,   5u }, /* the knee */
    { 1100u,   0u },
};

#define CURVE_LEN (sizeof(kCurve) / sizeof(kCurve[0]))

/* Percentage thresholds for the three-level DP, applied to the gauge
 * (Battery_UsablePercentFromMv): the share of the charge the cell can still
 * deliver to a report. A healthy Eneloop turns low at about 1240 mV resting,
 * with ~18 % of its full charge left above its 0 % point -- about seven weeks
 * at 6 reports a day, if the curve's anchors hold. A cell that sags more turns
 * low at a higher voltage. Kept at 20 % until a measured discharge checks the
 * curve: a late "low" costs missed reports, an early one only a recharge.
 */
#define STATE_LOW_MAX_PERCENT    20u
#define STATE_MIDDLE_MAX_PERCENT 60u

uint8_t Battery_PercentFromMv(uint16_t mv)
{
    /* Above the full anchor: a cell straight off the charger carries a surface
     * charge that takes it to 1.40 V for a few hours. Clamping is the whole
     * handling -- extrapolating would report more than 100 %. */
    if (mv >= kCurve[0].mv)
    {
        return kCurve[0].percent;
    }

    for (unsigned i = 1u; i < CURVE_LEN; i++)
    {
        if (mv >= kCurve[i].mv)
        {
            /* Linear between the two anchors that bracket the reading. Both
             * spans are small and positive, so this stays in 16-bit range with
             * room over: the largest product is 30 mV x 30 points. */
            uint16_t span_mv      = (uint16_t)(kCurve[i - 1u].mv - kCurve[i].mv);
            uint16_t span_percent = (uint16_t)(kCurve[i - 1u].percent - kCurve[i].percent);
            uint16_t above_mv     = (uint16_t)(mv - kCurve[i].mv);

            return (uint8_t)(kCurve[i].percent +
                             (uint16_t)(((uint32_t)above_mv * span_percent + (span_mv / 2u)) / span_mv));
        }
    }

    /* Below the empty anchor, and the 0 mV the BSP returns when it could not
     * measure at all. Both read flat, which is the direction that cannot
     * mislead. */
    return 0u;
}

Battery_State Battery_StateFromPercent(uint8_t percent)
{
    if (percent <= STATE_LOW_MAX_PERCENT)
    {
        return Battery_State_Low;
    }

    if (percent <= STATE_MIDDLE_MAX_PERCENT)
    {
        return Battery_State_Middle;
    }

    return Battery_State_High;
}

/* --- The sag: what the cell can still deliver -------------------------------
 *
 * The boost draws roughly constant power P from a cell whose path -- cell,
 * holder, traces -- has resistance R. So at the bottom of a transmit burst
 *
 *     P.R = (Vrest - Vmin) . Vmin
 *
 * with no current measurement needed. The most the path can deliver is at
 * Vmin = Vrest / 2; once Vrest^2 < 4.P.R it delivers less than the boost asks
 * for, and the input collapses however much charge is left. So the cell stops
 * powering reports at a resting voltage of
 *
 *     Vc = 2.sqrt(P.R)
 *
 * its collapse voltage. Measured on the office board: a healthy Eneloop at
 * 1.286 V pulled to 0.945 V, Vc ~1.135 V. The failed Eneloop on the same board
 * at 1.29 V pulled to 0.58 V -- below half, so already past the most it can
 * deliver -- which matches the 1.28 V it stopped working at on the front board.
 */

/* The 0 % point sits this far above the collapse voltage, so the gauge reads
 * empty while reports still get out rather than once they have stopped. It
 * covers about a 10 % error in P.R. */
#define COLLAPSE_MARGIN_MV 50u

/* From this collapse voltage up, the cell sags far more than a healthy one.
 * Midway between the office board's healthy Eneloop (~1135 mV) and the failed
 * one (~1285-1290 mV): a cell like that stops powering reports at a resting
 * voltage where a healthy one still has a good part of its charge. The
 * collapse voltage never exceeds the resting voltage, so a cell can only get
 * here while it still rests at 1.21 V or more -- an ordinary cell running flat
 * does not trip it. */
#define DAMAGED_COLLAPSE_MV 1210u

/* The trend weighs each window at 1/4, and no window may pull it further than
 * this before the weighting -- at most 15 mV a window. About three times the
 * variation expected between windows (~+-20 mV); the DP 101 history will show
 * the real one. */
#define TREND_STEP_LIMIT_MV 60

/* A cell in use never reads this far above its own average; a charged cell
 * replacing a used one does. Four times the largest rise in the November 2026
 * logs: two counts of noise, or a cell still recovering from a pairing window,
 * both 7 mV. A swap for a cell less than this much better goes unnoticed, and
 * the gauge then stays where the old cell left it until the new one gets
 * there -- low, never high. */
#define NEW_CELL_RISE_MV 30u

/* ...on this many readings in a row. One alone is more likely a bad read. */
#define NEW_CELL_READINGS 2u

/* No AA rests above this: a fresh lithium cell is ~1.8 V, a NiMH off the
 * charger ~1.45 V. A resting reading above it is a bad reference read, not a
 * cell, and its window gives no sample. Two in a row would otherwise set the
 * trend to them -- and at 15 mV a window, a good cell would read damaged for
 * weeks. It also keeps every value downstream small enough for the trend's
 * 16-bit quarter-millivolts and the gauge's 15 bits of sixteenths. */
#define CELL_MAX_MV 2000u

/* A cell's first readings, averaged plainly and shown as they come. Forty
 * minutes: long enough for whoever put the cell in to have closed the case
 * and walked away. */
#define GAUGE_SETTLE_READINGS 8u

/* After that each reading weighs 1 / (1 << GAUGE_FILTER_SHIFT) of the average:
 * 1/16, ~80 minutes. A count of noise (~3.3 mV, on about one reading in four)
 * then moves it ~0.2 mV. A cell falls a few millivolts a day, tens at the
 * knee, so the average trails it by a fraction of a millivolt at most. */
#define GAUGE_FILTER_SHIFT 4u

/* The gauge's retained word: the average in the top 15 bits, then the
 * percentage, the damaged flag, whether the cell has settled, and a check
 * byte. */
#define GAUGE_WORD_REST_SHIFT    17u
#define GAUGE_WORD_PERCENT_SHIFT 10u
#define GAUGE_WORD_PERCENT_MASK  0x7Fu
#define GAUGE_WORD_DAMAGED       (1u << 9)
#define GAUGE_WORD_SETTLED       (1u << 8)

/* Mixed into the check, so a word of zeros -- what a power-on leaves -- does
 * not carry its own check. Change it when the layout changes. */
#define GAUGE_MAGIC 0xB5u

_Static_assert(((uint32_t) CELL_MAX_MV << GAUGE_FILTER_SHIFT) < (1u << (32u - GAUGE_WORD_REST_SHIFT)),
               "the averaged resting voltage does not fit its field of the retained word");

/* Each pair counts for 1 / (1 << SAG_AVERAGE_SHIFT) of the running average:
 * 1/128, so ~22 ms at a pair every ~171 us. To be set from the DP 103 history.
 *
 * It was 1/8 (~1.4 ms) at first. A brand-new cell then read 470-750 mV, as
 * the window's one deep dip -- 0.40 V for about a millisecond -- pulled the
 * average half way down to it. The module rides that dip out, so it says
 * nothing about whether the cell can power a report. Against ~22 ms, a 1 ms
 * dip moves the average only ~1/20 of the way, while a sag that lasts a tenth
 * of a second still shows in full. */
#define SAG_AVERAGE_SHIFT 7u

/* The averages are compared in 16ths of a count -- at most 16 x 1023 -- so the
 * cross products stay inside 32 bits whatever the shift. A 16th of a count is
 * ~0.2 mV of cell. */
#define SAG_COMPARE_SHIFT ((SAG_AVERAGE_SHIFT > 4u) ? (SAG_AVERAGE_SHIFT - 4u) : 0u)

/* Whether pair a reads a lower cell voltage than pair b: cell / vrefint,
 * compared cross-multiplied, because the M0+ has no divider. */
static bool PairIsLower(Battery_AdcPair a, Battery_AdcPair b)
{
    return ((uint32_t) a.cell * b.vrefint) < ((uint32_t) b.cell * a.vrefint);
}

/* The same for two averages. */
static bool AverageIsLower(Battery_AdcAverage a, Battery_AdcAverage b)
{
    return ((a.cell >> SAG_COMPARE_SHIFT) * (b.vrefint >> SAG_COMPARE_SHIFT))
         < ((b.cell >> SAG_COMPARE_SHIFT) * (a.vrefint >> SAG_COMPARE_SHIFT));
}

/* A running average back to whole counts, rounded. */
static uint16_t ToCounts(uint32_t average)
{
    return (uint16_t)((average + (1u << (SAG_AVERAGE_SHIFT - 1u))) >> SAG_AVERAGE_SHIFT);
}

/* One step of a running average: a weight of 1 / (1 << SAG_AVERAGE_SHIFT)
 * for the new count. Rounded, not truncated, so a steady input settles on
 * itself instead of half a count off -- which would be a bias in one
 * direction only. */
static uint32_t AverageStep(uint32_t average, uint16_t raw)
{
    return average - ToCounts(average) + raw;
}

void Battery_SagSamplesReset(Battery_SagSamples* samples)
{
    /* Field by field here and below: whole-struct copies of these pairs made
     * the firmware link in memcpy. */
    samples->lowest.cell            = 0u;
    samples->lowest.vrefint         = 0u;
    samples->average.cell           = 0u;
    samples->average.vrefint        = 0u;
    samples->lowest_average.cell    = 0u;
    samples->lowest_average.vrefint = 0u;
}

void Battery_SagSamplesAdd(Battery_SagSamples* samples, uint16_t cell_raw, uint16_t vrefint_raw)
{
    if (vrefint_raw == 0u)
    {
        return;
    }

    Battery_AdcPair pair = { cell_raw, vrefint_raw };

    if ((samples->lowest.vrefint == 0u) || PairIsLower(pair, samples->lowest))
    {
        samples->lowest.cell    = cell_raw;
        samples->lowest.vrefint = vrefint_raw;
    }

    if (samples->average.vrefint == 0u)
    {
        /* The window's first pair: the average starts there, rather than
         * climbing from 0 through a dip that never happened. */
        samples->average.cell    = (uint32_t) cell_raw << SAG_AVERAGE_SHIFT;
        samples->average.vrefint = (uint32_t) vrefint_raw << SAG_AVERAGE_SHIFT;
    }
    else
    {
        /* Cell and VREFINT averaged apart, then taken as a ratio. While the
         * 3.3 V rail holds, VREFINT barely moves and this is the average of
         * the cell; when the rail sags, both counts rise together. */
        samples->average.cell    = AverageStep(samples->average.cell, cell_raw);
        samples->average.vrefint = AverageStep(samples->average.vrefint, vrefint_raw);
    }

    if ((samples->lowest_average.vrefint == 0u) || AverageIsLower(samples->average, samples->lowest_average))
    {
        samples->lowest_average.cell    = samples->average.cell;
        samples->lowest_average.vrefint = samples->average.vrefint;
    }
}

Battery_AdcPair Battery_SagSamplesLowest(const Battery_SagSamples* samples)
{
    return samples->lowest;
}

Battery_AdcPair Battery_SagSamplesLowestAverage(const Battery_SagSamples* samples)
{
    Battery_AdcPair pair = {
        ToCounts(samples->lowest_average.cell),
        ToCounts(samples->lowest_average.vrefint),
    };

    return pair;
}

uint16_t Battery_CollapseMv(uint16_t rest_mv, uint16_t min_mv)
{
    /* No sag seen, or nothing to measure it against -- a 0 from either reading
     * included, and a resting reading no cell gives. */
    if ((min_mv == 0u) || (min_mv >= rest_mv) || (rest_mv > CELL_MAX_MV))
    {
        return 0u;
    }

    /* At or past the most the path can deliver. P.R turns back down from here:
     * taken at face value, a deeper sag would read as a healthier cell. */
    if (((uint32_t) min_mv * 2u) <= rest_mv)
    {
        return rest_mv;
    }

    /* P.R in mV^2: at most (rest / 2)^2, so 32 bits with room to spare.
     *
     * Then 2.sqrt(P.R) without the square root, by its tangent at 1.2 V:
     * 600 + P.R / 600. The tangent of a concave curve lies above it, so this
     * only ever reads high -- the cautious direction -- by (Vc - 1200)^2 / 2400
     * mV: 4 mV at most between 1.10 and 1.30 V, 9 mV at 1.05 and 1.35 V. Below
     * ~1.05 V the value no longer moves the gauge. */
    uint32_t pr_mv2      = (uint32_t)(rest_mv - min_mv) * min_mv;
    uint32_t collapse_mv = 600u + (pr_mv2 / 600u);

    /* Just short of half the resting voltage the tangent overshoots it by a
     * few mV. Capped, so the value never drops on the way into the clamp
     * above: a deeper sag must never read better. */
    if (collapse_mv > rest_mv)
    {
        collapse_mv = rest_mv;
    }

    return (uint16_t) collapse_mv;
}

void Battery_SagTrendReset(Battery_SagTrend* trend)
{
    trend->quarter_mv = 0u;
    trend->last_mv    = 0u;
}

void Battery_SagTrendAdd(Battery_SagTrend* trend, uint16_t collapse_mv)
{
    if (collapse_mv == 0u)
    {
        return;
    }

    /* A window counts only once the next one confirms it. One deep window
     * says nothing a disturbed one would not: on 2026-11-05 a healthy cell's
     * first window, likely while it was still being seated, went as deep as
     * the failed cell's every window. What tells the failed cell apart is
     * that it does it every time. So of each pair of windows in a row, the
     * lower collapse voltage goes in. A real change shows one window later. */
    uint16_t previous_mv = trend->last_mv;

    trend->last_mv = collapse_mv;

    if (previous_mv == 0u)
    {
        /* The cell's first window, with nothing to pair it with yet. */
        return;
    }

    if (previous_mv < collapse_mv)
    {
        collapse_mv = previous_mv;
    }

    if (trend->quarter_mv == 0u)
    {
        /* The cell's first pair, with nothing to weigh it against. Taken
         * whole, so a cell that is bad from the start reads so on its third
         * report. */
        trend->quarter_mv = (uint16_t)(collapse_mv * 4u);
        return;
    }

    int32_t step_mv = (int32_t) collapse_mv - (int32_t) Battery_SagTrendMv(trend);

    if (step_mv > TREND_STEP_LIMIT_MV)
    {
        step_mv = TREND_STEP_LIMIT_MV;
    }
    else if (step_mv < -TREND_STEP_LIMIT_MV)
    {
        step_mv = -TREND_STEP_LIMIT_MV;
    }

    /* Added to quarter-millivolts: a quarter of the step, without dropping the
     * fraction. Samples are never below 600 mV, so the trend cannot fall to
     * the 0 that means "empty". */
    trend->quarter_mv = (uint16_t)((int32_t) trend->quarter_mv + step_mv);
}

uint16_t Battery_SagTrendMv(const Battery_SagTrend* trend)
{
    return (uint16_t)((trend->quarter_mv + 2u) / 4u);
}

uint8_t Battery_UsablePercentFromMv(uint16_t rest_mv, uint16_t collapse_mv)
{
    uint8_t percent = Battery_PercentFromMv(rest_mv);

    if (collapse_mv == 0u)
    {
        return percent;
    }

    uint8_t empty_percent = Battery_PercentFromMv((uint16_t)(collapse_mv + COLLAPSE_MARGIN_MV));

    if (empty_percent == 0u)
    {
        /* The 0 % point is still at or below the curve's own. */
        return percent;
    }

    if (percent <= empty_percent)
    {
        /* Including an empty point at the top of the curve, which leaves no
         * span to divide by. */
        return 0u;
    }

    /* The rest of the curve, stretched back over 0..100: a full cell reads 100
     * however far its sag moved the 0 % point. How much of a normal cell's
     * runtime that is, is for Battery_IsDamaged to say. */
    uint16_t span_percent = (uint16_t)(100u - empty_percent);

    return (uint8_t)((((uint16_t)(percent - empty_percent) * 100u) + (span_percent / 2u)) / span_percent);
}

bool Battery_IsDamaged(uint16_t collapse_mv)
{
    return collapse_mv >= DAMAGED_COLLAPSE_MV;
}

/* --- The gauge: what the app shows ------------------------------------------ */

void Battery_GaugeReset(Battery_Gauge* gauge)
{
    gauge->rest_x16 = 0u;
    gauge->readings = 0u;
    gauge->rises    = 0u;
    gauge->percent  = 0u;
    gauge->damaged  = false;
}

uint16_t Battery_GaugeRestMv(const Battery_Gauge* gauge)
{
    return (uint16_t)((gauge->rest_x16 + (1u << (GAUGE_FILTER_SHIFT - 1u))) >> GAUGE_FILTER_SHIFT);
}

bool Battery_GaugeAddRest(Battery_Gauge* gauge, uint16_t rest_mv)
{
    if ((rest_mv == 0u) || (rest_mv > CELL_MAX_MV))
    {
        return false;
    }

    bool new_cell = false;

    if ((gauge->readings != 0u) && (rest_mv >= (Battery_GaugeRestMv(gauge) + NEW_CELL_RISE_MV)))
    {
        gauge->rises++;

        if (gauge->rises < NEW_CELL_READINGS)
        {
            /* Not into the average either: if the next reading is back where
             * the cell was, this one was never the cell. */
            return false;
        }

        Battery_GaugeReset(gauge);
        new_cell = true;
    }
    else
    {
        gauge->rises = 0u;
    }

    uint16_t reading_x16 = (uint16_t)(rest_mv << GAUGE_FILTER_SHIFT);

    if (gauge->readings < GAUGE_SETTLE_READINGS)
    {
        /* Settling: the plain average of the readings so far, so the first one
         * counts for no more than the others. The average of the n - 1 before,
         * n - 1 times, and this one, over n: at most 8 x 32000, so 32 bits
         * with room to spare.
         *
         * Unsigned, and it has to stay so. The firmware links the unsigned
         * divide already; the signed one is another 468 bytes of a flash that
         * has not got them -- and the difference of two uint16_t, which is
         * how this was first written, is an int. */
        uint32_t before = (uint32_t) gauge->rest_x16 * gauge->readings;

        gauge->readings++;
        gauge->rest_x16 = (uint16_t)((before + reading_x16) / gauge->readings);
    }
    else
    {
        /* Settled: one step of the running average. In sixteenths the average
         * is its own accumulator -- it gives up a sixteenth of itself, rounded,
         * and takes the reading whole -- so a steady reading settles on itself
         * exactly, and nothing smaller than a step is lost. */
        gauge->readings = GAUGE_SETTLE_READINGS + 1u;
        gauge->rest_x16 = (uint16_t)(gauge->rest_x16 - Battery_GaugeRestMv(gauge) + rest_mv);
    }

    return new_cell;
}

void Battery_GaugeUpdate(Battery_Gauge* gauge, uint16_t collapse_mv)
{
    uint8_t percent = Battery_UsablePercentFromMv(Battery_GaugeRestMv(gauge), collapse_mv);
    bool    damaged = Battery_IsDamaged(collapse_mv);

    if (gauge->readings <= GAUGE_SETTLE_READINGS)
    {
        /* Still settling, or nothing read yet: as they come. */
        gauge->percent = percent;
        gauge->damaged = damaged;
        return;
    }

    if (percent < gauge->percent)
    {
        gauge->percent = percent;
    }

    if (damaged)
    {
        gauge->damaged = true;
    }
}

uint8_t Battery_GaugePercent(const Battery_Gauge* gauge)
{
    return gauge->percent;
}

bool Battery_GaugeIsDamaged(const Battery_Gauge* gauge)
{
    return gauge->damaged;
}

/* The check byte of a retained word: the top byte of everything above it
 * times an odd constant, which every bit below reaches. No run of eight equal
 * bits in the constant, so no single wrong bit leaves it unchanged. */
static uint8_t GaugeCheck(uint32_t word)
{
    return (uint8_t)((((word >> 8) * 0x9E3779B1u) >> 24) ^ GAUGE_MAGIC);
}

uint32_t Battery_GaugeStore(const Battery_Gauge* gauge)
{
    uint32_t word = ((uint32_t) gauge->rest_x16 << GAUGE_WORD_REST_SHIFT) |
                    ((uint32_t) gauge->percent << GAUGE_WORD_PERCENT_SHIFT);

    if (gauge->damaged)
    {
        word |= GAUGE_WORD_DAMAGED;
    }

    if (gauge->readings > GAUGE_SETTLE_READINGS)
    {
        word |= GAUGE_WORD_SETTLED;
    }

    return word | GaugeCheck(word);
}

bool Battery_GaugeRestore(uint32_t word, Battery_Gauge* gauge)
{
    uint16_t rest_x16 = (uint16_t)(word >> GAUGE_WORD_REST_SHIFT);
    uint8_t  percent  = (uint8_t)((word >> GAUGE_WORD_PERCENT_SHIFT) & GAUGE_WORD_PERCENT_MASK);

    Battery_GaugeReset(gauge);

    /* No average means no reading was ever taken: nothing worth restoring,
     * and what a word of zeros would claim if its check let it through. */
    if (((uint8_t) word != GaugeCheck(word)) || (rest_x16 == 0u) || (percent > 100u))
    {
        return false;
    }

    gauge->rest_x16 = rest_x16;
    gauge->percent  = percent;
    gauge->damaged  = (word & GAUGE_WORD_DAMAGED) != 0u;

    /* A cell that had not settled starts its settling again, with what it had
     * so far as the first reading. How far it had got is not kept. */
    gauge->readings = ((word & GAUGE_WORD_SETTLED) != 0u) ? (uint8_t)(GAUGE_SETTLE_READINGS + 1u) : 1u;

    return true;
}
