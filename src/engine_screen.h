/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (C) 2026 Kerem Kilic (Ellic Studio)
 *
 * The engine's own page in Melodee Sample (sample-plugin-sdk sample_screen, VST2): the preset's name on top, the
 * engine's sculpture moving with what it plays, and the three parameters K1-K3 turn at the bottom.
 *
 *   encoder        the preset before or after (engines with presets)
 *   - / +          the three parameters before or after (the bank)
 *   encoder push   the next bank
 *
 * tools/build.py includes this into the Open MPC wrapper's vst2_wrap.c, after program_name() and before dispatcher(),
 * so it uses the wrapper's own wrap_t and helpers. Input and draws come on the host's screen thread; a preset the
 * encoder picks is posted and loaded at the start of the next block, where the wrapper applies its other changes. */
#include "sample_screen.h"
#include "sculptures.h"
#include "sample_draw.h"
#include "drum_map.h"   /* the engine's drum voices for Melodee, or "" (tools/build.py) */
#include <time.h>

#define SCR_BG 0x000000u
#define SCR_FG 0xffffffu
#define SCR_DIM 0x8c8c8cu
#define SCR_TOP 20
#define SCR_KNOBS 36

typedef struct {
    sculpt_t art;
    int bank;
    volatile int post_prog;       /* a preset the encoder picked, -1 none */
    volatile float peak;          /* audio thread: output peak, decaying */
    volatile int held[SC_HELD];   /* audio side: notes held */
    volatile int last_note, selected;
    long long redraw_ms;          /* audio thread: when the last redraw was asked */
    long long busy_until;         /* audio thread: ask for redraws until then */
    int host_ok;                  /* the host answered audioMasterCanDo("sampleScreen") */
    char last_text[160];
} engine_screen;

static long long scr_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static engine_screen *scr_of(wrap_t *w)
{
    if (!w->scr) {
        engine_screen *s = calloc(1, sizeof *s);
        if (!s) return NULL;
        sculpt_init(&s->art, PLUG_NAME);
        s->post_prog = -1;
        for (int i = 0; i < SC_HELD; ++i) s->held[i] = -1;
        s->last_note = 60; s->selected = -1;
        w->scr = s;
    }
    return w->scr;
}

/* Audio thread, before the block: a preset the encoder picked. */
static void screen_apply(void *wp)
{
    wrap_t *w = wp;
    engine_screen *s = w->scr;
    if (!s) return;
    int prog = __atomic_exchange_n(&s->post_prog, -1, __ATOMIC_ACQ_REL);
    if (prog >= 0) set_program(w, prog);
}

/* Audio side: notes in. */
static void screen_midi(void *wp, const uint8_t *m)
{
    wrap_t *w = wp;
    engine_screen *s = w->scr;
    if (!s) return;
    int type = m[0] & 0xf0, note = m[1] & 127;
    if (type == 0x90 && m[2]) {
        int slot = -1;
        for (int i = 0; i < SC_HELD; ++i) if (s->held[i] == note) slot = i;
        for (int i = 0; i < SC_HELD && slot < 0; ++i) if (s->held[i] < 0) slot = i;
        if (slot >= 0) s->held[slot] = note;
        s->last_note = note;
        s->selected = (note + 128 - 36) % 16;
        s->busy_until = scr_now_ms() + 3000;
    } else if (type == 0x80 || type == 0x90) {
        for (int i = 0; i < SC_HELD; ++i) if (s->held[i] == note) s->held[i] = -1;
    } else if (type == 0xb0 && (m[1] == 123 || m[1] == 120)) {
        for (int i = 0; i < SC_HELD; ++i) s->held[i] = -1;
    }
}

/* Audio thread, after the block: the output's peak, and a redraw at most every 33 ms while anything moves. */
static void screen_meter(void *wp, float **out, int32_t n)
{
    wrap_t *w = wp;
    engine_screen *s = w->scr;
    if (!s || !out) return;
    float peak = 0;
    for (int c = 0; c < 2; ++c)
        if (out[c])
            for (int32_t i = 0; i < n; ++i) { float v = fabsf(out[c][i]); if (v > peak) peak = v; }
    float old = s->peak * 0.85f;   /* about 1.5 s from full to silence at 128-frame blocks */
    s->peak = peak > old ? peak : old < 1e-4f ? 0 : old;
    if (!s->host_ok) return;
    long long now = scr_now_ms();
    if (s->peak > 0.002f) s->busy_until = now + 500;
    if (now < s->busy_until && now - s->redraw_ms >= 33) {
        s->redraw_ms = now;
        w->master(&w->fx, 35 /* audioMasterVendorSpecific */, SAMPLE_SCREEN_VST2, 0, NULL, 0);
    }
}

static int scr_banks(void) { return NPARAMS ? (NPARAMS + 2) / 3 : 1; }

static void scr_text_fit(sdc_canvas *cv, int x, int y, int width, uint32_t col, const char *text)
{
    char buf[64];
    snprintf(buf, sizeof buf, "%s", text);
    int max = width / 12;   /* 6 px a glyph at scale 2 */
    if (max < 1) return;
    if ((int)strlen(buf) > max) buf[max] = 0;
    sdc_text(cv, x, y, 2, col, buf);
}

