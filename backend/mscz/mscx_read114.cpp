// MuseScore 1.x (<museScore version="1.14">, MuseScore 1.3) -> the layout of
// MuseScore 3/4 files, which mscx_read.cpp then reads.
//
// MuseScore 1 files have no <Score>: the Parts and Staffs are children of
// <museScore>. Measures hold one list of elements for all the voices, placed
// by absolute <tick>s (in <Division> ticks per quarter) and <track>s (staff *
// 4 + voice); measure lengths come from the <siglist>. Clefs, key signatures,
// time signatures, bar lines and texts use numbers where newer files use
// names. See MuseScore's src/engraving/rw/read114/read114.cpp.
#include "internal.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <set>

namespace mscz {

namespace {

// <chord id> -> name, from MuseScore's chords.xml (used by MuseScore 1's
// chord description files)
const std::pair<int, const char *> chordNames[] = {
    {1, ""}, {2, "Maj"}, {3, "5b"}, {4, "+"}, {5, "6"}, {6, "Maj7"}, {7, "Maj9"}, {8, "Maj9#11"},
    {9, "Maj13#11"}, {10, "Maj13"}, {11, "Maj9(no 3)"}, {12, "+"}, {13, "Maj7#5"}, {14, "69"}, {15, "2"},
    {16, "m"}, {17, "m+"}, {18, "mMaj7"}, {19, "m7"}, {20, "m9"}, {21, "m11"}, {22, "m13"}, {23, "m6"},
    {24, "m#5"}, {25, "m7#5"}, {26, "m69"}, {27, "Lyd"}, {28, "Maj7Lyd"}, {29, "Maj7b5"}, {32, "m7b5"},
    {33, "dim"}, {34, "m9b5"}, {40, "5"}, {56, "7+"}, {57, "9+"}, {58, "13+"}, {59, "(blues)"}, {60, "7(Blues)"},
    {64, "7"}, {65, "13"}, {66, "7b13"}, {67, "7#11"}, {68, "13#11"}, {69, "7#11b13"}, {70, "9"}, {72, "9b13"},
    {73, "9#11"}, {74, "13#11"}, {75, "9#11b13"}, {76, "7b9"}, {77, "13b9"}, {78, "7b9b13"}, {79, "7b9#11"},
    {80, "13b9#11"}, {81, "7b9#11b13"}, {82, "7#9"}, {83, "13#9"}, {84, "7#9b13"}, {85, "9#11"}, {86, "13#9#11"},
    {87, "7#9#11b13"}, {88, "7b5"}, {89, "13b5"}, {90, "7b5b13"}, {91, "9b5"}, {92, "9b5b13"}, {93, "7b5b9"},
    {94, "13b5b9"}, {95, "7b5b9b13"}, {96, "7b5#9"}, {97, "13b5#9"}, {98, "7b5#9b13"}, {99, "7#5"},
    {100, "13#5"}, {101, "7#5#11"}, {102, "13#5#11"}, {103, "9#5"}, {104, "9#5#11"}, {105, "7#5b9"},
    {106, "13#5b9"}, {107, "7#5b9#11"}, {108, "13#5b9#11"}, {109, "7#5#9"}, {110, "13#5#9#11"},
    {111, "7#5#9#11"}, {112, "13#5#9#11"}, {113, "7alt"}, {128, "7sus"}, {129, "13sus"}, {130, "7susb13"},
    {131, "7sus#11"}, {132, "13sus#11"}, {133, "7sus#11b13"}, {134, "9sus"}, {135, "9susb13"}, {136, "9sus#11"},
    {137, "13sus#11"}, {138, "13sus#11"}, {139, "9sus#11b13"}, {140, "7susb9"}, {141, "13susb9"},
    {142, "7susb9b13"}, {143, "7susb9#11"}, {144, "13susb9#11"}, {145, "7susb9#11b13"}, {146, "7sus#9"},
    {147, "13sus#9"}, {148, "7sus#9b13"}, {149, "9sus#11"}, {150, "13sus#9#11"}, {151, "7sus#9#11b13"},
    {152, "7susb5"}, {153, "13susb5"}, {154, "7susb5b13"}, {155, "9susb5"}, {156, "9susb5b13"},
    {157, "7susb5b9"}, {158, "13susb5b9"}, {159, "7susb5b9b13"}, {160, "7susb5#9"}, {161, "13susb5#9"},
    {162, "7susb5#9b13"}, {163, "7sus#5"}, {164, "13sus#5"}, {165, "7sus#5#11"}, {166, "13sus#5#11"},
    {167, "9sus#5"}, {168, "9sus#5#11"}, {169, "7sus#5b9"}, {170, "13sus#5b9"}, {171, "7sus#5b9#11"},
    {172, "13sus#5b9#11"}, {173, "7sus#5#9"}, {174, "13sus#5#9#11"}, {175, "7sus#5#9#11"}, {176, "13sus#5#9#11"},
    {177, "4"}, {184, "sus"}, {185, "dim7"}, {186, "sus2"}, {187, "maddb13"}, {188, "add#13"},
    {189, "add#11#13"}, {190, "add#13"}, {191, "6add9"}, {192, "sus4"}, {193, "11"}, {194, "Maj11"},
    {195, "Tristan"}, {196, "m7add11"}, {197, "Maj7add13"}, {198, "madd9"}, {199, "m9Maj7"}, {200, "5"},
    {201, "m11b5"}, {202, "dim7add#7"}, {203, "aug9"}, {204, "omit5"}, {205, "aug7"}, {206, "aug9"},
    {207, "aug13"}, {210, "Maj7#11"}, {211, "Maj9#5"}, {212, "Maj7#9"}, {213, "add2"}, {214, "add9"},
    {215, "susb9"}, {216, "Maj7sus"}, {217, "Maj9sus"}, {220, "m7b9"}, {221, "m7b13"}, {222, "Phryg"},
    {223, "madd2"}, {230, "7b9#9"}, {240, "sus#4"}, {241, "Maj7b13"},
};

// MuseScore 1 clef numbers
const char *clefName(int i)
{
    static const char *names[] = {"G",  "G8va", "G15ma", "G8vb", "F",    "F8vb", "F15mb", "F3",    "F5",   "C1",  "C2",
                                  "C3", "C4",   "TAB",   "PERC", "C5",   "G1",   "F8va",  "F15ma", "PERC", "TAB"};
    return i >= 0 && i < int(sizeof(names) / sizeof(names[0])) ? names[i] : "G";
}

const char *barLineName(int i)
{
    static const char *names[] = {"normal", "double", "start-repeat", "end-repeat", "dashed", "end", "end-start-repeat"};
    return i >= 0 && i < 7 ? names[i] : "normal";
}

// Nominal length of a durationType, 0 if unknown
Frac typeLen(const std::string &t)
{
    static const std::pair<const char *, Frac> types[] = {
        {"long", Frac(4)},       {"breve", Frac(2)},      {"whole", Frac(1)},      {"half", Frac(1, 2)},
        {"quarter", Frac(1, 4)}, {"eighth", Frac(1, 8)},  {"16th", Frac(1, 16)},   {"32nd", Frac(1, 32)},
        {"64th", Frac(1, 64)},   {"128th", Frac(1, 128)}, {"256th", Frac(1, 256)},
    };
    for (auto &[name, f] : types)
        if (t == name) return f;
    return Frac(0);
}

Frac withDots(Frac len, int dots)
{
    Frac add = len;
    for (int i = 0; i < dots; ++i) {
        add = add * Frac(1, 2);
        len += add;
    }
    return len;
}

std::string trim(const std::string &s)
{
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Plain text of a Qt rich text document (<html-data>): its paragraphs, one per line
void htmlText(const pugi::xml_node &n, std::string *out, bool inPara)
{
    for (pugi::xml_node c : n.children()) {
        if (c.type() == pugi::node_pcdata || c.type() == pugi::node_cdata) {
            if (inPara) *out += c.value();
        } else if (c.type() == pugi::node_element) {
            std::string name = c.name();
            if (name == "head" || name == "style") continue;
            if (name == "br") {
                *out += "\n";
            } else if (name == "p") {
                if (!out->empty() && out->back() != '\n') *out += "\n";
                htmlText(c, out, true);
            } else {
                htmlText(c, out, inPara);
            }
        }
    }
}

// Text of a MuseScore 1 text element: <html-data> or plain <text>
std::string text114(const pugi::xml_node &e)
{
    std::string s;
    if (pugi::xml_node h = e.child("html-data")) {
        htmlText(h, &s, false);
        if (s.empty()) { // no paragraphs
            for (pugi::xml_node c = h.first_child(); c; c = c.next_sibling()) {
                std::string part;
                htmlText(c, &part, true);
                s += part;
            }
        }
    } else if (pugi::xml_node t = e.child("text")) {
        s = t.text().as_string();
    }
    // lines, without the empty ones
    std::string out, line;
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == '\n') {
            line = trim(line);
            if (!line.empty()) out += (out.empty() ? "" : "\n") + line;
            line.clear();
        } else {
            line += s[i];
        }
    }
    return out;
}

// Writes text into <text>, with the MScore font's symbols as <sym>
void setText(pugi::xml_node parent, const std::string &s)
{
    static const std::pair<const char *, const char *> syms[] = {
        {"\xEE\x84\x8E", "accidentalNatural"}, {"\xEE\x84\x8C", "accidentalSharp"}, {"\xEE\x84\x8D", "accidentalFlat"},
        {"\xEE\x84\x84", "metNoteHalfUp"},     {"\xEE\x84\x85", "metNoteQuarterUp"}, {"\xEE\x84\x86", "metNote8thUp"},
        {"\xEE\x84\x87", "metNote16thUp"},     {"\xEE\x84\x8A", "metAugmentationDot"}, {"\xEE\x85\xA7", "segno"},
        {"\xEE\x85\xA8", "coda"},              {"\xEE\x85\xA9", "codaSquare"},
    };
    pugi::xml_node t = parent.append_child("text");
    std::string run;
    auto flush = [&] {
        if (!run.empty()) t.append_child(pugi::node_pcdata).set_value(run.c_str());
        run.clear();
    };
    for (size_t i = 0; i < s.size();) {
        // private use characters (U+E000..U+F8FF) are symbols of the MScore fonts
        unsigned char c = s[i];
        if (c == 0xEE || c == 0xEF) {
            if (i + 3 <= s.size()) {
                std::string ch = s.substr(i, 3);
                bool known = false;
                for (auto &[k, v] : syms)
                    if (ch == k) {
                        flush();
                        t.append_child("sym").text().set(v);
                        known = true;
                    }
                if (c == 0xEE || known) {
                    i += 3;
                    continue;
                }
            }
        }
        run += s[i++];
    }
    flush();
}

struct Tuplet114 {
    int normal = 2, actual = 3;
    int parent = -1; // index
};

struct Item {
    enum Kind { Chord, Rest, Clef, KeySig, TimeSig, BarLine, Text, Other };
    Kind kind = Other;
    Frac tick; // absolute, in whole notes
    int voice = 0;
    int order = 0;
    pugi::xml_node src;
    std::string clef;                   // Clef
    int key = 0;                        // KeySig
    int sigN = 4, sigD = 4, sigSym = 0; // TimeSig
    Frac len;                           // ChordRest
    bool grace = false;
    bool measureRest = false;
    bool tremolo = false;    // second chord of a two-chord tremolo
    bool halved = false;     // a chord of a two-chord tremolo: half its written length
    std::vector<int> tuplets; // outer to inner, indices into Staff114::tuplets
    std::vector<pugi::xml_node> lyrics;
    // ties and slurs: location of the end relative to this chord
    struct Rel {
        int measures = 0, staves = 0, voices = 0, notes = 0;
        Frac fractions;
        int note = -1; // tie: the note it starts from
    };
    std::vector<Rel> ties, slurs;
    int prio() const
    {
        if (kind == Clef || kind == KeySig || kind == TimeSig) return 0;
        if (kind == Chord || kind == Rest) return 2;
        if (kind == BarLine) return 3;
        return 1;
    }
};

struct Measure114 {
    pugi::xml_node src;
    std::vector<Item> items;
};

struct Staff114 {
    std::vector<Measure114> measures;
    std::vector<Tuplet114> tuplets;
    std::vector<pugi::xml_node> boxes;
    std::map<int, std::string> clefs; // cleflist: tick -> clef
    std::map<int, int> keys;          // keylist: tick -> key
    std::string defaultClef = "G";
};

struct Upgrader {
    pugi::xml_node root;
    pugi::xml_document *out;
    Warnings *w;
    int division = 480;
    std::vector<Staff114> staves;
    std::vector<Frac> measureTick, measureLen;
    std::map<int, std::pair<Frac, Meter>> sigs; // tick -> actual length, nominal meter

