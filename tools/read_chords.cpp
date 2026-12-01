// Reads the chords handwritten in a box of the grid, as the app does:
//   read_chords <glyphs.dat> <box width> <box height> < strokes
// with a stroke per line ("x,y x,y …", in the box's pixels)
#include "handwriting/chordreader.h"
#include "handwriting/glyphnet.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>

int main(int argc, char *argv[])
{
    if (argc != 4) {
        std::cerr << "Usage: " << argv[0] << " <glyphs.dat> <box width> <box height> < strokes" << std::endl;
        return 1;
    }
    GlyphNet net;
    if (!net.load(argv[1])) {
        return 1;
    }
    std::vector<handwriting::Stroke> strokes;
    for (std::string line; std::getline(std::cin, line);) {
        handwriting::Stroke stroke;
        std::istringstream in(line);
        for (std::string point; in >> point;) {
            const size_t comma = point.find(',');
            stroke.push_back({ std::stof(point.substr(0, comma)), std::stof(point.substr(comma + 1)) });
        }
        if (!stroke.empty()) {
            strokes.push_back(stroke);
        }
    }
    // What each glyph looks like to the network, with READ_CHORDS_DEBUG
    if (std::getenv("READ_CHORDS_DEBUG")) {
        for (const auto &glyph : handwriting::glyphsOf(strokes)) {
            const std::vector<float> p = net.classify(glyph);
            std::vector<int> order(p.size());
            for (size_t i = 0; i < p.size(); i++) {
                order[i] = int(i);
            }
            std::sort(order.begin(), order.end(), [&](int a, int b) { return p[a] > p[b]; });
            std::cerr << glyph.size() << " stroke(s):";
            for (int k = 0; k < 3; k++) {
                std::cerr << " " << handwriting::classes()[order[k]] << " " << int(std::exp(p[order[k]]) * 100) << "%";
            }
            std::cerr << std::endl;
        }
    }
    const handwriting::ChordReader reader([&](const std::vector<handwriting::Stroke> &glyph) { return net.classify(glyph); });
    for (const std::string &chord : reader.read(strokes, std::stof(argv[2]), std::stof(argv[3]))) {
        std::cout << "[" << chord << "]";
    }
    std::cout << std::endl;
    return 0;
}
