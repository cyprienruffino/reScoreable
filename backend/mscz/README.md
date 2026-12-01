# mscz: MuseScore import and export

Converts Score's MEI 5 files to MuseScore files (`.mscz`, `.mscx`) and back.
Qt-free C++20; it needs only pugixml and miniz, both bundled with Verovio.

```cpp
#include "mscz.h"

std::string warnings;
std::string mscx = mscz::meiToMscx(mei, &warnings);    // "" on failure, reason in warnings
mscz::writeMscz("/path/Song.mscz", mscx, &warnings);   // Song.mscx + META-INF/container.xml

std::string mscx2;
mscz::readMscz("/path/Other.mscz", &mscx2, &warnings);
std::string mei2 = mscz::mscxToMei(mscx2, &warnings);
```

What can't be converted is dropped, with one warning per kind of thing in
`*error` (newline-separated) and a non-empty result.

## Files

- `model.h`: the score model both formats are read into; `common.cpp`: shared helpers
- `mei_read.cpp`, `mei_write.cpp`: MEI <-> model
- `mscx_read.cpp`, `mscx_write.cpp`: MuseScore <-> model
- `mscx_read114.cpp`: MuseScore 1.x files, rewritten in the layout of newer
  files for `mscx_read.cpp`
- `zip.cpp`: the `.mscz` container (deflate via miniz)
- `deps.cpp`: pugixml and miniz for standalone builds only; in the app they
  come from the `verovio` library (compiling them twice would define their
  symbols twice)

## MuseScore files written

- `<museScore version="4.60">`, read by MuseScore 4.6 and later (MuseScore
  refuses files newer than itself; 4.6 and 4.7 share the reader). Change with
  `Options::museScoreVersion`.
- The staves of a `staffGrp symbol="brace"` make one part (a piano); every
  other staff is a part of its own. Parts are all "Piano" instruments, named
  after the staff's `label`. Brackets, braces and `bar.thru` are kept.
- Voice 1 of every staff always fills its measure, as MuseScore requires:
  missing staves and layers become measure rests, and short measures are
  padded with rests, except for the first and last measures and those with
  `metcon="false"`, which keep their length (a pickup is also excluded from
  the measure numbering).
- Beams are left to MuseScore's automatic beaming.

## Supported

| MEI | MuseScore |
| --- | --- |
| `meiHead` title (and `type="subtitle"`), `persName role="composer"/"lyricist"` | metaTags and title frame |
| `keysig` / `key.sig` / `keySig`, `meter.count`/`meter.unit`/`meter.sym` / `meterSig` | KeySig, TimeSig (common, cut) |
| mid-score `scoreDef` key and meter changes | KeySig/TimeSig at the measure |
| `staffDef` `n`, `lines`, `clef.*` (G, G8vb, G8va, G15.., F, F3, F5, F8vb.., C1-C5), `label`, `label.abbr` | staves, clefs, part names |
| `clef` in a layer | clef change (at a measure start: at the end of the previous measure, as MuseScore does) |
| `note` `pname`/`oct`, `accid` (written), `accid.ges`, `accid/@func="caution"` | Note `pitch`/`tpc`, Accidental (redundant written ones as user accidentals, so they stay) |
| `chord`, `rest`, `mRest`, `space`, `mSpace`, `dur` long..128, `dots`, `grace` | Chord, Rest, measure rests, invisible rests / gaps in voices 2-4 |
| `tuplet` `num`/`numbase`, nested | Tuplet |
| `@tie` i/m/t, `tie` and `slur` (startid/endid), `phrase` (as a slur) | Tie and Slur spanners |
| layers 1-4 | voices 1-4 |
| `verse`/`syl` `wordpos`, `con="u"` | Lyrics (verse, syllabic, melisma) |
| `dynam` (tstamp or startid) | Dynamic; other text as Expression |
| `harm` ("Cmaj7", "F#m7/C#", "Bb7") | Harmony (root, name, bass) |
| `dir`, `tempo` (`mm`, `mm.unit`) | StaffText, Tempo |
| `fermata` (control or `@fermata`) | Fermata |
| `artic` stacc, acc, ten, marc, stacciss, spicc, ten-stacc, acc-stacc, marc-stacc, acc-soft, upbow, dnbow, harm, snap, stop, open | Articulation |
| measure `right` end/dbl/rptend/rptboth/dashed/dotted/heavy/dblheavy/invis, `left` rptstart | BarLine, startRepeat/endRepeat |

Reading MuseScore files (4.x, 3.x, the first voice of 2.x, and 1.x) maps the
same things back. MEI is
written in the editor's style: `keysig`, `meter.count`/`meter.unit`, `accid`
for displayed accidentals and `accid.ges` for the others, `@tie`, controls
with `startid` and `tstamp`. Since Verovio doesn't beam automatically, beams
are added by beat (quarter notes in x/4, dotted quarters in compound meters).