    Frac ticks(int t) const { return Frac(t, 4 * division); }

    Frac sigAt(Frac tick) const
    {
        Frac len(1);
        for (auto &[t, s] : sigs)
            if (ticks(t) <= tick) len = s.first;
        return len;
    }

    void readSigList()
    {
        for (pugi::xml_node s : root.child("siglist").children("sig")) {
            int n = s.child("nom").text().as_int(4), d = s.child("denom").text().as_int(4);
            Meter m;
            m.count = s.child("nom2") ? s.child("nom2").text().as_int(n) : n;
            m.unit = s.child("denom2") ? s.child("denom2").text().as_int(d) : d;
            if (d > 0) sigs[s.attribute("tick").as_int(0)] = {Frac(n, d), m};
        }
    }

    // One staff's measures, as items placed by tick
    void readStaff(const pugi::xml_node &st, int s)
    {
        Staff114 &staff = staves[s];
        Frac cur;
        int mi = 0, order = 0;
        std::map<int, int> tupletIds; // id in this measure -> index
        for (pugi::xml_node mn : st.children()) {
            std::string name = mn.name();
            if (name == "VBox" || name == "HBox" || name == "TBox" || name == "FBox") {
                if (s == 0) staff.boxes.push_back(mn);
                continue;
            }
            if (name == "tick") {
                cur = ticks(mn.text().as_int(0));
                continue;
            }
            if (name != "Measure") continue;
            if (mn.child("multiMeasureRest")) continue;
            if (s == 0) {
                Frac start = measureTick.empty() ? Frac(0) : measureTick.back() + measureLen.back();
                Frac len = sigAt(start);
                std::string l = mn.attribute("len").as_string();
                if (size_t slash = l.find('/'); slash != std::string::npos && std::atoi(l.c_str() + slash + 1) > 0)
                    len = Frac(std::atoi(l.c_str()), std::atoi(l.c_str() + slash + 1));
                measureTick.push_back(start);
                measureLen.push_back(len);
            }
            if (mi >= int(measureTick.size())) {
                w->add("staff with more measures than the first one");
                break;
            }
            Measure114 m;
            m.src = mn;
            cur = measureTick[mi];
            tupletIds.clear();
            for (pugi::xml_node e : mn.children()) {
                std::string n = e.name();
                if (n == "tick") {
                    cur = ticks(e.text().as_int(0));
                    continue;
                }
                // (a tuplet's tick is its own)
                if (pugi::xml_node t = n == "Tuplet" ? pugi::xml_node() : e.child("tick")) {
                    Frac to = ticks(t.text().as_int(0));
                    // MuseScore 1 rounds positions in tuplets to whole ticks:
                    // keep the exact position when it is less than a 128th away
                    Frac d = to - cur;
                    if (d < Frac(0)) d = Frac(0) - d;
                    if (d >= Frac(1, 128)) cur = to;
                }
                Item it;
                it.tick = cur;
                it.order = order++;
                it.src = e;
                int track = e.child("track") ? e.child("track").text().as_int(s * 4) : s * 4;
                it.voice = track % 4;
                if (n == "Chord" || n == "Rest") {
                    it.kind = n == "Chord" ? Item::Chord : Item::Rest;
                    std::string dt = e.child("durationType").text().as_string();
                    for (pugi::xml_node c : e.children()) {
                        std::string cn = c.name();
                        if (cn == "appoggiatura" || cn == "acciaccatura" || cn.rfind("grace", 0) == 0) it.grace = true;
                    }
                    if (dt == "measure" || (dt.empty() && it.kind == Item::Rest)) {
                        it.measureRest = true;
                        it.len = measureLen[mi];
                    } else {
                        it.len = typeLen(dt);
                        if (it.len.zero()) {
                            w->add("unsupported duration " + dt);
                            it.len = Frac(1, 4);
                        }
                        it.len = withDots(it.len, e.child("dots").text().as_int(0));
                    }
                    if (pugi::xml_node tn = e.child("Tuplet")) {
                        auto f = tupletIds.find(tn.text().as_int(-1));
                        for (int ti = f == tupletIds.end() ? -1 : f->second, guard = 0; ti >= 0 && guard < 8;
                             ti = staff.tuplets[ti].parent, ++guard)
                            it.tuplets.insert(it.tuplets.begin(), ti);
                        for (int ti : it.tuplets) it.len = it.len * Frac(staff.tuplets[ti].normal, staff.tuplets[ti].actual);
                    }
                    if (it.grace) it.len = Frac(0);
                    // a two-chord tremolo (subtypes 3-5) lasts as long as one of its chords
                    int trem = e.child("Tremolo") ? e.child("Tremolo").child("subtype").text().as_int(0) : 0;
                    if (it.kind == Item::Chord && trem >= 3 && trem <= 5) {
                        Item *prev = nullptr;
                        for (Item &p : m.items)
                            if ((p.kind == Item::Chord || p.kind == Item::Rest) && !p.grace && p.voice == it.voice) prev = &p;
                        if (prev && prev->kind == Item::Chord) {
                            prev->len = prev->len * Frac(1, 2);
                            prev->halved = true;
                            it.tick = cur = prev->tick + prev->len;
                            it.len = it.len * Frac(1, 2);
                            it.halved = it.tremolo = true;
                        }
                    }
                    m.items.push_back(it);
                    cur += it.len;
                } else if (n == "Tuplet") {
                    Tuplet114 t;
                    t.normal = e.child("normalNotes").text().as_int(2);
                    t.actual = e.child("actualNotes").text().as_int(3);
                    if (t.normal < 1 || t.actual < 1) t.normal = t.actual = 1;
                    if (pugi::xml_node p = e.child("Tuplet")) {
                        auto f = tupletIds.find(p.text().as_int(-1));
                        if (f != tupletIds.end()) t.parent = f->second;
                    }
                    staff.tuplets.push_back(t);
                    tupletIds[e.attribute("id").as_int(0)] = int(staff.tuplets.size()) - 1;
                } else if (n == "Clef") {
                    it.kind = Item::Clef;
                    it.clef = clefName(e.child("subtype").text().as_int(0));
                    m.items.push_back(it);
                } else if (n == "KeySig") {
                    it.kind = Item::KeySig;
                    int sub = e.child("subtype").text().as_int(0);
                    int k = sub & 0xf;
                    if (k > 7) k -= 16;
                    it.key = e.child("accidental") ? e.child("accidental").text().as_int(0) : k;
                    if ((sub >> 24) & 1) w->add("custom key signature dropped");
                    m.items.push_back(it);
                } else if (n == "TimeSig") {
                    it.kind = Item::TimeSig;
                    it.sigN = e.child("nom1").text().as_int(0) + e.child("nom2").text().as_int(0) +
                              e.child("nom3").text().as_int(0) + e.child("nom4").text().as_int(0);
                    it.sigD = e.child("den").text().as_int(4);
                    if (e.child("sigN")) it.sigN = e.child("sigN").text().as_int(4);
                    if (e.child("sigD")) it.sigD = e.child("sigD").text().as_int(4);
                    unsigned sub = e.child("subtype").text().as_uint(0);
                    if (sub == 0x40000104) it.sigSym = 1;
                    if (sub == 0x40002084) it.sigSym = 2;
                    if (it.sigN < 1 || it.sigD < 1) it.sigN = it.sigD = 4;
                    if (it.tick == measureTick[mi]) m.items.push_back(it); // later ones are courtesy signatures
                } else if (n == "BarLine") {
                    it.kind = Item::BarLine;
                    m.items.push_back(it);
                } else if (n == "Lyrics") {
                    it.kind = Item::Other;
                    m.items.push_back(it); // attached to its chord below
                } else if (n == "Harmony" || n == "Dynamic" || n == "Tempo" || n == "Text" || n == "StaffText" ||
                           n == "RehearsalMark") {
                    it.kind = Item::Text;
                    m.items.push_back(it);
                } else if (n == "RepeatMeasure") {
                    w->add("measure repeats dropped");
                    it.kind = Item::Rest;
                    it.measureRest = true;
                    it.len = measureLen[mi];
                    m.items.push_back(it);
                    cur += it.len;
                } else if (n == "Marker" || n == "Jump") {
                    // copied onto the measure, as in newer files
                } else if (n == "HairPin" || n == "Ottava" || n == "Pedal" || n == "Trill" || n == "TextLine" || n == "Volta") {
                    w->add(n + " dropped");
                } else if (n == "Breath" || n == "Symbol" || n == "Image" || n == "FretDiagram" || n == "TremoloBar" ||
                           n == "InstrumentChange" || n == "StaffState") {
                    w->add(n + " dropped");
                }
                // measure properties, layout and beams are not kept
            }
            std::stable_sort(m.items.begin(), m.items.end(), [](const Item &a, const Item &b) {
                if (a.tick != b.tick) return a.tick < b.tick;
                return a.prio() < b.prio();
            });
            // measure-level lyrics go to their chord
            for (size_t i = 0; i < m.items.size(); ++i) {
                Item &ly = m.items[i];
                if (std::strcmp(ly.src.name(), "Lyrics") != 0) continue;
                for (Item &c : m.items)
                    if ((c.kind == Item::Chord || c.kind == Item::Rest) && !c.grace && c.tick == ly.tick && c.voice == ly.voice)
                        c.lyrics.push_back(ly.src);
            }
            m.items.erase(std::remove_if(m.items.begin(), m.items.end(),
                                         [](const Item &it) { return std::strcmp(it.src.name(), "Lyrics") == 0; }),
                          m.items.end());
            staff.measures.push_back(m);
            ++mi;
        }
    }

