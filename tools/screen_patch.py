# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Kerem Kilic (Ellic Studio)
"""Give the Open MPC VST2 wrapper the engine's own page (src/engine_screen.h).

Each replacement must find its text exactly once; a wrapper that changed upstream stops the build here, so the
patch is reviewed instead of applied blind."""
import re


def _once(source, old, new):
    count = source.count(old)
    assert count == 1, f'screen patch: expected one {old!r}, found {count}'
    return source.replace(old, new)


def patch(source):
    source = _once(source, '    void *spage;', '    void *spage;\n    void *scr;              /* engine_screen.h */')
    source = _once(source, '} wrap_t;\n',
                   '} wrap_t;\n\nstatic void screen_apply(void *w);\nstatic void screen_meter(void *w, float **out, int32_t n);\n'
                   'static void screen_midi(void *w, const uint8_t *m);\n')
    calls = re.compile(r'(static void (?:processReplacing|process)\(AEffect \*e, float \*\*in, float \*\*out, int32_t n\) \{ )'
                       r'((?:\(void\)in; )?run_block\([^;]*\);)( \})')
    source, n = calls.subn(r'\1screen_apply(e->object); \2 screen_meter(e->object, out, n);\3', source)
    assert n == 4, f'screen patch: expected four process calls, found {n}'
    source = _once(source, '                if (midi_control(w, (const uint8_t *)m->midiData)) continue;',
                   '                screen_midi(w, (const uint8_t *)m->midiData);\n'
                   '                if (midi_control(w, (const uint8_t *)m->midiData)) continue;')
    source = _once(source, '!strcmp(p, "receiveVstTimeInfo"))',
                   '!strcmp(p, "receiveVstTimeInfo") || !strcmp(p, SAMPLE_SCREEN_VST2_CANDO))')
    source = _once(source, '    case effCanDo:\n', '    case 50: /* effVendorSpecific */ return screen_vendor(w, idx);\n    case effCanDo:\n')
    source = _once(source, '        g_api->destroy(w->dsp);', '        screen_free(w);\n        g_api->destroy(w->dsp);')
    i = source.index('static intptr_t dispatcher(')
    return source[:i] + '#include "engine_screen.h"\n\n' + source[i:]
