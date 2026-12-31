/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* How much of its highest frequency a hot part may still use, and any part in Low Power Mode: pure rules, shared by ThermalProbe.cpp and scripts/check-heat-limit.py.
 * Nothing on this tablet lowers a clock for heat by itself: on 2026-12-26 a music player's animation kept the processor at 94 to 96
 * degrees for minutes, cores 4 to 6 at their highest 2745 MHz and the GPU around 800 MHz. The temperature is looked at four times a
 * second. It is held at 85 degrees, not at the 90 (GPU 85) where Linux starts on this chip: the tablet has no fan and is held in the
 * hand. jcs66/UniXNU-liuqin-ipados27 has a limit too (package/ThermalCap.h), in steps of a fifth of the levels. */
#ifndef LIUQIN_HEAT_LIMIT_H
#define LIUQIN_HEAT_LIMIT_H

#include <stdint.h>

enum {
    HEAT_PERIOD_MS = 250,
    HEAT_CPU_MC = 85000,
    HEAT_GPU_MC = 85000,     /* in start 19 it was 80: the processor beside it kept the GPU at its lowest limit */
    HEAT_CPU_HIGH_MC = 92000,  /* Performance mode (kern.unixnu_power_mode=2) CPU thermal ceiling */
    HEAT_GPU_HIGH_MC = 90000,  /* Performance mode GPU thermal ceiling */
    HEAT_CPU_BENCH_MC = 95000, /* Bench mode (kern.unixnu_power_mode=3) CPU ceiling; matches Linux SM8475 passive trip */
    HEAT_GPU_BENCH_MC = 92000, /* Bench mode GPU thermal ceiling */
    HEAT_FAR_MC = 5000,      /* so much above it the limit falls three steps at a time */
    HEAT_REST_MC = 3000,     /* so much below it the limit may rise again */
    HEAT_ALARM_MC = 105000,  /* the lowest frequency at once; Linux switches the chip off at 110 */
    HEAT_FULL = 1000,        /* per mille of the highest frequency */
    HEAT_LEAST = 400,        /* below that a clock saves little and everything waits */
    HEAT_STEP = 50,
    HEAT_HIGH_UP_STEP = 100, /* faster clock recovery once cool in Performance mode */
    HEAT_BENCH_UP_STEP = 150,/* fastest clock recovery once cool in Bench mode */
    HEAT_REST_LOOKS = 4,     /* looks in a row below, before one step up */
    HEAT_TURBO_REST_LOOKS = 2, /* 0.5 s below hold - rest before stepping up in Performance/Bench mode */
};

struct heat_limit { uint32_t pm, cool; };

/* MC is INT32_MIN when the sensors gave nothing: that is not cool. */
static inline void heat_limit_next(struct heat_limit *s, int32_t hold_mc, int32_t mc)
{
    if (mc != INT32_MIN && mc < hold_mc - HEAT_REST_MC) {
        if (s->pm == HEAT_FULL || ++s->cool < HEAT_REST_LOOKS) return;
        s->pm += HEAT_STEP;
        if (s->pm < HEAT_LEAST) s->pm = HEAT_LEAST;
        if (s->pm > HEAT_FULL) s->pm = HEAT_FULL;
    } else if (mc >= HEAT_ALARM_MC) {
        s->pm = 0;
    } else if (mc >= hold_mc && s->pm > HEAT_LEAST) {
        const uint32_t step = mc >= hold_mc + HEAT_FAR_MC ? 3 * HEAT_STEP : HEAT_STEP;
        s->pm -= step;
        if (s->pm < HEAT_LEAST) s->pm = HEAT_LEAST;
    }
    s->cool = 0;
}

/* The highest of the levels LOW to TOP of an ascending list that keeps to the limit, LOW when none does. */
static inline unsigned heat_limit_top(const uint32_t *freq, unsigned low, unsigned top, uint32_t pm)
{
    const uint64_t most = (uint64_t)freq[top] * pm;
    while (top > low && (uint64_t)freq[top] * HEAT_FULL > most) --top;
    return top;
}

/* The temperature that part I (0 to 3 as native_heat_limit_pm) is limited by. Cores 4 to 6 and core 7 are neighbours and warm each other;
 * each by its own sensors, start 19 held the three at 998 MHz while the one ran at 3187. They share the hotter one's. */
static inline int32_t heat_limit_by(unsigned i, const int32_t mc[4])
{
    return i != 1 && i != 2 ? mc[i] : mc[1] > mc[2] ? mc[1] : mc[2];
}

/* The limits of macOS's Low Power Mode: 0 to 3 as native_heat_limit_pm. The small cores do the work for less, so they keep all they have; the
 * others stop where their voltage starts to climb. yzddmr6/onepluspad-2pro-macos cuts its two clusters to 68 and 52 % and the GPU to 31 %. */
static inline uint32_t heat_limit_saver(unsigned part)
{
    return part == 0 ? HEAT_FULL : part == 1 ? 650 : part == 2 ? 600 : 450;
}

/* Target thermal hold temperature (millidegrees) for part I (0..2 CPU clusters, 3 GPU) under kern.unixnu_power_mode. */
static inline int32_t heat_limit_hold_mc(unsigned part, uint32_t mode)
{
    if (mode >= 3u) return part < 3u ? HEAT_CPU_BENCH_MC : HEAT_GPU_BENCH_MC;
    if (mode == 2u) return part < 3u ? HEAT_CPU_HIGH_MC : HEAT_GPU_HIGH_MC;
    return part < 3u ? HEAT_CPU_MC : HEAT_GPU_MC;
}

/* Mode-aware thermal state machine. Modes 0/1 match heat_limit_next() verbatim; modes 2/3 lift the hold ceiling and recover
 * faster once cool, while strictly preserving the 105 C HEAT_ALARM_MC emergency cutoff. */
static inline void heat_limit_next_mode(struct heat_limit *s, unsigned part, uint32_t mode, int32_t mc)
{
    const int32_t hold_mc = heat_limit_hold_mc(part, mode);
    if (mode < 2u) {
        heat_limit_next(s, hold_mc, mc);
        return;
    }
    const uint32_t up_step = mode >= 3u ? HEAT_BENCH_UP_STEP : HEAT_HIGH_UP_STEP;
    if (mc != INT32_MIN && mc < hold_mc - HEAT_REST_MC) {
        if (s->pm == HEAT_FULL || ++s->cool < HEAT_TURBO_REST_LOOKS) return;
        s->pm += up_step;
        if (s->pm < HEAT_LEAST) s->pm = HEAT_LEAST;
        if (s->pm > HEAT_FULL) s->pm = HEAT_FULL;
    } else if (mc >= HEAT_ALARM_MC) {
        s->pm = 0;
    } else if (mc >= hold_mc && s->pm > HEAT_LEAST) {
        const uint32_t step = mc >= hold_mc + HEAT_FAR_MC ? 3 * HEAT_STEP : HEAT_STEP;
        s->pm = s->pm > HEAT_LEAST + step ? s->pm - step : (uint32_t)HEAT_LEAST;
    }
    s->cool = 0;
}

#endif /* LIUQIN_HEAT_LIMIT_H */