    // Clefs and keys of the staff's cleflist/keylist that no element shows
    void addListed(int s)
    {
        Staff114 &staff = staves[s];
        std::set<std::pair<int64_t, int64_t>> clefAt, keyAt;
        for (Measure114 &m : staff.measures)
            for (Item &it : m.items) {
                if (it.kind == Item::Clef) clefAt.insert({it.tick.n, it.tick.d});
                if (it.kind == Item::KeySig) keyAt.insert({it.tick.n, it.tick.d});
            }
        auto measureOf = [&](Frac t) {
            for (int i = int(staff.measures.size()) - 1; i >= 0; --i)
                if (measureTick[i] <= t) return i;
            return -1;
        };
        for (auto &[tick, clef] : staff.clefs) {
            Frac t = ticks(tick);
            if (t.zero()) {
                staff.defaultClef = clef;
                continue;
            }
            if (clefAt.count({t.n, t.d})) continue;
            int mi = measureOf(t);
            if (mi < 0) continue;
            Item it;
            it.kind = Item::Clef;
            it.tick = t;
            it.clef = clef;
            staff.measures[mi].items.insert(staff.measures[mi].items.begin(), it);
        }
        for (auto &[tick, key] : staff.keys) {
            Frac t = ticks(tick);
            if (keyAt.count({t.n, t.d})) continue;
            int mi = measureOf(t);
            if (mi < 0) continue;
            Item it;
            it.kind = Item::KeySig;
            it.tick = t;
            it.key = key;
            staff.measures[mi].items.insert(staff.measures[mi].items.begin(), it);
        }
        // a clef at the start of the first measure is the staff's clef
        if (!staff.measures.empty())
            for (Item &it : staff.measures[0].items)
                if (it.kind == Item::Clef && it.tick.zero()) staff.defaultClef = it.clef;
        for (Measure114 &m : staff.measures)
            std::stable_sort(m.items.begin(), m.items.end(), [](const Item &a, const Item &b) {
                if (a.tick != b.tick) return a.tick < b.tick;
                return a.prio() < b.prio();
            });
    }

