# Score

A music score editor for the reMarkable Paper Pro Move, as an
[AppLoad](https://github.com/asivery/rm-appload) app (work in progress).

- **Write with the pen**: pick a duration in the palette, touch the staff
  where the note goes; the eraser end turns notes back into rests. Measures stay full: a note takes the time it needs
  from what follows, or leaves rests behind, aligned to the beats. The key
  signature applies by itself; eighths and shorter are beamed by beat.
- **Fingers select and turn pages**: tap a note to select it, the page's
  edges to turn. Palette buttons act on the selection: duration, dot, rest,
  accidentals, tie, chord (add notes to a note), voice 1 or 2, step up or
  down.
- **⋯** holds the rest: staccato, accent, tenuto, marcato, fermata, slurs,
  triplets, chord symbols (built from root, quality and bass), lyrics (typed
  syllable by syllable), dynamics; inserting, deleting, copying and pasting
  measures; repeat, double and final barlines; the staff's clef, the key,
  and transposing the whole score.
- **Any clef**: treble, bass, piano (grand staff), treble 8vb, alto, tenor.
- Unlimited undo and redo; tap the title to change it and the composer.
- **Read** shows the page on the whole screen; tap its right or left part
  to turn pages.
- **Files**: scores are [MEI](https://music-encoding.org) files, saved after
  every edit in `~/.local/share/score/scores`. **PDF** exports the score on
  A4 into My files. **Share over Wi-Fi** (in the score list) serves a page
  on the local network for downloading scores as MEI or MuseScore `.mscz`,
  and adding MEI, MusicXML or MuseScore files.

Engraving is [Verovio](https://www.verovio.org)'s, drawn with the tablet's
own Qt; the MuseScore converter is `backend/mscz` (see its README for what
it keeps). An edit takes about 0.2 s on a 16-measure piano score.

![Ode to Joy, on the tablet](docs/tablet.png)

## Building

In `nix develop` (the [SDK](https://github.com/cyprienruffino/cyps-remarkable-tools)'s shell, plus Qt SVG):

```sh
git submodule update --init

# On a PC
cmake -B build-pc -G Ninja && cmake --build build-pc
cmake --install build-pc --prefix dist-pc/score
QML_XHR_ALLOW_FILE_READ=1 appload-run dist-pc/score

# On the tablet
scripts/fetch-sysroot.sh
cmake -B build-rm/app -G Ninja -DCMAKE_TOOLCHAIN_FILE=$RM_TOOLCHAIN_FILE -DRM_TABLET=ON
cmake --build build-rm/app
cmake --install build-rm/app --prefix dist/score
rm-deploy dist/score
```

The tablet build compiles against the dev shell's Qt 6.10 headers and links
against the tablet's own Qt libraries, which `scripts/fetch-sysroot.sh` copies
from it; the backend then runs on the Qt that xochitl uses.

## How it works

- `backend/engraver.cpp`: Verovio lays the score out in pages of the screen's
  size and renders them as SVG, which Qt's SVG renderer draws into page images
  and into PDFs. Qt's renderer only handles SVG Tiny, so the SVG is adapted
  first (nested `<svg>` and `<tspan>`s).
- `backend/main.cpp`: the AppLoad backend. Pages and the positions of their
  notes are written to `/tmp/score`.
- `ui/main.qml`: the frontend.
- `backend/score.cpp`: the score model: editing commands on the MEI, undo.
- `backend/share.cpp`: the Wi-Fi page.
- `backend/mscz/`: MEI ↔ MuseScore conversion.
- `spike/`: the Verovio benchmark that checked it's fast enough on the tablet.
- Tests: `ctest` in `build-pc` (the score model, the MuseScore converter);
  `build-pc/render` renders an MEI file like the app does.

Verovio is LGPL-3.0; this app is GPL-3.0.
