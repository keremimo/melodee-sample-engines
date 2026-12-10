#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Kerem Kilic (Ellic Studio)
"""Build the engines as MPC VST2 plug-ins for Melodee Sample.

The engine sources and their per-engine build steps come from the pinned
upstream tree (upstream/rhythmer-os). They are copied to build/work and run
there, so the submodule stays clean. Their compiler calls go to zig cc
(aarch64 Linux, glibc 2.38) or to the Mac's cc (--host, for sample-preview).
The device probe that regenerated parameter lists is not run: the parameter
lists committed with each port (contract.json) are used as they are.

    tools/build.py                  every engine, for the MPC Sample
    tools/build.py obervave plaits  some engines
    tools/build.py --host obervave  for this Mac (sample-preview)
"""
import argparse
import hashlib
import tarfile
import urllib.request
import importlib
import xml.etree.ElementTree as ET
import json
import os
import platform
import re
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
UPSTREAM = REPO / 'upstream/rhythmer-os'
SDK = REPO / 'third_party/sample-plugin-sdk'
sys.path.insert(0, str(REPO / 'tools'))
import screen_patch  # noqa: E402
FM1 = ['cs1', 'elixir', 'fm106', 'fmini', 'guru600', 'hortator', 'kwasub', 'kwasub-kit',
       'mono2k', 'obervave', 'prophet', 's1vave']
MOVE = ['aphex', 'braids', 'dexed', 'hera', 'plaits', 'tenebrae']
SOURCE_MOVE = ['amino', 'fizzik', 'krautdrums', 'weird-dreams']   # Move engines built here from their pinned source
SCHWUNG = {'chordism': 'EChd', 'hush1': 'EHs1', 'simian': 'ESmn'}   # Schwung releases: id -> new VST2 uid
SINGLE = ['sophie', 'drumx']   # the engine and the wrapper in one library, no module/ folder


REAL_RUN = subprocess.run


class Compiled(Exception):
    """Raised at the device probe: the engine library is built, nothing after it is needed."""


def compilers(host):
    if host:
        return ['cc'], ['c++']
    zig = os.environ.get('ZIG', 'zig')
    # zig's objcopy cannot strip; shared libraries are linked stripped (-s) instead.
    target = ['-target', 'aarch64-linux-gnu.2.38']
    return [zig, 'cc', *target], [zig, 'c++', *target]


def make_run(host, real_run):
    cc, cxx = compilers(host)

    def run(cmd, *a, **k):
        if isinstance(cmd, list) and cmd:
            tool = Path(str(cmd[0])).name
            if tool == 'probe':
                raise Compiled()
            if tool in ('gcc', 'g++'):
                args = [str(x) for x in cmd[1:]]
                if host and platform.system() == 'Darwin':
                    args = [x for x in args if x != '-Wl,--no-undefined' and not x.startswith('-Wl,--gc')]
                    args = ['-DFM1_ISOLATED=0' if x == '-DFM1_ISOLATED=1' else x for x in args]
                    args = ['-include', str(REPO / 'src/host_compat.h')] + args
                    args = ['-undefined' if x == '-shared' else x for x in args]
                    if '-undefined' in args:
                        i = args.index('-undefined')
                        args[i:i + 1] = ['-shared', '-undefined', 'dynamic_lookup']
                if not host and '-shared' in args:
                    args = ['-s'] + args
                cmd = (cxx if tool == 'g++' else cc) + ['-I' + str(REPO / 'src'), '-I' + str(SDK / 'include')] + args
            elif tool == 'strip':
                return subprocess.CompletedProcess(cmd, 0)
        return real_run(cmd, *a, **k)
    return run


def sync_work(work):
    """Copy the upstream parts the build reads; build outputs already there stay."""
    for folder in ('ports', 'tools', 'config', 'vendor', 'release-ports', 'tests'):
        shutil.copytree(UPSTREAM / folder, work / folder, dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns('.git', '__pycache__', 'build'))
    shutil.copy2(UPSTREAM / 'VERSION', work / 'VERSION')
    # FM-1 firmware places buffers in named ELF sections (".pool"). The factory
    # data checks and --host builds compile on the Mac, whose Mach-O compiler
    # refuses ELF section names. In a Linux shared library such a section only
    # names where the buffer goes, so the copies here drop the attribute.
    # Only the section(...) item goes; anything beside it (aligned(4)) stays. An emptied __attribute__(()) is valid.
    section = re.compile(r'(?<=__attribute__\(\()\s*section\s*\(\s*"[^"]*"\s*\)\s*,?\s*')
    for path in (work / 'ports').rglob('*'):
        if path.suffix in ('.c', '.h') and path.is_file():
            text = path.read_text(errors='surrogateescape')
            if 'section' in text:
                new = section.sub('', text)
                if new != text:
                    path.write_text(new, errors='surrogateescape')


