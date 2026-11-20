#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <iterator>
#include <vector>

extern "C" {
#include "battery.h"
}

namespace {

// How to read these tests
//
// Each section opens with a table: one row per input, the output it must give
// and, where it matters, where the row comes from. To see what the gauge does
// with a reading, find its row. The loops that follow a table check a property
// over every input in range, which no table can list.
//
// The cells the rows come from, all measured on the office board:
//   - a healthy Eneloop: resting at 1286 mV and pulled to 945 mV by the
//     transmit bursts (DP 101), or 1300 -> 960 mV on the scope;
//   - the Eneloop that stopped working on the front board: resting at 1290 mV
//     and pulled to 580 mV, below half;
//   - three charged cells, rested a few days: 1322 to 1335 mV.

constexpr Battery_State kLow    = Battery_State_Low;
constexpr Battery_State kMiddle = Battery_State_Middle;
constexpr Battery_State kHigh   = Battery_State_High;

// The functions under test that return a percentage, as an int: a failure then
// prints a number rather than a character.
int PercentAtRest(uint16_t rest_mv)
{
    return Battery_PercentFromMv(rest_mv);
}

int PercentUnderLoad(uint16_t rest_mv, uint16_t collapse_mv)
{
    return Battery_UsablePercentFromMv(rest_mv, collapse_mv);
}

// =========================================================================
// The plain curve: resting voltage to percentage
// =========================================================================
//
// Battery_PercentFromMv, and the level DP 3 shows for it. The full anchor is
// field data; the rest of the curve is a datasheet-shaped estimate for one
// NiMH cell, to be replaced by a bench discharge.

struct PlainRow {
    uint16_t      rest_mv;
    int           percent;
    Battery_State level;
    const char*   note;
};

const PlainRow kPlainCurve[] = {
    // rest mV    %   level
    {     0,    0, kLow,    "the BSP could not measure: reads flat, never charged" },
    {   900,    0, kLow,    "below the empty anchor" },
    {  1099,    0, kLow,    "" },
    {  1100,    0, kLow,    "anchor: empty" },
    {  1104,    0, kLow,    "rounded down" },
    {  1105,    1, kLow,    "rounded up: the first 1 %" },
    {  1125,    3, kLow,    "" },
    {  1150,    5, kLow,    "anchor: the knee" },
    {  1175,   10, kLow,    "" },
    {  1200,   15, kLow,    "anchor" },
    {  1214,   20, kLow,    "the highest reading still Low" },
    {  1215,   21, kMiddle, "" },
    {  1240,   30, kMiddle, "anchor: the bottom of the plateau, not yet Low" },
    {  1252,   40, kMiddle, "" },
    {  1265,   50, kMiddle, "anchor: the middle of the plateau" },
    {  1278,   60, kMiddle, "the highest reading still Middle" },
    {  1279,   61, kHigh,   "" },
    {  1286,   67, kHigh,   "the healthy Eneloop today" },
    {  1290,   70, kHigh,   "anchor" },
    {  1300,   80, kHigh,   "" },
    {  1310,   90, kHigh,   "" },
    {  1319,   99, kHigh,   "" },
    {  1320,  100, kHigh,   "anchor: full, rested" },
    {  1322,  100, kHigh,   "Eneloop, front board, rested" },
    {  1330,  100, kHigh,   "Eneloop, office board, rested" },
    {  1335,  100, kHigh,   "Duracell, kitchen board, rested" },
    {  1400,  100, kHigh,   "straight off the charger: clamped, not extrapolated" },
    {  3300,  100, kHigh,   "" },
    { 65535,  100, kHigh,   "" },
};

TEST(BatteryTest, ThePlainCurve)
{
    for (const PlainRow& row : kPlainCurve)
    {
        int percent = PercentAtRest(row.rest_mv);

        EXPECT_EQ(row.percent, percent) << row.rest_mv << " mV: " << row.note;
        EXPECT_EQ(row.level, Battery_StateFromPercent(static_cast<uint8_t>(percent)))
            << row.rest_mv << " mV: " << row.note;
    }
}

TEST(BatteryTest, ThePlainCurveNeverGoesBackwardsOrPast100)
{
    // The property that matters most in the app: a cell that is discharging
    // must never read as gaining charge, whatever the table says.
    int previous = PercentAtRest(0);

    for (uint32_t mv = 1; mv <= UINT16_MAX; mv++)
    {
        int percent = PercentAtRest(static_cast<uint16_t>(mv));

        ASSERT_GE(percent, previous) << "went backwards at " << mv << " mV";
        ASSERT_LE(percent, 100) << "past 100 at " << mv << " mV";

        previous = percent;
    }
}

TEST(BatteryTest, ThePlainCurveSpendsMostOfItsScaleOnThePlateau)
{
    // NiMH holds roughly 1.30 V down to 1.24 V for most of its capacity, so
    // that 60 mV band has to carry a large share of the scale. If it did not,
    // the gauge would sit at 100 % for weeks and then collapse.
    EXPECT_GE(PercentAtRest(1300) - PercentAtRest(1240), 40);
}

// --- The level (DP 3) -------------------------------------------------------

struct LevelRow {
    int           percent;
    Battery_State level;
};

const LevelRow kLevels[] = {
    //  %   level
    {   0, kLow    },
    {  20, kLow    }, // the top of Low
    {  21, kMiddle },
    {  60, kMiddle }, // the top of Middle
    {  61, kHigh   },
    { 100, kHigh   },
};

TEST(BatteryTest, PercentageToLevel)
{
    for (const LevelRow& row : kLevels)
    {
        EXPECT_EQ(row.level, Battery_StateFromPercent(static_cast<uint8_t>(row.percent))) << row.percent << " %";
    }
}

TEST(BatteryTest, LevelsMatchTheTuyaWireCodes)
{
    // The DP is an enum whose wire value is the index of low / middle / high.
    // Reordering the enum would silently relabel every device in the field.
    EXPECT_EQ(0, static_cast<int>(Battery_State_Low));
    EXPECT_EQ(1, static_cast<int>(Battery_State_Middle));
    EXPECT_EQ(2, static_cast<int>(Battery_State_High));
}

// =========================================================================
// The sag monitor's samples: one window's readings
// =========================================================================
//
// Battery_SagSamples, fed the way the sag monitor's interrupt feeds it: one
// pair every ~171 us. Each row is one window, written as the cell voltage of
// each pair in turn, and what it gives: the lowest single reading (DP 101) and
// the lowest point of the running average (DP 103, and what the gauge uses).
//
// The rows are in millivolts, turned into counts as the ADC sees them with the
// 3.3 V rail holding: VREFINT (1.224 V) reads 379 counts, and one count is
// 3.2 mV. So a value can read back a millivolt or two off: 1336 as 1337.

constexpr uint16_t kVrefintCounts = 379;
constexpr double   kVrefintMv     = 1224.0;

uint16_t CellCounts(int mv)
{
    return static_cast<uint16_t>(std::lround(mv * kVrefintCounts / kVrefintMv));
}

int PairMv(Battery_AdcPair pair)
{
    return (pair.vrefint == 0) ? 0 : static_cast<int>(std::lround(pair.cell * kVrefintMv / pair.vrefint));
}

using Window = std::vector<int>; // the cell voltage of each pair, in mV

// `pairs` pairs at one voltage.
Window Steady(int mv, int pairs)
{
    return Window(static_cast<size_t>(pairs), mv);
}

// `pairs` pairs of transmit bursts: every `period`th pair pulled to low_mv,
// the rest at high_mv.
Window Bursts(int high_mv, int low_mv, int pairs, int period)
{
    Window window;

    for (int i = 0; i < pairs; i++)
    {
        window.push_back((i % period) == 0 ? low_mv : high_mv);
    }

    return window;
}

Window Then(std::initializer_list<Window> parts)
{
    Window window;

    for (const Window& part : parts)
    {
        window.insert(window.end(), part.begin(), part.end());
    }

    return window;
}

struct SamplesRow {
    Window      window;
    int         lowest_mv;
    int         average_mv;
    const char* note;
};

// The scope's dense region: transmit bursts on every other pair, the cell
// back only to 1.25 V between them, for half a second.
Window Dense()
{
    return Bursts(1250, 800, 3000, 2);
}

const SamplesRow kSamples[] = {
    // A pair is ~0.17 ms, so 6 pairs are ~1 ms, 128 are ~22 ms and 600 are
    // ~0.1 s.
    //
    // window                                                         lowest  average
    { {},                                                                  0,      0, "nothing measured" },
    { Steady(1336, 20),                                                 1337,   1337, "at rest: the average starts at the first pair, not climbing from 0" },
    { Then({ Steady(1336, 20), Steady(490, 1), Steady(1336, 20) }),      491,   1331, "one spike: it moves the average 1/128 of the way" },
    { Then({ Steady(1336, 20), Steady(400, 6), Steady(1336, 20) }),      400,   1295, "the dip on the scope: 0.40 V for ~1 ms" },
    { Then({ Steady(1336, 20), Steady(400, 18), Steady(1336, 20) }),     400,   1214, "the same dip ~3 ms long, as the 1/8 average's lowest readings point to" },
    { Then({ Steady(1336, 20), Steady(800, 128), Steady(1336, 20) }),    801,    998, "a sag ~22 ms long: ~2/3 of the way" },
    { Then({ Steady(1336, 20), Steady(800, 600) }),                      801,    804, "a sag that lasts 0.1 s: all but a few mV" },
    { Then({ Steady(1336, 20), Steady(800, 3000) }),                     801,    801, "a sag that lasts 0.5 s: all the way" },
    { Then({ Steady(1336, 20), Bursts(1336, 800, 3000, 4) }),            801,   1201, "bursts on one pair in four" },
    { Then({ Steady(1336, 20), Bursts(1336, 800, 3000, 2) }),            801,   1069, "bursts on every other pair" },
    { Then({ Steady(1336, 20), Dense() }),                               801,   1024, "the dense region: read as its mean" },
    { Then({ Steady(1336, 20), Dense(), Steady(400, 6), Dense() }),      400,    998, "the dense region with the ~1 ms dip in it" },
    { Then({ Steady(1336, 20), Dense(), Steady(400, 18), Dense() }),     400,    943, "the dense region with a ~3 ms dip in it" },
    { Then({ Steady(1290, 20), Steady(580, 3000) }),                     581,    581, "the failed Eneloop, if its sag lasts" },
};

TEST(BatteryTest, TheSagMonitorsSamples)
{
    for (const SamplesRow& row : kSamples)
    {
        Battery_SagSamples samples;
        Battery_SagSamplesReset(&samples);

        for (int mv : row.window)
        {
            Battery_SagSamplesAdd(&samples, CellCounts(mv), kVrefintCounts);
        }

        EXPECT_EQ(row.lowest_mv, PairMv(Battery_SagSamplesLowest(&samples))) << row.note;
        EXPECT_EQ(row.average_mv, PairMv(Battery_SagSamplesLowestAverage(&samples))) << row.note;
    }
}

TEST(BatteryTest, TheSamplesCompareVoltagesNotCounts)
{
    // The 3.3 V rail sags to 3.0 V: VREFINT now reads 417 counts, and a cell
    // at 1290 mV reads 440 -- more counts than the 414 that 1336 mV read
    // before, yet a lower voltage.
    Battery_SagSamples samples;
    Battery_SagSamplesReset(&samples);

    Battery_SagSamplesAdd(&samples, 414, 379); // 1336 mV, rail at 3.3 V
    Battery_SagSamplesAdd(&samples, 440, 417); // 1290 mV, rail at 3.0 V

    Battery_AdcPair lowest = Battery_SagSamplesLowest(&samples);

    EXPECT_EQ(440u, lowest.cell);
    EXPECT_EQ(417u, lowest.vrefint);
    EXPECT_EQ(1292, PairMv(lowest));
}

TEST(BatteryTest, TheAverageHoldsWhenTheRailSags)
{
    // A failing cell is when the 3.3 V rail sags, and a sagging rail raises
    // both counts: at 2.0 V, VREFINT reads 626 and a cell at 1336 mV 683. Two
    // averages kept in 128ths of a count that size multiply past 32 bits, so
    // the comparison has to drop precision first. The same 0.1 s sag to
    // 800 mV as in kSamples, and the same reading.
    const double rail_mv = 2000.0;

    auto counts = [rail_mv](double mv) { return static_cast<uint16_t>(std::lround(mv / rail_mv * 1023.0)); };

    Battery_SagSamples samples;
    Battery_SagSamplesReset(&samples);

    for (int pair = 0; pair < 20; pair++)
    {
        Battery_SagSamplesAdd(&samples, counts(1336), counts(kVrefintMv));
    }

    for (int pair = 0; pair < 600; pair++)
    {
        Battery_SagSamplesAdd(&samples, counts(800), counts(kVrefintMv));
    }

    ASSERT_EQ(626u, Battery_SagSamplesLowestAverage(&samples).vrefint);
    EXPECT_EQ(804, PairMv(Battery_SagSamplesLowestAverage(&samples)));
}

TEST(BatteryTest, APairWithoutAReferenceIsSkipped)
{
    // A VREFINT of 0 is not a reading: it would make any cell count the
    // lowest there is.
    Battery_SagSamples samples;
    Battery_SagSamplesReset(&samples);

    Battery_SagSamplesAdd(&samples, 414, 0);
    EXPECT_EQ(0, PairMv(Battery_SagSamplesLowest(&samples)));
    EXPECT_EQ(0, PairMv(Battery_SagSamplesLowestAverage(&samples)));

    Battery_SagSamplesAdd(&samples, 414, 379);
    Battery_SagSamplesAdd(&samples, 100, 0);

    EXPECT_EQ(1337, PairMv(Battery_SagSamplesLowest(&samples)));
    EXPECT_EQ(1337, PairMv(Battery_SagSamplesLowestAverage(&samples)));

    // Nor does it touch the average: taken in, it would drag the averaged
    // VREFINT down and hide the burst that follows.
    Battery_SagSamplesAdd(&samples, 100, 0);

    for (int pair = 0; pair < 128; pair++)
    {
        Battery_SagSamplesAdd(&samples, CellCounts(800), kVrefintCounts);
    }

    EXPECT_EQ(801, PairMv(Battery_SagSamplesLowest(&samples)));
    EXPECT_EQ(998, PairMv(Battery_SagSamplesLowestAverage(&samples))); // as in kSamples: a sag ~22 ms long
}

TEST(BatteryTest, AResetForgetsTheWindow)
{
    Battery_SagSamples samples;
    Battery_SagSamplesReset(&samples);
    Battery_SagSamplesAdd(&samples, CellCounts(800), kVrefintCounts);

    Battery_SagSamplesReset(&samples);
    EXPECT_EQ(0, PairMv(Battery_SagSamplesLowest(&samples)));
    EXPECT_EQ(0, PairMv(Battery_SagSamplesLowestAverage(&samples)));

    // The next window's average starts from its own first pair.
    Battery_SagSamplesAdd(&samples, CellCounts(1336), kVrefintCounts);
    EXPECT_EQ(1337, PairMv(Battery_SagSamplesLowestAverage(&samples)));
}

TEST(BatteryTest, TheAverageStaysBetweenTheLowestPairAndTheFirst)
{
    // Fixed pseudo-random windows: a rail that wanders between 2.9 and 3.4 V,
    // and cells anywhere from 0.3 to 1.5 V. However the pairs come, the
    // average's lowest point is never deeper than the deepest pair, nor
    // higher than where the window started; and the lowest pair is the lowest.
    // Within two counts, for the rounding of the average.
    uint32_t seed = 54321u;

    auto next = [&seed]() {
        seed = (seed * 1664525u) + 1013904223u;
        return seed >> 8;
    };

    auto ratio = [](Battery_AdcPair pair) { return static_cast<double>(pair.cell) / pair.vrefint; };

    for (int run = 0; run < 300; run++)
    {
        Battery_SagSamples samples;
        Battery_SagSamplesReset(&samples);

        double first  = 0.0;
        double lowest = 1e9;

        for (int pair = 0; pair < 200; pair++)
        {
            double   rail_mv     = 2900.0 + (next() % 501u);
            double   cell_mv     = 300.0 + (next() % 1201u);
            uint16_t vrefint_raw = static_cast<uint16_t>(std::lround(kVrefintMv / rail_mv * 1023.0));
            uint16_t cell_raw    = static_cast<uint16_t>(std::lround(cell_mv / rail_mv * 1023.0));

            Battery_SagSamplesAdd(&samples, cell_raw, vrefint_raw);

            double this_ratio = static_cast<double>(cell_raw) / vrefint_raw;

            if (pair == 0)
            {
                first = this_ratio;
            }

            lowest = std::min(lowest, this_ratio);

            ASSERT_DOUBLE_EQ(lowest, ratio(Battery_SagSamplesLowest(&samples))) << "run " << run << ", pair " << pair;

            double average = ratio(Battery_SagSamplesLowestAverage(&samples));
            double slack   = 2.0 / 379.0; // two counts of the cell, as a ratio

            ASSERT_GE(average, lowest - slack) << "run " << run << ", pair " << pair;
            ASSERT_LE(average, first + slack) << "run " << run << ", pair " << pair;
        }
    }
}

// =========================================================================
// The collapse voltage: what one window says
// =========================================================================
//
// Battery_CollapseMv: the resting voltage below which the cell could no longer
// power a report, from its resting voltage and the lowest a window pulled it
// to. "exact" in a note is 2.sqrt(P.R), which the firmware approximates by a
// tangent at 1.2 V rather than take a square root.

struct CollapseRow {
    uint16_t    rest_mv;
    uint16_t    min_mv;
    uint16_t    collapse_mv;
    const char* note;
};

const CollapseRow kCollapse[] = {
    // rest   min  collapse
    { 1290,    0,     0, "the monitor measured nothing" },
    {    0,  900,     0, "the resting read failed" },
    { 1290, 1290,     0, "no sag" },
    { 1290, 1300,     0, "a minimum above the resting voltage" },
    { 2001,  945,     0, "a resting reading no AA gives: a bad reference read" },
    { 2000,  945,  2000, "the highest resting reading still taken as a cell" },
    { 1290, 1289,   602, "a 1 mV sag, exact 72: far from 1.2 V the tangent reads high, where it moves nothing" },
    { 1100,  800,  1000, "exact 980" },
    { 1400, 1100,  1150, "a cell off the charger pulled to 1.10 V, exact 1149" },
    { 1300,  960,  1144, "the healthy Eneloop on the scope, exact 1143" },
    { 1286,  945,  1137, "the healthy Eneloop from DP 101, exact 1135" },
    { 1290,  965,  1122, "exact 1120" },
    { 1390,  965,  1283, "the failed Eneloop recharged, if its resistance holds, exact 1281" },
    { 1290,  646,  1290, "just above half, exact 1290: the tangent's 1293 is capped" },
    { 1290,  645,  1290, "half: the most the path can deliver" },
    { 1290,  580,  1290, "the failed Eneloop: past half, so collapsing at its resting voltage" },
    { 1200,  500,  1200, "past half" },
    { 1290,    1,  1290, "pulled to nothing" },
};

TEST(BatteryTest, TheCollapseVoltage)
{
    for (const CollapseRow& row : kCollapse)
    {
        EXPECT_EQ(row.collapse_mv, Battery_CollapseMv(row.rest_mv, row.min_mv))
            << row.rest_mv << " mV pulled to " << row.min_mv << " mV: " << row.note;
    }
}

double ExactCollapseMv(uint16_t rest_mv, uint16_t min_mv)
{
    return 2.0 * std::sqrt(static_cast<double>(rest_mv - min_mv) * min_mv);
}

TEST(BatteryTest, TheApproximationNeverReadsLowAndStaysClose)
{
    // Above the true value everywhere (less up to 1 mV of integer division),
    // and within 9 mV of it wherever the value can move the gauge.
    for (uint16_t rest_mv = 1000; rest_mv <= 2000; rest_mv += 5)
    {
        for (uint16_t min_mv = static_cast<uint16_t>(rest_mv / 2 + 1); min_mv < rest_mv; min_mv++)
        {
            double exact  = ExactCollapseMv(rest_mv, min_mv);
            double approx = Battery_CollapseMv(rest_mv, min_mv);

            ASSERT_GE(approx + 1.0, exact) << rest_mv << " mV pulled to " << min_mv;

            if ((exact >= 1050.0) && (exact <= 1350.0))
            {
                ASSERT_LE(approx, exact + 9.5) << rest_mv << " mV pulled to " << min_mv;
            }
        }
    }
}

TEST(BatteryTest, ADeeperSagNeverReadsAsAHealthierCell)
{
    // The trap in P.R: it peaks at half the resting voltage and falls again
    // below that. Taken at face value, a cell pulled to 0.3 V would read
    // healthier than one pulled to 0.96 V. Nor does any sag read past the
    // resting voltage.
    for (uint16_t rest_mv = 1; rest_mv <= 2000; rest_mv++)
    {
        uint16_t previous = 0;

        for (int min_mv = rest_mv - 1; min_mv >= 1; min_mv--)
        {
            uint16_t collapse_mv = Battery_CollapseMv(rest_mv, static_cast<uint16_t>(min_mv));

            ASSERT_GE(collapse_mv, previous) << rest_mv << " mV pulled to " << min_mv;
            ASSERT_LE(collapse_mv, rest_mv) << rest_mv << " mV pulled to " << min_mv;

            previous = collapse_mv;
        }
    }
}

TEST(BatteryTest, NoRestingReadingAbove2VIsTakenAsACell)
{
    for (uint32_t rest_mv = 2001; rest_mv <= UINT16_MAX; rest_mv++)
    {
        uint16_t rest = static_cast<uint16_t>(rest_mv);

        ASSERT_EQ(0u, Battery_CollapseMv(rest, 945)) << rest_mv << " mV";
        ASSERT_EQ(0u, Battery_CollapseMv(rest, static_cast<uint16_t>(rest - 1))) << rest_mv << " mV";
    }
}

// =========================================================================
// The trend: the collapse voltage over a cell's windows
// =========================================================================
//
// Battery_SagTrend. Each table is one cell's windows in order: the collapse
// voltage the window measured, and the trend after it.
//
// Each window is paired with the one before it, and the lower of the two goes
// in. That sample then counts for a quarter, but may pull the trend no more
// than 60 mV before that -- so 15 mV at most.

struct TrendRow {
    uint16_t window_mv;
    uint16_t trend_mv;
};

void ExpectTrend(std::initializer_list<TrendRow> rows)
{
    Battery_SagTrend trend;
    Battery_SagTrendReset(&trend);

    int window = 0;

    for (const TrendRow& row : rows)
    {
        window++;
        Battery_SagTrendAdd(&trend, row.window_mv);

        EXPECT_EQ(row.trend_mv, Battery_SagTrendMv(&trend))
            << "after window " << window << ", which measured " << row.window_mv << " mV";
    }
}

TEST(BatteryTest, ATrendStartsEmpty)
{
    Battery_SagTrend trend;
    Battery_SagTrendReset(&trend);

    EXPECT_EQ(0u, Battery_SagTrendMv(&trend));
}

TEST(BatteryTest, TheFirstWindowWaitsForASecond)
{
    // One window alone could be a disturbed one, so the trend stays empty and
    // the gauge reads the plain curve.
    ExpectTrend({
        // window  trend
        { 1290,       0 },
    });
}

TEST(BatteryTest, TheFirstPairSetsTheTrendOutright)
{
    // To the lower of the two -- so a cell that is bad from the start reads
    // so on its third report.
    ExpectTrend({
        // window  trend
        { 1290,       0 },
        { 1290,    1290 }, // the failed Eneloop, twice
    });
    ExpectTrend({
        // window  trend
        { 1290,       0 }, // deep, alone
        { 1137,    1137 },
    });
    ExpectTrend({
        // window  trend
        { 1137,       0 },
        { 1290,    1137 }, // deep, alone
    });
}

TEST(BatteryTest, AWindowThatMeasuredNothingIsSkipped)
{
    // Neither a sample nor a break in the pairing: the windows either side of
    // it pair up.
    ExpectTrend({
        // window  trend
        {    0,       0 },
        { 1200,       0 }, // the first window
        {    0,       0 },
        { 1210,    1200 }, // paired with the 1200 two windows back
        {    0,    1200 },
        {    0,    1200 },
    });
}

TEST(BatteryTest, ASampleCountsForAQuarter)
{
    ExpectTrend({
        // window  trend
        { 1100,       0 },
        { 1100,    1100 },
        { 1140,    1100 }, // paired with 1100: no sample above the trend yet
        { 1140,    1110 }, // a quarter of 40 mV
        { 1140,    1118 }, // 1117.5: the fraction is kept, not dropped
        { 1140,    1123 },
    });
}

TEST(BatteryTest, ALoneDeepWindowNeverReachesTheTrend)
{
    // The healthy Eneloop, and one window as deep as the failed cell's.
    ExpectTrend({
        // window  trend
        { 1137,       0 },
        { 1137,    1137 },
        { 1290,    1137 }, // paired with the 1137 before it
        { 1137,    1137 }, // and with the 1137 after it
        { 1137,    1137 },
    });
}

TEST(BatteryTest, WindowsFarAboveTheTrendMoveIt15MvFromTheSecond)
{
    ExpectTrend({
        // window  trend
        { 1100,       0 },
        { 1100,    1100 },
        { 1300,    1100 }, // alone so far
        { 1300,    1115 }, // confirmed: a quarter of 60 mV, not of 200
        { 1300,    1130 },
        { 1300,    1145 },
    });
}

TEST(BatteryTest, AWindowFarBelowTheTrendMovesIt15MvAtOnce)
{
    // The lower of a pair is the new window itself, so a window below the
    // trend needs no second. Still 15 mV at most.
    ExpectTrend({
        // window  trend
        { 1100,       0 },
        { 1100,    1100 },
        {  900,    1085 },
        {  900,    1070 },
    });
}

TEST(BatteryTest, WindowsThatAlternateAreReadByTheBetterOnes)
{
    // The price of the pairing: a cell that goes deep on every other window
    // only, never two in a row, reads as its better windows. Its deep ones
    // still show in DP 101.
    ExpectTrend({
        // window  trend
        { 1137,       0 },
        { 1290,    1137 },
        { 1137,    1137 },
        { 1290,    1137 },
        { 1137,    1137 },
        { 1290,    1137 },
    });
}

TEST(BatteryTest, ASustainedChangeIsFollowedAllTheWay)
{
    // 200 mV in 22 windows, to within 2 mV: one window to confirm it, then
    // 15 mV a window and less as it closes in.
    Battery_SagTrend trend;
    Battery_SagTrendReset(&trend);
    Battery_SagTrendAdd(&trend, 1100);
    Battery_SagTrendAdd(&trend, 1100);

    for (int window = 0; window < 22; window++)
    {
        Battery_SagTrendAdd(&trend, 1300);
    }

    EXPECT_NEAR(1300, Battery_SagTrendMv(&trend), 2);
}

TEST(BatteryTest, AResetForgetsTheCell)
{
    // A healthy cell comes out and the failed one goes in. Had its last window
    // been kept, the failed cell's first window would pair with it and seed
    // the trend as healthy.
    Battery_SagTrend trend;
    Battery_SagTrendReset(&trend);
    Battery_SagTrendAdd(&trend, 1137);
    Battery_SagTrendAdd(&trend, 1137);

    Battery_SagTrendReset(&trend);
    EXPECT_EQ(0u, Battery_SagTrendMv(&trend));

    Battery_SagTrendAdd(&trend, 1290);
    EXPECT_EQ(0u, Battery_SagTrendMv(&trend)); // its first window, alone

    Battery_SagTrendAdd(&trend, 1290);
    EXPECT_EQ(1290u, Battery_SagTrendMv(&trend)); // taken whole, not stepped towards
}

TEST(BatteryTest, NoWindowMovesTheTrendMoreThan15MvOrPastItsPair)
{
    // Fixed pseudo-random runs of windows over everything Battery_CollapseMv
    // can return: mostly a random walk, now and then a jump anywhere, and
    // some windows that measured nothing.
    uint32_t seed = 12345u;

    auto next = [&seed]() {
        seed = (seed * 1664525u) + 1013904223u;
        return seed >> 8;
    };

    for (int run = 0; run < 500; run++)
    {
        Battery_SagTrend trend;
        Battery_SagTrendReset(&trend);

        int window_mv   = 600 + static_cast<int>(next() % 1401u);
        int previous_mv = 0; // the last window that measured something
        int lowest      = 2000;
        int highest     = 0;

        for (int window = 0; window < 100; window++)
        {
            uint32_t roll = next() % 16u;

            if (roll == 0u)
            {
                window_mv = 600 + static_cast<int>(next() % 1401u);
            }
            else
            {
                window_mv = std::clamp(window_mv + static_cast<int>(next() % 161u) - 80, 600, 2000);
            }

            uint16_t measured = (roll == 1u) ? 0u : static_cast<uint16_t>(window_mv);
            int      before   = Battery_SagTrendMv(&trend);

            Battery_SagTrendAdd(&trend, measured);

            int after = Battery_SagTrendMv(&trend);

            if (measured == 0u)
            {
                ASSERT_EQ(before, after) << "run " << run << ", window " << window;
                continue;
            }

            int paired_with = previous_mv;
            previous_mv     = measured;

            if (paired_with == 0)
            {
                // The cell's first window: nothing yet.
                ASSERT_EQ(0, after) << "run " << run << ", window " << window;
                continue;
            }

            int sample = std::min(paired_with, static_cast<int>(measured));

            lowest  = std::min(lowest, sample);
            highest = std::max(highest, sample);

            if (before == 0)
            {
                ASSERT_EQ(sample, after) << "run " << run << ", window " << window;
                continue;
            }

            ASSERT_LE(std::abs(after - before), 15) << "run " << run << ", window " << window;

            // Towards the lower of the pair, and never past it.
            ASSERT_LE(std::min(before, sample), after) << "run " << run << ", window " << window;
            ASSERT_GE(std::max(before, sample), after) << "run " << run << ", window " << window;

            // So it rises only when both windows of the pair are above it...
            if (after > before)
            {
                ASSERT_GT(paired_with, before) << "run " << run << ", window " << window;
                ASSERT_GT(static_cast<int>(measured), before) << "run " << run << ", window " << window;
            }

            // ...and never leaves the range of what the pairs measured.
            ASSERT_LE(lowest, after) << "run " << run << ", window " << window;
            ASSERT_GE(highest, after) << "run " << run << ", window " << window;
        }
    }
}

// =========================================================================
// The gauge: the percentage under load
// =========================================================================
//
// Battery_UsablePercentFromMv: the plain curve with its 0 % point moved up to
// 50 mV above the collapse voltage, and what is left stretched back over
// 0..100, so a full cell still reads 100.
//
// One row per collapse voltage, one column per resting voltage: each row is
// the curve a cell with that sag reads along as it runs down.
//
//   collapse
//       0   nothing measured yet: the plain curve
//    1050   a small sag: the 0 % point is still the curve's own, 1100 mV
//    1100   0 % at 1150 mV, where the plain curve reads 5 %
//    1137   the healthy Eneloop: 0 % at 1187 mV, plain 12 %
//    1150   0 % at 1200 mV, plain 15 %
//    1200   0 % at 1250 mV, plain 38 %
//    1210   the lowest that is damaged (DP 102): 0 % at 1260 mV, plain 46 %
//    1250   0 % at 1300 mV, plain 80 %: from 100 % to 0 % in 20 mV
//    1270   0 % at the full anchor: empty even when full
//    1290   the failed Eneloop

constexpr uint16_t kGaugeRestMv[] = {
    1100, 1120, 1140, 1160, 1180, 1200, 1220, 1240, 1260, 1280, 1300, 1320, 1400,
};

constexpr size_t kGaugeColumns = std::size(kGaugeRestMv);

struct GaugeRow {
    uint16_t collapse_mv;
    int      percent[kGaugeColumns];
};

const GaugeRow kGauge[] = {
    //             the gauge resting at this many mV:
    // collapse  1100  1120  1140  1160  1180  1200  1220  1240  1260  1280  1300  1320  1400
    {    0, {       0,    2,    4,    7,   11,   15,   23,   30,   46,   62,   80,  100,  100 } },
    { 1050, {       0,    2,    4,    7,   11,   15,   23,   30,   46,   62,   80,  100,  100 } },
    { 1100, {       0,    0,    0,    2,    6,   11,   19,   26,   43,   60,   79,  100,  100 } },
    { 1137, {       0,    0,    0,    0,    0,    3,   13,   20,   39,   57,   77,  100,  100 } },
    { 1150, {       0,    0,    0,    0,    0,    0,    9,   18,   36,   55,   76,  100,  100 } },
    { 1200, {       0,    0,    0,    0,    0,    0,    0,    0,   13,   39,   68,  100,  100 } },
    { 1210, {       0,    0,    0,    0,    0,    0,    0,    0,    0,   30,   63,  100,  100 } },
    { 1250, {       0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,  100,  100 } },
    { 1270, {       0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0 } },
    { 1290, {       0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0 } },
};

TEST(BatteryTest, TheGaugeForEachSag)
{
    for (const GaugeRow& row : kGauge)
    {
        for (size_t i = 0; i < kGaugeColumns; i++)
        {
            EXPECT_EQ(row.percent[i], PercentUnderLoad(kGaugeRestMv[i], row.collapse_mv))
                << "collapsing at " << row.collapse_mv << " mV, resting at " << kGaugeRestMv[i] << " mV";
        }
    }
}

TEST(BatteryTest, WithNothingMeasuredTheGaugeIsThePlainCurve)
{
    for (uint32_t mv = 0; mv <= UINT16_MAX; mv++)
    {
        uint16_t rest_mv = static_cast<uint16_t>(mv);

        ASSERT_EQ(PercentAtRest(rest_mv), PercentUnderLoad(rest_mv, 0)) << mv << " mV";
    }
}

TEST(BatteryTest, TheCurveIsLeftAloneUntilTheZeroPointClimbsPast1104Mv)
{
    // The plain curve reads 0 up to 1104 mV, so a collapse voltage up to 1054
    // leaves the gauge as it was. From 1055 the 0 % point starts to climb.
    for (uint16_t collapse_mv = 1; collapse_mv <= 1054; collapse_mv++)
    {
        for (uint16_t rest_mv = 1050; rest_mv <= 1350; rest_mv++)
        {
            ASSERT_EQ(PercentAtRest(rest_mv), PercentUnderLoad(rest_mv, collapse_mv))
                << "collapsing at " << collapse_mv << " mV, resting at " << rest_mv << " mV";
        }
    }

    EXPECT_EQ(15, PercentUnderLoad(1200, 1054));
    EXPECT_EQ(14, PercentUnderLoad(1200, 1055));
}

TEST(BatteryTest, AFullCellReadsFullUntilTheZeroPointReachesTheFullAnchor)
{
    // The 0 % point is 50 mV above the collapse voltage, so up to 1269 mV
    // (0 % at 1319) a full cell still reads 100. From 1270 the 0 % point is
    // the full anchor itself, and nothing is left above it.
    for (uint16_t rest_mv : { 1320, 1335, 1400 })
    {
        for (uint16_t collapse_mv = 0; collapse_mv <= 1269; collapse_mv++)
        {
            ASSERT_EQ(100, PercentUnderLoad(rest_mv, collapse_mv))
                << "collapsing at " << collapse_mv << " mV, resting at " << rest_mv << " mV";
        }

        for (uint16_t collapse_mv = 1270; collapse_mv <= 2000; collapse_mv++)
        {
            ASSERT_EQ(0, PercentUnderLoad(rest_mv, collapse_mv))
                << "collapsing at " << collapse_mv << " mV, resting at " << rest_mv << " mV";
        }
    }
}

TEST(BatteryTest, AnUnreadableCellReadsFlatWhateverItsSag)
{
    for (uint16_t collapse_mv = 0; collapse_mv <= 2000; collapse_mv++)
    {
        ASSERT_EQ(0, PercentUnderLoad(0, collapse_mv)) << "collapsing at " << collapse_mv << " mV";
    }
}

TEST(BatteryTest, ASagNeverMakesTheGaugeReadHigher)
{
    for (uint16_t rest_mv = 0; rest_mv <= 2100; rest_mv++)
    {
        for (uint16_t collapse_mv = 0; collapse_mv <= 2000; collapse_mv += 7)
        {
            ASSERT_LE(PercentUnderLoad(rest_mv, collapse_mv), PercentAtRest(rest_mv))
                << "collapsing at " << collapse_mv << " mV, resting at " << rest_mv << " mV";
        }
    }
}

TEST(BatteryTest, TheGaugeNeverReadsHigherForADeeperSagOrALowerCell)
{
    // Along a row of the table above, and down a column.
    for (uint16_t rest_mv = 0; rest_mv <= 2100; rest_mv += 5)
    {
        int previous = 100;

        for (uint16_t collapse_mv = 0; collapse_mv <= 2000; collapse_mv++)
        {
            int percent = PercentUnderLoad(rest_mv, collapse_mv);

            ASSERT_LE(percent, previous) << "collapsing at " << collapse_mv << " mV, resting at " << rest_mv << " mV";

            previous = percent;
        }
    }

    for (uint16_t collapse_mv = 0; collapse_mv <= 2000; collapse_mv += 5)
    {
        int previous = 0;

        for (uint16_t rest_mv = 0; rest_mv <= 2100; rest_mv++)
        {
            int percent = PercentUnderLoad(rest_mv, collapse_mv);

            ASSERT_GE(percent, previous) << "collapsing at " << collapse_mv << " mV, resting at " << rest_mv << " mV";
            ASSERT_LE(percent, 100) << "collapsing at " << collapse_mv << " mV, resting at " << rest_mv << " mV";

            previous = percent;
        }
    }
}

// =========================================================================
// A damaged cell (DP 102)
// =========================================================================

struct DamagedRow {
    uint16_t    collapse_mv;
    bool        damaged;
    const char* note;
};

const DamagedRow kDamaged[] = {
    // collapse  damaged
    {    0,      false, "nothing measured" },
    { 1137,      false, "the healthy Eneloop" },
    { 1150,      false, "a cell off the charger pulled to 1.10 V" },
    { 1209,      false, "" },
    { 1210,      true,  "the threshold: midway between the two Eneloops" },
    { 1283,      true,  "the failed Eneloop recharged" },
    { 1290,      true,  "the failed Eneloop" },
    { 2000,      true,  "" },
};

TEST(BatteryTest, DamagedFromACollapseVoltageOf1210Mv)
{
    for (const DamagedRow& row : kDamaged)
    {
        EXPECT_EQ(row.damaged, Battery_IsDamaged(row.collapse_mv)) << row.collapse_mv << " mV: " << row.note;
    }
}

TEST(BatteryTest, ACellRestingBelow1210MvIsNeverDamagedWhateverItsSag)
{
    // Its collapse voltage cannot exceed its resting voltage. A cell that
    // gives out below 1.21 V is empty, not damaged.
    for (uint16_t rest_mv = 0; rest_mv < 1210; rest_mv++)
    {
        for (uint16_t min_mv = 0; min_mv <= rest_mv + 10; min_mv++)
        {
            ASSERT_FALSE(Battery_IsDamaged(Battery_CollapseMv(rest_mv, min_mv)))
                << rest_mv << " mV pulled to " << min_mv << " mV";
        }
    }
}

// =========================================================================
// Whole cells: what the sag makes of them
// =========================================================================
//
// Every step at once: the collapse voltage of a window, the trend it seeds,
// and what DP 4 (percentage), DP 3 (level) and DP 102 (damaged) then say. Each
// row is a cell's first two windows, alike -- or what a cell whose windows all
// sag alike settles at.
//
// (*) Not measured: the cell's measured P.R carried to another resting
//     voltage, as if its resistance held.

struct CellRow {
    const char*   cell;
    uint16_t      rest_mv;
    uint16_t      min_mv;
    uint16_t      collapse_mv;
    int           plain_percent;
    int           percent;
    Battery_State level;
    bool          damaged;
};

const CellRow kCells[] = {
    //                                        rest   min  collapse  plain  gauge  level    DP 102
    { "healthy Eneloop off the charger (*)",  1400,  1110,  1136,    100,   100,  kHigh,   false },
    { "healthy Eneloop, full, rested (*)",    1320,   997,  1136,    100,   100,  kHigh,   false },
    { "healthy Eneloop on the scope",         1300,   960,  1144,     80,    77,  kHigh,   false },
    { "healthy Eneloop today, from DP 101",   1286,   945,  1137,     67,    63,  kHigh,   false },
    { "healthy Eneloop at 1265 mV (*)",       1265,   911,  1137,     50,    43,  kMiddle, false },
    { "healthy Eneloop at 1240 mV (*)",       1240,   869,  1137,     30,    20,  kLow,    false },
    { "healthy Eneloop at 1220 mV (*)",       1220,   833,  1137,     23,    13,  kLow,    false },
    { "healthy Eneloop at 1200 mV (*)",       1200,   794,  1137,     15,     3,  kLow,    false },
    { "healthy Eneloop at its 0 % point (*)", 1187,   767,  1136,     12,     0,  kLow,    false },
    { "failed Eneloop",                       1290,   580,  1290,     70,     0,  kLow,    true  },
    { "failed Eneloop recharged (*)",         1390,   965,  1283,    100,     0,  kLow,    true  },

    // Pulled exactly as far as the recharged failed cell, but from 100 mV
    // lower: the opposite verdict. The minimum alone cannot tell them apart.
    { "a cell at 1290 mV pulled to 965 mV",   1290,   965,  1122,     70,    67,  kHigh,   false },
};

TEST(BatteryTest, WholeCells)
{
    for (const CellRow& row : kCells)
    {
        uint16_t collapse_mv = Battery_CollapseMv(row.rest_mv, row.min_mv);

        Battery_SagTrend trend;
        Battery_SagTrendReset(&trend);
        Battery_SagTrendAdd(&trend, collapse_mv);
        Battery_SagTrendAdd(&trend, collapse_mv);

        uint16_t trend_mv = Battery_SagTrendMv(&trend);
        int      percent  = PercentUnderLoad(row.rest_mv, trend_mv);

        EXPECT_EQ(row.collapse_mv, collapse_mv) << row.cell;
        EXPECT_EQ(row.collapse_mv, trend_mv) << row.cell;
        EXPECT_EQ(row.plain_percent, PercentAtRest(row.rest_mv)) << row.cell;
        EXPECT_EQ(row.percent, percent) << row.cell;
        EXPECT_EQ(row.level, Battery_StateFromPercent(static_cast<uint8_t>(percent))) << row.cell;
        EXPECT_EQ(row.damaged, Battery_IsDamaged(trend_mv)) << row.cell;
    }
}

// --- Whole cells, window by window ----------------------------------------
//
// One cell resting at a fixed voltage, and what each window does to the trend
// and the DPs. In the firmware each row's DPs go out one report later.

struct WindowRow {
    uint16_t      window_mv;
    uint16_t      trend_mv;
    int           percent;
    Battery_State level;
    bool          damaged;
};

void ExpectWindows(uint16_t rest_mv, std::initializer_list<WindowRow> rows)
{
    Battery_SagTrend trend;
    Battery_SagTrendReset(&trend);

    int window = 0;

    for (const WindowRow& row : rows)
    {
        window++;
        Battery_SagTrendAdd(&trend, row.window_mv);

        uint16_t trend_mv = Battery_SagTrendMv(&trend);
        int      percent  = PercentUnderLoad(rest_mv, trend_mv);

        EXPECT_EQ(row.trend_mv, trend_mv) << "after window " << window;
        EXPECT_EQ(row.percent, percent) << "after window " << window;
        EXPECT_EQ(row.level, Battery_StateFromPercent(static_cast<uint8_t>(percent))) << "after window " << window;
        EXPECT_EQ(row.damaged, Battery_IsDamaged(trend_mv)) << "after window " << window;
    }
}

TEST(BatteryTest, AHealthyCellIgnoresOneDeepWindow)
{
    // The healthy Eneloop at 1286 mV, and one window as deep as the failed
    // cell's -- taken alone, that window would read 0 % and damaged.
    ExpectWindows(1286, {
        // window  trend  gauge  level    DP 102
        { 1137,       0,   67,   kHigh,   false }, // one window: the plain curve
        { 1137,    1137,   63,   kHigh,   false },
        { 1286,    1137,   63,   kHigh,   false }, // pulled to 580 mV
        { 1137,    1137,   63,   kHigh,   false },
        { 1137,    1137,   63,   kHigh,   false },
        { 1137,    1137,   63,   kHigh,   false },
    });
}

TEST(BatteryTest, ADeepFirstWindowIsIgnoredToo)
{
    // What happened on 2026-11-05: a healthy cell's first window, likely while
    // it was still being seated, as deep as the failed cell's. Taken whole, it
    // read 0 % and damaged.
    ExpectWindows(1286, {
        // window  trend  gauge  level    DP 102
        { 1286,       0,   67,   kHigh,   false }, // pulled to 580 mV
        { 1137,    1137,   63,   kHigh,   false },
        { 1137,    1137,   63,   kHigh,   false },
        { 1137,    1137,   63,   kHigh,   false },
    });
}

TEST(BatteryTest, AHealthyCellThatStartsToSagLikeTheFailedOne)
{
    // From the third window on, every window as deep as the failed cell's:
    // the cell or its holder going bad. The first of them waits for the
    // second; then DP 102 comes on at the eighth window and the gauge is at
    // 0 % by the tenth -- under two days at six reports a day.
    ExpectWindows(1286, {
        // window  trend  gauge  level    DP 102
        { 1137,       0,   67,   kHigh,   false },
        { 1137,    1137,   63,   kHigh,   false },
        { 1286,    1137,   63,   kHigh,   false }, // alone so far
        { 1286,    1152,   61,   kHigh,   false },
        { 1286,    1167,   58,   kMiddle, false },
        { 1286,    1182,   55,   kMiddle, false },
        { 1286,    1197,   48,   kMiddle, false },
        { 1286,    1212,   37,   kMiddle, true  },
        { 1286,    1227,   18,   kLow,    true  },
        { 1286,    1242,    0,   kLow,    true  },
        { 1286,    1253,    0,   kLow,    true  },
        { 1286,    1261,    0,   kLow,    true  },
        { 1286,    1267,    0,   kLow,    true  },
        { 1286,    1272,    0,   kLow,    true  },
    });
}

TEST(BatteryTest, TheFailedCellReadsEmptyAndDamagedFromItsSecondWindow)
{
    ExpectWindows(1290, {
        // window  trend  gauge  level    DP 102
        { 1290,       0,   70,   kHigh,   false }, // one window: the plain curve
        { 1290,    1290,    0,   kLow,    true  },
        { 1290,    1290,    0,   kLow,    true  },
    });
}

// =========================================================================
// The gauge: what the app shows
// =========================================================================
//
// Battery_Gauge, fed the way the firmware feeds it: each cycle's resting
// reading, then the collapse voltage the sag trend gives. Each table is one
// cell, cycle by cycle -- a cycle is five minutes -- and each row is what the
// app would show if that cycle reported.
//
// One reading is good to a count or two of the ADC, about 3.3 mV each, which
// is why the rows wobble by 3 or 4 and 7 mV: the wobble of the November 2026
// logs. "plain" is what the curve alone makes of the row's reading, which is
// what the app showed until 2026-11-20.

struct CycleRow {
    uint16_t      rest_mv;     // this cycle's resting reading
    uint16_t      collapse_mv; // from the sag trend, 0 for none
    bool          new_cell;    // the reading was taken for a swapped cell
    int           average_mv;  // the gauge's resting voltage
    int           percent;     // DP 4
    Battery_State level;       // DP 3
    bool          damaged;     // DP 102
    int           plain;       // the curve alone, for this reading
    const char*   note;
};

void ExpectCycles(Battery_Gauge& gauge, std::initializer_list<CycleRow> rows)
{
    int cycle = 0;

    for (const CycleRow& row : rows)
    {
        cycle++;

        bool new_cell = Battery_GaugeAddRest(&gauge, row.rest_mv);
        Battery_GaugeUpdate(&gauge, row.collapse_mv);

        int percent = Battery_GaugePercent(&gauge);

        EXPECT_EQ(row.new_cell, new_cell) << "cycle " << cycle << ": " << row.note;
        EXPECT_EQ(row.average_mv, Battery_GaugeRestMv(&gauge)) << "cycle " << cycle << ": " << row.note;
        EXPECT_EQ(row.percent, percent) << "cycle " << cycle << ": " << row.note;
        EXPECT_EQ(row.level, Battery_StateFromPercent(static_cast<uint8_t>(percent)))
            << "cycle " << cycle << ": " << row.note;
        EXPECT_EQ(row.damaged, Battery_GaugeIsDamaged(&gauge)) << "cycle " << cycle << ": " << row.note;
        EXPECT_EQ(row.plain, PercentAtRest(row.rest_mv)) << "cycle " << cycle << ": the table's own plain column";
    }
}

// A cell that has just gone in: nothing read yet.
Battery_Gauge NewCell()
{
    Battery_Gauge gauge;
    Battery_GaugeReset(&gauge);
    return gauge;
}

// A cell past its settling, resting steadily at `rest_mv`, with no sag
// measured: nine readings, the ninth being the first one past the eight.
Battery_Gauge SettledAt(uint16_t rest_mv)
{
    Battery_Gauge gauge = NewCell();

    for (int i = 0; i < 9; i++)
    {
        Battery_GaugeAddRest(&gauge, rest_mv);
        Battery_GaugeUpdate(&gauge, 0);
    }

    return gauge;
}

TEST(BatteryTest, ANewCellHasNothingToShowYet)
{
    Battery_Gauge gauge = NewCell();

    EXPECT_EQ(0, Battery_GaugeRestMv(&gauge));
    EXPECT_EQ(0, Battery_GaugePercent(&gauge));
    EXPECT_FALSE(Battery_GaugeIsDamaged(&gauge));

    // ...and showing it before the first reading changes nothing.
    Battery_GaugeUpdate(&gauge, 0);

    EXPECT_EQ(0, Battery_GaugePercent(&gauge));
    EXPECT_FALSE(Battery_GaugeIsDamaged(&gauge));
}

TEST(BatteryTest, ACellsFirstEightReadingsAreAveragedPlainlyAndShownAsTheyCome)
{
    // Settling: each row's average is the plain mean of the readings so far,
    // and the percentage follows it up as well as down. From the ninth
    // reading on it is held.
    Battery_Gauge gauge = NewCell();

    ExpectCycles(gauge, {
        // rest  collapse  new cell  average  gauge  level   DP 102  plain
        { 1293,     0,     false,    1293,     73,   kHigh,  false,   73,  "the first reading, taken whole" },
        { 1300,     0,     false,    1297,     77,   kHigh,  false,   80,  "the mean of two: up" },
        { 1296,     0,     false,    1296,     76,   kHigh,  false,   76,  "of three: down" },
        { 1300,     0,     false,    1297,     77,   kHigh,  false,   80,  "up again" },
        { 1303,     0,     false,    1298,     78,   kHigh,  false,   83,  "" },
        { 1300,     0,     false,    1299,     79,   kHigh,  false,   80,  "" },
        { 1296,     0,     false,    1298,     78,   kHigh,  false,   76,  "" },
        { 1300,     0,     false,    1298,     78,   kHigh,  false,   80,  "the eighth: the last one shown as it comes" },
        { 1300,     0,     false,    1299,     78,   kHigh,  false,   80,  "the average is up a millivolt; the gauge is not" },
        { 1284,     0,     false,    1298,     78,   kHigh,  false,   65,  "a reading 16 mV low moves the average 1 mV" },
        { 1300,     0,     false,    1298,     78,   kHigh,  false,   80,  "" },
    });
}

TEST(BatteryTest, OnceSettledEachReadingWeighsASixteenth)
{
    // A cell at 1300 mV whose readings step up 16 mV: the average takes a
    // sixteenth of the gap each time -- 1 mV at first, then less -- and comes
    // back the same way. The gauge holds through all of it.
    Battery_Gauge gauge = SettledAt(1300);

    ExpectCycles(gauge, {
        // rest  collapse  new cell  average  gauge  level   DP 102  plain
        { 1316,     0,     false,    1301,     80,   kHigh,  false,   96,  "1300 + 16/16" },
        { 1316,     0,     false,    1302,     80,   kHigh,  false,   96,  "" },
        { 1316,     0,     false,    1303,     80,   kHigh,  false,   96,  "" },
        { 1316,     0,     false,    1304,     80,   kHigh,  false,   96,  "" },
        { 1316,     0,     false,    1304,     80,   kHigh,  false,   96,  "the gap is under 16 mV now, the step under 1" },
        { 1316,     0,     false,    1305,     80,   kHigh,  false,   96,  "" },
        { 1300,     0,     false,    1305,     80,   kHigh,  false,   80,  "and back" },
        { 1300,     0,     false,    1305,     80,   kHigh,  false,   80,  "" },
        { 1300,     0,     false,    1304,     80,   kHigh,  false,   80,  "" },
        { 1300,     0,     false,    1304,     80,   kHigh,  false,   80,  "" },
    });
}

TEST(BatteryTest, ACountOrTwoOfNoiseDoesNotShow)
{
    // The front board in November 2026: resting at 1293 mV and read anywhere
    // from 1286 to 1300. The plain column is what its log looks like.
    Battery_Gauge gauge = SettledAt(1293);

    ExpectCycles(gauge, {
        // rest  collapse  new cell  average  gauge  level   DP 102  plain
        { 1296,     0,     false,    1293,     73,   kHigh,  false,   76,  "a count high" },
        { 1290,     0,     false,    1293,     73,   kHigh,  false,   70,  "a count low" },
        { 1293,     0,     false,    1293,     73,   kHigh,  false,   73,  "" },
        { 1293,     0,     false,    1293,     73,   kHigh,  false,   73,  "" },
        { 1286,     0,     false,    1293,     73,   kHigh,  false,   67,  "two counts low" },
        { 1293,     0,     false,    1293,     73,   kHigh,  false,   73,  "" },
        { 1296,     0,     false,    1293,     73,   kHigh,  false,   76,  "" },
        { 1293,     0,     false,    1293,     73,   kHigh,  false,   73,  "" },
        { 1290,     0,     false,    1293,     73,   kHigh,  false,   70,  "" },
        { 1293,     0,     false,    1293,     73,   kHigh,  false,   73,  "" },
        { 1293,     0,     false,    1293,     73,   kHigh,  false,   73,  "" },
        { 1300,     0,     false,    1293,     73,   kHigh,  false,   80,  "two counts high" },
        { 1293,     0,     false,    1293,     73,   kHigh,  false,   73,  "" },
    });
}

TEST(BatteryTest, ThePercentageOnlyGoesDown)
{
    // A settled cell at 1300 mV. Lower readings take the gauge down as the
    // average follows them; higher ones bring the average back up and leave
    // the gauge where it was.
    Battery_Gauge gauge = SettledAt(1300);

    ExpectCycles(gauge, {
        // rest  collapse  new cell  average  gauge  level   DP 102  plain
        { 1300,     0,     false,    1300,     80,   kHigh,  false,   80,  "" },
        { 1290,     0,     false,    1299,     79,   kHigh,  false,   70,  "down with the average" },
        { 1290,     0,     false,    1299,     79,   kHigh,  false,   70,  "" },
        { 1300,     0,     false,    1299,     79,   kHigh,  false,   80,  "" },
        { 1310,     0,     false,    1300,     79,   kHigh,  false,   90,  "the average is back at 1300; the gauge stays" },
        { 1280,     0,     false,    1298,     78,   kHigh,  false,   62,  "" },
        { 1280,     0,     false,    1297,     77,   kHigh,  false,   62,  "" },
        { 1280,     0,     false,    1296,     76,   kHigh,  false,   62,  "" },
        { 1300,     0,     false,    1296,     76,   kHigh,  false,   80,  "" },
    });
}

TEST(BatteryTest, ASagTakesTheGaugeDownAndItStaysDownWhenTheSagGoes)
{
    // The healthy Eneloop at 1286 mV. Its collapse voltage moves the 0 %
    // point, and the gauge with it; a trend that is lost again -- a reset
    // clears it -- does not bring the gauge back. Nor does a sag that eases
    // clear DP 102: once damaged, damaged until the cell is changed.
    Battery_Gauge gauge = SettledAt(1286);

    ExpectCycles(gauge, {
        // rest  collapse  new cell  average  gauge  level    DP 102  plain
        { 1286,     0,     false,    1286,     67,   kHigh,   false,   67,  "no sag measured yet: the plain curve" },
        { 1286,  1137,     false,    1286,     63,   kHigh,   false,   67,  "the healthy cell's sag" },
        { 1286,  1137,     false,    1286,     63,   kHigh,   false,   67,  "" },
        { 1286,     0,     false,    1286,     63,   kHigh,   false,   67,  "the trend is gone, after a reset: held" },
        { 1286,  1212,     false,    1286,     37,   kMiddle, true,    67,  "a sag past the damaged line" },
        { 1286,  1137,     false,    1286,     37,   kMiddle, true,    67,  "it eases: both stay" },
        { 1286,     0,     false,    1286,     37,   kMiddle, true,    67,  "and through a reset" },
    });
}

TEST(BatteryTest, WhileACellSettlesItsSagIsShownAsItComesToo)
{
    // The 2026-11-05 cell: its first windows ran while it was still being
    // seated and went as deep as the failed cell's. Inside the first eight
    // readings that is shown and then taken back; nothing is latched.
    Battery_Gauge gauge = NewCell();

    ExpectCycles(gauge, {
        // rest  collapse  new cell  average  gauge  level   DP 102  plain
        { 1286,     0,     false,    1286,     67,   kHigh,  false,   67,  "" },
        { 1286,  1286,     false,    1286,      0,   kLow,   true,    67,  "two deep windows" },
        { 1286,  1137,     false,    1286,     63,   kHigh,  false,   67,  "the trend comes back to the healthy sag" },
    });
}

// --- A new cell ---------------------------------------------------------------
//
// A swap normally resets the MCU, and the power-on leaves no gauge to restore.
// The 3.3 V rail's capacitors can carry the sleeping MCU through a quick one,
// though, and then the readings are all there is to go by.

TEST(BatteryTest, ANewCellIsTwoReadingsInARow30MvAboveTheAverage)
{
    // A used cell swapped for a better one.
    Battery_Gauge gauge = SettledAt(1250);

    ExpectCycles(gauge, {
        // rest  collapse  new cell  average  gauge  level    DP 102  plain
        { 1250,     0,     false,    1250,     38,   kMiddle, false,   38,  "the old cell" },
        { 1280,     0,     false,    1250,     38,   kMiddle, false,   62,  "30 mV up, once: not yet, and not averaged in" },
        { 1280,     0,     true,     1280,     62,   kHigh,   false,   62,  "twice: a new cell, starting from this reading" },
        { 1284,     0,     false,    1282,     64,   kHigh,   false,   65,  "and settling like any new cell: the mean of two" },
    });
}

TEST(BatteryTest, ARiseOf29MvIsNotANewCell)
{
    // One millivolt short, however often. The readings go into the average,
    // which climbs towards them, and the gauge stays where the old cell left
    // it: low, never high. A swap for a cell this little better is the one
    // the gauge cannot see.
    Battery_Gauge gauge = SettledAt(1250);

    ExpectCycles(gauge, {
        // rest  collapse  new cell  average  gauge  level    DP 102  plain
        { 1279,     0,     false,    1252,     38,   kMiddle, false,   61,  "29 mV above 1250" },
        { 1279,     0,     false,    1254,     38,   kMiddle, false,   61,  "" },
        { 1280,     0,     false,    1255,     38,   kMiddle, false,   62,  "26 mV above the average by now" },
        { 1250,     0,     false,    1255,     38,   kMiddle, false,   38,  "" },
        { 1280,     0,     false,    1256,     38,   kMiddle, false,   62,  "" },
        { 1280,     0,     false,    1258,     38,   kMiddle, false,   62,  "" },
        { 1280,     0,     false,    1259,     38,   kMiddle, false,   62,  "" },
    });
}

TEST(BatteryTest, WhatIsNotAReadingChangesNothing)
{
    // A lone high reading, a read the BSP could not make (0), a bad reference
    // read (above 2 V: no AA rests there). None of them moves the average or
    // the gauge, and the last two do not even count as "not a rise": a new
    // cell's two readings may have one of them in between.
    Battery_Gauge gauge = SettledAt(1250);

    ExpectCycles(gauge, {
        // rest  collapse  new cell  average  gauge  level    DP 102  plain
        { 1400,     0,     false,    1250,     38,   kMiddle, false,  100,  "150 mV up, once" },
        { 1250,     0,     false,    1250,     38,   kMiddle, false,   38,  "and back: it was never the cell" },
        { 1250,     0,     false,    1250,     38,   kMiddle, false,   38,  "" },
        { 4000,     0,     false,    1250,     38,   kMiddle, false,  100,  "a bad reference read" },
        { 4000,     0,     false,    1250,     38,   kMiddle, false,  100,  "two in a row: still not a cell" },
        { 2001,     0,     false,    1250,     38,   kMiddle, false,  100,  "the lowest that is not a reading" },
        { 1250,     0,     false,    1250,     38,   kMiddle, false,   38,  "" },
        {    0,     0,     false,    1250,     38,   kMiddle, false,    0,  "the read failed: the gauge does not read flat" },
        {    0,     0,     false,    1250,     38,   kMiddle, false,    0,  "" },
        { 1250,     0,     false,    1250,     38,   kMiddle, false,   38,  "" },
        { 1400,     0,     false,    1250,     38,   kMiddle, false,  100,  "the first of two..." },
        {    0,     0,     false,    1250,     38,   kMiddle, false,    0,  "...a failed read in between..." },
        { 1400,     0,     true,     1400,    100,   kHigh,   false,  100,  "...and the second: a new cell" },
    });
}

TEST(BatteryTest, ACellSeatedBadlyAtFirstStartsOver)
{
    // The first reading taken while the cell was still going in. The plain
    // mean would carry it for all eight readings; two good ones in a row
    // count as a new cell instead, and it is gone.
    Battery_Gauge gauge = NewCell();

    ExpectCycles(gauge, {
        // rest  collapse  new cell  average  gauge  level  DP 102  plain
        { 1180,     0,     false,    1180,     11,   kLow,  false,   11,  "a poor contact" },
        { 1320,     0,     false,    1180,     11,   kLow,  false,  100,  "" },
        { 1320,     0,     true,     1320,    100,   kHigh, false,  100,  "" },
        { 1320,     0,     false,    1320,    100,   kHigh, false,  100,  "" },
    });
}

TEST(BatteryTest, ANewCellDropsTheOldOnesDamagedFlag)
{
    Battery_Gauge gauge = SettledAt(1290);

    ExpectCycles(gauge, {
        // rest  collapse  new cell  average  gauge  level  DP 102  plain
        { 1290,  1290,     false,    1290,      0,   kLow,  true,    70,  "the failed Eneloop" },
        { 1400,  1290,     false,    1290,      0,   kLow,  true,   100,  "" },
        { 1400,     0,     true,     1400,    100,   kHigh, false,  100,  "the caller has reset the trend with it" },
    });
}

TEST(BatteryTest, TheTopOfTheRangeIsStillAReading)
{
    // 2000 mV is, 2001 is not; and at 2000 the average is at the top of its
    // 15 bits of sixteenths without running over.
    Battery_Gauge gauge = SettledAt(2000);

    EXPECT_EQ(2000, Battery_GaugeRestMv(&gauge));
    EXPECT_EQ(100, Battery_GaugePercent(&gauge));

    for (int i = 0; i < 100; i++)
    {
        EXPECT_FALSE(Battery_GaugeAddRest(&gauge, 2000));
        ASSERT_EQ(2000, Battery_GaugeRestMv(&gauge));
    }
}

// --- A day of a real log --------------------------------------------------------
//
// The roof board on 2026-11-19, report by report. "logged" is what the app
// showed, and the reading is the lowest resting voltage the curve gives that
// percentage for. The cell sat on the High / Middle line all day: the log
// crosses it 14 times, the gauge once.
//
// The firmware feeds the gauge every cycle, not only the 43 that reported, so
// on the board the average is smoother than here.

struct LogRow {
    const char*   time;
    uint16_t      rest_mv;
    int           logged;       // DP 4 as logged
    Battery_State logged_level; // DP 3 as logged
    int           average_mv;
    int           percent;      // DP 4 from the gauge
    Battery_State level;        // DP 3 from the gauge
};

const LogRow kRoofLog[] = {
    //  time     rest  logged           average  gauge
    { "00:03",  1277,   60,  kMiddle,   1280,     62,  kHigh   },
    { "00:34",  1281,   63,  kHigh,     1280,     62,  kHigh   },
    { "02:00",  1281,   63,  kHigh,     1280,     62,  kHigh   },
    { "02:30",  1281,   63,  kHigh,     1280,     62,  kHigh   },
    { "03:26",  1277,   60,  kMiddle,   1280,     62,  kHigh   },
    { "04:21",  1277,   60,  kMiddle,   1280,     62,  kHigh   },
    { "05:07",  1277,   60,  kMiddle,   1279,     61,  kHigh   },
    { "06:53",  1274,   57,  kMiddle,   1279,     61,  kHigh   },
    { "07:59",  1277,   60,  kMiddle,   1279,     61,  kHigh   },
    { "08:30",  1277,   60,  kMiddle,   1279,     61,  kHigh   },
    { "09:00",  1277,   60,  kMiddle,   1279,     61,  kHigh   },
    { "09:30",  1277,   60,  kMiddle,   1279,     61,  kHigh   },
    { "10:01",  1281,   63,  kHigh,     1279,     61,  kHigh   },
    { "10:21",  1277,   60,  kMiddle,   1279,     61,  kHigh   },
    { "10:31",  1281,   63,  kHigh,     1279,     61,  kHigh   },
    { "10:41",  1281,   63,  kHigh,     1279,     61,  kHigh   },
    { "10:51",  1274,   57,  kMiddle,   1279,     61,  kHigh   },
    { "11:06",  1277,   60,  kMiddle,   1278,     60,  kMiddle },
    { "11:47",  1277,   60,  kMiddle,   1278,     60,  kMiddle },
    { "12:02",  1281,   63,  kHigh,     1279,     60,  kMiddle },
    { "12:32",  1277,   60,  kMiddle,   1278,     60,  kMiddle },
    { "13:02",  1277,   60,  kMiddle,   1278,     60,  kMiddle },
    { "13:32",  1274,   57,  kMiddle,   1278,     60,  kMiddle },
    { "14:12",  1277,   60,  kMiddle,   1278,     60,  kMiddle },
    { "15:07",  1277,   60,  kMiddle,   1278,     60,  kMiddle },
    { "15:48",  1281,   63,  kHigh,     1278,     60,  kMiddle },
    { "16:18",  1284,   65,  kHigh,     1279,     60,  kMiddle },
    { "16:28",  1281,   63,  kHigh,     1279,     60,  kMiddle },
    { "16:58",  1284,   65,  kHigh,     1279,     60,  kMiddle },
    { "17:18",  1284,   65,  kHigh,     1279,     60,  kMiddle },
    { "17:38",  1277,   60,  kMiddle,   1279,     60,  kMiddle },
    { "17:58",  1281,   63,  kHigh,     1279,     60,  kMiddle },
    { "18:29",  1280,   62,  kHigh,     1279,     60,  kMiddle },
    { "18:59",  1277,   60,  kMiddle,   1279,     60,  kMiddle },
    { "19:29",  1280,   62,  kHigh,     1279,     60,  kMiddle },
    { "19:59",  1274,   57,  kMiddle,   1279,     60,  kMiddle },
    { "20:30",  1277,   60,  kMiddle,   1279,     60,  kMiddle },
    { "21:00",  1277,   60,  kMiddle,   1279,     60,  kMiddle },
    { "21:30",  1277,   60,  kMiddle,   1279,     60,  kMiddle },
    { "22:01",  1277,   60,  kMiddle,   1279,     60,  kMiddle },
    { "22:31",  1277,   60,  kMiddle,   1278,     60,  kMiddle },
    { "23:01",  1274,   57,  kMiddle,   1278,     60,  kMiddle },
    { "23:32",  1277,   60,  kMiddle,   1278,     60,  kMiddle },
};

TEST(BatteryTest, ADayOfTheRoofBoardsLog)
{
    // Settled at 1280 mV, 62 %: the day before's median.
    Battery_Gauge gauge = SettledAt(1280);

    int logged_rises = 0, logged_crossings = 0, rises = 0, crossings = 0;
    int logged_before = kRoofLog[0].logged, before = 62;
    Battery_State logged_level_before = kRoofLog[0].logged_level, level_before = kHigh;

    for (const LogRow& row : kRoofLog)
    {
        // The table's own columns agree: the reading gives the logged values.
        ASSERT_EQ(row.logged, PercentAtRest(row.rest_mv)) << row.time;
        ASSERT_EQ(row.logged_level, Battery_StateFromPercent(static_cast<uint8_t>(row.logged))) << row.time;

        EXPECT_FALSE(Battery_GaugeAddRest(&gauge, row.rest_mv)) << row.time;
        Battery_GaugeUpdate(&gauge, 0);

        int           percent = Battery_GaugePercent(&gauge);
        Battery_State level   = Battery_StateFromPercent(static_cast<uint8_t>(percent));

        EXPECT_EQ(row.average_mv, Battery_GaugeRestMv(&gauge)) << row.time;
        EXPECT_EQ(row.percent, percent) << row.time;
        EXPECT_EQ(row.level, level) << row.time;

        logged_rises     += (row.logged > logged_before) ? 1 : 0;
        logged_crossings += (row.logged_level != logged_level_before) ? 1 : 0;
        rises            += (percent > before) ? 1 : 0;
        crossings        += (level != level_before) ? 1 : 0;

        logged_before       = row.logged;
        logged_level_before = row.logged_level;
        before              = percent;
        level_before        = level;
    }

    EXPECT_EQ(14, logged_rises);
    EXPECT_EQ(14, logged_crossings);
    EXPECT_EQ(0, rises);
    EXPECT_EQ(1, crossings);
}

// --- What no table can list ---------------------------------------------------

// The wobble of the logs, the same every run: of every 100 readings about 70
// are right, 13 a count (3 mV) off each way and 2 two counts (7 mV) off each
// way.
struct Wobble {
    uint32_t state = 12345;