    // Ties (to the next chord of the voice) and slurs (by number)
    void resolveSpanners()
    {
        struct Ref {
            int staff, measure, index;
        };
        auto item = [&](const Ref &r) -> Item & { return staves[r.staff].measures[r.measure].items[r.index]; };
        auto rel = [&](const Ref &from, const Ref &to) {
            Item::Rel l;
            l.measures = to.measure - from.measure;
            l.staves = to.staff - from.staff;
            l.voices = item(to).voice - item(from).voice;
            l.fractions = (item(to).tick - measureTick[to.measure]) - (item(from).tick - measureTick[from.measure]);
            return l;
        };
        std::map<int, Ref> slurStart, slurStop;
        for (int s = 0; s < int(staves.size()); ++s) {
            std::vector<Ref> voices[4];
            for (int mi = 0; mi < int(staves[s].measures.size()); ++mi) {
                std::vector<Item> &items = staves[s].measures[mi].items;
                for (int i = 0; i < int(items.size()); ++i) {
                    if (items[i].kind != Item::Chord && items[i].kind != Item::Rest) continue;
                    if (!items[i].grace) voices[items[i].voice].push_back({s, mi, i});
                    for (pugi::xml_node sl : items[i].src.children("Slur")) {
                        int id = sl.attribute("number").as_int(sl.attribute("id").as_int(0));
                        std::string type = sl.attribute("type").as_string();
                        if (type == "start") slurStart[id] = {s, mi, i};
                        else if (type == "stop") slurStop[id] = {s, mi, i};
                    }
                }
            }
            for (auto &list : voices)
                for (size_t k = 0; k < list.size(); ++k) {
                    Item &from = item(list[k]);
                    int ni = 0;
                    for (pugi::xml_node note : from.src.children("Note")) {
                        if (note.child("Tie")) {
                            bool done = false;
                            if (k + 1 < list.size() && item(list[k + 1]).kind == Item::Chord) {
                                int pitch = note.child("pitch").text().as_int(note.attribute("pitch").as_int(-1));
                                int nj = 0;
                                for (pugi::xml_node n2 : item(list[k + 1]).src.children("Note")) {
                                    if (n2.child("pitch").text().as_int(n2.attribute("pitch").as_int(-2)) == pitch && !done) {
                                        Item::Rel l = rel(list[k], list[k + 1]);
                                        l.note = ni;
                                        l.notes = nj - ni;
                                        from.ties.push_back(l);
                                        done = true;
                                    }
                                    ++nj;
                                }
                            }
                            if (!done) w->add("tie with an unknown end dropped");
                        }
                        ++ni;
                    }
                }
        }
        for (auto &[id, start] : slurStart) {
            auto stop = slurStop.find(id);
            if (stop == slurStop.end()) {
                w->add("slur with an unknown end dropped");
                continue;
            }
            item(start).slurs.push_back(rel(start, stop->second));
        }
    }

