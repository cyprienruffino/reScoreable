// The score model both formats are read into and written from.
#pragma once

#include <cstdint>
#include <map>
#include <numeric>
#include <optional>
#include <string>
#include <vector>

namespace mscz {

// A duration or position, as a fraction of a whole note.
struct Frac {
    int64_t n = 0, d = 1;
    Frac() = default;
    Frac(int64_t num, int64_t den = 1) : n(num), d(den) { norm(); }
    void norm()
    {
        if (d < 0) { n = -n; d = -d; }
        if (d == 0) { n = 0; d = 1; return; }
        int64_t g = std::gcd(n < 0 ? -n : n, d);
        if (g > 1) { n /= g; d /= g; }
    }
    Frac operator+(const Frac &o) const { return Frac(n * o.d + o.n * d, d * o.d); }
    Frac operator-(const Frac &o) const { return Frac(n * o.d - o.n * d, d * o.d); }
    Frac operator*(const Frac &o) const { return Frac(n * o.n, d * o.d); }
    Frac operator/(const Frac &o) const { return Frac(n * o.d, d * o.n); }
    Frac &operator+=(const Frac &o) { return *this = *this + o; }
    Frac &operator-=(const Frac &o) { return *this = *this - o; }
    bool operator==(const Frac &o) const { return n == o.n && d == o.d; }
    bool operator!=(const Frac &o) const { return !(*this == o); }
    bool operator<(const Frac &o) const { return n * o.d < o.n * d; }
    bool operator<=(const Frac &o) const { return !(o < *this); }
    bool operator>(const Frac &o) const { return o < *this; }
    bool operator>=(const Frac &o) const { return !(*this < o); }
    bool zero() const { return n == 0; }
    std::string str() const { return std::to_string(n) + "/" + std::to_string(d); }
    double toDouble() const { return double(n) / double(d); }
};

struct Clef {
    char shape = 'G'; // G, F, C, P (percussion), T (tablature)
    int line = 2;
    int dis = 0;      // 8 or 15
    bool disAbove = false;
    bool operator==(const Clef &o) const
    {
        return shape == o.shape && line == o.line && dis == o.dis && (dis == 0 || disAbove == o.disAbove);
    }
    bool operator!=(const Clef &o) const { return !(*this == o); }
};

struct Meter {
    int count = 4, unit = 4;
    std::string sym; // "", "common", "cut"
    Frac len() const { return Frac(count, unit); }
    bool operator==(const Meter &o) const { return count == o.count && unit == o.unit && sym == o.sym; }
    bool operator!=(const Meter &o) const { return !(*this == o); }
};

struct Note {
    std::string id;
    int step = 0;  // 0..6 = C D E F G A B
    int alter = 0; // -2..2, sounding
    int oct = 4;
    std::string accid; // written (displayed) accidental, MEI value: s f n ss x ff...
    bool cautionary = false;
    std::string tieTo; // id of the note this one is tied to
    bool tieEnd = false;
    bool slash = false; // a slash notehead (rhythm only)
    int string = 0; // tablature: 1 the top string, 0 none
    int fret = -1;
    int midi() const;
    int tpc() const;
};

struct Lyric {
    int verse = 1;
    std::string text;
    char wordpos = 0; // 0 (single), 'i', 'm', 't'
    bool extender = false;
};

struct Event {
    enum Kind { Chord, Rest, MRest, Space, ClefChange };
    Kind kind = Rest;
    std::string id;
    int dur = 4; // MEI @dur: 1 2 4 8 ... 128; 0 = breve, -1 = long
    int dots = 0;
    Frac onset;  // within the measure
    Frac len;    // actual length, tuplets applied; 0 for grace notes and clefs
    std::vector<Note> notes; // Chord, ascending pitch
    std::vector<int> tuplets; // indices into Layer::tuplets, outer to inner
    char grace = 0;           // 0, 'a' (appoggiatura), 'u' (acciaccatura)
    std::vector<std::string> artics; // MEI values: stacc acc ten marc stacciss...
    std::vector<Lyric> lyrics;
    char fermata = 0; // 0, 'a' (above), 'b' (below)
    bool visible = true;
    Clef clef; // ClefChange
    bool beamBreak = false; // from MuseScore BeamMode "no"/"begin"
    bool beamStart = false;
    bool repeat = false; // MRest: the previous measure again (%)
    bool noStem = false;
    bool isChordRest() const { return kind == Chord || kind == Rest || kind == MRest || kind == Space; }
};

struct Tuplet {
    int num = 3, numbase = 2;
};

struct Layer {
    int n = 1;
    std::vector<Event> events;
    std::vector<Tuplet> tuplets;
};

struct StaffMeasure {
    int n = 1;
    std::vector<Layer> layers;
};

// Text and lines attached to a position.
struct Control {
    enum Kind { Dynam, Harm, Dir, Reh, Tempo, Slur, Mark }; // Reh: a rehearsal mark; Mark: segno, D.S. al Coda…
    Kind kind = Dir;
    int staff = 1;
    int layer = 1;
    Frac pos;            // within the measure
    std::string startid; // event the control is attached to (resolved)
    std::string endid;   // Slur
    std::string text;
    double mm = 0;       // Tempo: beats per minute of mmUnit
    int mmUnit = 4;
    char place = 0;      // 0, 'a', 'b'
    // Mark: "segno", "coda" (at the measure's start), "toCoda", "fine",
    // "dc", "dcFine", "ds", "dsCoda" (at its end)
    std::string mark;
};

// The text a stage direction shows, or "" for the segno and coda symbols
std::string markText(const std::string &mark);
bool markAtEnd(const std::string &mark);

struct Measure {
    std::string n;
    Frac len;            // actual length
    bool irregular = false; // excluded from measure numbering (pickups)
    bool metcon = true;     // false: its length may differ from the time signature
    std::string left, right; // MEI @left/@right
    std::vector<StaffMeasure> staves;
    std::vector<Control> controls;
    // Changes that take effect at the start of this measure.
    std::optional<int> key;
    std::optional<Meter> meter;
    std::map<int, Clef> clefs; // staff n -> clef
};

struct StaffDef {
    int n = 1;
    int lines = 5;
    Clef clef;
    std::string label, labelAbbr;
    // Tablature: the staff it shows (its notes, on strings), and its strings
    // from the top, as MEI names ("g2"); tabOf 0 for other staves
    int tabOf = 0;
    std::vector<std::string> strings;
};

struct Group {
    std::string symbol; // brace, bracket, bracketsq, line, none
    bool barThru = false;
    std::vector<int> staves; // staff n
};

struct Score {
    std::string title, subtitle, composer, lyricist;
    int key = 0;
    Meter meter;
    std::vector<StaffDef> staffDefs;
    std::vector<Group> groups; // staves outside of groups stand alone
    std::vector<Measure> measures;
};

std::string midiName(int midi); // 40 -> "e2"
int nameMidi(const std::string &name); // "e2" -> 40

// Shared helpers
Frac durationOf(int dur, int dots); // nominal length of a MEI @dur + dots
int parseKeySig(const std::string &s, bool *ok = nullptr); // "2s" -> 2, "3f" -> -3
std::string keySigString(int fifths);
int stepFromName(char c); // 'c' -> 0
char stepName(int step);  // 0 -> 'c'
int accidAlter(const std::string &accid, bool *ok = nullptr);
std::string alterAccid(int alter);

struct Warnings {
    std::vector<std::string> list;
    void add(const std::string &w);
    std::string joined() const;
};

// Tablature read as its own staff of notes made into a staff with a
// tablature under it, and a tablature under a staff of the same notes
// linked to it: its strings and frets given to the staff's notes
void linkTablature(Score *score, Warnings *warnings);

} // namespace mscz