    int Next()
    {
        state = state * 1664525u + 1013904223u;

        uint32_t roll = (state >> 16) % 100u;

        if (roll < 70u) return 0;
        if (roll < 83u) return 3;
        if (roll < 96u) return -3;
        if (roll < 98u) return 7;
        return -7;
    }
};

TEST(BatteryTest, NoiseNeverMovesTheGaugeUpAndCostsItTwoPercentAtMost)
{
    // Every resting voltage on the curve, for a thousand cycles each -- three
    // and a half days. A gauge that only goes down ends at the lowest its
    // average got to, so noise does cost something: this is how much.
    Wobble wobble;

    for (uint16_t true_mv = 1090; true_mv <= 1340; true_mv++)
    {
        Battery_Gauge gauge = SettledAt(true_mv);

        int start    = Battery_GaugePercent(&gauge);
        int previous = start;

        ASSERT_EQ(PercentAtRest(true_mv), start);

        for (int cycle = 0; cycle < 1000; cycle++)
        {
            ASSERT_FALSE(Battery_GaugeAddRest(&gauge, static_cast<uint16_t>(true_mv + wobble.Next())));
            Battery_GaugeUpdate(&gauge, 0);

            int percent = Battery_GaugePercent(&gauge);

            ASSERT_LE(percent, previous) << "went up at " << true_mv << " mV, cycle " << cycle;
            ASSERT_LE(std::abs(Battery_GaugeRestMv(&gauge) - true_mv), 2) << "at " << true_mv << " mV, cycle " << cycle;

            previous = percent;
        }

        EXPECT_GE(previous, start - 2) << "at " << true_mv << " mV";
    }
}

TEST(BatteryTest, ACellRunningDownIsFollowedAllTheWayAndNeverUpwards)
{
    // From off the charger to flat at 1 mV every 100 cycles, about 3 mV a day
    // as in the logs, with the same wobble. The gauge never rises, never reads
    // more than the cell has, and trails the plain curve of the true voltage
    // by the cost of the noise at most.
    Wobble        wobble;
    Battery_Gauge gauge    = SettledAt(1340);
    int           previous = Battery_GaugePercent(&gauge);

    for (uint16_t true_mv = 1340; true_mv >= 1090; true_mv--)
    {
        for (int cycle = 0; cycle < 100; cycle++)
        {
            ASSERT_FALSE(Battery_GaugeAddRest(&gauge, static_cast<uint16_t>(true_mv + wobble.Next())));
            Battery_GaugeUpdate(&gauge, 0);

            int percent = Battery_GaugePercent(&gauge);

            ASSERT_LE(percent, previous) << "went up at " << true_mv << " mV";
            ASSERT_LE(percent, PercentAtRest(static_cast<uint16_t>(true_mv + 1))) << "reads high at " << true_mv << " mV";
            ASSERT_GE(percent, PercentAtRest(true_mv) - 2) << "reads low at " << true_mv << " mV";

            previous = percent;
        }
    }

    EXPECT_EQ(0, previous);
}

TEST(BatteryTest, ASteadyReadingSettlesOnItselfExactly)
{
    // From anywhere: the average loses nothing to rounding, in either
    // direction, so there is no reading it stalls short of.
    for (int from_mv : { 1100, 1250, 1400 })
    {
        for (int to_mv = from_mv - 29; to_mv <= from_mv + 29; to_mv++)
        {
            Battery_Gauge gauge = SettledAt(static_cast<uint16_t>(from_mv));

            for (int cycle = 0; cycle < 200; cycle++)
            {
                ASSERT_FALSE(Battery_GaugeAddRest(&gauge, static_cast<uint16_t>(to_mv)));
            }

            ASSERT_EQ(to_mv, Battery_GaugeRestMv(&gauge)) << "from " << from_mv << " mV";
        }
    }
}

// --- Across a reset -------------------------------------------------------------
//
// The gauge is kept in one retained word, so the Reset button, the watchdog
// and flashing leave what the app shows alone. A power-on leaves the word at
// zero, and that is how a new cell starts from nothing.

struct StoredRow {
    const char* cell;
    uint16_t    rest_x16;
    int         readings; // before the reset
    int         percent;
    bool        damaged;
    int         readings_after; // after it
};

const StoredRow kStored[] = {
    //                                                 1/16 mV  readings   %   DP 102  readings after
    { "settled at 1293 mV",                             20688,     9,      73,  false,  9 },
    { "settled, the average between two millivolts",    20695,     9,      73,  false,  9 },
    { "settled, held below what its average reads",     20800,     9,      63,  false,  9 },
    { "settled, damaged, empty",                        20640,     9,       0,  true,   9 },
    { "settled, damaged, not yet empty",                20576,     9,      37,  true,   9 },
    { "settled and full, off the charger",              22400,     9,     100,  false,  9 },
    { "settled at the top of the range, 2000 mV",       32000,     9,     100,  false,  9 },
    { "settled and flat",                               17000,     9,       0,  false,  9 },
    { "the lowest average there is",                        1,     9,       0,  false,  9 },
    { "on its first reading: settling starts again",    20688,     1,      73,  false,  1 },
    { "on its eighth: again from the first",            20775,     8,      78,  false,  1 },
    { "settling, read as damaged so far",               20576,     3,       0,  true,   1 },
};

Battery_Gauge Make(const StoredRow& row)
{
    Battery_Gauge gauge = NewCell();

    gauge.rest_x16 = row.rest_x16;
    gauge.readings = static_cast<uint8_t>(row.readings);
    gauge.percent  = static_cast<uint8_t>(row.percent);
    gauge.damaged  = row.damaged;

    return gauge;
}

TEST(BatteryTest, AGaugeComesBackAsItWasStored)
{
    for (const StoredRow& row : kStored)
    {
        Battery_Gauge stored = Make(row);
        stored.rises = 1; // not kept: a rise does not carry over a reset

        Battery_Gauge back = SettledAt(1111);
        back.rises = 1;

        ASSERT_TRUE(Battery_GaugeRestore(Battery_GaugeStore(&stored), &back)) << row.cell;

        EXPECT_EQ(row.rest_x16, back.rest_x16) << row.cell;
        EXPECT_EQ(row.percent, back.percent) << row.cell;
        EXPECT_EQ(row.damaged, back.damaged) << row.cell;
        EXPECT_EQ(row.readings_after, back.readings) << row.cell;
        EXPECT_EQ(0, back.rises) << row.cell;
    }
}

TEST(BatteryTest, EveryGaugeThereIsComesBackAsItWasStored)
{
    for (uint32_t rest_x16 = 1; rest_x16 <= 32000; rest_x16 += 7)
    {
        for (int percent = 0; percent <= 100; percent++)
        {
            for (int flags = 0; flags < 4; flags++)
            {
                Battery_Gauge stored = NewCell();
                stored.rest_x16 = static_cast<uint16_t>(rest_x16);
                stored.readings = (flags & 1) ? 9 : 5;
                stored.percent  = static_cast<uint8_t>(percent);
                stored.damaged  = (flags & 2) != 0;

                Battery_Gauge back;

                ASSERT_TRUE(Battery_GaugeRestore(Battery_GaugeStore(&stored), &back));
                ASSERT_EQ(stored.rest_x16, back.rest_x16);
                ASSERT_EQ(stored.percent, back.percent);
                ASSERT_EQ(stored.damaged, back.damaged);
                ASSERT_EQ((flags & 1) ? 9 : 1, back.readings);
            }
        }
    }
}

TEST(BatteryTest, AWordThatHoldsNoGaugeIsANewCell)
{
    Battery_Gauge settled = SettledAt(1293);
    Battery_Gauge empty   = NewCell();

    const uint32_t good = Battery_GaugeStore(&settled);

    struct Row {
        const char* what;
        uint32_t    word;
    };

    const Row rows[] = {
        { "zero, as a power-on leaves it",                             0x00000000 },
        { "all ones",                                                  0xFFFFFFFF },
        { "a gauge stored before its first reading",                   Battery_GaugeStore(&empty) },
        { "one bit off in the check byte",                             good ^ 0x00000001 },
        { "one bit off in the average",                                good ^ 0x00020000 },
        { "one bit off in the percentage",                             good ^ 0x00000400 },
        { "the damaged flag flipped",                                  good ^ 0x00000200 },
        { "the settled flag flipped",                                  good ^ 0x00000100 },
    };

    for (const Row& row : rows)
    {
        Battery_Gauge gauge = SettledAt(1250);
        gauge.damaged = true;
        gauge.rises   = 1;

        EXPECT_FALSE(Battery_GaugeRestore(row.word, &gauge)) << row.what;

        // ...and left as a cell nothing is known about.
        EXPECT_EQ(0, gauge.rest_x16) << row.what;
        EXPECT_EQ(0, gauge.readings) << row.what;
        EXPECT_EQ(0, gauge.rises) << row.what;
        EXPECT_EQ(0, gauge.percent) << row.what;
        EXPECT_FALSE(gauge.damaged) << row.what;
    }
}

TEST(BatteryTest, NoSingleWrongBitGetsPastTheGaugesCheck)
{
    for (const StoredRow& row : kStored)
    {
        Battery_Gauge stored = Make(row);

        const uint32_t good = Battery_GaugeStore(&stored);

        for (int bit = 0; bit < 32; bit++)
        {
            Battery_Gauge back;
            EXPECT_FALSE(Battery_GaugeRestore(good ^ (1u << bit), &back)) << row.cell << ", bit " << bit;
        }
    }
}

TEST(BatteryTest, WhatTheOldFirmwareLeftInTheWordIsGoneByTheSecondReading)
{
    // Until 2026-11-20 this retained word was the diagnostic record's: its
    // pairing fields in the low three bytes, the top byte zero. Flashing keeps
    // the power on, so that is what the first run of this firmware finds
    // there. One such word in 256 gets past the check byte by chance -- but
    // as an average of 8 mV at most, so the cell's own readings are taken for
    // a new cell at once, and the gauge starts over.
    int taken_for_a_gauge = 0;

    for (uint32_t pairings = 0; pairings <= 255; pairings++)
    {
        for (uint32_t outcome = 0; outcome <= 5; outcome++)
        {
            for (uint32_t sends = 0; sends <= 3; sends++)
            {
                Battery_Gauge gauge;

                if (Battery_GaugeRestore((pairings << 16) | (outcome << 8) | sends, &gauge))
                {
                    taken_for_a_gauge++;
                    ASSERT_LE(Battery_GaugeRestMv(&gauge), 8);
                }

                Battery_GaugeAddRest(&gauge, 1290);
                Battery_GaugeUpdate(&gauge, 0);
                Battery_GaugeAddRest(&gauge, 1290);
                Battery_GaugeUpdate(&gauge, 0);

                ASSERT_EQ(1290, Battery_GaugeRestMv(&gauge)) << pairings << " " << outcome << " " << sends;
                ASSERT_EQ(70, Battery_GaugePercent(&gauge)) << pairings << " " << outcome << " " << sends;
                ASSERT_FALSE(Battery_GaugeIsDamaged(&gauge)) << pairings << " " << outcome << " " << sends;
            }
        }
    }

    EXPECT_EQ(24, taken_for_a_gauge); // of 6144; at 0 this test would have nothing to show
}

TEST(BatteryTest, APercentagePast100IsNotAGauge)
{
    // Seven bits hold up to 127. With its check byte right, such a word is
    // still not something the gauge ever stored.
    for (int percent = 101; percent <= 127; percent++)
    {
        Battery_Gauge stored = SettledAt(1293);
        stored.percent = static_cast<uint8_t>(percent);

        Battery_Gauge back;
        EXPECT_FALSE(Battery_GaugeRestore(Battery_GaugeStore(&stored), &back)) << percent;
    }
}

TEST(BatteryTest, ARestoredCellCarriesOnWhereItWas)
{
    // Settled: the first reading after the reset is one more step of the
    // average, and the gauge is still held.
    Battery_Gauge before = SettledAt(1293);
    Battery_Gauge gauge;

    ASSERT_TRUE(Battery_GaugeRestore(Battery_GaugeStore(&before), &gauge));

    ExpectCycles(gauge, {
        // rest  collapse  new cell  average  gauge  level   DP 102  plain
        { 1309,     0,     false,    1294,     73,   kHigh,  false,   89,  "a sixteenth of 16 mV; the gauge held" },
        { 1293,     0,     false,    1294,     73,   kHigh,  false,   73,  "" },
    });

    // Still settling: what it had counts as the first of eight again.
    before = NewCell();
    Battery_GaugeAddRest(&before, 1293);
    Battery_GaugeAddRest(&before, 1293);
    Battery_GaugeAddRest(&before, 1293);
    Battery_GaugeUpdate(&before, 0);

    ASSERT_TRUE(Battery_GaugeRestore(Battery_GaugeStore(&before), &gauge));

    ExpectCycles(gauge, {
        // rest  collapse  new cell  average  gauge  level   DP 102  plain
        { 1309,     0,     false,    1301,     81,   kHigh,  false,   89,  "the mean of two, and shown as it comes" },
        { 1293,     0,     false,    1298,     78,   kHigh,  false,   73,  "of three" },
    });
}

} // namespace