### MuseScore 1.x

`<museScore version="1.14">` (MuseScore 1.3) has no `<Score>`: parts and
staves are children of `<museScore>`, and a measure lists the elements of all
its voices, placed by `<tick>` (in `<Division>` ticks per quarter) and
`<track>` (staff * 4 + voice). `mscx_read114.cpp` sorts them into `<voice>`s
and translates the old encodings, following MuseScore's own reader
(`src/engraving/rw/read114/read114.cpp`):

- measure lengths from `<siglist>` (actual `nom`/`denom`; a pickup has a
  shorter one), the displayed meter from `TimeSig` `nom1..4`/`den` (common and
  cut time from `subtype`); `<irregular/>` measures are left out of the numbering
- clefs by number (`cleflist` `idx`, `Clef` `subtype`), keys from `keylist` and
  `KeySig` `subtype` (its low 4 bits, signed)
- `Chord`/`Rest` `durationType`, `dots`, measure rests, grace notes, tuplets
  (`Tuplet` ids, nested ones through their parent id), two-chord tremolos
  (half length each; the tremolo itself is dropped)
- only the accidentals the user set are written (`Accidental`,
  `userAccidental`): the others are worked out from the key and the measure
  (none on percussion staves)
- `Tie` in a note: to the same pitch in the voice's next chord; slurs from the
  chords' `<Slur type="start|stop" number>`
- `Harmony` `root`/`base` tpc and `extension` (an id of MuseScore's chord list,
  `chords.xml`), or its text; `Dynamic` `subtype`; `Tempo` (`tempo` in beats
  per second); rehearsal marks and staff text
- rich text (`html-data`: Qt HTML) as plain text, the MScore fonts' note and
  accidental symbols as characters; title, subtitle, composer and lyricist
  from the frames' texts (`subtype`, or `style` 2-5); part names from the
  part's `name` (MuseScore doesn't show the `trackName`)
- lyrics in chords (or in the measure, at their chord's tick)
- `BarLine` `subtype` 0-6, `startRepeat`/`endRepeat`

Positions that MuseScore 1 rounded to whole ticks (in tuplets) are snapped
back. Repeat marks (segno, coda, D.S.) are dropped with a warning; layout
breaks, beams and parts (`Excerpt`) are not kept. Nested tuplets made without
a parent id (MuseScore 1's "Other..." dialog) are read as consecutive ones.
MuseScore 4 puts the chord symbols that carry a `<tick>` at the start of their
measure; here they keep their position.

## Dropped (with a warning)

Hairpins, ottavas, pedals, trills and other lines, voltas (their measures are
kept), tremolos, arpeggios, ornaments, fingerings, breath marks, figured
bass, fret diagrams, measure repeats, local (per-staff) time signatures,
custom key signatures, layers beyond the 4th, durations shorter than a 128th.
Transposing instruments are
read at concert pitch. Percussion and tablature staves are written as normal
staves. Layout (breaks, spacing, stem directions, positions) is not kept.

## Testing

```sh
nix develop
cmake -S backend/mscz -B build-mscz -G Ninja && cmake --build build-mscz
build-mscz/mscz-tests .                  # or: ctest --test-dir build-mscz
build-mscz/mscz-convert samples/Ode to Joy.mei /tmp/ode.mscz
build-mscz/mscz-convert /tmp/ode.mscz /tmp/ode.mei
```

`mscz-tests` converts `samples/Ode to Joy.mei`, `tests/scores/*.mei` and `tests/mscz/*.mei`
(ties across barlines and in chords, slurs, grace notes, triplets and quintuplets, lyrics
in two verses, chord symbols, dynamics, tempo, fermatas, articulations,
repeats, a 6/8 and a 3/4 pickup, rests and measure rests, two voices, treble
8vb and bass and tenor clefs, key and meter changes) to MuseScore and back,
checking that the music is the same and that voice 1 fills every measure.
MuseScore files listed in `tests/mscz/musescore/files.txt` are also read,
and compared with an MEI file or with another MuseScore file (for the 1.x
files of MuseScore's `compat114` tests: MuseScore's own conversion, `-ref`).
`MSCZ_DIFFS=n` shows up to n differences (8 by default), and
`mscz-tests --compare a.mei b.mei` compares two MEI files.

`tests/mscz/validate-musescore.sh build-mscz <mscore>` then has MuseScore
itself open each converted file, render it (`build-mscz/validate/*.png`) and
re-save it; the re-saved file must convert back to the same music. Validated
with MuseScore 4.7.4 (nixpkgs); `tests/mscz/musescore/*.ms47.mscz` are its
re-saved files. The library also runs on the tablet (cross-built `mscz-tests`
passes there).
MuseScore 4 runs headless with `QT_QPA_PLATFORM=offscreen` (`mscore` from
`nix shell nixpkgs#musescore`).
