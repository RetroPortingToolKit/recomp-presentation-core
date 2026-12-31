/* SPDX-License-Identifier: MIT
 * Pictures between a title's own, made from the finished ones. The title keeps its speed.
 *
 * Adapted from psxrecomp runtime/src/scanout_motion.inc and gc-wii-core (gcnllr)
 * native/gx/scanout_interpolation.inc, both MIT; revisions in PROVENANCE.json. The search, the
 * agreement between neighbours, the protection of standing artwork, the first cut test and the
 * cadence lock are theirs. New here: slots in the wait before a picture is due instead of after it,
 * images that need no more than three 8-bit RGBA inputs per step, a second cut test for scenes in
 * like colours, and 2D taken over from the newer picture.
 *
 * Nothing here touches a graphics API. A host
 *   1. asks retro_frame_motion_slots() for the times to show something at, once per new picture,
 *   2. runs the RETRO_FRAME_MOTION_* steps below as full-image fragment passes,
 *   3. shows the results, and the title's own picture when it is due.
 * A host that cannot do any of this shows the title's pictures as before. */
#ifndef RETRO_PRESENTATION_FRAME_MOTION_H
#define RETRO_PRESENTATION_FRAME_MOTION_H

#ifdef __cplusplus
extern "C" {
#endif

/* ---- When ---- */

typedef struct retro_frame_motion_picture {
    double due;              /* Host clock, seconds: when this picture is to be shown. */
    double now;              /* Host clock, seconds. */
    double field;            /* Seconds per display field of the title's machine, 1/59.94 for example. */
    double rate;             /* Pictures per second wanted: 60, or the display's rate. */
    double margin;           /* Seconds it takes to make and hand over one picture. */
    unsigned fields;         /* Fields since the title's previous new picture. */
    unsigned long long epoch;/* Another value when history ends: size, shape, a loaded state, speed. */
    int usable;              /* It shows a 3D scene and its images are at hand. 0 for movies and plain 2D. */
} retro_frame_motion_picture;

typedef struct retro_frame_motion_cadence {
    unsigned period, matches;
    unsigned long long epoch;
    int usable;
} retro_frame_motion_cadence;

typedef struct retro_frame_motion_slot {
    double at;               /* Host clock, seconds. */
    float phase;             /* 0 is the previous picture, 1 the new one. */
} retro_frame_motion_slot;

enum {
    RETRO_FRAME_MOTION_SHOWN = 0,   /* There are slots. */
    RETRO_FRAME_MOTION_UNUSABLE,    /* Movie, 2D only, or no images. */
    RETRO_FRAME_MOTION_NO_HISTORY,  /* The picture before is no neighbour of this one. */
    RETRO_FRAME_MOTION_UNSTEADY,    /* The interval has not repeated yet. */
    RETRO_FRAME_MOTION_NO_ROOM,     /* The title already shows pictures at this rate. */
    RETRO_FRAME_MOTION_LATE,        /* The picture was finished too late for any slot. */
    RETRO_FRAME_MOTION_REASONS
};
#define RETRO_FRAME_MOTION_MAX_FIELDS 4u  /* Slower than 15 pictures a second is no motion. */
#define RETRO_FRAME_MOTION_MAX_SLOTS 23   /* 15 pictures to 360. */

/* Slots for the pictures between the previous one and this one, in order. Returns their number and
 * says why there is none. Two equal intervals lock the cadence and one different interval unlocks it.
 * The new picture itself is never moved: slots lie in the time a host waits for it to be due, so
 * nothing is shown later than without them. */
static inline int retro_frame_motion_slots(retro_frame_motion_cadence *c,
        const retro_frame_motion_picture *p, retro_frame_motion_slot *slots, int capacity, int *reason)
{
    const int joined = p->usable && c->usable && p->epoch == c->epoch && p->fields > 0 &&
        p->fields <= RETRO_FRAME_MOTION_MAX_FIELDS;
    int why = RETRO_FRAME_MOTION_SHOWN, count = 0;
    if (!joined) c->period = c->matches = 0;
    else if (p->fields != c->period) { c->period = p->fields; c->matches = 1; }
    else if (c->matches < 2) ++c->matches;
    c->usable = p->usable;
    c->epoch = p->epoch;
    if (!p->usable) why = RETRO_FRAME_MOTION_UNUSABLE;
    else if (!joined) why = RETRO_FRAME_MOTION_NO_HISTORY;
    else if (c->matches < 2) why = RETRO_FRAME_MOTION_UNSTEADY;
    else if (!(p->rate > 0.0) || !(p->field > 0.0)) why = RETRO_FRAME_MOTION_NO_ROOM;
    else {
        const double interval = p->fields * p->field, per_field = p->rate * p->field;
        double spacing = 1.0 / p->rate, first = p->now + p->margin;
        const double times = (double)(int)(per_field + 0.5), fields = (double)(int)(1.0 / per_field + 0.5);
        int k, last;
        /* 59.94 and 60 are one rate: keep to the title's fields where they nearly agree. */
        if (times >= 1.0 && per_field - times < 0.02 && times - per_field < 0.02) spacing = p->field / times;
        else if (fields >= 1.0 && 1.0 / per_field - fields < 0.02 && fields - 1.0 / per_field < 0.02)
            spacing = p->field * fields;
        last = (int)(interval / spacing - 0.25);
        if (last > capacity) last = capacity;
        if (last > RETRO_FRAME_MOTION_MAX_SLOTS) last = RETRO_FRAME_MOTION_MAX_SLOTS;
        if (last < 1) why = RETRO_FRAME_MOTION_NO_ROOM;
        for (k = last; k >= 1; --k) {
            double at = p->due - k * spacing;
            /* A little late is shown at once, at the pose of that moment. Later than halfway to
             * the next picture it is left out. */
            if (at < first) {
                if (first > at + spacing * 0.5) continue;
                at = first;
            }
            slots[count].at = at;
            slots[count].phase = (float)(1.0 - (p->due - at) / interval);
            ++count;
        }
        if (last >= 1 && !count) why = RETRO_FRAME_MOTION_LATE;
    }
    if (reason) *reason = why;
    return count;
}

/* ---- 2D over the whole scene ----
 *
 * A fade, a flash or a dimmed background changes every pixel after the scene was kept. A host that notes the
 * flat ones here lets the scene move on under them; without that FINISH takes such a picture for 2D all over. */
typedef struct retro_frame_motion_veil {
    float color[3];          /* Added to the scene, 0..1. */
    float left;              /* What is left of the scene itself. */
    float slack;             /* How far 8-bit rounding may take a pixel from this. */
} retro_frame_motion_veil;

static inline void retro_frame_motion_veil_clear(retro_frame_motion_veil *v)
{
    v->color[0] = v->color[1] = v->color[2] = 0.0f;
    v->left = 1.0f;
    v->slack = 0.002f;
}
/* One more over it: picture = picture * left + color. */
static inline void retro_frame_motion_veil_add(retro_frame_motion_veil *v, const float color[3], float left)
{
    int i;
    if (left == 1.0f && color[0] == 0.0f && color[1] == 0.0f && color[2] == 0.0f) return;
    for (i = 0; i < 3; ++i) {
        const float c = v->color[i] * left + color[i];
        v->color[i] = c > 1.0f ? 1.0f : c;
    }
    v->left *= left;
    v->slack += 0.004f;
}

/* ---- What ----
 *
 * Images are 8-bit RGBA without filtering between steps unless said otherwise. With `w`, `h` the size of
 * the scene and `t` = retro_frame_motion_tile(h):
 *
 *   step      size                      input 0          input 1          input 2
 *   LEVELS    w x levels_height(h)      scene (linear)   -                -
 *   SEARCH    grid(w,t) x grid(h,t)     levels, before   levels, now      -
 *   AGREE     grid                      levels, before   levels, now      SEARCH
 *   SMOOTH    grid                      AGREE            SEARCH           -
 *   WARP      w x h                     levels, before   levels, now      SMOOTH
 *   FINISH    w x h                     WARP             levels, now      finished picture, now
 *
 * LEVELS runs once per picture and is kept for the next one. SEARCH, AGREE and SMOOTH run once per
 * picture that has slots. WARP and FINISH run per slot. The levels images are sampled linearly.
 *
 * The scene is the picture before the title draws its 2D over it, the finished picture is what it shows.
 * A host that cannot tell them apart passes the same image; standing 2D is then recognised by its
 * not changing, as in the donors.
 *
 * A step is the text RETRO_FRAME_MOTION_COMMON followed by its own; it defines vec4 fm_step(vec2 position)
 * for a pixel centre. The text is the common ground of GLSL 3.30, GLSL ES 3.00 and, with the usual
 * names defined (vec2 float2, ivec2 int2, mix lerp, fract frac), HLSL. Before it the host declares
 *   vec4 fm_size;   w, h, t, log2(t)
 *   vec4 fm_time;   phase, slack of the veil, 0, 0
 *   vec4 fm_veil;   color of the veil, what it leaves of the scene
 *   FM_LOADn(p)     texel p (ivec2) of input n as vec4, n = 0..2
 *   FM_LINEARn(uv)  input n sampled at uv (0..1), no mip levels, clamped, n = 0..1 */

static inline int retro_frame_motion_tile(int h) { return h <= 800 ? 8 : h <= 1600 ? 16 : 32; }
static inline int retro_frame_motion_tile_log2(int h) { return h <= 800 ? 3 : h <= 1600 ? 4 : 5; }
static inline int retro_frame_motion_grid(int size, int tile) { return (size + tile - 1) / tile; }
static inline int retro_frame_motion_levels_height(int h) { return h + h / 2; }
#define RETRO_FRAME_MOTION_MIN_SIZE 128

#define RETRO_FRAME_MOTION_COMMON \
"vec2 fm_level_size(int level) { return floor(fm_size.xy / exp2(float(level))); }\n" \
"vec2 fm_level_origin(int level) {\n" \
"    if (level == 0) return vec2(0.0, 0.0);\n" \
"    if (level == 1) return vec2(0.0, fm_size.y);\n" \
"    float y = fm_size.y;\n" \
"    for (int i = 2; i < level; ++i) y += fm_level_size(i).y;\n" \
"    return vec2(floor(fm_size.x * 0.5), y);\n" \
"}\n" \
"vec2 fm_levels_uv(vec2 p, int level) {\n" \
"    vec2 size = fm_level_size(level);\n" \
"    vec2 at = clamp(p * size / fm_size.xy, vec2(0.5, 0.5), size - vec2(0.5, 0.5)) + fm_level_origin(level);\n" \
"    return at / vec2(fm_size.x, fm_size.y + floor(fm_size.y * 0.5));\n" \
"}\n" \
"vec2 fm_grid() { return floor((fm_size.xy + vec2(fm_size.z - 1.0, fm_size.z - 1.0)) / fm_size.z); }\n" \
"ivec2 fm_in_grid(ivec2 p) { return ivec2(clamp(vec2(p), vec2(0.0, 0.0), fm_grid() - vec2(1.0, 1.0))); }\n" \
"bool fm_same(vec3 a, vec3 b) { vec3 d = abs(a - b); return max(d.x, max(d.y, d.z)) < 0.002; }\n" \
"float fm_weigh(vec3 d) { return dot(abs(d), vec3(0.27, 0.55, 0.18)); }\n" \
"/* Motion in whole pixels, 10 bits each, and two values of 6 bits. */\n" \
"vec4 fm_pack(vec2 v, float a, float b) {\n" \
"    vec2 q = clamp(floor(v + 0.5), vec2(-511.0, -511.0), vec2(511.0, 511.0)) + vec2(512.0, 512.0);\n" \
"    float s = floor(clamp(a, 0.0, 1.0) * 63.0 + 0.5), t = floor(clamp(b, 0.0, 1.0) * 63.0 + 0.5);\n" \
"    return vec4(floor(q.x / 4.0), mod(q.x, 4.0) * 64.0 + floor(q.y / 16.0),\n" \
"        mod(q.y, 16.0) * 16.0 + floor(s / 4.0), mod(s, 4.0) * 64.0 + t) / 255.0;\n" \
"}\n" \
"vec4 fm_unpack(vec4 c) {\n" \
"    vec4 b = floor(c * 255.0 + 0.5);\n" \
"    float x = b.x * 4.0 + floor(b.y / 64.0), y = mod(b.y, 64.0) * 16.0 + floor(b.z / 16.0);\n" \
"    float s = mod(b.z, 16.0) * 4.0 + floor(b.w / 64.0), t = mod(b.w, 64.0);\n" \
"    return vec4(x - 512.0, y - 512.0, s / 63.0, t / 63.0);\n" \
"}\n" \
"/* Motion in 1/32 pixels, 15 bits each, and whether the scene changed. */\n" \
"vec4 fm_pack_flow(vec2 v, float cut) {\n" \
"    vec2 q = clamp(floor(v * 32.0 + 0.5), vec2(-16383.0, -16383.0), vec2(16383.0, 16383.0)) + vec2(16384.0, 16384.0);\n" \
"    return vec4(floor(q.x / 128.0), mod(q.x, 128.0) + 128.0 * cut, floor(q.y / 128.0), mod(q.y, 128.0)) / 255.0;\n" \
"}\n" \
"vec3 fm_unpack_flow(vec4 c) {\n" \
"    vec4 b = floor(c * 255.0 + 0.5);\n" \
"    float cut = b.y >= 128.0 ? 1.0 : 0.0;\n" \
"    return vec3((b.x * 128.0 + b.y - 128.0 * cut - 16384.0) / 32.0, (b.z * 128.0 + b.w - 16384.0) / 32.0, cut);\n" \
"}\n"

/* The scene and five smaller copies of it, each the plain average of its texels, in one image. */
#define RETRO_FRAME_MOTION_LEVELS \
"vec4 fm_step(vec2 position) {\n" \
"    ivec2 texel = ivec2(position);\n" \
"    if (position.y < fm_size.y) return FM_LOAD0(texel);\n" \
"    int level = 1;\n" \
"    if (position.x >= floor(fm_size.x * 0.5)) {\n" \
"        level = 2;\n" \
"        for (int i = 3; i <= 5; ++i) if (position.y >= fm_level_origin(i).y) level = i;\n" \
"    }\n" \
"    vec2 size = fm_level_size(level), p = position - fm_level_origin(level);\n" \
"    if (p.x >= size.x || p.y >= size.y) return vec4(0.0, 0.0, 0.0, 1.0);\n" \
"    vec2 span = fm_size.xy / size, corner = (p - vec2(0.5, 0.5)) * span;\n" \
"    int taps = 1;\n" \
"    for (int k = 1; k < level; ++k) taps *= 2;\n" \
"    vec4 sum = vec4(0.0, 0.0, 0.0, 0.0);\n" \
"    for (int y = 0; y < taps; ++y) for (int x = 0; x < taps; ++x)\n" \
"        sum += FM_LINEAR0((corner + (vec2(float(x), float(y)) + vec2(0.5, 0.5)) * span / float(taps)) / fm_size.xy);\n" \
"    return sum / float(taps * taps);\n" \
"}\n"

#define RETRO_FRAME_MOTION_SEARCH \
"/* Anchor the patch on a real image. Moving both ends of a search lets a feature disappear if the\n" \
"   samples both land on its background. */\n" \
"float fm_cost(vec2 p, vec2 v, int level) {\n" \
"    float spacing = max(2.0, exp2(float(level))), sum = 0.0;\n" \
"    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {\n" \
"        vec2 q = p + vec2(float(x), float(y)) * spacing;\n" \
"        sum += fm_weigh(FM_LINEAR1(fm_levels_uv(q, level)).rgb - FM_LINEAR0(fm_levels_uv(q - v, level)).rgb);\n" \
"    }\n" \
"    return sum / 9.0 + 0.0015 * length(v) / fm_size.z;\n" \
"}\n" \
"vec4 fm_step(vec2 position) {\n" \
"    vec2 p = position * fm_size.z + vec2(0.5, 0.5), best = vec2(0.0, 0.0);\n" \
"    float still = fm_cost(p, best, 0), score = still;\n" \
"    int coarse = int(fm_size.w + 0.5);\n" \
"    if (still > 0.002) {\n" \
"        /* Start with an area large enough to track a turning camera. Reduce the search pitch and\n" \
"           the filter footprint together. */\n" \
"        for (int level = coarse; level >= 0; --level) {\n" \
"            float pitch = exp2(float(level));\n" \
"            vec2 around = best;\n" \
"            int radius = level == coarse ? 5 : 1;\n" \
"            best = vec2(0.0, 0.0);\n" \
"            score = fm_cost(p, best, level);\n" \
"            for (int y = -radius; y <= radius; ++y) for (int x = -radius; x <= radius; ++x) {\n" \
"                vec2 v = around + vec2(float(x), float(y)) * pitch;\n" \
"                float s = fm_cost(p, v, level);\n" \
"                if (s < score) { best = v; score = s; }\n" \
"            }\n" \
"        }\n" \
"        /* A small scroll may be invisible at the coarsest scale. */\n" \
"        for (int i = -7; i <= 7; ++i) for (int axis = 0; axis < 2; ++axis) {\n" \
"            vec2 v = axis == 0 ? vec2(float(i), 0.0) : vec2(0.0, float(i));\n" \
"            float s = fm_cost(p, v, 0);\n" \
"            if (s < score) { best = v; score = s; }\n" \
"        }\n" \
"    }\n" \
"    return fm_pack(best, sqrt(still), sqrt(score));\n" \
"}\n"

#define RETRO_FRAME_MOTION_AGREE \
"/* Check each candidate against the current tile. Use a wide patch to distinguish isolated details\n" \
"   from the repeated texture behind them. */\n" \
"float fm_fit(vec2 p, vec2 v, int level) {\n" \
"    float sum = 0.0;\n" \
"    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) {\n" \
"        vec2 q = p + vec2(float(x), float(y)) * fm_size.z * 0.375;\n" \
"        sum += min(0.42, fm_weigh(FM_LINEAR1(fm_levels_uv(q, level)).rgb - FM_LINEAR0(fm_levels_uv(q - v, level)).rgb));\n" \
"    }\n" \
"    return sum / 25.0;\n" \
"}\n" \
"vec4 fm_step(vec2 position) {\n" \
"    ivec2 id = ivec2(position);\n" \
"    vec2 p = position * fm_size.z, best = vec2(0.0, 0.0), grid = fm_grid();\n" \
"    int level = int(fm_size.w + 0.5) - 2, count = 0;\n" \
"    float base = fm_fit(p, best, level), score = base, confidence = 0.0;\n" \
"    vec2 candidates[25];\n" \
"    for (int n = 0; n < 25; ++n) candidates[n] = vec2(0.0, 0.0);\n" \
"    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) {\n" \
"        ivec2 at = id + ivec2(x, y);\n" \
"        if (at.x < 0 || at.y < 0 || float(at.x) >= grid.x || float(at.y) >= grid.y) continue;\n" \
"        vec4 f = fm_unpack(FM_LOAD2(at));\n" \
"        if (f.z * f.z > 0.002) { candidates[count] = f.xy; ++count; }\n" \
"    }\n" \
"    if (base > 0.001) for (int i = 0; i < count; ++i) {\n" \
"        vec2 v = candidates[i];\n" \
"        if (dot(v, v) < 0.25) continue;\n" \
"        bool seen = false;\n" \
"        float support = 0.0;\n" \
"        for (int j = 0; j < count; ++j) {\n" \
"            vec2 delta = v - candidates[j];\n" \
"            float apart = dot(delta, delta);\n" \
"            if (j < i && apart < 0.25) seen = true;\n" \
"            support += 1.0 / (1.0 + apart * 0.25);\n" \
"        }\n" \
"        float extent = length(v) / fm_size.z;\n" \
"        if (seen || (support < 1.8 && extent > 1.25)) continue;\n" \
"        float s = fm_fit(p, v, level) + (0.009 + 0.008 * extent) / support;\n" \
"        if (s < score) { score = s; best = v; confidence = support; }\n" \
"    }\n" \
"    float trust = smoothstep(0.0, 0.55, 1.0 - score / max(0.001, base)) * min(1.0, confidence * 0.4);\n" \
"    /* A new animation pose can give a weak best match despite high local contrast. Keep its\n" \
"       artwork where the title drew it. */\n" \
"    trust *= 1.0 - smoothstep(0.045, 0.12, score);\n" \
"    return fm_pack(best, trust, sqrt(score));\n" \
"}\n"

#define RETRO_FRAME_MOTION_SMOOTH \
"/* The scene changed when most of it did and either nothing looks alike any more, or there is no\n" \
"   motion that neighbours agree on: two scenes in the same colours have chance matches. */\n" \
"float fm_cut() {\n" \
"    int changed = 0, unmatched = 0, moving = 0, lost = 0;\n" \
"    vec2 grid = fm_grid();\n" \
"    for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) {\n" \
"        ivec2 at = ivec2((vec2(float(x), float(y)) * 2.0 + vec2(1.0, 1.0)) * grid / 16.0);\n" \
"        vec4 f = fm_unpack(FM_LOAD1(at));\n" \
"        float still = f.z * f.z;\n" \
"        if (still > 0.14) ++changed;\n" \
"        if (f.w * f.w > 0.10) ++unmatched;\n" \
"        if (still > 0.04) { ++moving; if (fm_unpack(FM_LOAD0(at)).z < 0.35) ++lost; }\n" \
"    }\n" \
"    return (changed >= 36 && unmatched >= 25) || (moving >= 36 && lost * 2 >= moving) ? 1.0 : 0.0;\n" \
"}\n" \
"vec4 fm_step(vec2 position) {\n" \
"    ivec2 id = ivec2(position);\n" \
"    /* Fit the neighborhood first. A distant copy of a repeating detail can have a lower patch error\n" \
"       than the right copy. An isolated estimate must not pull the rest of the image with it. */\n" \
"    vec2 mean = vec2(0.0, 0.0), sum = vec2(0.0, 0.0);\n" \
"    float weights = 0.0, total = 0.0, radius = fm_size.z * 0.6;\n" \
"    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) {\n" \
"        vec4 v = fm_unpack(FM_LOAD0(fm_in_grid(id + ivec2(x, y))));\n" \
"        float w = v.z / (1.0 + 0.3 * float(x * x + y * y));\n" \
"        mean += w * v.xy;\n" \
"        weights += w;\n" \
"    }\n" \
"    mean /= max(0.001, weights);\n" \
"    for (int j = -2; j <= 2; ++j) for (int i = -2; i <= 2; ++i) {\n" \
"        vec4 v = fm_unpack(FM_LOAD0(fm_in_grid(id + ivec2(i, j))));\n" \
"        vec2 delta = (mean - v.xy) / radius;\n" \
"        float w = v.z / ((1.0 + 0.55 * float(i * i + j * j)) * (1.0 + dot(delta, delta)));\n" \
"        sum += w * v.xy;\n" \
"        total += w;\n" \
"    }\n" \
"    float score = fm_unpack(FM_LOAD0(id)).w;\n" \
"    float confidence = 1.0 - smoothstep(0.08, 0.17, score * score);\n" \
"    return fm_pack_flow(sum / max(total, 0.001) * smoothstep(0.14, 0.9, total) * confidence, fm_cut());\n" \
"}\n"

/* Alpha is 0 where the scene changed: FINISH then shows the new picture. */
#define RETRO_FRAME_MOTION_WARP \
"vec2 fm_flow(vec2 p) {\n" \
"    vec2 at = p / fm_size.z - vec2(0.5, 0.5), low = floor(at), part = at - low;\n" \
"    ivec2 id = ivec2(low);\n" \
"    vec2 a = fm_unpack_flow(FM_LOAD2(fm_in_grid(id))).xy, b = fm_unpack_flow(FM_LOAD2(fm_in_grid(id + ivec2(1, 0)))).xy;\n" \
"    vec2 c = fm_unpack_flow(FM_LOAD2(fm_in_grid(id + ivec2(0, 1)))).xy, d = fm_unpack_flow(FM_LOAD2(fm_in_grid(id + ivec2(1, 1)))).xy;\n" \
"    return mix(mix(a, b, part.x), mix(c, d, part.x), part.y);\n" \
"}\n" \
"ivec2 fm_inside(ivec2 p, vec2 size) { return ivec2(clamp(vec2(p), vec2(0.0, 0.0), size - vec2(1.0, 1.0))); }\n" \
"bool fm_fixed(ivec2 p) {\n" \
"    /* Coincidental matches are common on moving scenery. A stationary edge must also be present in\n" \
"       the surrounding texels. */\n" \
"    if (!fm_same(FM_LOAD0(p).rgb, FM_LOAD1(p).rgb)) return false;\n" \
"    int matches = 0;\n" \
"    for (int i = 0; i < 4; ++i) {\n" \
"        int way = (i == 0 || i == 2) ? -2 : 2;\n" \
"        ivec2 q = fm_inside(p + (i < 2 ? ivec2(way, 0) : ivec2(0, way)), fm_size.xy);\n" \
"        if (fm_same(FM_LOAD0(q).rgb, FM_LOAD1(q).rgb)) ++matches;\n" \
"    }\n" \
"    return matches >= 3;\n" \
"}\n" \
"/* Antialiasing mixes the outline of standing 2D with moving scenery. Detect a nearby stationary,\n" \
"   textured region in the original images. */\n" \
"bool fm_fixed_region(vec2 p) {\n" \
"    ivec2 middle = ivec2(p * 0.5), origin = ivec2(fm_level_origin(1));\n" \
"    int stable = 0, radius = int(max(fm_size.z / 4.0, 2.0));\n" \
"    vec3 low = vec3(1.0, 1.0, 1.0), high = vec3(0.0, 0.0, 0.0);\n" \
"    for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {\n" \
"        ivec2 q = fm_inside(middle + ivec2(i, j) * radius, fm_level_size(1)) + origin;\n" \
"        vec3 color = FM_LOAD1(q).rgb;\n" \
"        if (fm_same(color, FM_LOAD0(q).rgb)) { ++stable; low = min(low, color); high = max(high, color); }\n" \
"    }\n" \
"    return stable >= 2 && length(high - low) > 0.12;\n" \
"}\n" \
"vec4 fm_step(vec2 position) {\n" \
"    float phase = fm_time.x;\n" \
"    ivec2 texel = ivec2(position);\n" \
"    vec4 result = phase < 0.5 ? FM_LOAD0(texel) : FM_LOAD1(texel);\n" \
"    result.a = 1.0;\n" \
"    if (fm_unpack_flow(FM_LOAD2(ivec2(0, 0))).z > 0.5) return vec4(result.rgb, 0.0);\n" \
"    /* The motion is that of the newer image. Follow it back to this moment, then sample a single\n" \
"       pose to keep edges crisp. */\n" \
"    vec2 v = fm_flow(position), there = fm_flow(position + (1.0 - phase) * v);\n" \
"    float d = length(there - v) / fm_size.z;\n" \
"    v = mix(v, there, 1.0 / (1.0 + d * d));\n" \
"    if (length(v) < 0.5) return result;\n" \
"    vec2 before = position - phase * v, after = before + v;\n" \
"    if (min(before.x, after.x) < 0.0 || min(before.y, after.y) < 0.0 ||\n" \
"        max(before.x, after.x) >= fm_size.x || max(before.y, after.y) >= fm_size.y) return result;\n" \
"    /* Preserve fixed artwork at its original position. Reject it as a source for the moving layer\n" \
"       too: otherwise a camera pan makes a second copy of it beside the first one. */\n" \
"    vec2 from = phase < 0.5 ? before : after;\n" \
"    if (fm_fixed(texel) || fm_fixed_region(from) || fm_fixed_region(position)) return result;\n" \
"    ivec2 corner = ivec2(floor(from - vec2(0.5, 0.5)));\n" \
"    for (int j = 0; j < 2; ++j) for (int i = 0; i < 2; ++i)\n" \
"        if (fm_fixed(fm_inside(corner + ivec2(i, j), fm_size.xy))) return result;\n" \
"    vec2 uv = fm_levels_uv(from, 0);\n" \
"    if (phase < 0.5) result = FM_LINEAR0(uv); else result = FM_LINEAR1(uv);\n" \
"    result.a = 1.0;\n" \
"    return result;\n" \
"}\n"

/* 2D belongs to the newer picture: wherever the title drew over its scene, its finished picture stays. So it
   does where nothing moved, to the last bit. A flat veil over the scene is no reason to stop it. */
#define RETRO_FRAME_MOTION_FINISH \
"vec4 fm_step(vec2 position) {\n" \
"    ivec2 texel = ivec2(position);\n" \
"    vec4 moved = FM_LOAD0(texel), finished = FM_LOAD2(texel);\n" \
"    vec3 scene = FM_LOAD1(texel).rgb, d = abs(finished.rgb - min(scene * fm_veil.a + fm_veil.rgb, vec3(1.0, 1.0, 1.0)));\n" \
"    bool own = moved.a < 0.5 || fm_same(moved.rgb, scene) || max(d.x, max(d.y, d.z)) > fm_time.y;\n" \
"    return vec4(own ? finished.rgb : min(moved.rgb * fm_veil.a + fm_veil.rgb, vec3(1.0, 1.0, 1.0)), 1.0);\n" \
"}\n"

#ifdef __cplusplus
}
#endif
#endif
