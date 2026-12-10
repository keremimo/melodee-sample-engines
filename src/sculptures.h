/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (C) 2026 Kerem Kilic (Ellic Studio): the C port and the rasteriser.
 *
 * One moving sculpture per engine, driven by what the engine plays: its output level, the keys held, the last note
 * and the preset. Ported to plain C from runtime/src/rhythmer/pages/performance_art.inc in upstream/rhythmer-os
 * (dd68969, AGPL-3.0-only), which drew through JUCE in the host; here the plug-in draws it into its own
 * sample_screen frame (0x00RRGGBB). The meshes, motion and lighting are unchanged; faces are filled by scanline and
 * outlined with one-pixel lines instead of JUCE paths.
 *
 * Draw thread only. No allocation; a sculpt_t holds all of its state. */
#ifndef ENGINES_SCULPTURES_H
#define ENGINES_SCULPTURES_H

#include <math.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#define SC_PI 3.14159265359f
#define SC_FACES 384
#define SC_HELD 16

enum {
    SC_SOPHIE, SC_APHEX, SC_ELIXIR, SC_FM106, SC_FMINI, SC_CS1, SC_OBERVAVE, SC_KWASUB, SC_HERA, SC_BRAIDS,
    SC_PLAITS, SC_HORTATOR, SC_MONO2K, SC_PROPHET, SC_S1VAVE, SC_DEXED, SC_GURU600, SC_ACID, SC_KIT, SC_BREAK,
    SC_FRODHES, SC_TENEBRAE, SC_AMINO, SC_FIZZIK, SC_CHORDISM, SC_HUSH, SC_OTHER
};

static inline int sculpt_kind(const char *name)
{
    static const char *names[] = {"Sophie", "Aphex", "Elixir", "FM-106", "FMini-1", "CS-1", "OberVave", "K-WASUB",
                                  "Hera", "Braids", "Plaits", "Hortator", "MONO2K", "Prophet", "S1Vave", "Dexed",
                                  "Guru-600", "Acid Engine", "Kit", "Break Engine", "Frodhes", "Tenebrae", "Amino",
                                  "Fizzik", "Chordism", "HUSH ONE"};
    /* By the start of the name: "Elixir Kit", "Hortator Kit" and "K-WASUB Kit" take their engine's sculpture. */
    for (unsigned i = 0; i < sizeof names / sizeof *names; ++i)
        if (!strncmp(name, names[i], strlen(names[i]))) return (int)i;
    return SC_OTHER;
}

/* What the engine is doing now, gathered by the plug-in. */
typedef struct {
    float level;           /* output peak, 0..1 */
    int held[SC_HELD];     /* MIDI notes held, -1 for none */
    int last_note;         /* 0..127 */
    int selected;          /* the pad (0..15) a kit last played, -1: none */
    uint64_t now;          /* ms */
    const char *preset;    /* the preset's name */
} sculpt_signal_t;

typedef struct { float x, y, z; } sc_v;
typedef struct { sc_v v[4]; float z, light; } sc_face;
typedef struct { uint64_t at; float strength; int pad; } sc_hit;

typedef struct {
    int kind;
    /* gesture memory, kept between frames */
    uint64_t at, down; int note; unsigned preset; int held; float level; int primed;
    /* kit pose */
    sc_hit hits[6]; int prev_held[SC_HELD]; uint64_t kit_at; unsigned next;
    float tail, kyaw, kyaw_vel, prev_level;
    /* this frame */
    float a, age, impact, sustain, phrase, drive, yaw, tilt, roll, expansion, kit_yaw;
    sc_face faces[SC_FACES]; unsigned count;
} sculpt_t;

static inline float sc_clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float sc_min(float a, float b) { return a < b ? a : b; }
static inline float sc_max(float a, float b) { return a > b ? a : b; }

static inline void sculpt_init(sculpt_t *s, const char *engine)
{
    memset(s, 0, sizeof *s);
    s->kind = sculpt_kind(engine);
    for (int i = 0; i < SC_HELD; ++i) s->prev_held[i] = -1;
}

/* ---- the mesh ---- */

static sc_v sc_rotate(const sculpt_t *s, sc_v v)
{
    if (s->kind == SC_KIT) {
        float tx = v.x * cosf(s->kit_yaw) + v.z * sinf(s->kit_yaw), tz = -v.x * sinf(s->kit_yaw) + v.z * cosf(s->kit_yaw);
        const float tilt = .694f;
        float ty = v.y * cosf(tilt) - tz * sinf(tilt), depth = v.y * sinf(tilt) + tz * cosf(tilt);
        return (sc_v){tx, ty, depth};
    }
    /* The mesh stays; twist, orbit and envelope-driven depth make it articulate. */
    float twist = s->a * .16f * sinf(v.y * 1.8f + s->phrase + s->sustain * SC_PI);
    float vx = v.x * cosf(twist) + v.z * sinf(twist), vz = -v.x * sinf(twist) + v.z * cosf(twist);
    float xx = vx * cosf(s->yaw) + vz * sinf(s->yaw), zz = -vx * sinf(s->yaw) + vz * cosf(s->yaw);
    float yy = v.y * cosf(s->tilt) - zz * sinf(s->tilt), depth = v.y * sinf(s->tilt) + zz * cosf(s->tilt);
    return (sc_v){(xx * cosf(s->roll) - yy * sinf(s->roll)) * s->expansion,
                  (xx * sinf(s->roll) + yy * cosf(s->roll)) * s->expansion, depth};
}