    static void addLocation(pugi::xml_node parent, const Item::Rel &l)
    {
        pugi::xml_node loc = parent.append_child("next").append_child("location");
        if (l.staves) loc.append_child("staves").text().set(l.staves);
        if (l.voices) loc.append_child("voices").text().set(l.voices);
        if (l.measures) loc.append_child("measures").text().set(l.measures);
        if (!l.fractions.zero()) loc.append_child("fractions").text().set(l.fractions.str().c_str());
        if (l.notes) loc.append_child("notes").text().set(l.notes);
    }

    void writeLyrics(pugi::xml_node chord, const pugi::xml_node &src)
    {
        pugi::xml_node l = chord.append_child("Lyrics");
        if (src.child("no")) l.append_child("no").text().set(src.child("no").text().as_int(0));
        if (src.child("syllabic")) l.append_child("syllabic").text().set(src.child("syllabic").text().as_string());
        if (src.child("ticks")) l.append_child("ticks").text().set(src.child("ticks").text().as_int(0));
        else if (src.child("endTick")) l.append_child("ticks").text().set(1);
        setText(l, text114(src));
    }

    void writeChordRest(pugi::xml_node voice, const Item &it)
    {
        const pugi::xml_node &e = it.src;
        // fermatas were articulations
        for (pugi::xml_node a : e.children())
            if ((std::strcmp(a.name(), "Articulation") == 0 || std::strcmp(a.name(), "Attribute") == 0) &&
                std::string(a.child("subtype").text().as_string()).find("fermata") != std::string::npos) {
                // ufermata, dfermata, ushortfermata...
                bool below = a.child("subtype").text().as_string()[0] == 'd';
                voice.append_child("Fermata").append_child("subtype").text().set(below ? "fermataBelow" : "fermataAbove");
            }
        pugi::xml_node c = voice.append_child(it.kind == Item::Chord ? "Chord" : "Rest");
        if (e.child("visible") && !e.child("visible").text().as_bool()) c.append_child("visible").text().set(0);
        for (pugi::xml_node g : e.children()) {
            std::string gn = g.name();
            if (gn == "appoggiatura" || gn == "acciaccatura" || gn.rfind("grace", 0) == 0) c.append_child(gn.c_str());
        }
        if (e.child("BeamMode")) c.append_child("BeamMode").text().set(e.child("BeamMode").text().as_string());
        if (it.measureRest) {
            c.append_child("durationType").text().set("measure");
            c.append_child("duration").text().set(curMeasureLen.str().c_str());
        } else {
            if (int dots = e.child("dots").text().as_int(0)) c.append_child("dots").text().set(dots);
            c.append_child("durationType").text().set(e.child("durationType").text().as_string());
            if (it.halved) {
                Frac len = withDots(typeLen(e.child("durationType").text().as_string()), e.child("dots").text().as_int(0));
                c.append_child("duration").text().set((len * Frac(1, 2)).str().c_str());
            }
        }
        for (pugi::xml_node l : e.children("Lyrics")) writeLyrics(c, l);
        for (const pugi::xml_node &l : it.lyrics) writeLyrics(c, l);
        for (pugi::xml_node a : e.children()) {
            if (std::strcmp(a.name(), "Articulation") != 0 && std::strcmp(a.name(), "Attribute") != 0) continue;
            std::string sub = a.child("subtype").text().as_string();
            if (sub.find("fermata") != std::string::npos) continue;
            c.append_child("Articulation").append_child("subtype").text().set(sub.c_str());
        }
        for (const Item::Rel &l : it.slurs) {
            pugi::xml_node sp = c.append_child("Spanner");
            sp.append_attribute("type") = "Slur";
            sp.append_child("Slur");
            addLocation(sp, l);
        }
        if (it.tremolo) c.append_child("TremoloTwoChord");
        else if (e.child("Tremolo")) c.append_child("TremoloSingleChord");
        if (e.child("Arpeggio")) c.append_child("Arpeggio");
        if (e.child("Glissando")) c.append_child("Glissando");
        int ni = 0;
        for (pugi::xml_node n : e.children("Note")) {
            pugi::xml_node o = c.append_child("Note");
            o.append_child("pitch").text().set(n.child("pitch").text().as_int(n.attribute("pitch").as_int(60)));
            if (n.child("tpc") || n.attribute("tpc")) o.append_child("tpc").text().set(n.child("tpc").text().as_int(n.attribute("tpc").as_int(0)));
            // user accidentals (the others are not written)
            int alter = -100;
            bool bracket = false;
            if (pugi::xml_node a = n.child("Accidental")) {
                std::string sub = a.child("subtype").text().as_string();
                bracket = a.child("bracket").text().as_int(0) != 0;
                char *end = nullptr;
                long k = std::strtol(sub.c_str(), &end, 10);
                if (!sub.empty() && end && *end == 0) {
                    if (k & 0x8000) bracket = true;
                    k &= 0xfff;
                    if (k >= 6 && k <= 10) bracket = true, k -= 5;
                    if (k >= 11 && k <= 15) k -= 10;
                    static const int alters[] = {-100, 1, -1, 2, -2, 0};
                    alter = k >= 0 && k <= 5 ? alters[k] : -100;
                    if (k > 15) w->add("microtonal accidental dropped");
                } else {
                    if (sub == "sharp") alter = 1;
                    else if (sub == "flat") alter = -1;
                    else if (sub == "double sharp") alter = 2;
                    else if (sub == "double flat") alter = -2;
                    else if (sub == "natural") alter = 0;
                    else if (!sub.empty()) w->add("microtonal accidental dropped");
                }
            } else if (pugi::xml_node u = n.child("userAccidental")) {
                int k = u.text().as_int(0);
                bracket = k & 0x8000;
                k &= 0xfff;
                static const int alters[] = {-100, 1, -1, 2, -2, 0};
                alter = k >= 0 && k <= 5 ? alters[k] : -100;
                if (k > 5) w->add("microtonal accidental dropped");
            }
            if (alter != -100) {
                static const char *names[] = {"accidentalDoubleFlat", "accidentalFlat", "accidentalNatural", "accidentalSharp",
                                              "accidentalDoubleSharp"};
                pugi::xml_node a = o.append_child("Accidental");
                a.append_child("subtype").text().set(names[alter + 2]);
                if (bracket) a.append_child("bracket").text().set(1);
            }
            for (const Item::Rel &l : it.ties)
                if (l.note == ni) {
                    pugi::xml_node sp = o.append_child("Spanner");
                    sp.append_attribute("type") = "Tie";
                    sp.append_child("Tie");
                    addLocation(sp, l);
                }
            ++ni;
        }
    }

