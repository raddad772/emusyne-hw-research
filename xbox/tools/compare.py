#!/usr/bin/env python3
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
"""Compare a probe run with the console reference, section by section and line by line.

    compare.py RUN/probe-data.txt                 against ../reference (beside this tool)
    compare.py RUN/probe-data.txt --ref OTHER     OTHER: a reference folder, or another run's probe-data.txt
    options: --section NAME (or PREFIX*; repeatable)  --show N (differing lines shown per section, default 6)
             --summary (one line a section)  --screen (also compare "| " screen lines where the reference has none)

A section's lines are aligned in order. A reference line and a run line at the same place are a match or differ;
a reference line with nothing opposite is missing from the run, a run line with nothing opposite is extra. Lines
starting with "gpu error detail:" are left out (registers only some builds print). Screen lines ("| text") are compared
only where the reference has screen lines, and a reference of screen lines alone is compared with the run's screen
lines alone. Exit status: 0 if every compared section matches, 1 otherwise.
"""
import argparse, difflib, os, re, sys

def read_text(path):
    return open(path, encoding='latin-1').read().replace('\r\n', '\n').replace('\r', '\n')

def parse_run(path):
    """probe-data.txt -> {section: [lines]}; 'preamble' = lines before the first section; skipped sections -> None."""
    sections, cur, name = {'preamble': []}, None, None
    lines = read_text(path).split('\n')
    cur = sections['preamble']
    for k, l in enumerate(lines):
        if k == 0 and l.endswith(' data'): continue
        if l == 'started': continue
        m = re.match(r'^#### (end )?(\S+)( skipped)?$', l)
        if m:
            if m.group(3): sections[m.group(2)] = None
            elif m.group(1): cur = None
            else: cur = sections[m.group(2)] = []
            continue
        if cur is not None: cur.append(l)
    return sections

def parse_reference_dir(folder):
    """reference/NAME.txt files ("## " lines are notes) -> {section: [lines]}, {section: notes}."""
    out, notes = {}, {}
    for f in sorted(os.listdir(folder)):
        if not f.endswith('.txt'): continue
        lines = read_text(os.path.join(folder, f)).split('\n')
        name = f[:-4]
        notes[name] = [l[3:] for l in lines if l.startswith('## ')]
        out[name] = [l for l in lines if not l.startswith('## ')]
    return out, notes

def clean(lines, keep_screen):
    lines = [l for l in lines if not l.startswith('gpu error detail:')]
    if not keep_screen: lines = [l for l in lines if not l.startswith('| ')]
    while lines and not lines[0]: lines.pop(0)
    while lines and not lines[-1]: lines.pop()
    return lines

def compare_section(ref, run, screen=False):
    """-> dict(match, differ, missing, extra, pairs=[(ref_index, ref_line, run_line)]); lines as lists of str."""
    ref_has_screen = any(l.startswith('| ') for l in ref)
    ref_has_data = any(l and not l.startswith('| ') for l in ref)
    a, b = clean(ref, True), clean(run, ref_has_screen or screen)
    if not ref_has_data: b = [l for l in b if l.startswith('| ')]  # a reference of screen lines alone
    r = dict(match=0, differ=0, missing=0, extra=0, pairs=[])
    for op, i1, i2, j1, j2 in difflib.SequenceMatcher(None, a, b, autojunk=False).get_opcodes():
        if op == 'equal': r['match'] += i2 - i1; continue
        n = min(i2 - i1, j2 - j1)
        r['differ'] += n
        r['missing'] += (i2 - i1) - n
        r['extra'] += (j2 - j1) - n
        for k in range(max(i2 - i1, j2 - j1)):
            r['pairs'].append((i1 + k + 1, a[i1 + k] if i1 + k < i2 else None, b[j1 + k] if j1 + k < j2 else None))
    return r

def selected(name, patterns):
    if not patterns: return True
    return any(name == p or (p.endswith('*') and name.startswith(p[:-1])) for p in patterns)

def show_line(line, width=110):
    return '(none)' if line is None else (line if len(line) <= width else line[:width] + '...')

def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('run')
    ap.add_argument('--ref', default=os.path.join(here, '..', 'reference'))
    ap.add_argument('--section', action='append', default=[])
    ap.add_argument('--show', type=int, default=6)
    ap.add_argument('--summary', action='store_true')
    ap.add_argument('--screen', action='store_true')
    o = ap.parse_args()
    run = parse_run(o.run)
    if os.path.isdir(o.ref): ref, notes = parse_reference_dir(o.ref)
    else: ref, notes = {k: v for k, v in parse_run(o.ref).items() if v is not None}, {}
    totals = dict(match=0, differ=0, missing=0, extra=0)
    counts = dict(same=0, different=0, absent=0, skipped=0)
    for name in sorted(ref, key=lambda n: (n != 'preamble', n)):
        if not selected(name, o.section): continue
        if name not in run:
            counts['absent'] += 1
            print('%-18s NOT IN RUN' % name)
            continue
        if run[name] is None:
            counts['skipped'] += 1
            print('%-18s skipped in the run' % name)
            continue
        r = compare_section(ref[name], run[name], o.screen)
        for k in totals: totals[k] += r[k]
        same = not (r['differ'] or r['missing'] or r['extra'])
        counts['same' if same else 'different'] += 1
        print('%-18s %s  %d match, %d differ, %d missing, %d extra' % (name, 'MATCH ' if same else 'DIFFER', r['match'],
              r['differ'], r['missing'], r['extra']))
        if not same and not o.summary:
            for at, a, b in r['pairs'][:o.show]:
                print('    ref line %d: %s' % (at, show_line(a)))
                print('    run       : %s' % show_line(b))
            if len(r['pairs']) > o.show: print('    ... %d more' % (len(r['pairs']) - o.show))
    extra = [n for n in run if n not in ref and run[n] is not None and selected(n, o.section) and n != 'preamble']
    if extra: print('no reference for: ' + ' '.join(extra))
    print('summary: %d sections match, %d differ, %d not in the run, %d skipped; lines: %d match, %d differ, %d missing, '
          '%d extra' % (counts['same'], counts['different'], counts['absent'], counts['skipped'], totals['match'],
                        totals['differ'], totals['missing'], totals['extra']))
    return 0 if not counts['different'] and not counts['absent'] else 1

if __name__ == '__main__':
    sys.exit(main())
