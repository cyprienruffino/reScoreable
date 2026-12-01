// The glyph classifier the chord reader uses: the network trained by
// tools/train_glyphs.py
#pragma once

#include "chordreader.h"

#include <memory>
#include <string>
#include <vector>

class GlyphNet {
public:
    GlyphNet();
    ~GlyphNet();
    bool load(const std::string &path);
    bool loaded() const { return m_net != nullptr; }
    // Log-probabilities of each class of handwriting::classes()
    std::vector<float> classify(const std::vector<handwriting::Stroke> &strokes);

private:
    struct Network;
    std::unique_ptr<Network> m_net;
};