    Frac curMeasureLen;

    void writeText(pugi::xml_node voice, const Item &it)
    {
        const pugi::xml_node &e = it.src;
        std::string n = e.name();
        std::string sub = e.child("subtype").text().as_string();
        if (n == "Harmony") {
            pugi::xml_node h = voice.append_child("Harmony");
            if (e.child("root")) h.append_child("root").text().set(e.child("root").text().as_int(14));
            std::string name;
            if (e.child("name")) {
                name = e.child("name").text().as_string();
            } else if (e.child("extension")) {
                int id = e.child("extension").text().as_int(0);
                bool found = false;
                for (auto &[k, v] : chordNames)
                    if (k == id) {
                        name = v;
                        found = true;
                    }
                if (!found) w->add("unknown chord symbol " + std::to_string(id));
            }
            if (!name.empty()) h.append_child("name").text().set(name.c_str());
            if (e.child("base")) h.append_child("base").text().set(e.child("base").text().as_int(14));
            if (!e.child("root")) {
                // a chord symbol typed as text, accidentals as in "F#m7"
                std::string text = text114(e);
                for (auto [sym, ascii] : {std::pair{"\xEE\x84\x8C", "#"}, std::pair{"\xEE\x84\x8D", "b"}})
                    for (size_t p; (p = text.find(sym)) != std::string::npos;) text.replace(p, 3, ascii);
                setText(h, text);
            }
        } else if (n == "Dynamic") {
            pugi::xml_node d = voice.append_child("Dynamic");
            if (!sub.empty() && sub != "other-dynamics" && !std::isdigit((unsigned char)sub[0])) d.append_child("subtype").text().set(sub.c_str());
            else setText(d, text114(e));
        } else if (n == "Tempo") {
            pugi::xml_node t = voice.append_child("Tempo");
            t.append_child("tempo").text().set(e.child("tempo").text().as_string());
            setText(t, text114(e));
        } else {
            if (sub == "MeasureNumber" || sub == "Title" || sub == "Subtitle" || sub == "Composer" || sub == "Poet" ||
                sub == "Lyricist")
                return;
            std::string text = text114(e);
            if (text.empty()) return;
            setText(voice.append_child(sub == "RehearsalMark" || n == "RehearsalMark" ? "RehearsalMark" : "StaffText"), text);
        }
    }

