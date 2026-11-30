#!/usr/bin/env python3
# Generates MEI test scores for the Verovio benchmark: a piano piece (grand
# staff, chords, beamed eighths, accidentals, ties) or a single-staff melody.
#   gen_score.py piano 100 > piano-100.mei
#   gen_score.py melody 64 > melody-64.mei
import random
import sys

kind, measures = sys.argv[1], int(sys.argv[2])
random.seed(measures)
steps = "cdefgab"
uid = 0


def xid(prefix):
    global uid
    uid += 1
    return f'{prefix}{uid}'


def note(octave_lo, octave_hi, dur, extra=""):
    step = random.choice(steps)
    octave = random.randint(octave_lo, octave_hi)
    accid = random.choice(['', '', '', '', ' accid="s"', ' accid="f"'])
    return f'<note xml:id="{xid("n")}" dur="{dur}" pname="{step}" oct="{octave}"{accid}{extra}/>'


def bar_upper():
    # Beats of 4/4: a quarter, a beamed pair of eighths, a chord, a half or two quarters
    out = []
    beats = 0
    while beats < 4:
        choice = random.random()
        if choice < 0.3 and beats <= 3:
            out.append(f'<beam xml:id="{xid("b")}">{note(4, 5, 8)}{note(4, 5, 8)}</beam>')
            beats += 1
        elif choice < 0.5 and beats <= 3:
            out.append(f'<chord xml:id="{xid("c")}" dur="4">{note(4, 4, 4)}{note(5, 5, 4)}</chord>')
            beats += 1
        elif choice < 0.6 and beats <= 2:
            out.append(note(4, 5, 2))
            beats += 2
        elif choice < 0.65:
            out.append(f'<rest xml:id="{xid("r")}" dur="4"/>')
            beats += 1
        else:
            out.append(note(4, 5, 4))
            beats += 1
    return "".join(out)


def bar_lower():
    out = []
    for _ in range(2):
        out.append(f'<chord xml:id="{xid("c")}" dur="2">{note(2, 2, 2)}{note(3, 3, 2)}</chord>')
    return "".join(out)


staves = 2 if kind == "piano" else 1
body = []
for m in range(1, measures + 1):
    layers = [f'<staff n="1"><layer n="1">{bar_upper()}</layer></staff>']
    if staves == 2:
        layers.append(f'<staff n="2"><layer n="1">{bar_lower()}</layer></staff>')
    body.append(f'<measure xml:id="{xid("m")}" n="{m}">{"".join(layers)}</measure>')

staff_defs = '<staffDef n="1" lines="5" clef.shape="G" clef.line="2"/>'
if staves == 2:
    staff_defs = (f'<staffGrp symbol="brace" bar.thru="true">{staff_defs}'
                  '<staffDef n="2" lines="5" clef.shape="F" clef.line="4"/></staffGrp>')
else:
    staff_defs = f'<staffGrp>{staff_defs}</staffGrp>'

print(f'''<?xml version="1.0" encoding="UTF-8"?>
<mei xmlns="http://www.music-encoding.org/ns/mei" meiversion="5.1">
<meiHead><fileDesc><titleStmt><title>Benchmark {kind} {measures}</title></titleStmt><pubStmt/></fileDesc></meiHead>
<music><body><mdiv><score>
<scoreDef key.sig="2s" meter.count="4" meter.unit="4">{staff_defs}</scoreDef>
<section>{"".join(body)}</section>
</score></mdiv></body></music>
</mei>''')