def credit(port, ident):
    """The VST vendor string: the engine's authors (config/engines.json)."""
    credits = json.loads((REPO / 'config/engines.json').read_text())
    vst = port / 'vst.json'
    if ident in credits and vst.is_file():
        cfg = json.loads(vst.read_text())
        cfg['vendor'] = credits[ident]['vendor']
        vst.write_text(json.dumps(cfg, indent=2) + '\n')


def build_engine(work, kind, ident, host):
    """The engine library (FM-1 ports: dsp.so) and the wrapper with its page; returns the port folder."""
    for port in (work / 'ports' / ident, work / 'ports' / f'{kind}-{ident}'):
        if port.is_dir():
            credit(port, ident)
    sys.path.insert(0, str(work / 'tools'))
    real_run = subprocess.run
    subprocess.run = make_run(host, real_run)
    try:
        repairs = importlib.import_module('wrapper_repairs')
        upstream_repair = getattr(repairs, '_upstream_repair', repairs.repair)
        repairs._upstream_repair = upstream_repair
        repairs.repair = lambda source: screen_patch.patch(upstream_repair(source))
        moves = importlib.import_module('compile_moves')
        port = work / 'ports' / f'{kind}-{ident}'
        if kind == 'fm1':
            try:
                importlib.import_module('compile_fm1').build(ident)
            except Compiled:
                pass
        if kind == 'schwung':
            port = schwung_port(work, ident, host)
            cfg = json.loads((port / 'vst.json').read_text())
            write_drum_map(port)
            moves.compile_wrapper(port, cfg, ident)
        elif kind == 'single':
            port = work / 'ports' / ident
            write_drum_map(port)
            build_single(work, port)
        else:
            if ident == 'tenebrae':
                build_tenebrae(port)
            elif ident in SOURCE_MOVE:
                port = import_source_move(work, ident)
                credit(port, ident)
                build_source_move(port)
            cfg = json.loads((port / 'vst.json').read_text())
            write_drum_map(port)
            moves.compile_wrapper(port, cfg, ident)
    finally:
        subprocess.run = real_run
        sys.path.remove(str(work / 'tools'))
    return port


def write_drum_map(port):
    """A drum engine's voices, kept in the library as JSON, where Melodee reads them (plugin/drum_map.h)."""
    contract = json.loads((port / 'contract.json').read_text()) if (port / 'contract.json').is_file() else {}
    hierarchy = contract.get('ui_hierarchy') or {}
    text = ''
    if isinstance(hierarchy, dict) and hierarchy.get('pad_layout') == 'drums' and hierarchy.get('levels'):
        text = json.dumps({'pad_layout': 'drums', 'levels': hierarchy['levels']}, separators=(',', ':'))
    (port / 'build').mkdir(exist_ok=True)
    (port / 'build/drum_map.h').write_text('/* Generated by tools/build.py from contract.json. */\n'
                                           'static const char engine_drum_map[] __attribute__((used)) = '
                                           + json.dumps(text) + ';\n')


