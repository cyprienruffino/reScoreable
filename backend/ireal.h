// iReal Pro chord charts: read from the irealb:// (or older irealbook://)
// links iReal Pro shares and exports in HTML files, and written as such.
//
// A chart is measures of chord symbols, with sections, repeats, measure
// repeats and stage directions. Read, it becomes a score of slashes under
// its chords; a score's chords are written back as a chart.
#pragma once

#include <string>
#include <vector>

namespace ireal {

struct Chord {
    double beat = 1; // from 1
    std::string text; // as reScoreable writes it: CΔ7, D-7, Eø7, F°7, C7/G
};

struct Measure {
    int count = 4, unit = 4; // its meter
    std::vector<Chord> chords;
    bool repeat = false;     // the measure before again (%)
    std::string left, right; // MEI barlines: "rptstart"; "rptend", "dbl", "end"
    std::string rehearsal;   // a section: "A", "B", "Intro"…
    std::vector<std::string> marks; // stage directions, as reScoreable names them: "segno", "dsCoda"…
    std::string text;        // other text, and endings ("1.")
};

struct Song {
    std::string title, composer, style;
    int fifths = 0; // the key
    bool minor = false;
    int tempo = 0;
    std::vector<Measure> measures;
};

// Every chart in a text holding iReal Pro links (an HTML file, a link)
std::vector<Song> parse(const std::string &text, std::string *error = nullptr);

// The iReal Pro links in a text, and a link's playlist name ("" for one
// chart alone)
std::vector<std::string> links(const std::string &text);
std::string playlistName(const std::string &link);

// Imports of this many charts or more are kept as a library of charts (the
// Jazz 1460…), browsed and opened one by one, rather than a score each
constexpr size_t LIBRARY_SIZE = 8;

// A chart as a score: slashes under its chords, at concert pitch
std::string meiOf(const Song &song);

// A score's chart, from its chord grid (Score::chordGrid()'s JSON)
Song songOf(const std::string &title, const std::string &composer, int fifths, const std::string &gridJson);

// Charts as an iReal Pro link, and as an HTML page with it, as iReal Pro
// exports them (it opens them)
std::string linkOf(const std::vector<Song> &songs, const std::string &playlist = {});
std::string htmlOf(const std::vector<Song> &songs, const std::string &playlist = {});

// The obfuscation iReal Pro applies to a chart's music (its own inverse)
std::string scramble(const std::string &music);

} // namespace ireal