static void sc_add(sculpt_t *s, sc_v v0, sc_v v1, sc_v v2, sc_v v3, float light)
{
    if (s->count >= SC_FACES) return;
    sc_face *f = &s->faces[s->count++];
    f->v[0] = sc_rotate(s, v0); f->v[1] = sc_rotate(s, v1); f->v[2] = sc_rotate(s, v2); f->v[3] = sc_rotate(s, v3);
    f->z = (f->v[0].z + f->v[1].z + f->v[2].z + f->v[3].z) * .25f;
    f->light = light;
}

static void sc_box(sculpt_t *s, sc_v c, sc_v d, float light)
{
    static const int q[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    sc_v v[8];
    for (int i = 0; i < 8; ++i)
        v[i] = (sc_v){c.x + (i & 1 ? d.x : -d.x), c.y + (i & 2 ? d.y : -d.y), c.z + (i & 4 ? d.z : -d.z)};
    for (int n = 0; n < 6; ++n) sc_add(s, v[q[n][0]], v[q[n][1]], v[q[n][2]], v[q[n][3]], light);
}

static sc_v sc_lathe_point(const sculpt_t *s, sc_v c, float radius, float height, int sides, int rings, int shape, int u,
                           int v)
{
    float f = (float)v / rings, q = 2 * SC_PI * u / sides, rr = radius;
    if (shape == 0) rr *= .22f + .78f * f * f;
    if (shape == 1) rr *= .55f + .45f * sinf(SC_PI * f);
    if (shape == 2) rr *= .72f + .28f * cosf(f * SC_PI * 4 + s->drive * s->a);
    return (sc_v){c.x + rr * cosf(q), c.y + (f - .5f) * height, c.z + rr * sinf(q)};
}

static void sc_lathe(sculpt_t *s, sc_v c, float radius, float height, int sides, int rings, int shape)
{
    for (int j = 0; j < rings; ++j)
        for (int i = 0; i < sides; ++i)
            sc_add(s, sc_lathe_point(s, c, radius, height, sides, rings, shape, i, j),
                   sc_lathe_point(s, c, radius, height, sides, rings, shape, i + 1, j),
                   sc_lathe_point(s, c, radius, height, sides, rings, shape, i + 1, j + 1),
                   sc_lathe_point(s, c, radius, height, sides, rings, shape, i, j + 1),
                   .55f + .2f * sinf(i * 2 * SC_PI / sides));
}

static sc_v sc_torus_point(sc_v c, float radius, float tube, int sides, int rings, float twist, int i, int j)
{
    float q = i * 2 * SC_PI / sides, r = j * 2 * SC_PI / rings + q * twist, rr = radius + tube * cosf(r);
    return (sc_v){c.x + rr * cosf(q), c.y + rr * sinf(q), c.z + tube * sinf(r)};
}

static void sc_torus(sculpt_t *s, sc_v c, float radius, float tube, int sides, int rings, float twist)
{
    for (int i = 0; i < sides; ++i)
        for (int j = 0; j < rings; ++j)
            sc_add(s, sc_torus_point(c, radius, tube, sides, rings, twist, i, j),
                   sc_torus_point(c, radius, tube, sides, rings, twist, i + 1, j),
                   sc_torus_point(c, radius, tube, sides, rings, twist, i + 1, j + 1),
                   sc_torus_point(c, radius, tube, sides, rings, twist, i, j + 1), .62f);
}

static sc_v sc_ribbon_point(const sculpt_t *s, int bands, int steps, float frequency, float amplitude, float phase, int j,
                            int i, int edge)
{
    float u = (float)i / steps, xx = (u - .5f) * 3.2f, q = u * frequency + s->drive * .7f + phase + j * .6f;
    return (sc_v){xx, sinf(q) * amplitude + (j - (bands - 1) * .5f) * .13f + edge * .055f, cosf(q) * .3f + j * .04f};
}

static void sc_ribbon(sculpt_t *s, int bands, int steps, float frequency, float amplitude, float phase)
{
    for (int j = 0; j < bands; ++j)
        for (int i = 0; i < steps; ++i)
            sc_add(s, sc_ribbon_point(s, bands, steps, frequency, amplitude, phase, j, i, 0),
                   sc_ribbon_point(s, bands, steps, frequency, amplitude, phase, j, i + 1, 0),
                   sc_ribbon_point(s, bands, steps, frequency, amplitude, phase, j, i + 1, 1),
                   sc_ribbon_point(s, bands, steps, frequency, amplitude, phase, j, i, 1), .35f + j * .08f);
}

/* Kit: a drum skin deformed by the last hits. */
static sc_v sc_skin(const sculpt_t *s, uint64_t now, int radial, int segment)
{
    const float r = radial / 7.0f, q = segment * 2 * SC_PI / 24;
    const float xx = r * cosf(q), yy = r * sinf(q);
    float deformation = 0;
    for (int n = 0; n < 6; ++n) {
        const sc_hit *hit = &s->hits[n];
        if (!hit->at) continue;
        float age = (float)(now - hit->at) * .001f;
        if (age > 2.4f) continue;
        int voice = hit->pad % 4;
        float angle = hit->pad * 2 * SC_PI / 16;
        float dx = xx - cosf(angle) * .24f, dy = yy - sinf(angle) * .20f, rr = sqrtf(dx * dx + dy * dy);
        float frequency = voice == 0 ? 9.0f : voice == 1 ? 18.0f : voice == 3 ? 27.0f : 12.0f;
        float damping = voice == 0 ? 4.5f : voice == 1 ? 8.0f : voice == 3 ? 14.0f : 6.0f;
        deformation += -.09f * hit->strength * expf(-age * 24.0f) * expf(-rr * rr * 10.0f) +
                       .055f * hit->strength * expf(-age * damping) * cosf(rr * frequency - age * 42.0f) * expf(-rr * .75f);
    }
    return (sc_v){xx, yy, .14f * tanhf(deformation / .14f) * sqrtf(sc_max(0.0f, 1.0f - r))};
}

static sc_v sc_ring(float r, float angle, float z) { return (sc_v){r * cosf(angle), r * sinf(angle), z}; }

/* ---- motion: what the signal does to the sculpture this frame ---- */

static void sc_motion(sculpt_t *s, const sculpt_signal_t *sig)
{
    int held = 0;
    for (int i = 0; i < SC_HELD; ++i) held |= sig->held[i] >= 0;
    const float level = sc_clamp(sig->level, 0.0f, 1.0f);
    const float a = sc_clamp(sqrtf(level) * 1.15f + (held ? .32f : 0.0f), 0.0f, 1.0f);
    const float pitch = (float)(sig->last_note % 128) / 127.0f;
    const char *name = sig->preset ? sig->preset : "";
    unsigned seed = 2166136261u;
    for (const char *c = name; *c; ++c) seed = (seed ^ (unsigned char)*c) * 16777619u;
    const uint64_t now = sig->now;
    const int note = sig->last_note;
    const int reset = !s->primed || s->preset != seed || now < s->at || now - s->at > 2000;
    if (reset) { s->at = s->down = now; s->note = note; s->preset = seed; s->held = 0; s->level = 0; s->primed = 1; }
    const int strike = (held && !s->held) || note != s->note || level > s->level + .18f;
    if (strike) s->down = now;
    s->age = (float)(now - s->down) * .001f;
    s->sustain = held ? sc_min(s->age / 3.0f, 1.0f) : 0.0f;
    s->impact = a * expf(-s->age * 5.0f);
    s->at = now; s->note = note; s->held = held; s->level = level;
    const float t = a > .005f ? (float)((now / 50) % 20000) * .05f : 0.0f;
    const float register_speed = .62f + pitch * .95f;
    s->phrase = t * register_speed + (note % 12) * SC_PI / 6.0f;
    const float breath = a * (.5f + .5f * sinf(s->phrase * .83f));
    s->roll = a * (.16f * sinf(s->phrase * .57f) + s->sustain * .18f * sinf(s->phrase * 1.13f));
    s->expansion = 1.0f + s->impact * .12f + breath * .08f + s->sustain * .08f;
    s->drive = t * register_speed;
    s->a = a;
    s->yaw = .35f + sinf(s->phrase * .64f) * a * (.82f + s->sustain * .3f);
    s->tilt = .26f + (pitch - .5f) * .22f + sinf(s->phrase * .43f) * a * .32f;

    if (s->kind != SC_KIT) return;
    if (reset || !s->kit_at) {
        memset(s->hits, 0, sizeof s->hits);
        for (int i = 0; i < SC_HELD; ++i) s->prev_held[i] = -1;
        s->kit_at = 0; s->next = 0; s->tail = s->kyaw = s->kyaw_vel = s->prev_level = 0;
    }
    float dt = s->kit_at ? sc_clamp((float)(now - s->kit_at) * .001f, 0.0f, .10f) : .033f;
    s->kit_at = now;
    s->tail = sc_max(a, s->tail * expf(-dt * 2.5f));
    unsigned added = 0;
    const float level_change = level - s->prev_level;
    s->prev_level = level;
    const int selected = sig->selected < 0 ? 0 : sig->selected % 16;
#define SC_KIT_HIT(PAD)                                                                                                \
    do {                                                                                                               \
        const float strength = powf(sc_clamp(level * 1.35f, 0.0f, 1.0f), .85f);                                      \
        s->hits[s->next % 6] = (sc_hit){now, a, (PAD)};                                                                \
        ++s->next;                                                                                                     \
        if (strength >= .015f) {                                                                                       \
            float direction = ((float)((PAD) % 4) - 1.5f) / 1.5f;                                                      \
            if (s->kyaw * direction > .34f) direction = -direction;                                                    \
            const float impulse = (.10f + 4.60f * powf(strength, 1.35f)) * direction;                                  \
            s->kyaw_vel = sc_clamp(s->kyaw_vel + impulse, -6.0f, 6.0f);                                                \
        }                                                                                                              \
    } while (0)
    for (int i = 0; i < SC_HELD; ++i) {
        int key = sig->held[i];
        if (key < 0) continue;
        int was_down = 0;
        for (int j = 0; j < SC_HELD; ++j) was_down |= s->prev_held[j] == key;
        if (!was_down && a > .025f) { SC_KIT_HIT((key + 128 - 36) % 16); ++added; }
    }
    if (!added && strike && a > .025f) { SC_KIT_HIT(selected); ++added; }
#undef SC_KIT_HIT
    for (int i = 0; i < SC_HELD; ++i) s->prev_held[i] = -1;
    unsigned held_index = 0;
    for (int i = 0; i < SC_HELD; ++i)
        if (sig->held[i] >= 0) s->prev_held[held_index++] = sig->held[i];
    /* No free-running oscillator: only strikes and real envelope changes add energy. */
    if (!added && fabsf(level_change) > .006f) {
        float side = ((float)(selected % 4) - 1.5f) / 1.5f;
        s->kyaw_vel += level_change * side * .55f;
    }
    const float damping = 6.3f - sc_min(1.0f, s->tail) * .7f;
    const float step = dt * .25f;
    for (int i = 0; i < 4; ++i) {
        s->kyaw_vel += (-46.0f * s->kyaw - damping * s->kyaw_vel) * step;
        s->kyaw += s->kyaw_vel * step;
        if (s->kyaw > .65f) { s->kyaw = .65f; s->kyaw_vel = sc_min(0.0f, s->kyaw_vel) * .35f; }
        if (s->kyaw < -.65f) { s->kyaw = -.65f; s->kyaw_vel = sc_max(0.0f, s->kyaw_vel) * .35f; }
    }
    if (fabsf(s->kyaw) < .00015f && fabsf(s->kyaw_vel) < .0005f) s->kyaw = s->kyaw_vel = 0;
    s->kit_yaw = .14f * tanhf(s->kyaw / .30f);
}

/* ---- the sculptures ---- */

static void sc_build(sculpt_t *s, const sculpt_signal_t *sig)
{
    const float a = s->a, drive = s->drive, phrase = s->phrase, age = s->age;
    unsigned seed = s->preset;
    const float m = (float)(seed % 997) / 997.0f;
    const int selected = sig->selected;
    s->count = 0;
    switch (s->kind) {
    case SC_SOPHIE: /* a struck metal bell, opening with impact */
        sc_lathe(s, (sc_v){0, 0, 0}, .9f + a * .32f, 1.65f, 28, 10, 0);
        sc_box(s, (sc_v){0, .85f, 0}, (sc_v){.12f, .08f, .12f}, 1);
        break;
    case SC_APHEX: /* fractured, opposing monoliths */
        for (int i = 0; i < 11; ++i) {
            float u = (i - 5) * .27f, q = i * 1.7f + drive * 1.8f;
            sc_box(s, (sc_v){u, sinf(q) * a * .27f, cosf(q) * .2f},
                   (sc_v){.085f, .48f + .28f * sinf(i + m) + a * .22f, .23f}, i % 3 ? .5f : 1);
        }
        break;
    case SC_ELIXIR: /* six sculptural resonators */
        for (int i = 0; i < 6; ++i)
            sc_lathe(s, (sc_v){(i - 2.5f) * .52f, 0, sinf((float)i) * .15f}, .23f + a * .07f,
                     .9f + .5f * sinf(i * .8f + m) + a * .3f, 12, 4, 1);
        break;
    case SC_FM106: /* six DCO voices spread into a chorus veil */
        sc_ribbon(s, 6, 40, 2 * SC_PI, .48f + a * .2f, .4f);
        break;
    case SC_FMINI: /* three oscillator towers, saw-edged and detuned */
        for (int i = 0; i < 3; ++i)
            sc_lathe(s, (sc_v){(i - 1) * .91f, 0, .12f * i}, .34f + a * .09f, 1.4f + a * .25f, 10 + i * 2, 7, 2);
        break;
    case SC_CS1: /* two intertwined ribbons, one per sound layer */
        sc_ribbon(s, 2, 64, 3 * SC_PI, .65f + a * .12f, SC_PI * .5f);
        break;
    case SC_OBERVAVE: /* a six-voice fan around an analog core */
        for (int j = 0; j < 6; ++j) {
            float q = (j - 2.5f) * .45f;
            for (int i = 0; i < 18; ++i) {
                float f = (float)i / 18, g = (float)(i + 1) / 18;
#define OBV(Z, E) ((sc_v){sinf(q) * (1 + (Z) * .6f), (.5f - (Z)) * 1.7f + (E), cosf(q) * ((Z) - .5f) + sinf((Z) * 5 + drive) * a * .1f})
                sc_add(s, OBV(f, 0), OBV(g, 0), OBV(g, .09f), OBV(f, .09f), .45f + j * .07f);
#undef OBV
            }
        }
        break;
    case SC_KWASUB: /* counterwound bass-pressure rings */
        sc_torus(s, (sc_v){-.5f, 0, 0}, .58f, .17f + a * .13f, 24, 7, 1);
        sc_torus(s, (sc_v){.55f, 0, .1f}, .58f, .13f + a * .12f, 24, 7, -1);
        break;
    case SC_HERA: /* hard pulse gates with receding chorus repeats */
        for (int i = 0; i < 7; ++i) {
            float r = 1.4f - i * .16f, z = -i * .17f, hh = .74f - i * .055f;
            sc_box(s, (sc_v){0, hh, z}, (sc_v){r, .028f, .025f}, .7f);
            sc_box(s, (sc_v){0, -hh, z}, (sc_v){r, .028f, .025f}, .7f);
            sc_box(s, (sc_v){-r, 0, z}, (sc_v){.028f, hh, .025f}, .7f);
            sc_box(s, (sc_v){r, 0, z}, (sc_v){.028f, hh, .025f}, .7f);
        }
        break;
    case SC_BRAIDS: /* a three-strand woven macro oscillator */
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 30; ++i) {
                float u = (float)i / 30, v = (float)(i + 1) / 30;
#define BRD(F, E) ((sc_v){((F) - .5f) * 3.15f, sinf((F) * 3 * SC_PI + j * 2 * SC_PI / 3 + drive * .5f) * (.46f + a * .15f) + (E), cosf((F) * 3 * SC_PI + j * 2 * SC_PI / 3 + drive * .5f) * .45f})
                sc_add(s, BRD(u, -.065f), BRD(v, -.065f), BRD(v, .065f), BRD(u, .065f), .45f + j * .2f);
#undef BRD
            }
        break;
    case SC_PLAITS: /* a constellation of faceted sound models */
        for (int i = 0; i < 7; ++i) {
            float q = i * 2 * SC_PI / 7 + drive * .12f, rr = i ? 1.05f : 0, r = .23f + a * .12f;
            sc_v c = {i ? cosf(q) * rr : 0, i ? sinf(q) * .5f : 0, sinf(q) * .35f};
            sc_v v[6] = {{c.x - r, c.y, c.z}, {c.x, c.y, c.z - r}, {c.x + r, c.y, c.z},
                         {c.x, c.y, c.z + r}, {c.x, c.y + r * 1.8f, c.z}, {c.x, c.y - r * 1.8f, c.z}};
            for (int n = 0; n < 4; ++n) {
                sc_add(s, v[n], v[(n + 1) % 4], v[4], v[4], .85f);
                sc_add(s, v[n], v[5], v[(n + 1) % 4], v[(n + 1) % 4], .4f);
            }
        }
        break;
    case SC_HORTATOR: /* a machined drum cam with rhythm-shaped teeth */
        for (int i = 0; i < 48; ++i) {
#define HRT(N, Z) ((sc_v){cosf((N) * 2 * SC_PI / 48 + drive * .25f) * (((N) % 3 == 0 ? 1.0f : .86f) + a * .12f * sinf((N) + drive * 3)) * 1.3f, sinf((N) * 2 * SC_PI / 48 + drive * .25f) * (((N) % 3 == 0 ? 1.0f : .86f) + a * .12f * sinf((N) + drive * 3)) * .78f, (Z)})
            sc_add(s, HRT(i, -.2f), HRT(i + 1, -.2f), HRT(i + 1, .2f), HRT(i, .2f), .7f);
            sc_add(s, (sc_v){0, 0, .2f}, HRT(i, .2f), HRT(i + 1, .2f), (sc_v){0, 0, .2f}, i % 3 ? .35f : .75f);
#undef HRT
        }
        break;
    case SC_MONO2K: /* an extruded saw sculpture */
        for (int i = 0; i < 9; ++i) {
            float xx = (i - 4) * .34f, hh = .5f + a * .3f * sinf(i + drive * 2);
            sc_add(s, (sc_v){xx - .15f, -.65f, -.2f}, (sc_v){xx + .15f, -.65f, -.2f}, (sc_v){xx + .15f, hh, .2f},
                   (sc_v){xx - .15f, -.65f, .2f}, .5f + i * .045f);
            sc_box(s, (sc_v){xx, -.67f, 0}, (sc_v){.15f, .03f, .2f}, .4f);
        }
        break;
    case SC_PROPHET: /* five stacked analog voice pillars */
        for (int i = 0; i < 5; ++i) {
            float hh = .48f + sinf(i * .8f + m) * .22f + a * .15f;
            sc_box(s, (sc_v){(i - 2) * .6f, 0, 0}, (sc_v){.19f, hh, .25f}, .5f + i * .09f);
            sc_box(s, (sc_v){(i - 2) * .6f, hh + .12f, 0}, (sc_v){.22f, .04f, .28f}, .9f);
        }
        break;
    case SC_S1VAVE: /* a broad sculpted wave surface */
        sc_ribbon(s, 10, 30, 2 * SC_PI, .38f + a * .28f, m * SC_PI);
        break;
    case SC_DEXED: /* six operator pipes with modulation bridges */
        for (int i = 0; i < 6; ++i) {
            float hh = .8f + .3f * sinf(i * 1.7f + m) + a * .2f;
            sc_lathe(s, (sc_v){(i - 2.5f) * .52f, 0, 0}, .16f, hh, 12, 4, 2);
            if (i < 5) sc_box(s, (sc_v){(i - 2) * .52f, .25f * (i % 2 ? 1 : -1), -.1f}, (sc_v){.26f, .025f, .025f}, .9f);
        }
        break;
    case SC_GURU600: /* an analog iris, breathing with the envelope */
        sc_torus(s, (sc_v){0, 0, 0}, .56f + a * .25f, .29f, 32, 10, 3);
        break;
    case SC_ACID: /* a resonant, twisting filter tunnel */
        for (int j = 0; j < 10; ++j)
            for (int i = 0; i < 24; ++i) {
#define ACD(Z, N) ((sc_v){cosf((N) * 2 * SC_PI / 24 + (float)(Z) / 10 * (.8f + a * .8f) + drive * .25f) * (1.3f - (float)(Z) / 10 * .95f), sinf((N) * 2 * SC_PI / 24 + (float)(Z) / 10 * (.8f + a * .8f) + drive * .25f) * (1.3f - (float)(Z) / 10 * .95f) * .7f, -(float)(Z) / 10 * 1.7f})
                sc_add(s, ACD(j, i), ACD(j, i + 1), ACD(j + 1, i + 1), ACD(j + 1, i), j % 2 ? .36f : .8f);
#undef ACD
            }
        break;
    case SC_KIT: { /* struck drum skin, rebound, angular pressure waves */
        const int pad = selected < 0 ? 0 : selected % 16;
        const float hit_angle = pad * 2 * SC_PI / 16;
        const int voice = pad % 4;
        const float damping = voice == 0 ? 4.5f : voice == 1 ? 8.0f : voice == 3 ? 14.0f : 6.0f;
        const float pulse = a * expf(-age * damping);
        for (int i = 0; i < 24; ++i) { /* clamped rim and a shallow shell */
            const float q = i * 2 * SC_PI / 24, qq = (i + 1) * 2 * SC_PI / 24;
            sc_add(s, sc_ring(1.0f, q, 0), sc_ring(1.08f, q, 0), sc_ring(1.08f, qq, 0), sc_ring(1.0f, qq, 0), .76f);
            sc_add(s, sc_ring(1.08f, q, 0), sc_ring(1.08f, q, -.16f), sc_ring(1.08f, qq, -.16f), sc_ring(1.08f, qq, 0), .28f);
        }
        for (int j = 0; j < 7; ++j)
            for (int i = 0; i < 24; ++i)
                sc_add(s, sc_skin(s, sig->now, j, i), sc_skin(s, sig->now, j + 1, i), sc_skin(s, sig->now, j + 1, i + 1),
                       sc_skin(s, sig->now, j, i + 1), .30f + .26f * pulse + .16f * (float)((i + pad) % 3 == 0));
        for (unsigned n = 0; n < 3 && n < s->next; ++n) { /* pressure rings leaving the surface */
            const sc_hit *hit = &s->hits[(s->next - 1 - n) % 6];
            float hage = (float)(sig->now - hit->at) * .001f;
            if (hage >= .55f || hit->strength < .025f) continue;
            const float hp = hit->strength * expf(-hage * 6.0f);
            for (int j = 0; j < 2; ++j) {
                const float radius = 1.12f + hage * 1.30f + j * .19f;
                if (radius > 1.90f) continue;
                const float thickness = .014f + .018f * hp;
                for (int i = 0; i < 16; ++i) {
                    float q0 = i * 2 * SC_PI / 16, q1 = (i + 1) * 2 * SC_PI / 16;
                    sc_add(s, sc_ring(radius, q0, .015f), sc_ring(radius, q1, .015f), sc_ring(radius + thickness, q1, .015f),
                           sc_ring(radius + thickness, q0, .015f), .14f + hp * .65f - j * .12f - n * .08f);
                }
            }
        }
        if (s->impact > .10f && age < .16f) /* short angular attack fragments */
            for (int i = 0; i < 8; ++i) {
                float q = hit_angle + i * 2 * SC_PI / 8, r = 1.16f + age * 1.5f, tip = r + .09f + s->impact * .18f;
                sc_v a0 = {r * cosf(q - .035f), r * sinf(q - .035f), .05f};
                sc_v b0 = {tip * cosf(q), tip * sinf(q), .05f + s->impact * .12f};
                sc_v c0 = {r * cosf(q + .035f), r * sinf(q + .035f), .05f};
                sc_add(s, a0, b0, c0, c0, .9f);
            }
        break;
    }
    case SC_BREAK: /* a segmented tape loop, separating and returning */
        for (int i = 0; i < 16; ++i) {
            float q = i * 2 * SC_PI / 16 + drive * .18f, r = 1.0f + a * .18f * sinf(i * .7f + drive * 1.8f);
            sc_box(s, (sc_v){cosf(q) * r * 1.28f, sinf(q) * r * .63f, sinf(q * 2) * a * .3f}, (sc_v){.12f, .12f, .12f},
                   selected >= 0 && i == selected % 16 ? 1 : .55f);
        }
        break;
    case SC_FRODHES: /* struck tines above a resonant soundboard */
        sc_box(s, (sc_v){0, -.61f, 0}, (sc_v){1.46f, .055f, .28f}, .35f);
        for (int i = 0; i < 12; ++i) {
            float u = i / 11.0f, xx = (u - .5f) * 2.65f;
            float height = .31f + .43f * (1 - u), bend = a * .12f * sinf(phrase * 2.1f + i * .61f) * expf(-age * .8f);
            sc_box(s, (sc_v){xx, -.56f + height, bend}, (sc_v){.052f, height, .065f}, .4f + .35f * u);
            sc_box(s, (sc_v){xx, -.48f, .19f}, (sc_v){.075f, .08f, .075f}, .78f);
        }
        break;
    case SC_TENEBRAE: /* layered, opening folds in a heavy chamber */
        for (int i = 0; i < 9; ++i) {
            float z = ((float)i - 4) * .18f, q = (float)i * .31f;
            float fold = .25f + .22f * sinf(q) + a * .16f * sinf(phrase * .7f + q);
            float spread = 1.12f + a * .10f * sinf(phrase + q);
            sc_v l = {-spread, -.46f, z}, m0 = {0, -fold, z - .16f}, r0 = {spread, -.46f, z};
            sc_v lt = {-spread, .46f, z}, mt = {0, fold, z - .16f}, rt = {spread, .46f, z};
            sc_add(s, l, m0, mt, lt, .3f + (float)i * .055f);
            sc_add(s, m0, r0, rt, mt, .78f - (float)i * .045f);
        }
        break;
    case SC_AMINO: /* four wavetable layers, one moving surface each */
        for (int layer = 0; layer < 4; ++layer)
            for (int u = 0; u < 12; ++u) {
#define AMN(N, E) ((sc_v){((float)(N) / 12 - .5f) * 2.7f, ((float)layer - 1.5f) * .33f + a * .16f * sinf(((float)(N) / 12 - .5f) * 2.7f * (2 + layer * .35f) + phrase + layer), (float)((E) ? 1 : -1) * .45f + .12f * cosf(((float)(N) / 12 - .5f) * 2.7f * 2 + phrase * .4f + layer)})
                sc_add(s, AMN(u, 0), AMN(u + 1, 0), AMN(u + 1, 1), AMN(u, 1), .35f + layer * .15f);
#undef AMN
            }
        break;
    case SC_FIZZIK: /* two coupled resonators with a vibrating bridge */
        sc_lathe(s, (sc_v){-.62f, 0, 0}, .41f, .95f + a * .15f, 16, 8, 1);
        sc_lathe(s, (sc_v){.62f, 0, 0}, .41f, 1.2f + a * .12f * sinf(phrase), 16, 8, 1);
        for (int n = 0; n < 10; ++n) {
            float xx = (n / 9.f - .5f) * 1.2f;
            sc_box(s, (sc_v){xx, .13f * a * sinf(phrase * 2 + n * .7f), 0}, (sc_v){.06f, .025f, .035f}, .8f);
        }
        break;
    case SC_CHORDISM: /* stacked chord voices move apart as the note opens */
        for (int voice = 0; voice < 4; ++voice)
            for (int n = 0; n < 12; ++n) {
                float x0 = (n / 12.f - .5f) * 2.6f, x1 = ((n + 1) / 12.f - .5f) * 2.6f;
#define CHD(X, SIDE) ((sc_v){(X), (voice - 1.5f) * (.27f + a * .12f) + a * .19f * sinf((X) * 3 + voice * .9f + phrase), (SIDE) * .42f + (voice - 1.5f) * .07f})
                sc_add(s, CHD(x0, -1), CHD(x1, -1), CHD(x1, 1), CHD(x0, 1), .32f + voice * .15f);
#undef CHD
            }
        break;
    case SC_HUSH: /* a pulse opens and narrows with the monophonic envelope */
        for (int n = 0; n < 14; ++n) {
            float x = (n / 13.f - .5f) * 2.55f;
            float p = sinf(n * .92f + phrase) * (.19f + a * .21f);
            sc_box(s, (sc_v){x, p, 0}, (sc_v){.071f, .29f + a * .14f, .24f + .09f * cosf(phrase + n * .4f)}, .43f + n * .030f);
        }
        break;
    default:
        sc_lathe(s, (sc_v){0, 0, 0}, .9f, 1.5f, 24, 8, 1);
        break;
    }
}