    void writeVoice(pugi::xml_node voice, const std::vector<const Item *> &items, Frac measureStart)
    {
        Frac pos, end;
        std::vector<int> open; // tuplets
        auto moveTo = [&](Frac t) {
            if (t == pos) return;
            voice.append_child("location").append_child("fractions").text().set((t - pos).str().c_str());
            if (t > end) end = t;
            pos = t < Frac(0) ? Frac(0) : t;
        };
        for (const Item *it : items) {
            Frac t = it->tick - measureStart;
            bool cr = it->kind == Item::Chord || it->kind == Item::Rest;
            if (cr) {
                if (t < end) {
                    w->add("overlapping notes in a voice dropped");
                    continue;
                }
                size_t k = 0;
                while (k < open.size() && k < it->tuplets.size() && open[k] == it->tuplets[k]) ++k;
                while (open.size() > k) {
                    voice.append_child("endTuplet");
                    open.pop_back();
                }
                moveTo(t);
                for (size_t i = k; i < it->tuplets.size(); ++i) {
                    const Tuplet114 &tu = staves[curStaff].tuplets[it->tuplets[i]];
                    pugi::xml_node tn = voice.append_child("Tuplet");
                    tn.append_child("normalNotes").text().set(tu.normal);
                    tn.append_child("actualNotes").text().set(tu.actual);
                    open.push_back(it->tuplets[i]);
                }
                writeChordRest(voice, *it);
                pos += it->len;
                end = pos;
                continue;
            }
            moveTo(t);
            switch (it->kind) {
            case Item::Clef: voice.append_child("Clef").append_child("concertClefType").text().set(it->clef.c_str()); break;
            case Item::KeySig: voice.append_child("KeySig").append_child("accidental").text().set(it->key); break;
            case Item::TimeSig: {
                pugi::xml_node ts = voice.append_child("TimeSig");
                if (it->sigSym) ts.append_child("subtype").text().set(it->sigSym);
                ts.append_child("sigN").text().set(it->sigN);
                ts.append_child("sigD").text().set(it->sigD);
                break;
            }
            case Item::BarLine: {
                pugi::xml_node b = voice.append_child("BarLine");
                b.append_child("subtype").text().set(barLineName(it->src.child("subtype").text().as_int(0)));
                if (it->src.child("visible") && !it->src.child("visible").text().as_bool()) b.append_child("visible").text().set(0);
                break;
            }
            case Item::Text: writeText(voice, *it); break;
            default: break;
            }
        }
        while (!open.empty()) {
            voice.append_child("endTuplet");
            open.pop_back();
        }
    }
    int curStaff = 0;

