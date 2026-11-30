# Score

A music score editor for the reMarkable Paper Pro Move, as an
[AppLoad](https://github.com/asivery/rm-appload) app. Work in progress: it
shows and exports scores so far.

- Scores are [MEI](https://music-encoding.org) files, engraved by
  [Verovio](https://www.verovio.org) in the backend and drawn with the
  tablet's own Qt.
- **PDF** exports the score on A4 into My files.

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
- `spike/`: the Verovio benchmark that checked it's fast enough on the tablet.

Verovio is LGPL-3.0; this app is GPL-3.0.
