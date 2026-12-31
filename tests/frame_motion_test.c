/* SPDX-License-Identifier: MIT
 * When frame_motion.h puts pictures between a title's own, on recorded sequences. */
#include "retro_presentation/frame_motion.h"
#include "frame_motion_recorded.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#define REQUIRE(x) do { if (!(x)) { printf("frame_motion_test.c:%d: %s\n", __LINE__, #x); return 1; } } while (0)

static const double Field = 1.001 / 60.0;
typedef struct Run {
    retro_frame_motion_cadence cadence;
    retro_frame_motion_slot slots[RETRO_FRAME_MOTION_MAX_SLOTS];
    double due, rate, work;
    int reason, shown, pictures, reasons[RETRO_FRAME_MOTION_REASONS];
    unsigned long long epoch;
} Run;

/* One new picture: finished `work` seconds after the picture before it was due. */
static int next(Run *r, unsigned fields, int usable)
{
    retro_frame_motion_picture p;
    int count;
    p.now = r->due + r->work;
    r->due += fields * Field;
    p.due = r->due; p.field = Field; p.rate = r->rate; p.margin = 0.001;
    p.fields = fields; p.epoch = r->epoch; p.usable = usable;
    count = retro_frame_motion_slots(&r->cadence, &p, r->slots, RETRO_FRAME_MOTION_MAX_SLOTS, &r->reason);
    r->shown += count; r->pictures++; r->reasons[r->reason]++;
    return count;
}
static Run start(double rate, double work)
{
    Run r;
    memset(&r, 0, sizeof r);
    r.rate = rate; r.work = work; r.due = 100.0;
    return r;
}
static int close_to(double a, double b) { return fabs(a - b) < 1e-5; }

/* Every slot lies in the wait, in order, at the pose of its moment. */
static int sound(const Run *r, int count, double interval, double now)
{
    int i;
    for (i = 0; i < count; ++i) {
        const retro_frame_motion_slot *s = &r->slots[i];
        if (s->at < now || s->at >= r->due || (i && s->at <= s[-1].at)) return 0;
        if (!(s->phase > 0.0f && s->phase < 1.0f)) return 0;
        if (!close_to(s->phase, 1.0 - (r->due - s->at) / interval)) return 0;
    }
    return 1;
}

static int steady_thirty(void)
{
    Run r = start(60.0, 0.011);
    int i;
    REQUIRE(next(&r, 2, 1) == 0 && r.reason == RETRO_FRAME_MOTION_NO_HISTORY);
    REQUIRE(next(&r, 2, 1) == 0 && r.reason == RETRO_FRAME_MOTION_UNSTEADY);
    for (i = 0; i < 20; ++i) {
        REQUIRE(next(&r, 2, 1) == 1 && r.reason == RETRO_FRAME_MOTION_SHOWN);
        REQUIRE(close_to(r.slots[0].phase, 0.5) && close_to(r.slots[0].at, r.due - Field));
    }
    return 0;
}

static int recorded(void)
{
    const char *p;
    Run r = start(60.0, 0.011), field, movie, loading;
    int late_of = 0, i;
    for (p = recorded_fight; *p; ++p) {
        const double now = r.due + r.work;
        const int count = next(&r, (unsigned)(*p - '0'), 1);
        REQUIRE(sound(&r, count, (*p - '0') * Field, now));
        REQUIRE(count <= 1 || *p != '2');
    }
    /* All but the start and what follows an odd interval. */
    REQUIRE(r.shown > r.pictures * 9 / 10);

    /* A dropped field: that picture and the next one go without, the third has one again. */
    field = start(60.0, 0.011);
    for (p = recorded_field, i = 0; *p; ++p, ++i) {
        const int count = next(&field, (unsigned)(*p - '0'), 1);
        if (*p != '2') late_of = i;
        if (i < 2 || (late_of && i - late_of < 2)) REQUIRE(!count);
        else REQUIRE(count == 1 && close_to(field.slots[0].phase, 0.5));
    }
    REQUIRE(late_of > 0);  /* The recording has one. */

    movie = start(60.0, 0.004);
    for (p = recorded_movie; *p; ++p) REQUIRE(next(&movie, (unsigned)(*p - '0'), 0) == 0);
    REQUIRE(movie.shown == 0 && movie.reasons[RETRO_FRAME_MOTION_UNUSABLE] == movie.pictures);

    /* An unsteady stretch shows nothing until two equal intervals have passed. */
    loading = start(60.0, 0.004);
    for (p = recorded_loading; *p; ++p) {
        const int count = next(&loading, (unsigned)(*p - '0'), 1);
        if (p - recorded_loading < 2 || p[0] != p[-1] || *p == '1' || *p > '4') REQUIRE(!count);
    }
    REQUIRE(loading.reasons[RETRO_FRAME_MOTION_UNSTEADY] > 4);
    return 0;
}