static bool scr_draw(const void *plugin, const sample_screen_frame_t *f)
{
    wrap_t *w = ((const AEffect *)plugin)->object;
    engine_screen *s = scr_of(w);
    if (!s) return false;
    char preset[32] = "", names[3][32], values[3][32], text[160];
    if (NUM_PROGRAMS) program_name(w, get_program(w), preset);
    if (!preset[0]) copy_str(preset, PLUG_NAME, sizeof preset);
    for (int k = 0; k < 3; ++k) {
        int idx = s->bank * 3 + k;
        names[k][0] = values[k][0] = 0;
        if (idx < NPARAMS) { param_name_text(w, idx, names[k], 32); param_value_text(w, idx, values[k], 32); }
    }
    snprintf(text, sizeof text, "%s|%s|%s|%s|%s|%s|%s|%d%d%d", preset, names[0], values[0], names[1], values[1],
             names[2], values[2], f->pots_live[0], f->pots_live[1], f->pots_live[2]);
    long long now = scr_now_ms();
    int moving = s->peak > 0.002f || now < s->busy_until;
    for (int i = 0; i < SC_HELD; ++i) moving |= s->held[i] >= 0;
    if (!f->redraw_all && !moving && !strcmp(text, s->last_text)) return false;
    snprintf(s->last_text, sizeof s->last_text, "%s", text);

    sdc_canvas cv = {f->pixels, (int)f->stride, (int)f->width, (int)f->height};
    sdc_fill(&cv, 0, 0, cv.w, cv.h, SCR_BG);
    const int page = f->area == SAMPLE_SCREEN_PAGE;
    const int art_y = page ? SCR_TOP : 0, art_h = cv.h - art_y - (page ? SCR_KNOBS : 0);
    sculpt_signal_t sig;
    sig.level = s->peak;
    for (int i = 0; i < SC_HELD; ++i) sig.held[i] = s->held[i];
    sig.last_note = s->last_note;
    sig.selected = s->selected;
    sig.now = f->time_ms ? f->time_ms : (uint64_t)now;
    sig.preset = preset;
    sc_canvas sc = {f->pixels, (int)f->stride, (int)f->width, (int)f->height};
    sculpt_draw(&s->art, &sig, &sc, 0, art_y, cv.w, art_h, SCR_FG);
    if (!page) return true;

    scr_text_fit(&cv, 4, 3, cv.w - 8, SCR_FG, preset);
    const int col_w = cv.w / 3, y = cv.h - SCR_KNOBS + 3;
    sdc_fill(&cv, 0, cv.h - SCR_KNOBS, cv.w, 1, SCR_DIM);
    for (int k = 0; k < 3; ++k) {
        if (!names[k][0]) continue;
        int x = k * col_w + 4;
        scr_text_fit(&cv, x, y, col_w - 8, SCR_DIM, names[k]);
        scr_text_fit(&cv, x, y + 17, col_w - 8, f->pots_live[k] ? SCR_FG : SCR_DIM, values[k]);
    }
    if (scr_banks() > 1) {   /* which bank: a short bar per bank under the line */
        int bw = (cv.w - 8) / scr_banks();
        sdc_fill(&cv, 4 + s->bank * bw, cv.h - SCR_KNOBS - 1, bw - 1, 3, SCR_FG);
    }
    return true;
}

static bool scr_input(const void *plugin, const sample_screen_input_t *in)
{
    wrap_t *w = ((const AEffect *)plugin)->object;
    engine_screen *s = scr_of(w);
    if (!s) return false;
    if (in->kind == SAMPLE_SCREEN_WHEEL) {
        if (!NUM_PROGRAMS) return false;
        int prog = s->post_prog >= 0 ? s->post_prog : get_program(w);
        prog += in->value;
        if (prog < 0) prog = 0;
        if (prog > NUM_PROGRAMS - 1) prog = NUM_PROGRAMS - 1;
        __atomic_store_n(&s->post_prog, prog, __ATOMIC_RELEASE);
        s->busy_until = scr_now_ms() + 300;
        if (s->host_ok) w->master(&w->fx, 35, SAMPLE_SCREEN_VST2, SAMPLE_SCREEN_RUN, NULL, 0);
        return true;
    }
    if (in->kind == SAMPLE_SCREEN_STEP || in->kind == SAMPLE_SCREEN_PUSH) {
        int step = in->kind == SAMPLE_SCREEN_PUSH ? 1 : in->value;
        s->bank = ((s->bank + step) % scr_banks() + scr_banks()) % scr_banks();
        s->last_text[0] = 0;
        return true;
    }
    return false;
}

static void scr_controls(const void *plugin, uint32_t ids[3])
{
    wrap_t *w = ((const AEffect *)plugin)->object;
    engine_screen *s = scr_of(w);
    for (int k = 0; k < 3; ++k) {
        int idx = (s ? s->bank : 0) * 3 + k;
        ids[k] = idx < NPARAMS ? (uint32_t)idx : SAMPLE_SCREEN_NO_CONTROL;
    }
}

static const sample_screen_t SCR_TABLE = {scr_draw, scr_input, scr_controls};

/* effVendorSpecific(SAMPLE_SCREEN_VST2): the table, once the host says it takes screens. */
static intptr_t screen_vendor(wrap_t *w, int32_t idx)
{
    if (idx != (int32_t)SAMPLE_SCREEN_VST2) return 0;
    engine_screen *s = scr_of(w);
    if (!s) return 0;
    s->host_ok = w->master && w->master(&w->fx, 37 /* audioMasterCanDo */, 0, 0, (void *)SAMPLE_SCREEN_VST2_CANDO, 0) == 1;
    return (intptr_t)&SCR_TABLE;
}

static void screen_free(wrap_t *w) { free(w->scr); w->scr = NULL; }