def build_single(work, port):
    """Sophie (a Schwung engine, with Open MPC's Schwung adapter) or DRUM-X (its own engine.h port), with the
    wrapper and its page, in one library."""
    mv = work / 'vendor/mpc-vst-plugins'
    cfg = json.loads((port / 'vst.json').read_text())
    out = port / 'build'
    out.mkdir(exist_ok=True)
    adapter = [] if port.name == 'drumx' else [mv / 'adapters/schwung/schwung_engine.c']
    if port.name == 'drumx':
        subprocess.run([sys.executable, str(work / 'tools/prepare_drumx.py'), '--generate', str(port)], check=True)
    subprocess.run([sys.executable, str(mv / 'tools/gen_vst.py'), str(port / 'vst.json')], check=True)
    if port.name == 'drumx':   # upstream's check against the original voice code, on this computer, under ASan/UBSan
        inc = ['-I' + str(out), '-I' + str(mv / 'wrapper')]
        san = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-fwrapv', '-g', '-O1']
        test = REPO / 'build' / 'drumx-test'
        REAL_RUN(['cc', '-std=gnu11', *san, *inc, '-c', str(work / 'tests/drumx_reference.c'), '-o', str(out / 'ref-test.o')], check=True)
        REAL_RUN(['c++', '-std=gnu++17', *san, *inc, str(work / 'tests/drumx.cpp'), str(port / 'drumx.cpp'),
                  str(out / 'ref-test.o'), '-o', str(test)], check=True)
        REAL_RUN([str(test)], check=True)
    from wrapper_repairs import repair
    wrapper = out / 'vst2_wrap.c'
    wrapper.write_text(repair((mv / 'wrapper/vst2_wrap.c').read_text()))
    objects = []
    for i, source in enumerate([port / x for x in cfg['build']['sources']] + adapter + [wrapper]):
        cpp = source.suffix in ('.cpp', '.cc', '.cxx')
        flags = [f for f in cfg['build'].get('cflags', []) if not f.startswith('-std=')] + ['-fwrapv']
        obj = out / f'{i}.o'
        subprocess.run(['g++' if cpp else 'gcc', '-O2', '-fPIC', '-fvisibility=hidden', '-std=gnu++17' if cpp else '-std=gnu11',
                        *flags, '-I' + str(port), '-I' + str(out), '-I' + str(mv / 'wrapper'), '-c', str(source), '-o', str(obj)],
                       check=True, cwd=port)
        objects.append(str(obj))
    subprocess.run(['g++', '-shared', *objects, '-lm', '-lpthread', '-ldl', '-Wl,--no-undefined', '-o', str(out / cfg['so'])],
                   check=True, cwd=port)


def import_source_move(work, ident):
    """Amino, Fizzik, KrautDrums, Weird Dreams: upstream keeps their port folder (pinned original source, vst.json,
    contract.json) under release-ports/.../Source/port; it becomes ports/move-<id> here."""
    source = next((work / 'release-ports').glob(f'* - Move - {ident} - */Source/port'))
    port = work / 'ports' / f'move-{ident}'
    shutil.copytree(source, port, dirs_exist_ok=True)
    # Their contract.json has no defaults, so the wrapper started every level at 0 (silent): take each parameter's
    # default from the engine's own module.json.
    defaults = {}

    def walk(o):
        if isinstance(o, dict):
            if 'key' in o and 'default' in o:
                defaults.setdefault(o['key'], o['default'])
            for v in o.values():
                walk(v)
        elif isinstance(o, list):
            for v in o:
                walk(v)
    walk(json.loads((port / 'original/src/module.json').read_text()))
    contract = json.loads((port / 'contract.json').read_text())
    for param in contract.get('chain_params', []):
        if param.get('default') is None and param.get('key') in defaults:
            param['default'] = defaults[param['key']]
    (port / 'contract.json').write_text(json.dumps(contract, indent=2) + '\n')
    return port


def build_source_move(port):
    """The engine from its pinned original source, as upstream's build-linux.sh does, into build/module/."""
    pin = json.loads((port / 'SOURCE.json').read_text())
    for relative, expected in pin.get('files', {}).items():
        path = port / 'original' / relative
        if path.is_file() and hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            sys.exit(f"{pin['id']}: pinned source changed: {relative}")
    dsp = port / 'original/src/dsp'
    module = port / 'build/module'
    module.mkdir(parents=True, exist_ok=True)
    subprocess.run(['gcc', '-std=gnu11', '-O2', '-shared', '-fPIC', '-I' + str(dsp), *sorted(str(c) for c in dsp.glob('*.c')),
                    '-Wl,--no-undefined', '-o', str(module / 'dsp.so'), '-lm', '-lpthread'], check=True)
    shutil.copy2(port / 'original/src/module.json', module / 'module.json')


