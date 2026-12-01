#!/usr/bin/env python3
# Writes samples/Ode to Joy.mei: Beethoven's Ode to Joy theme for piano, in D major.
melody = """
f#4 f#4 g4 a4 | a4 g4 f#4 e4 | d4 d4 e4 f#4 | f#4. e8 e2 |
f#4 f#4 g4 a4 | a4 g4 f#4 e4 | d4 d4 e4 f#4 | e4. d8 d2 |
e4 e4 f#4 d4 | e4 f#8 g8 f#4 d4 | e4 f#8 g8 f#4 e4 | d4 e4 a3/2 |
f#4 f#4 g4 a4 | a4 g4 f#4 e4 | d4 d4 e4 f#4 | e4. d8 d2
"""
# Left hand: one chord per half measure (root, fifth)
bass = """
d3a3 d3a3 | a2e3 a2e3 | d3a3 g2d3 | a2e3 a2e3 |
d3a3 d3a3 | a2e3 a2e3 | d3a3 g2d3 | a2e3 d3a3 |
a2e3 d3a3 | a2e3 d3a3 | a2e3 d3a3 | a2e3 a2e3 |
d3a3 d3a3 | a2e3 a2e3 | d3a3 g2d3 | a2e3 d3a3
"""
uid = 0


def xid(prefix):
    global uid
    uid += 1
    return f'{prefix}{uid}'


def parse_note(token):
    # f#4. / e8 / a3/2 (pitch a3 as a half): name, accidental, octave, duration, dots
    pitch, _, dur = token.partition('/')
    dots = pitch.count('.')
    pitch = pitch.rstrip('.')
    name = pitch[0]
    accid = '#' if '#' in pitch else ''
    rest = pitch[1:].replace('#', '')
    if dur:
        octave, duration = int(rest), int(dur)
    else:
        # Melody tokens are name + duration, in octave 4 (5 for the top D, none here)
        octave, duration = 4, int(rest)
    return name, accid, octave, duration, dots


def note_xml(name, accid, octave, duration, dots, in_chord=False):
    # Key of D: F# and C# come from the key signature, so accid.ges only
    attrs = f'xml:id="{xid("n")}" pname="{name}" oct="{octave}"'
    if not in_chord:
        attrs += f' dur="{duration}"' + (f' dots="{dots}"' if dots else '')
    if accid:
        attrs += ' accid.ges="s"'
    return f'<note {attrs}/>'


def melody_layer(bar):
    out = []
    tokens = bar.split()
    i = 0
    while i < len(tokens):
        n = parse_note(tokens[i])
        # Beam consecutive eighths
        if n[3] == 8 and i + 1 < len(tokens) and parse_note(tokens[i + 1])[3] == 8:
            out.append(f'<beam xml:id="{xid("b")}">{note_xml(*n)}{note_xml(*parse_note(tokens[i + 1]))}</beam>')
            i += 2
            continue
        out.append(note_xml(*n))
        i += 1
    return ''.join(out)


def bass_layer(bar):
    out = []
    for chord in bar.split():
        notes = [chord[0:2], chord[2:4]]
        inner = ''.join(note_xml(p[0], '', int(p[1]), 2, 0, True) for p in notes)
        out.append(f'<chord xml:id="{xid("c")}" dur="2">{inner}</chord>')
    return ''.join(out)


measures = []
for n, (top, bottom) in enumerate(zip(melody.strip().replace('\n', ' ').split('|'),
                                      bass.strip().replace('\n', ' ').split('|')), start=1):
    right = f'<staff n="1"><layer n="1">{melody_layer(top)}</layer></staff>'
    left = f'<staff n="2"><layer n="1">{bass_layer(bottom)}</layer></staff>'
    last = ' right="end"' if n == 16 else ''
    measures.append(f'<measure xml:id="{xid("m")}" n="{n}"{last}>{right}{left}</measure>')

print(f'''<?xml version="1.0" encoding="UTF-8"?>
<mei xmlns="http://www.music-encoding.org/ns/mei" meiversion="5.1">
  <meiHead>
    <fileDesc>
      <titleStmt>
        <title>Ode to Joy</title>
        <respStmt><persName role="composer">Ludwig van Beethoven</persName></respStmt>
      </titleStmt>
      <pubStmt/>
    </fileDesc>
  </meiHead>
  <music><body><mdiv><score>
    <scoreDef keysig="2s" meter.count="4" meter.unit="4">
      <staffGrp symbol="brace" bar.thru="true">
        <staffDef n="1" lines="5" clef.shape="G" clef.line="2"/>
        <staffDef n="2" lines="5" clef.shape="F" clef.line="4"/>
      </staffGrp>
    </scoreDef>
    <section>
{chr(10).join(measures)}
    </section>
  </score></mdiv></body></music>
</mei>''')
