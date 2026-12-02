// Reads handwritten chord symbols written in a box of the chord grid.
//
// A box holds one chord, or several: "C|G" (a tall vertical stroke between
// them), or one in each half of a diagonal drawn across the box. A chord's
// bass is written "C/G", or under it with a line between ("C" over "G").
//
// Strokes are split into glyphs (strokes overlapping across are one glyph),
// each glyph is classified, and the chord read is the valid chord spelling
// that best matches the glyphs: a root A to G, an accidental, a quality and
// extensions ("m7b5", "maj9", "7#11", "sus4"…), and a bass. So "Cn7", with
// a glyph mistaken, still reads Cm7.
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace handwriting {

struct Point {
    float x;
    float y;
};
using Stroke = std::vector<Point>;

// The glyph classes, in the classifier's order
const std::vector<std::string> &classes();

class ChordReader {
public:
    // Log-probabilities of a glyph's strokes being each class
    using Classifier = std::function<std::vector<float>(const std::vector<Stroke> &)>;

    explicit ChordReader(Classifier classifier);

    // The chords written in a box of this size, in order; none if it's empty
    std::vector<std::string> read(const std::vector<Stroke> &strokes, float boxWidth, float boxHeight) const;

    // One chord written alone (no separators)
    std::string readChord(const std::vector<Stroke> &strokes) const;

private:
    // The best spelling for these glyphs, from the chords or the bass notes
    std::string decode(const std::vector<std::vector<Stroke>> &glyphs, bool bassOnly) const;

    Classifier m_classify;
};

// A fret number written by hand, from 0 to highest, or -1: digits, each
// classified (log-probabilities of 0 to 9), read as the likeliest number
int readFret(const std::vector<Stroke> &strokes, const std::function<std::vector<float>(const std::vector<Stroke> &)> &digits, int highest);

// Splits strokes into glyphs, left to right
std::vector<std::vector<Stroke>> glyphsOf(const std::vector<Stroke> &strokes);

} // namespace handwriting