def schwung_port(work, ident, host):
    """Chordism, HUSH ONE, Simian. Upstream hosts them inside its own app, so there is no parameter list for the
    wrapper: build the engine from its pinned source on this computer, ask it for its parameters (upstream's
    probe, get_param("chain_params")), and write the port folder. The MPC build then wraps the authors' released
    engine; a --host build wraps the one built here."""
    source = work / 'release-ports' / f'Schwung - {ident}'
    port = work / 'ports' / f'schwung-{ident}'
    out = port / 'build'
    (out / 'host-module').mkdir(parents=True, exist_ok=True)
    src = source / 'src'
    files = sorted(str(f) for f in (src / 'dsp').glob('*') if f.suffix in ('.c', '.cpp', '.cc'))
    cpp = any(f.endswith(('.cpp', '.cc')) for f in files)
    inc = ['-I' + str(src), '-I' + str(src / 'dsp'), '-I' + str(work / 'ports/common/move-sdk')]
    if (src / 'host').is_dir():
        inc.append('-I' + str(src / 'host'))
    library = out / 'host-module/dsp.so'
    REAL_RUN(['c++' if cpp else 'cc', '-std=gnu++17' if cpp else '-std=gnu11', '-O2', '-shared', '-fPIC',
              '-undefined', 'dynamic_lookup', *inc, *files, '-o', str(library)], check=True)
    shutil.copy2(src / 'module.json', out / 'host-module/module.json')
    probe = REPO / 'build' / 'move-probe'
    if not probe.is_file():
        REAL_RUN(['cc', '-O1', str(work / 'tools/probe_move.c'), '-o', str(probe)], check=True, cwd=work / 'tools')
    text = REAL_RUN([str(probe), str(library), str(out / 'host-module')], capture_output=True, text=True, timeout=60,
                    check=True).stdout
    info = json.loads(text.split('RHYTHMER_PROBE_BEGIN\n', 1)[1])
    hierarchy = json.loads(info['ui_hierarchy']) if info.get('ui_hierarchy') else {}
    params = json.loads(info['chain_params']) if info.get('chain_params') else []
    if not params:   # HUSH ONE states its parameters only in its pages (ui_hierarchy), each once
        seen = set()
        declared = json.loads((src / 'module.json').read_text()).get('capabilities', {}).get('ui_hierarchy') or {}
        for level in (declared.get('levels') or {}).values():
            for q in level.get('params') or []:
                if isinstance(q, dict) and q.get('key') and q['key'] not in seen:
                    seen.add(q['key'])
                    param = {k: q[k] for k in ('key', 'type', 'min', 'max', 'step', 'default', 'options') if k in q}
                    param['name'] = q.get('label', q['key'])
                    if q.get('max_param') and str(info.get(q['max_param'], '')).isdigit():
                        param['max'] = max(0, int(info[q['max_param']]) - 1)
                    params.append(param)
    contract = {'chain_params': params, 'ui_hierarchy': hierarchy}
    (port / 'contract.json').write_text(json.dumps(contract, indent=2) + '\n')
    module = json.loads((src / 'module.json').read_text())
    pin = json.loads((source / 'RHYTHMER-SOURCE.json').read_text())
    (port / 'SOURCE.json').write_text(json.dumps(pin, indent=2) + '\n')
    (port / 'vst.json').write_text(json.dumps({
        'name': pin.get('name') if pin.get('name') != 'SIMIAN' else 'Simian', 'vendor': module.get('author', ''),
        'uid': SCHWUNG[ident], 'version': 1000, 'so': f'{ident}.so', 'module': 'contract.json',
        'custom_skin': True, 'targets': ['aarch64'],
        'defines': {'MODULE_SUBDIR': '"module"', 'HAS_SONG_POS': 1}}, indent=2) + '\n')
    for f in ('LICENSE', 'NOTICES.md'):
        if (source / f).is_file():
            shutil.copy2(source / f, port / f)
    credit(port, ident)
    return port


def build_tenebrae(port):
    """Tenebrae's engine from its pinned source (upstream builds it from source too), into build/module/."""
    pin = json.loads((port / 'SOURCE.json').read_text())
    for relative, expected in pin['files'].items():
        if hashlib.sha256((port / 'original' / relative).read_bytes()).hexdigest() != expected:
            sys.exit('tenebrae: pinned source changed: ' + relative)
    src = port / 'original/src'
    module = port / 'build/module'
    module.mkdir(parents=True, exist_ok=True)
    subprocess.run(['gcc', '-O3', '-shared', '-fPIC', '-std=gnu11', '-fno-math-errno', '-fno-trapping-math',
                    '-fvisibility=hidden', '-I' + str(src), '-I' + str(src / 'dsp'), str(src / 'dsp/tenebrae.c'),
                    '-o', str(module / 'dsp.so'), '-lm', '-lpthread'], check=True)
    shutil.copy2(src / 'module.json', module / 'module.json')


