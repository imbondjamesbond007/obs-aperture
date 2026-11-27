#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Static check: every pass gets all of its uniforms set after the previous pass ended.

OBS clears the value of every effect parameter when a technique ends (gs_technique_end).
A uniform set before an earlier pass is gone by the time a later pass draws; D3D11 then
drops the draw ("Not all shader parameters were set") or, if the shader saw the value once
before, keeps using a stale one. This walks src/aperture-filter.c in source order and, for
each run_pass(..., "Tech"), checks that every uniform the technique's pixel shader uses
(OBS collects them by name from the function bodies) was set since the previous pass.
"""
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')


def strip_comments(text):
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    return re.sub(r'//[^\n]*', ' ', text)


def effect_deps(path):
    """technique -> set of uniform names its pixel shader depends on (ViewProj excluded)."""
    src = strip_comments(open(path, encoding='utf-8').read())
    uniforms = set(re.findall(r'^\s*uniform\s+\w+\s+(\w+)', src, flags=re.M)) - {'ViewProj'}
    funcs = {}
    for m in re.finditer(r'^\s*\w+\s+(\w+)\s*\([^)]*\)\s*(?::\s*\w+\s*)?\{', src, flags=re.M):
        depth, i = 1, m.end()
        while depth:
            depth += {'{': 1, '}': -1}.get(src[i], 0)
            i += 1
        funcs[m.group(1)] = src[m.end():i - 1]

    def deps(name, seen):
        if name in seen:
            return set()
        seen.add(name)
        tokens = set(re.findall(r'[A-Za-z_]\w*', funcs[name]))
        out = tokens & uniforms
        for t in tokens & funcs.keys():
            out |= deps(t, seen)
        return out

    techs = {}
    for m in re.finditer(r'technique\s+(\w+)\s*\{.*?pixel_shader\s*=\s*(\w+)', src, flags=re.S):
        techs[m.group(1)] = deps(m.group(2), set())
    return techs


def check(c_path, effect_path):
    techs = effect_deps(effect_path)
    src = strip_comments(open(c_path, encoding='utf-8').read())
    pvars = dict(re.findall(r'f->(p_\w+)\s*=\s*gs_effect_get_param_by_name\(f->effect,\s*"(\w+)"\)', src))
    errors = []
    since_pass = set()
    for lineno, line in enumerate(src.splitlines(), 1):
        if re.match(r'^(static\s+)?[\w\s\*]+\w+\([^;]*$', line) and not line.startswith(('\t', ' ')):
            since_pass = set()  # a new function starts
        for p in re.findall(r'(?:gs_effect_set_\w+|set_texel)\(\s*f->(p_\w+)', line):
            if p in pvars:
                since_pass.add(pvars[p])
        m = re.search(r'run_pass\([^"]*"(\w+)"\)', line)
        if m:
            tech = m.group(1)
            if tech not in techs:
                errors.append(f'{c_path}:{lineno}: unknown technique {tech}')
            else:
                missing = sorted(techs[tech] - since_pass)
                if missing:
                    errors.append(f'aperture-filter.c:{lineno}: pass {tech} draws without setting: '
                                  + ', '.join(missing))
            since_pass = set()
    return errors


if __name__ == '__main__':
    errs = check(os.path.join(ROOT, 'src', 'aperture-filter.c'),
                 os.path.join(ROOT, 'data', 'effects', 'aperture.effect'))
    for e in errs:
        print('FAIL', e)
    if errs:
        sys.exit(1)
    print('check_pass_params: all passes set their uniforms')
