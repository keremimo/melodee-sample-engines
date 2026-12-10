// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Kerem Kilic (Ellic Studio)
//
// An engine's page as PNGs, with notes played: what sample-preview does, plus MIDI, so the sculpture moves as the
// engine sounds. Mac builds of the engines only (tools/build.py --host).
//
//   engine-preview <plugin.so> <out folder> [program] [notes...]
//
// Writes 0.png (silent), then one frame every 100 ms: the notes held for 1.5 s, then 1 s after they are let go.
// Prints the peak level of each frame, so a silent engine shows.
#include "png.h"
#include <sample_host/screen.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <sys/stat.h>
#include <vector>

struct AEffect;
using Vst2Host = intptr_t (*)(AEffect*, int32_t, int32_t, intptr_t, void*, float);
struct AEffect {
    int32_t magic;
    intptr_t (*dispatcher)(AEffect*, int32_t, int32_t, intptr_t, void*, float);
    void (*process)(AEffect*, float**, float**, int32_t);
    void (*setParameter)(AEffect*, int32_t, float);
    float (*getParameter)(AEffect*, int32_t);
    int32_t numPrograms, numParams, numInputs, numOutputs, flags;
    intptr_t resvd1, resvd2;
    int32_t initialDelay, realQualities, offQualities;
    float ioRatio;
    void *object, *user;
    int32_t uniqueID, version;
    void (*processReplacing)(AEffect*, float**, float**, int32_t);
};
struct VstMidiEvent { int32_t type, byteSize, deltaFrames, flags, noteLength, noteOffset; char midiData[4]; char detune, noteOffVelocity, r1, r2; };
struct VstEvents { int32_t numEvents; intptr_t reserved; void* events[16]; };

enum { effOpen = 0, effClose = 1, effSetProgram = 2, effSetSampleRate = 10, effSetBlockSize = 11, effMainsChanged = 12,
       effProcessEvents = 25, effStartProcess = 71 };

static intptr_t host_call(AEffect*, int32_t op, int32_t index, intptr_t, void* ptr, float)
{
    if (op == 1) return 2400;                                                       // audioMasterVersion
    if (op == 37) return sample_host::vst2_host_can_do(static_cast<const char*>(ptr), true); // audioMasterCanDo
    if (op == 35) return sample_host::vst2_host_vendor(index) != sample_host::Vst2ScreenCall::None;
    return 0;
}

int main(int argc, char** argv)
{
    if (argc < 3) { std::fprintf(stderr, "usage: engine-preview <plugin.so> <out> [program] [notes...]\n"); return 1; }
    void* lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!lib) { std::fprintf(stderr, "%s\n", dlerror()); return 1; }
    auto entry = reinterpret_cast<AEffect* (*)(Vst2Host)>(dlsym(lib, "VSTPluginMain"));
    AEffect* e = entry ? entry(host_call) : nullptr;
    if (!e) { std::fprintf(stderr, "no plug-in\n"); return 1; }
    auto call = [&](int32_t op, int32_t idx = 0, intptr_t v = 0, void* p = nullptr, float o = 0) {
        return e->dispatcher(e, op, idx, v, p, o);
    };
    const int rate = 44100, block = 128;
    call(effOpen);
    call(effSetSampleRate, 0, 0, nullptr, float(rate));
    call(effSetBlockSize, 0, block);
    call(effMainsChanged, 0, 1);
    call(effStartProcess);
    const sample_screen_t* screen = sample_host::vst2_screen([&](int32_t op, int32_t i, intptr_t v, void* p) { return call(op, i, v, p); });
    if (!screen) { std::fprintf(stderr, "no screen\n"); return 1; }
    if (argc > 3) call(effSetProgram, 0, std::atoi(argv[3]));
    std::vector<int> notes;
    for (int i = 4; i < argc; ++i) notes.push_back(std::atoi(argv[i]));
    if (notes.empty()) notes.push_back(60);

    std::string out = argv[2];
    mkdir(out.c_str(), 0755);
    const unsigned W = 320, H = 218;
    std::vector<uint32_t> px(W * H, 0);
    sample_screen_frame_t f {};
    f.pixels = px.data(); f.width = W; f.height = H; f.stride = W; f.area = SAMPLE_SCREEN_PAGE; f.redraw_all = 1;
    f.colour = 0xff2fa0; f.pots[0] = f.pots[1] = f.pots[2] = -1;
    std::vector<float> l(block), r(block);
    float* outs[2] = {l.data(), r.data()};
    float* ins[2] = {l.data(), r.data()};
    auto midi = [&](uint8_t s, uint8_t n, uint8_t v) {
        VstMidiEvent m {}; m.type = 1; m.byteSize = sizeof m; m.midiData[0] = char(s); m.midiData[1] = char(n); m.midiData[2] = char(v);
        VstEvents ev {}; ev.numEvents = 1; ev.events[0] = &m;
        call(effProcessEvents, 0, 0, &ev);
    };
    int frame_no = 0;
    auto shoot = [&](uint64_t ms, float peak) {
        f.time_ms = ms;
        screen->draw(e, &f);
        f.redraw_all = 0;
        std::string file = out + "/" + std::to_string(frame_no++) + ".png";
        sample_preview::write_png(file, px.data(), W, H, W);
        std::printf("%s peak=%.3f\n", file.c_str(), peak);
    };
    shoot(1000, 0);
    const int total_ms = 2500, frame_ms = 100;
    uint64_t t = 1000;
    float peak = 0;
    for (int ms = 0, next = 0; ms < total_ms;) {
        if (ms == 0) for (int n : notes) midi(0x90, uint8_t(n), 100);
        if (ms >= 1500 && ms - (block * 1000 / rate) < 1500) for (int n : notes) midi(0x80, uint8_t(n), 0);
        std::fill(l.begin(), l.end(), 0.0f); std::fill(r.begin(), r.end(), 0.0f);
        e->processReplacing(e, ins, outs, block);
        for (int i = 0; i < block; ++i) peak = std::fmax(peak, std::fmax(std::fabs(l[i]), std::fabs(r[i])));
        ms += block * 1000 / rate; t += block * 1000 / rate;
        if (ms >= next) { shoot(t, peak); peak = 0; next += frame_ms; }
    }
    call(effMainsChanged, 0, 0);
    call(effClose);
    return 0;
}
