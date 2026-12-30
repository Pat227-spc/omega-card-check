#!/usr/bin/env python3
"""texts.py main.c : every line of text must fit on the screen (6 pixels a letter, 240 wide)"""
import re, sys
s = open(sys.argv[1]).read(); bad = []; seen = []
WRONG = re.compile(r'\b[Mm]emory\b|PSRAM|FRAM|[Ss]ave chip|[Kk]ernel chip|(?<!SD )(?<!a )(?<!full )\b[Cc]ards?\b(?! check)')   # every part of the card has one name, "card" alone could be the SD card or the Omega
def fit(kind, t, room):
    if WRONG.search(t): bad.append(f'{kind}: use one clear name for each part of the Omega: "{t}"')
    if len(t) > room: bad.append(f'{kind}: {len(t)} letters, room for {room}: "{t}"')
D = dict(re.findall(r'^#define (SAVES|ON_SD) "([^"]*)"', s, re.M)); S = r'"((?:[^"\\]|\\.)*)"'
for m in re.finditer(r'^ \[(F_\w+)\] = \{ \w+, \w+, ' + S + r', \{ (.*?) \}, (SAVES|ON_SD|0|"[^"]*"), \{ (.*?) \}, \{ (.*?) \} \},', s, re.M):
    f, title, see, safe, why, fix = m.groups(); q = lambda l: [t.replace('\\', '') for t in re.findall(S, l)]; fit(f + ' title', title, 38); fit(f + ' safe', D.get(safe, safe.strip('"')), 26)
    for t in q(see): fit(f + ' notice', t, 38)
    for t in q(fix): fit(f + ' fix', t, 36)
    for t in q(why): fit(f + ' why', t, 30)
    if '.' not in q(see)[-1][-2:]: bad.append(f'{f}: what you notice is not a whole sentence')
    seen.append(f)
n = len(re.findall(r'^ \[F_\w+\] = ', s, re.M)); want = len(re.findall(r'\bF_[A-Z0-9_]+', re.search(r'enum \{ F_NONE,(.*?)F_COUNT', s, re.S).group(1)))
if n != want or len(seen) != n: bad.append(f'{want} findings, {n} with a text, {len(seen)} looked at')
for m in re.finditer(r'const char \*const \w+\[\] = \{(.*?), 0 \}', s, re.S): [fit('line', t, 38) for t in re.findall(r'"([^"]*)"', m.group(1))]
M = re.findall(r'^\t\{ "([^"]*)", "([^"]*)", "([^"]*)", T_', s, re.M); bad += [] if len(M) == 12 else [f'{len(M)} menu lines found, 12 expected']
for a, b, c in M: fit('menu title', b, 30); fit('menu line', c, 30)
for t in re.findall(r'\btest\("([^"]*)"\)', s): fit('test', t, 24)
for t in re.findall(r'pair\("[^"]*", "([^"]*)"', s): fit('page', t, 30)
print(f'texts: {n} findings' + (': ' + '; '.join(bad) if bad else ', all lines fit')); sys.exit(bool(bad))