/* ---- the rasteriser ---- */

typedef struct { uint32_t *px; int stride, w, h; } sc_canvas;

static inline void sc_blend(uint32_t *p, uint32_t col, float alpha)
{
    if (alpha <= 0) return;
    if (alpha >= 1) { *p = col; return; }
    const uint32_t d = *p, k = (uint32_t)(alpha * 256.0f), ik = 256 - k;
    const uint32_t r = (((d >> 16) & 255) * ik + ((col >> 16) & 255) * k) >> 8;
    const uint32_t g = (((d >> 8) & 255) * ik + ((col >> 8) & 255) * k) >> 8;
    const uint32_t b = ((d & 255) * ik + (col & 255) * k) >> 8;
    *p = r << 16 | g << 8 | b;
}

/* A quad, even-odd, sampled at pixel centres, clipped to the box. */
static void sc_fill_quad(sc_canvas *cv, const float *xs, const float *ys, int bx, int by, int bw, int bh, uint32_t col,
                         float alpha)
{
    float top = ys[0], bottom = ys[0];
    for (int i = 1; i < 4; ++i) { top = sc_min(top, ys[i]); bottom = sc_max(bottom, ys[i]); }
    int y0 = (int)ceilf(top - .5f), y1 = (int)floorf(bottom - .5f);
    if (y0 < by) y0 = by;
    if (y1 > by + bh - 1) y1 = by + bh - 1;
    for (int y = y0; y <= y1; ++y) {
        float yc = y + .5f, cross[4];
        int n = 0;
        for (int i = 0; i < 4; ++i) {
            float ax = xs[i], ay = ys[i], bxx = xs[(i + 1) & 3], byy = ys[(i + 1) & 3];
            if ((ay <= yc && byy > yc) || (byy <= yc && ay > yc)) cross[n++] = ax + (yc - ay) / (byy - ay) * (bxx - ax);
        }
        for (int i = 1; i < n; ++i)
            for (int j = i; j > 0 && cross[j] < cross[j - 1]; --j) { float t = cross[j]; cross[j] = cross[j - 1]; cross[j - 1] = t; }
        for (int i = 0; i + 1 < n; i += 2) {
            int x0 = (int)ceilf(cross[i] - .5f), x1 = (int)floorf(cross[i + 1] - .5f);
            if (x0 < bx) x0 = bx;
            if (x1 > bx + bw - 1) x1 = bx + bw - 1;
            uint32_t *row = cv->px + (size_t)y * (size_t)cv->stride;
            for (int x = x0; x <= x1; ++x) sc_blend(row + x, col, alpha);
        }
    }
}

