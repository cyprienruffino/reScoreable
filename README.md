# reScoreable

A music score reader and editor for the reMarkable Paper Pro and Paper Pro Move, as an
[AppLoad](https://github.com/asivery/rm-appload) app. Write notes with the
pen, read and edit MuseScore files, export PDFs. Based on [Verovio](https://www.verovio.org/index.xhtml)

Reads and writes MuseScore (`.mscz`), MusicXML and MEI; exports PDF and
MIDI.

![Ode to Joy, on the tablet](docs/tablet.png)

- **Write with the pen**: pick a duration in the palette, touch the staff
  where the note goes; the eraser end turns notes back into rests. Measures
  stay full: a note takes the time it needs from what follows, or leaves
  rests behind, aligned to the beats. The key signature applies by itself;
  eighths and shorter are beamed by beat.
- **Select** with a finger, or with the pen after turning on the pointer (the
  first palette button). Palette buttons act on the selection: duration,
  dot, rest, accidentals, tie, chord (**+♪**: then each pen tap adds a pitch
  to the selected note), voice 1 or 2, step up or down.
- **⋯** holds the rest, and shows which are on: staccato, accent, tenuto,
  marcato, fermata, slurs, triplets, chord symbols (built from root, quality
  and bass), lyrics (typed syllable by syllable), tempo, text, dynamics;
  inserting, deleting, copying and pasting measures (Copy, then Copy to
  here for several); stage directions (segno, coda, To Coda, Fine, D.C., D.S.
  and their al Fine and al Coda); slashes (a beat each, for chord charts); measure repeats (%,
  shown in the chord grid too); repeat, double and final
  barlines; the staff's clef, the key, and transposing the whole score.
- **Any clef**: treble, bass, piano (grand staff), treble 8vb, bass 8vb,
  alto, tenor.
- **Transposing instruments**: a staff can be shown written for B♭, E♭, F or
  A instruments (⋯ → Written for), with its key and chord symbols; the score
  stays at concert pitch, and what's written on that staff is read as
  written for it. With the other staves hidden, it's that player's part.
- **Tablature** for 4-string bass and 6-string guitar, under a staff (**Bass
  + tab** or **Guitar + tab** for a new score, or ⋯ → Tablature). It shows the
  staff's notes on strings and frets, chosen near the previous note. Touch a
  string with the pen to set its fret: tap it for the fret pad, or write the
  number right on the string, over its beat. Saved,
  and exported to MuseScore and MusicXML, with its frets.
- **Chord grid** (Grid, at the top): the score's chord symbols, four measures
  a row, with repeats and rehearsal marks. **Write chords in the boxes** with
  the pen: `C|G` for two in a measure, `C/G` (or C over a line over G) for a
  bass, or a diagonal across the box with a chord in each half; Δ, ø and °
  are read too. The eraser empties a box; a tap opens it in the chord panel,
  beat by beat. They're the score's own chords. − and + make the boxes
  smaller (down to 55%, more rows a page) or larger. Exports to PDF.
- **Parts**: show only some staves, with or without the chord symbols (in
  ⋯): to read and edit the bass line alone, say, and export it as its own
  PDF. The score keeps everything; it's only hidden. **Rests joined** shows
  measures of rest in a row as one multi-measure rest, as in printed parts.
- **Pages**: swipe left or right, or tap the page's edges. **Read** shows the
  page on the whole screen; tap its right or left part to turn pages.
- **Folders** in the score list: **New folder…**, tap one to go in, **Back**
  to come out; **Edit list** moves scores between folders (their ink and
  setlists follow) and deletes empty folders.
- **Setlists** (in the score list): scores in the order of a gig. **Play**
  reads them one after the other: turning past a score's last page opens the
  next one, and back past its first page, the previous one's last.
- Unlimited undo and redo; tap the title to change it and the composer.
- **Files**: scores are [MEI](https://music-encoding.org) files, saved after
  every edit in `~/.local/share/score/scores`. **Open…** imports MEI,
  MusicXML and MuseScore files (`.mscz`, `.mscx`, MuseScore 1 to 4) from the
  tablet, and iReal Pro charts (the HTML files iReal Pro exports, a score per
  chart: slashes under the chords, with sections, repeats, endings, % and
  D.S./D.C. directions). A playlist of many charts, like the forums' Jazz
  1460, becomes a **library** at the top of the score list instead: search it
  by title or composer, and tap a chart to open it as a score (kept in a
  folder named after the library). **iReal Pro…** (in the score list) gets
  them on the tablet over Wi-Fi: iReal Pro's main playlists (Jazz 1460,
  Brazilian 220, Pop 400, Blues 50, Latin 50, Country 50) in a tap, or the
  links on any page (a forum thread's address). The Wi-Fi page takes a
  pasted `irealb://` link too. **Export** writes the score as a PDF on A4 into My
  files (the staves shown, or the chord grid), or as a MuseScore, MusicXML,
  MEI or MIDI file into a folder of the tablet, or its chord grid as an iReal
  Pro chart. **Share over Wi-Fi** (in the score list) serves a page on the
  local network, at `http://<the tablet's address>:8080`, for downloading
  scores as MEI, MuseScore, MusicXML or iReal Pro, and adding MEI, MusicXML,
  MuseScore or iReal Pro files.

Engraving is [Verovio](https://www.verovio.org)'s, drawn with the tablet's
own Qt; the MuseScore converter is `backend/mscz` (see its README for what
it keeps). An edit takes about 0.15 s, even on long scores.

## Installing

You need a reMarkable Paper Pro or Paper Pro Move in developer mode, with
[xovi](https://github.com/asivery/xovi) and
[AppLoad](https://github.com/asivery/rm-appload) installed. reScoreable is
built for the Paper Pro family, against the tablet's Qt 6.10. It's tested on
the Paper Pro Move; on the Paper Pro, its screens were checked at that
tablet's resolution but not on the device itself. If you try it there,
please say how it went in an
[issue](https://github.com/cyprienruffino/reScoreable/issues).

1. Download `rescoreable-<version>-aarch64.tar.gz` from the
   [releases](https://github.com/cyprienruffino/reScoreable/releases).
2. Copy it to the tablet and unpack it into AppLoad's folder (over USB, the
   tablet is `10.11.99.1`):
   ```sh
   scp rescoreable-*-aarch64.tar.gz root@10.11.99.1:
   ssh root@10.11.99.1 'tar -xzf rescoreable-*-aarch64.tar.gz -C /home/root/xovi/exthome/appload/'
   ```
3. On the tablet, open AppLoad and tap **Reload**, then **reScoreable**.

To update, do the same with the new release, with reScoreable closed.

## Building

The backend is C++ (Verovio, the score model, the converter); the frontend
is QML, run by AppLoad inside xochitl. The tablet build compiles against Qt
6 headers from the PC and links against the tablet's own Qt libraries,
which `scripts/fetch-sysroot.sh` copies from it over ssh; the backend then
runs on the Qt that xochitl uses.

```sh
git clone --recursive https://github.com/cyprienruffino/reScoreable
cd reScoreable
```

### With Nix

In `nix develop` (the [SDK](https://github.com/cyprienruffino/cyps-remarkable-tools)'s
shell, plus Qt SVG):

```sh
# On a PC
cmake -B build-pc -G Ninja && cmake --build build-pc
cmake --install build-pc --prefix dist-pc/rescoreable
QML_XHR_ALLOW_FILE_READ=1 appload-run dist-pc/rescoreable

# For the tablet
scripts/fetch-sysroot.sh
cmake -B build-rm/app -G Ninja -DCMAKE_TOOLCHAIN_FILE=$RM_TOOLCHAIN_FILE -DRM_TABLET=ON
cmake --build build-rm/app
cmake --install build-rm/app --prefix dist/rescoreable
rm-deploy dist/rescoreable
```

### Without Nix

You need an aarch64 cross compiler (GCC 13 or newer), CMake, Ninja, and Qt 6
(up to 6.10) with Qt SVG for the headers and `rcc`. On Debian 13 or Ubuntu
24.04:

```sh
sudo apt install g++-aarch64-linux-gnu cmake ninja-build qt6-base-dev qt6-base-dev-tools qt6-svg-dev
```

Then, with the tablet reachable over ssh as `root@10.11.99.1`:

```sh
scripts/fetch-sysroot.sh root@10.11.99.1
cmake -B build-rm/app -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-linux-gnu.cmake -DRM_TABLET=ON \
    -DQT_HEADERS=/usr/include/x86_64-linux-gnu/qt6 -DRCC_EXECUTABLE=/usr/lib/qt6/libexec/rcc
cmake --build build-rm/app
cmake --install build-rm/app --prefix dist/rescoreable
scp -r dist/rescoreable root@10.11.99.1:/home/root/xovi/exthome/appload/
```

and tap **Reload** in AppLoad. Elsewhere:

- `QT_HEADERS` is the folder holding `QtCore`, `QtGui`… (`qmake6 -query
  QT_INSTALL_HEADERS` tells it). If Qt SVG's headers are in another folder,
  add `-DQT_SVG_HEADERS=…`.
- `rcc` is in Qt's `libexec` folder (`qmake6 -query QT_INSTALL_LIBEXECS`).
- Another cross compiler: `-DRM_CROSS_PREFIX=aarch64-none-linux-gnu-` for
  `aarch64-none-linux-gnu-g++`, for instance.

The tests run on a PC: `cmake -B build-pc -G Ninja && cmake --build build-pc
&& ctest --test-dir build-pc` (needs Qt 6 with Qt SVG for the PC).

## Handwriting

`backend/handwriting/` reads the chords written in the grid: strokes are
split into glyphs, each glyph is classified by a small network, and the chord
read is the valid chord spelling that best matches the glyphs, so a misread
glyph is set right by the spelling. The network, `data/glyphs.dat`, is trained
on [EMNIST](https://www.nist.gov/itl/products-and-services/emnist-dataset)'s
handwritten letters and digits, and on generated ♯ + / – Δ ø glyphs. To
retrain it (PyTorch, a few minutes a pass), gunzip EMNIST's four
`emnist-byclass` files into a directory, then:

```sh
build-pc/prepare_glyphs <emnist directory> /tmp/glyphs
tools/train_glyphs.py /tmp/glyphs data/glyphs.dat
```

Tablature frets are read by another network of the same kind, on EMNIST's
digits only, `data/digits.dat`:

```sh
build-pc/prepare_glyphs --digits <emnist directory> /tmp/digits
GLYPHS=digits tools/train_glyphs.py /tmp/digits data/digits.dat
```

`build-pc/read_chords data/glyphs.dat <width> <height> < strokes` reads
strokes from a file, a stroke per line (`x,y x,y …`).

## How it works

- `backend/engraver.cpp`: Verovio lays the score out in pages of the
  screen's size and renders them as SVG, which Qt's SVG renderer draws into
  page images and into PDFs. Qt's renderer only handles SVG Tiny, so the SVG
  is adapted first (nested `<svg>` and `<tspan>`s). After an edit, only the
  page being edited is engraved, with the layout's line breaks, while the
  whole score is laid out again on another core.
- `backend/main.cpp`: the AppLoad backend. Pages and the positions of their
  notes are written to `/tmp/score`.
- `ui/main.qml`: the frontend.
- `backend/score.cpp`: the score model: editing commands on the MEI, undo.
- `backend/share.cpp`: the Wi-Fi page.
- `backend/mscz/`: MEI ↔ MuseScore conversion.
- Tests: `ctest` in `build-pc` (the score model, page layouts, the MuseScore
  converter); `build-pc/render` renders an MEI file like the app does.

## License

GPL-3.0 (see `LICENSE`). Verovio, in `third_party/verovio`, is LGPL-3.0.
Some converter tests use files from [MuseScore](https://github.com/musescore/MuseScore)'s
own tests (GPL-3.0); `tests/mscz/musescore/files.txt` lists them.