def stage(out, port, kind, module_dir=None):
    """Melodee/Plugins/<name>/: the wrapper, its engine in module/, the MPC plug-in entry and the licences."""
    cfg = json.loads((port / 'vst.json').read_text())
    name = cfg['name']
    dest = out / 'Plugins' / name
    if dest.exists():
        shutil.rmtree(dest)
    (dest / 'module').mkdir(parents=True)
    so = re.sub(r'^rhythmer-(fm1-|move-)?', '', cfg['so'])
    shutil.copy2(port / 'build' / cfg['so'], dest / so)
    if kind == 'fm1':
        shutil.copy2(port / 'build' / 'dsp.so', dest / 'module' / 'dsp.so')
    elif kind == 'single':
        (dest / 'module').rmdir()
    else:
        shutil.copytree(module_dir, dest / 'module', dirs_exist_ok=True)
    xml = ET.Element('PLUGIN', dict(name=name, descriptiveName=name, format='VST', category='Synth',
                                    manufacturer=cfg['vendor'], version='1.0', file='%payload-path%/' + name + '/' + so,
                                    uid=format(int.from_bytes(cfg['uid'].encode(), 'big'), 'x'), isInstrument='1',
                                    fileTime='0', infoUpdateTime='0', numInputs='0', numOutputs='2', isShell='0'))
    ET.ElementTree(xml).write(dest / 'plugin-meta.xml', encoding='utf-8')
    for f in ('LICENSE', 'LICENSING.md', 'NOTICE.md', 'SOURCE.json', 'VENDORED.md', 'COPYING'):
        if (port / f).is_file():
            shutil.copy2(port / f, dest / f)
    for f in ('LICENSE', 'COPYING', 'THIRD_PARTY_NOTICES.md', 'NOTICES.md'):   # ports that keep them with the original
        if not (dest / f).exists() and (port / 'original' / f).is_file():
            shutil.copy2(port / 'original' / f, dest / f)
    if (port / 'LICENSES').is_dir():
        shutil.copytree(port / 'LICENSES', dest / 'LICENSES')
    mv = port.parents[1] / 'vendor/mpc-vst-plugins'
    shutil.copy2(mv / 'LICENSE', dest / 'Open-MPC-MIT-LICENSE.txt')
    shutil.copy2(port.parent / 'common/move-sdk/LICENSE', dest / 'Schwung-API-MIT-LICENSE.txt')
    return dest


def fetch_module(out, port):
    """A Move engine as its authors released it: the pinned tarball, checked against its sha256, unpacked once."""
    pin = json.loads((port / 'SOURCE.json').read_text())
    downloads = REPO / 'build' / 'downloads'
    downloads.mkdir(parents=True, exist_ok=True)
    archive = downloads / (pin['sha256'] + '.tar.gz')
    if not archive.is_file():
        print('fetch', pin['url'], flush=True)
        data = urllib.request.urlopen(pin['url'], timeout=60).read()
        if hashlib.sha256(data).hexdigest() != pin['sha256']:
            sys.exit(f"{pin['id']}: {pin['url']} does not match its pinned sha256")
        archive.write_bytes(data)
    unpacked = downloads / pin['id']
    if not unpacked.is_dir():
        with tarfile.open(archive) as t:
            t.extractall(unpacked, filter='data')
    module = next(p.parent for p in unpacked.rglob('dsp.so'))
    staged = out / 'work' / 'modules' / pin['id']
    if staged.exists():
        shutil.rmtree(staged)
    # Only what the engine runs on: the Move's own UI scripts and pictures are not used here.
    shutil.copytree(module, staged, ignore=shutil.ignore_patterns('*.js', '*.html', '*.png', '*.svg', '*.woff', '*.woff2', '*.ttf'))
    return staged


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('engines', nargs='*')
    ap.add_argument('--host', action='store_true', help='build for this computer, for sample-preview')
    args = ap.parse_args()
    out = REPO / 'build' / ('host' if args.host else 'mpc')
    work = out / 'work'
    work.mkdir(parents=True, exist_ok=True)
    os.environ['PATH'] = str(REPO / 'tools/bin') + os.pathsep + os.environ['PATH']
    sync_work(work)
    wanted = args.engines or FM1 + MOVE + SOURCE_MOVE + SINGLE + list(SCHWUNG)
    done, failed = {}, []
    for ident in wanted:
        kind = ('fm1' if ident in FM1 else 'move' if ident in MOVE + SOURCE_MOVE else 'single' if ident in SINGLE
                else 'schwung' if ident in SCHWUNG else None)
        if not kind:
            sys.exit(f'unknown engine: {ident}')
        print(f'== {ident}', flush=True)
        try:
            port = build_engine(work, kind, ident, args.host)
            module = (port / 'build/module' if ident in ['tenebrae'] + SOURCE_MOVE else
                      port / 'build/host-module' if kind == 'schwung' and args.host else
                      None if kind in ('fm1', 'single') else fetch_module(out, port))
            done[ident] = str(stage(out, port, kind, module))
        except Exception as error:  # one engine's failure does not stop the others
            print(f'FAILED {ident}: {error}', flush=True)
            failed.append(ident)
    (out / 'built.json').write_text(json.dumps(done, indent=2))
    if failed:
        sys.exit('failed: ' + ' '.join(failed))


if __name__ == '__main__':
    main()