static int cut_and_movie(void)
{
    Run r = start(60.0, 0.011);
    int i;
    for (i = 0; i < 6; ++i) next(&r, 2, 1);
    REQUIRE(r.reason == RETRO_FRAME_MOTION_SHOWN);
    /* The host knows of a break: another shape, a loaded state. */
    r.epoch++;
    REQUIRE(next(&r, 2, 1) == 0 && r.reason == RETRO_FRAME_MOTION_NO_HISTORY);
    REQUIRE(next(&r, 2, 1) == 0 && next(&r, 2, 1) == 1);
    /* 3D, a movie, 3D: the first scene after the movie has no neighbour. */
    for (i = 0; i < 5; ++i) REQUIRE(next(&r, 2, 0) == 0 && r.reason == RETRO_FRAME_MOTION_UNUSABLE);
    REQUIRE(next(&r, 2, 1) == 0 && r.reason == RETRO_FRAME_MOTION_NO_HISTORY);
    REQUIRE(next(&r, 2, 1) == 0 && next(&r, 2, 1) == 1);
    REQUIRE(next(&r, 9, 1) == 0 && next(&r, 0, 1) == 0);
    return 0;
}

static int rates(void)
{
    const double wanted[] = {60, 59.94, 120, 144, 165, 240, 360, 50, 75};
    unsigned i;
    int k;
    for (i = 0; i < sizeof wanted / sizeof *wanted; ++i) {
        Run r = start(wanted[i], 0.002);
        int count = 0;
        for (k = 0; k < 4; ++k) {
            const double now = r.due + r.work;
            count = next(&r, 2, 1);
            REQUIRE(sound(&r, count, 2 * Field, now));
        }
        /* No faster than asked for, and no gap of more than two of its steps. */
        REQUIRE((count + 1) / (2 * Field) <= wanted[i] * 1.3);
        REQUIRE((count + 1) / (2 * Field) >= wanted[i] * 0.6);
        for (k = 1; k < count; ++k) REQUIRE(r.slots[k].at - r.slots[k - 1].at < 1.6 / wanted[i]);
    }
    {   /* A title at 60: nothing to add on a 60 Hz display, one picture at 120. */
        Run r = start(60.0, 0.004);
        for (k = 0; k < 4; ++k) REQUIRE(next(&r, 1, 1) == 0);
        REQUIRE(r.reason == RETRO_FRAME_MOTION_NO_ROOM);
        r.rate = 120.0;
        REQUIRE(next(&r, 1, 1) == 1 && close_to(r.slots[0].phase, 0.5));
        r.rate = 0.0;
        REQUIRE(next(&r, 1, 1) == 0);
    }
    return 0;
}

static int slow_hosts(void)
{
    double work;
    for (work = 0.0; work < 0.04; work += 0.0005) {
        Run r = start(60.0, work), fast = start(240.0, work);
        int k, count = 0, many = 0;
        for (k = 0; k < 4; ++k) {
            const double now = r.due + work;
            count = next(&r, 2, 1);
            REQUIRE(sound(&r, count, 2 * Field, now));
            many = next(&fast, 2, 1);
            REQUIRE(sound(&fast, many, 2 * Field, now));
        }
        /* The first moment is made from the time it is shown; past three quarters there is none. */
        if (work < 0.015) REQUIRE(count == 1 && close_to(r.slots[0].phase, 0.5));
        if (work > 0.017 && work < 0.0235) REQUIRE(count == 1 && r.slots[0].phase > 0.5f);
        if (work > 0.025) REQUIRE(count == 0 && r.reason == RETRO_FRAME_MOTION_LATE);
        if (work < 0.02) REQUIRE(many >= 3);
    }
    return 0;
}

int main(void)
{
    REQUIRE(retro_frame_motion_tile(272) == 8 && retro_frame_motion_tile(1088) == 16 && retro_frame_motion_tile(2176) == 32);
    REQUIRE(1 << retro_frame_motion_tile_log2(272) == 8 && 1 << retro_frame_motion_tile_log2(1088) == 16);
    REQUIRE(retro_frame_motion_grid(480, 8) == 60 && retro_frame_motion_grid(481, 8) == 61);
    if (steady_thirty() || recorded() || cut_and_movie() || rates() || slow_hosts()) return 1;
    puts("steady, recorded, cut, movie, rate and slow-host sequences passed");
    return 0;
}
