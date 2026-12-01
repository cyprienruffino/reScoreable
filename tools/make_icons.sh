#!/bin/sh
# Draws the palette's icons from Leland's glyphs (in Verovio's data) into
# ui/icons, with rsvg-convert.
#   tools/make_icons.sh
set -e
cd "$(dirname "$0")/.."
glyphs=third_party/verovio/data/Leland
mkdir -p ui/icons
icon() { # name glyph size scale x y
    d=$(grep -o ' d="[^"]*"' "$glyphs/$2.xml" | head -n 1)
    cat > /tmp/score-icon.svg <<SVG
<svg xmlns="http://www.w3.org/2000/svg" width="$3" height="$3" viewBox="0 0 100 100">
<g transform="translate($5,$6) scale($4,-$4)"><path$d fill="black"/></g></svg>
SVG
    rsvg-convert -w "$3" -h "$3" /tmp/score-icon.svg -o "ui/icons/$1.png"
}
# Notes stand on their head's baseline, 0.25 em above the bottom
icon whole E1D2 96 0.1 30 60
icon half E1D3 96 0.09 36 88
icon quarter E1D5 96 0.09 36 88
icon eighth E1D7 96 0.09 30 88
icon sixteenth E1D9 96 0.09 30 88
icon thirtysecond E1DB 96 0.09 30 92
icon rest E4E5 96 0.1 36 50
icon sharp E262 96 0.1 38 50
icon flat E260 96 0.1 40 64
icon natural E261 96 0.1 40 50
icon dot E1E7 96 0.16 40 50
rm -f /tmp/score-icon.svg

# Undo and redo: curved arrows, as the tablet's fonts have no ↶ ↷
arrow() { # name transform
    cat > /tmp/score-icon.svg <<SVG
<svg xmlns="http://www.w3.org/2000/svg" width="96" height="96" viewBox="0 0 100 100">
<g transform="$2" fill="none" stroke="black" stroke-width="9" stroke-linecap="round" stroke-linejoin="round">
<path d="M30 40 H62 A20 20 0 0 1 62 80 H38"/><path d="M42 24 L26 40 L42 56"/></g></svg>
SVG
    rsvg-convert -w 96 -h 96 /tmp/score-icon.svg -o "ui/icons/$1.png"
}
arrow undo ""
arrow redo "translate(100,0) scale(-1,1)"
rm -f /tmp/score-icon.svg

# The select tool: a pointer
cat > /tmp/score-icon.svg <<SVG
<svg xmlns="http://www.w3.org/2000/svg" width="96" height="96" viewBox="0 0 100 100">
<path d="M32 18 V74 L45 61 L55 82 L64 78 L54 57 H72 Z" fill="black" stroke="black" stroke-width="4" stroke-linejoin="round"/></svg>
SVG
rsvg-convert -w 96 -h 96 /tmp/score-icon.svg -o ui/icons/select.png
rm -f /tmp/score-icon.svg

# Ink: a pencil
cat > /tmp/score-icon.svg <<SVG
<svg xmlns="http://www.w3.org/2000/svg" width="96" height="96" viewBox="0 0 100 100">
<g transform="rotate(45 50 50)"><path d="M42 14 H58 V68 L50 84 L42 68 Z" fill="none" stroke="black" stroke-width="6" stroke-linejoin="round"/>
<path d="M42 26 H58" stroke="black" stroke-width="6"/><path d="M47 76 L50 84 L53 76 Z" fill="black"/></g></svg>
SVG
rsvg-convert -w 96 -h 96 /tmp/score-icon.svg -o ui/icons/ink.png
rm -f /tmp/score-icon.svg