    void writeStaff(pugi::xml_node score, int s)
    {
        Staff114 &staff = staves[s];
        pugi::xml_node st = score.append_child("Staff");
        st.append_attribute("id") = s + 1;
        for (const pugi::xml_node &box : staff.boxes) {
            pugi::xml_node b = st.append_child(box.name());
            for (const pugi::xpath_node &xn : box.select_nodes(".//Text")) {
                pugi::xml_node t = xn.node();
                std::string sub = t.child("subtype").text().as_string();
                int style = t.child("style").text().as_int(0);
                if (style == 2) sub = "Title";
                if (style == 3) sub = "Subtitle";
                if (style == 4) sub = "Composer";
                if (style == 5) sub = "Lyricist";
                if (sub.empty()) continue;
                pugi::xml_node o = b.append_child("Text");
                o.append_child("style").text().set(sub.c_str());
                setText(o, text114(t));
            }
        }
        curStaff = s;
        Meter meter;
        bool haveMeter = false;
        for (int mi = 0; mi < int(staff.measures.size()); ++mi) {
            const Measure114 &m = staff.measures[mi];
            pugi::xml_node mo = st.append_child("Measure");
            curMeasureLen = measureLen[mi];
            // the displayed meter; the length comes from the siglist
            for (const Item &it : m.items)
                if (it.kind == Item::TimeSig) {
                    meter.count = it.sigN;
                    meter.unit = it.sigD;
                    haveMeter = true;
                }
            if (!haveMeter) {
                auto sig = sigs.find(0);
                if (sig != sigs.end()) meter = sig->second.second;
                haveMeter = true;
            }
            if (meter.len() != measureLen[mi]) mo.append_attribute("len") = measureLen[mi].str().c_str();
            if (m.src.child("irregular")) mo.append_child("irregular").text().set(1);
            if (m.src.child("startRepeat")) mo.append_child("startRepeat");
            if (m.src.child("endRepeat")) mo.append_child("endRepeat").text().set(m.src.child("endRepeat").text().as_int(2));
            for (pugi::xml_node e : m.src.children())
                if (std::string(e.name()) == "Marker" || std::string(e.name()) == "Jump") mo.append_copy(e);
            int last = 0;
            for (const Item &it : m.items) last = std::max(last, it.voice);
            for (int v = 0; v <= last; ++v) {
                std::vector<const Item *> items;
                for (const Item &it : m.items)
                    if (it.voice == v) items.push_back(&it);
                writeVoice(mo.append_child("voice"), items, measureTick[mi]);
            }
        }
    }

    bool run(std::string *error)
    {
        division = root.child("Division").text().as_int(480);
        if (division <= 0) division = 480;
        readSigList();
        pugi::xml_node ms = out->append_child("museScore");
        ms.append_attribute("version") = "1.14";
        pugi::xml_node score = ms.append_child("Score");
        auto meta = [&](const char *name, const std::string &value) {
            if (value.empty()) return;
            pugi::xml_node t = score.append_child("metaTag");
            t.append_attribute("name") = name;
            t.text().set(value.c_str());
        };
        for (pugi::xml_node t : root.children("metaTag")) meta(t.attribute("name").as_string(), t.text().as_string());
        meta("workTitle", root.child("work-title").text().as_string());
        // Parts
        int n = 0;
        for (pugi::xml_node part : root.children("Part")) {
            pugi::xml_node po = score.append_child("Part");
            pugi::xml_node ins = part.child("Instrument");
            bool drums = ins.child("useDrumset").text().as_int(0) != 0;
            std::vector<pugi::xml_node> outStaves;
            for (pugi::xml_node st : part.children("Staff")) {
                Staff114 staff;
                for (pugi::xml_node c : st.child("cleflist").children("clef"))
                    staff.clefs[c.attribute("tick").as_int(0)] = clefName(c.attribute("idx").as_int(0));
                for (pugi::xml_node k : st.child("keylist").children("key"))
                    staff.keys[k.attribute("tick").as_int(0)] = k.attribute("custom") ? 0 : k.attribute("idx").as_int(0);
                staves.push_back(staff);
                pugi::xml_node so = po.append_child("Staff");
                so.append_attribute("id") = ++n;
                pugi::xml_node type = so.append_child("StaffType");
                type.append_attribute("group") = drums ? "percussion" : "pitched";
                type.append_child("lines").text().set(st.child("lines").text().as_int(5));
                for (pugi::xml_node b : st.children("bracket")) {
                    pugi::xml_node bo = so.append_child("bracket");
                    bo.append_attribute("type") = b.attribute("type").as_int(-1);
                    bo.append_attribute("span") = b.attribute("span").as_int(0);
                }
                if (st.child("barLineSpan")) so.append_child("barLineSpan").text().set(st.child("barLineSpan").text().as_int(1));
                outStaves.push_back(so);
            }
            pugi::xml_node io = po.append_child("Instrument");
            // the part's name as shown on the score; MuseScore 1 doesn't show the trackName
            std::string longName = text114(part.child("name")), shortName = text114(part.child("shortName"));
            if (!longName.empty()) io.append_child("longName").text().set(longName.c_str());
            if (!shortName.empty()) io.append_child("shortName").text().set(shortName.c_str());
            if (ins.child("transposeChromatic")) io.append_child("transposeChromatic").text().set(ins.child("transposeChromatic").text().as_int(0));
            partStaves.push_back(outStaves);
        }
        if (staves.empty()) {
            *error = "MuseScore file without parts";
            return false;
        }
        for (pugi::xml_node st : root.children("Staff")) {
            int s = st.attribute("id").as_int(1) - 1;
            if (s < 0 || s >= int(staves.size())) {
                w->add("staff without a part");
                continue;
            }
            if (s > 0 && measureTick.empty()) {
                *error = "MuseScore file without the first staff";
                return false;
            }
            readStaff(st, s);
        }
        for (int s = 0; s < int(staves.size()); ++s) addListed(s);
        // the staves' first clefs
        int k = 0;
        for (auto &list : partStaves)
            for (pugi::xml_node so : list) {
                so.insert_child_after("defaultClef", so.child("StaffType")).text().set(staves[k].defaultClef.c_str());
                ++k;
            }
        resolveSpanners();
        for (int s = 0; s < int(staves.size()); ++s) writeStaff(score, s);
        return true;
    }
    std::vector<std::vector<pugi::xml_node>> partStaves;
};

} // namespace

bool upgradeMscx114(const pugi::xml_node &root, pugi::xml_document *out, Warnings *w, std::string *error)
{
    Upgrader u{root, out, w};
    return u.run(error);
}

} // namespace mscz