static void sc_line(sc_canvas *cv, float x0, float y0, float x1, float y1, int bx, int by, int bw, int bh, uint32_t col,
                    float alpha)
{
    float dx = x1 - x0, dy = y1 - y0, len = sc_max(fabsf(dx), fabsf(dy));
    int steps = (int)len + 1;
    for (int i = 0; i <= steps; ++i) {
        float t = (float)i / steps;
        int x = (int)floorf(x0 + dx * t), y = (int)floorf(y0 + dy * t);
        if (x < bx || y < by || x >= bx + bw || y >= by + bh) continue;
        sc_blend(cv->px + (size_t)y * (size_t)cv->stride + x, col, alpha);
    }
}

static int sc_by_depth(const void *a, const void *b)
{
    float za = ((const sc_face *)a)->z, zb = ((const sc_face *)b)->z;
    return za < zb ? -1 : za > zb;
}

/* Draws the sculpture for this frame into the box (x, y, w, h); the box must be cleared first. */
static void sculpt_draw(sculpt_t *s, const sculpt_signal_t *sig, sc_canvas *cv, int x, int y, int w, int h,
                        uint32_t col)
{
    sc_motion(s, sig);
    sc_build(s, sig);
    const int kit = s->kind == SC_KIT;
    const float kx = kit ? .217f : .29f, ky = kit ? .235f : .48f;
    float fit = 1, cx = 0, cy = 0;
    if ((s->kind == SC_FRODHES || s->kind == SC_TENEBRAE) && s->count) {
        float left = 1e6f, right = -1e6f, top = 1e6f, bottom = -1e6f;
        for (unsigned i = 0; i < s->count; ++i)
            for (int n = 0; n < 4; ++n) {
                sc_v v = s->faces[i].v[n];
                float p = 3.6f / (3.6f - v.z * .35f), px = v.x * w * kx * p, py = -v.y * h * ky * p;
                left = sc_min(left, px); right = sc_max(right, px); top = sc_min(top, py); bottom = sc_max(bottom, py);
            }
        fit = sc_min((w - 6) / sc_max(1.0f, right - left), (h - 6) / sc_max(1.0f, bottom - top));
        cx = (left + right) * .5f; cy = (top + bottom) * .5f;
    }
    qsort(s->faces, s->count, sizeof *s->faces, sc_by_depth);
    for (unsigned i = 0; i < s->count; ++i) {
        const sc_face *f = &s->faces[i];
        float light = sc_clamp(f->light * .55f + .15f + f->z * .12f, .12f, .9f), xs[4], ys[4];
        for (int n = 0; n < 4; ++n) {
            sc_v v = f->v[n];
            float p = 3.6f / (3.6f - v.z * .35f);
            xs[n] = x + w * .5f + (v.x * w * kx * p - cx) * fit;
            ys[n] = y + h * .5f + (-v.y * h * ky * p - cy) * fit;
        }
        sc_fill_quad(cv, xs, ys, x, y, w, h, col, light);
        const float edge = sc_min(1.0f, light + .27f) * .6f;
        for (int n = 0; n < 4; ++n) sc_line(cv, xs[n], ys[n], xs[(n + 1) & 3], ys[(n + 1) & 3], x, y, w, h, col, edge);
    }
}

#endif
