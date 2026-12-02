// MuseScore .mscx -> Score
#include "internal.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <tuple>

namespace mscz {

namespace {

std::string txt(const pugi::xml_node &n, const char *name) { return n.child(name).text().as_string(); }

Frac parseFrac(const std::string &s)
{
    size_t slash = s.find('/');
    if (slash == std::string::npos) return Frac(std::atoll(s.c_str()));
    int64_t d = std::atoll(s.c_str() + slash + 1);
    return d ? Frac(std::atoll(s.c_str()), d) : Frac(0);
}

int durFromType(const std::string &t, bool *ok)
{
    *ok = true;
    if (t == "long") return -1;
    if (t == "breve") return 0;
    if (t == "whole") return 1;
    if (t == "half") return 2;
    if (t == "quarter") return 4;
    if (t == "eighth") return 8;
    if (t == "16th") return 16;
    if (t == "32nd") return 32;
    if (t == "64th") return 64;
    if (t == "128th") return 128;
    *ok = false;
    if (t == "256th" || t == "512th" || t == "1024th") return 128;
    return 4;
}

// Text of a MuseScore rich text element, with music symbols as characters
void richText(const pugi::xml_node &n, std::string *out)
{
    for (pugi::xml_node c : n.children()) {
        if (c.type() == pugi::node_pcdata || c.type() == pugi::node_cdata) {
            *out += c.value();
        } else if (c.type() == pugi::node_element) {
            std::string name = c.name();
            if (name == "sym") {
                std::string s = c.text().as_string();
                if (s.rfind("dynamic", 0) == 0) {
                    static const std::pair<const char *, char> dyn[] = {
                        {"dynamicPiano", 'p'}, {"dynamicMezzo", 'm'}, {"dynamicForte", 'f'}, {"dynamicRinforzando", 'r'},
                        {"dynamicSforzando", 's'}, {"dynamicZ", 'z'}, {"dynamicNiente", 'n'}};
                    for (auto &[k, v] : dyn)
                        if (s == k) *out += v;
                } else if (s.rfind("metNoteQuarter", 0) == 0)
                    *out += "\xE2\x99\xA9";
                else if (s.rfind("metNote8th", 0) == 0)
                    *out += "\xE2\x99\xAA";
                else if (s.rfind("metNoteHalf", 0) == 0)
                    *out += "\xF0\x9D\x85\x9E";
                else if (s == "metNoteWhole")
                    *out += "\xF0\x9D\x85\x9D";
                else if (s == "metAugmentationDot")
                    *out += ".";
                else if (s == "space")
                    *out += " ";
                else if (s == "accidentalSharp")
                    *out += "\xE2\x99\xAF";
                else if (s == "accidentalFlat")
                    *out += "\xE2\x99\xAD";
                else if (s == "accidentalNatural")
                    *out += "\xE2\x99\xAE";
            } else {
                richText(c, out);
            }
        }
    }
}

std::string textOf(const pugi::xml_node &parent)
{
    std::string s;
    richText(parent.child("text"), &s);
    return s;
}

std::string tpcName(int tpc)
{
    if (tpc < -1 || tpc > 33) return "";
    static const char names[] = "FCGDAEB";
    int idx = (tpc + 1) % 7;
    int alter = (tpc + 1) / 7 - 2;
    std::string s(1, names[idx]);
    for (int i = 0; i < alter; ++i) s += '#';
    for (int i = 0; i > alter; --i) s += 'b';
    return s;
}

Clef clefFromType(const std::string &t, Warnings *w)
{
    Clef c;
    if (t.empty()) return c;
    if (t == "PERC" || t == "PERC2") {
        c.shape = 'P';
        return c;
    }
    if (t.rfind("TAB", 0) == 0) {
        c.shape = 'T';
        c.line = 5;
        return c;
    }
    c.shape = t[0];
    if (c.shape == 'G') c.line = 2;
    else if (c.shape == 'F') c.line = 4;
    else if (c.shape == 'C') c.line = 3;
    else {
        w->add("unsupported clef " + t + ", using treble");
        c.shape = 'G';
        c.line = 2;
        return c;
    }
    std::string rest = t.substr(1);
    if (rest == "1" || rest == "2" || rest == "3" || rest == "4" || rest == "5") c.line = rest[0] - '0';
    else if (rest == "8vb" || rest == "8vbo" || rest == "8vbp" || rest == "8vbc") c.dis = 8;
    else if (rest == "8va") c.dis = 8, c.disAbove = true;
    else if (rest == "15mb") c.dis = 15;
    else if (rest == "15ma") c.dis = 15, c.disAbove = true;
    else if (rest == "4_8VB") c.line = 4, c.dis = 8;
    else if (!rest.empty()) w->add("clef " + t + " approximated");
    return c;
}

std::string articFromSubtype(const std::string &s)
{
    auto starts = [&](const char *p) { return s.rfind(p, 0) == 0; };
    if (starts("articTenutoStaccato")) return "ten-stacc";
    if (starts("articAccentStaccato")) return "acc-stacc";
    if (starts("articMarcatoStaccato")) return "marc-stacc";
    if (starts("articStaccatissimoStroke") || starts("articStaccatissimoWedge")) return "spicc";
    if (starts("articStaccatissimo")) return "stacciss";
    if (starts("articStaccato")) return "stacc";
    if (starts("articAccent")) return "acc";
    if (starts("articTenuto")) return "ten";
    if (starts("articMarcato")) return "marc";
    if (starts("articSoftAccent")) return "acc-soft";
    if (s == "stringsDownBow") return "dnbow";
    if (s == "stringsUpBow") return "upbow";
    if (s == "stringsHarmonic") return "harm";
    if (starts("pluckedSnapPizzicato")) return "snap";
    if (s == "brassMuteClosed") return "stop";
    if (s == "brassMuteOpen") return "open";
    // MuseScore 3 names
    if (s == "staccato") return "stacc";
    if (s == "sforzato" || s == "accent") return "acc";
    if (s == "tenuto") return "ten";
    if (s == "umarcato" || s == "dmarcato" || s == "marcato") return "marc";
    if (s == "staccatissimo") return "stacciss";
    return "";
}

struct Target {
    int measure, staff, voice;
    Frac onset;
    int note;
    bool operator<(const Target &o) const
    {
        return std::tie(measure, staff, voice, onset.n, onset.d, note) < std::tie(o.measure, o.staff, o.voice, o.onset.n, o.onset.d, o.note);
    }
};

struct Reader {
    Score *score;
    Warnings *w;
    int idCounter = 0;
    std::string newId(const char *p) { return std::string(p) + std::to_string(++idCounter); }

    struct StaffInfo {
        Clef clef;
        int lines = 5;
        std::string label, abbr;
        std::vector<std::string> strings; // tablature, from the top
    };
    std::vector<StaffInfo> staves;

    // Positions of notes and chords, to resolve spanners
    std::map<Target, std::string> noteAt, chordAt;
    struct PendingTie {
        std::string from;
        Target to;
    };
    std::vector<PendingTie> ties;
    struct PendingSlur {
        std::string from;
        int measure, staff, layer;
        Target to;
    };
    std::vector<PendingSlur> slurs;
    std::map<std::string, std::string> oldTies; // MuseScore 3 id -> start note id

    // Where MuseScore's measure tick counter is
    std::vector<Frac> measureLen;
    std::vector<int> measureKey;
    std::vector<Meter> measureMeter;

    void readParts(const pugi::xml_node &sc)
    {
        for (pugi::xml_node part : sc.children("Part")) {
            int first = int(staves.size());
            pugi::xml_node ins = part.child("Instrument");
            std::string longName, shortName;
            // (newer files: in <InstrumentLabel>)
            pugi::xml_node names = ins.child("InstrumentLabel") ? ins.child("InstrumentLabel") : ins;
            richText(names.child("longName"), &longName);
            richText(names.child("shortName"), &shortName);
            int k = 0;
            bool hasBrace = false;
            for (pugi::xml_node st : part.children("Staff")) {
                StaffInfo info;
                pugi::xml_node type = st.child("StaffType");
                if (type.child("lines")) info.lines = type.child("lines").text().as_int(5);
                std::string group = type.attribute("group").as_string();
                if (group == "percussion") info.clef = clefFromType("PERC", w);
                if (group == "tablature") {
                    info.clef = clefFromType("TAB", w);
                    // Its strings, from the lowest
                    for (pugi::xml_node string : ins.child("StringData").children("string"))
                        info.strings.insert(info.strings.begin(), midiName(string.text().as_int()));
                }
                std::string dc = txt(st, "defaultClef");
                if (dc.empty()) dc = txt(st, "defaultConcertClef");
                for (pugi::xml_node c : ins.children("clef"))
                    if (c.attribute("staff").as_int(1) == k + 1) dc = c.text().as_string();
                for (pugi::xml_node c : ins.children("concertClef"))
                    if (c.attribute("staff").as_int(1) == k + 1) dc = c.text().as_string();
                if (!dc.empty()) info.clef = clefFromType(dc, w);
                if (k == 0) {
                    info.label = longName;
                    info.abbr = shortName;
                }
                int n = int(staves.size()) + 1;
                for (pugi::xml_node b : st.children("bracket")) {
                    int t = b.attribute("type").as_int(-1);
                    int span = b.attribute("span").as_int(0);
                    if (t < 0 || span < 1) continue;
                    Group g;
                    g.symbol = t == 1 ? "brace" : t == 0 ? "bracket" : t == 2 ? "bracketsq" : "line";
                    if (t == 1) hasBrace = true;
                    for (int i = 0; i < span; ++i) g.staves.push_back(n + i);
                    g.barThru = st.child("barLineSpan").text().as_int(0) != 0;
                    score->groups.push_back(g);
                }
                staves.push_back(info);
                ++k;
            }
            if (k > 1 && !hasBrace) {
                Group g;
                g.symbol = "brace";
                g.barThru = true;
                for (int i = 0; i < k; ++i) g.staves.push_back(first + i + 1);
                score->groups.push_back(g);
            }
            if (txt(part, "transposeChromatic") != "" || ins.child("transposeChromatic"))
                if (ins.child("transposeChromatic").text().as_int(0) != 0)
                    w->add("transposing instrument read at concert pitch");
        }
    }

    // One pass per staff; measures are created by the first staff
    void readStaff(const pugi::xml_node &st, int s)
    {
        int mi = 0;
        Meter meter = score->meter;
        int key = score->key;
        for (pugi::xml_node mn : st.children()) {
            std::string name = mn.name();
            if (name == "VBox" || name == "HBox" || name == "TBox" || name == "FBox") {
                if (s == 0) readBox(mn);
                continue;
            }
            if (name != "Measure") continue;
            if (mn.child("multiMeasureRest")) continue; // MuseScore 3's generated multimeasure rests
            if (mi >= int(score->measures.size())) {
                Measure m;
                score->measures.push_back(m);
                measureLen.push_back(Frac(0));
                measureKey.push_back(key);
                measureMeter.push_back(meter);
            }
            Measure &m = score->measures[mi];
            StaffMeasure sm;
            sm.n = s + 1;
            if (s == 0) {
                if (mn.child("startRepeat")) m.left = "rptstart";
                if (mn.child("endRepeat")) m.right = "rptend";
                if (mn.child("irregular").text().as_int(0)) m.irregular = true;
                if (mn.attribute("len")) m.metcon = false;
                // Stage directions: markers (segno, coda…) and jumps (D.S. al Coda…)
                for (pugi::xml_node e : mn.children()) {
                    const std::string tag = e.name();
                    std::string mark;
                    if (tag == "Marker") {
                        const std::string label = e.child("markerType") ? txt(e, "markerType") : txt(e, "label");
                        mark = label == "segno" || label == "varsegno" ? "segno"
                            : label == "codab" || label == "varcoda" || label == "codetta" ? "coda"
                            : label == "coda" || label == "codasym" ? "toCoda" : label == "fine" ? "fine" : "";
                    } else if (tag == "Jump") {
                        const std::string to = txt(e, "jumpTo"), until = txt(e, "playUntil");
                        const char *after = until == "fine" ? "Fine" : until == "coda" ? "Coda" : "";
                        mark = to == "start" ? std::string("dc") + after : to == "segno" ? std::string("ds") + after : "";
                    } else {
                        continue;
                    }
                    if (mark.empty()) {
                        w->add(tag + " " + txt(e, "label") + " dropped");
                        continue;
                    }
                    Control c;
                    c.kind = Control::Mark;
                    c.mark = mark;
                    c.text = markText(mark);
                    c.staff = 1;
                    c.place = 'a';
                    c.pos = markAtEnd(mark) ? Frac(-1) : Frac(0); // the end, once the measure's length is known
                    m.controls.push_back(c);
                }
            }
            // MuseScore 2 has no <voice>: the measure holds the first voice,
            // the others after <track> elements
            std::vector<pugi::xml_node> voices;
            for (pugi::xml_node vn : mn.children("voice")) voices.push_back(vn);
            if (voices.empty()) voices.push_back(mn);
            // Meter at the start of this measure (TimeSig at tick 0 of any voice)
            for (pugi::xml_node v : voices)
                for (pugi::xml_node e : v.children()) {
                    std::string n = e.name();
                    if (n == "TimeSig") {
                        Meter mt;
                        mt.count = e.child("sigN").text().as_int(4);
                        mt.unit = e.child("sigD").text().as_int(4);
                        int sub = e.child("subtype").text().as_int(0);
                        if (sub == 1) mt.sym = "common";
                        if (sub == 2) mt.sym = "cut";
                        if (mi == 0 && s == 0) score->meter = mt;
                        else if (s == 0 && mt != meter) m.meter = mt;
                        meter = mt;
                        break;
                    }
                    if (n == "Chord" || n == "Rest" || n == "location") break;
                }
            Frac len = meter.len();
            if (mn.attribute("len")) len = parseFrac(mn.attribute("len").as_string());
            if (s == 0) {
                measureLen[mi] = len;
                measureMeter[mi] = meter;
                m.len = len;
            }
            int v = 0;
            for (pugi::xml_node vn : voices) {
                Layer layer;
                layer.n = v + 1;
                readVoice(vn, mi, s, v, &layer, &key, len);
                if (s == 0 && v == 0) measureKey[mi] = key;
                bool useful = false;
                for (const Event &e : layer.events)
                    if (e.kind != Event::Space && !(e.kind == Event::MRest && !e.visible)) useful = true;
                if (useful || v == 0) sm.layers.push_back(layer);
                ++v;
            }
            if (sm.layers.empty()) {
                Layer l;
                Event e;
                e.kind = Event::MRest;
                e.id = newId("r");
                l.events.push_back(e);
                sm.layers.push_back(l);
            }
            m.staves.push_back(sm);
            ++mi;
        }
    }

    void readBox(const pugi::xml_node &box)
    {
        for (pugi::xml_node t : box.children("Text")) {
            std::string style = txt(t, "style");
            std::string value = textOf(t);
            if ((style == "title" || style == "Title") && score->title.empty()) score->title = value;
            if ((style == "subtitle" || style == "Subtitle") && score->subtitle.empty()) score->subtitle = value;
            if ((style == "composer" || style == "Composer") && score->composer.empty()) score->composer = value;
            if ((style == "lyricist" || style == "Lyricist" || style == "poet" || style == "Poet") && score->lyricist.empty())
                score->lyricist = value;
        }
    }

    void addSpace(Layer *layer, Frac len)
    {
        while (len > Frac(0)) {
            Frac piece;
            int dur = 0;
            for (int d : {1, 2, 4, 8, 16, 32, 64, 128})
                if (Frac(1, d) <= len) {
                    piece = Frac(1, d);
                    dur = d;
                    break;
                }
            if (!dur) {
                w->add("gap shorter than a 128th dropped");
                return;
            }
            Event e;
            e.kind = Event::Space;
            e.id = newId("s");
            e.dur = dur;
            layer->events.push_back(e);
            len -= piece;
        }
    }

    Target target(const pugi::xml_node &location, int mi, int s, int v, const Frac &tick, int note)
    {
        Target t{mi, s, v, tick, note};
        t.staff += location.child("staves").text().as_int(0);
        t.voice += location.child("voices").text().as_int(0);
        t.measure += location.child("measures").text().as_int(0);
        if (location.child("fractions")) t.onset = tick + parseFrac(location.child("fractions").text().as_string());
        t.note += location.child("notes").text().as_int(0);
        return t;
    }

    void readVoice(const pugi::xml_node &vn, int mi, int s, int v, Layer *layer, int *key, const Frac &measureLength)
    {
        Measure &m = score->measures[mi];
        Frac tick, end; // position, end of the content
        std::vector<int> tuplets;
        char fermata = 0;
        for (pugi::xml_node e : vn.children()) {
            std::string name = e.name();
            if (name == "track") {
                if (e.text().as_int(0) % 4 != 0) {
                    w->add("MuseScore 2 voices 2-4 dropped");
                    break;
                }
            } else if (name == "tick" || name == "Measure" || name == "voice" || name == "startRepeat" || name == "endRepeat" ||
                       name == "irregular" || name == "stretch" || name == "LayoutBreak" || name == "vspacer" ||
                       name == "vspacerDown" || name == "vspacerUp" || name == "noOffset" || name == "breakMultiMeasureRest" ||
                       name == "Marker" || name == "Jump") {
                // measure properties (seen when reading MuseScore 2 measures as voices)
            } else if (name == "location") {
                // Moves the position; forward past the content leaves a gap.
                // Backward moves place annotations (e.g. chord symbols over a
                // measure rest)
                Frac f = parseFrac(e.child("fractions").text().as_string());
                Frac to = tick + f;
                if (to > end) {
                    addSpace(layer, to - end);
                    end = to;
                }
                tick = to < Frac(0) ? Frac(0) : to;
            } else if (name == "Chord" || name == "Rest" || name == "MeasureRepeat") {
                if (tick < end) {
                    w->add("overlapping notes in a voice dropped");
                    continue;
                }
                Event ev;
                ev.kind = name == "Chord" ? Event::Chord : Event::Rest;
                ev.id = newId(name == "Chord" ? "c" : "r");
                std::string dt = txt(e, "durationType");
                bool ok = true;
                if (dt == "measure" || name == "MeasureRepeat") {
                    ev.kind = Event::MRest;
                    ev.repeat = name == "MeasureRepeat";
                    if (ev.repeat && e.child("subtype").text().as_int(1) != 1) w->add("repeats of several measures read as one");
                } else {
                    ev.dur = durFromType(dt, &ok);
                    if (!ok) w->add("unsupported duration " + dt);
                }
                ev.dots = e.child("dots").text().as_int(0);
                ev.tuplets = tuplets;
                if (e.child("visible") && !e.child("visible").text().as_bool()) {
                    ev.visible = false;
                    if (ev.kind == Event::Rest) ev.kind = Event::Space;
                }
                if (fermata) {
                    ev.fermata = fermata;
                    fermata = 0;
                }
                for (pugi::xml_node c : e.children()) {
                    std::string cn = c.name();
                    if (cn == "acciaccatura") ev.grace = 'u';
                    else if (cn == "appoggiatura" || cn.rfind("grace", 0) == 0) ev.grace = 'a';
                    else if (cn == "Lyrics") {
                        Lyric l;
                        l.verse = c.child("no").text().as_int(0) + 1;
                        std::string syl = txt(c, "syllabic");
                        if (syl == "begin") l.wordpos = 'i';
                        else if (syl == "middle") l.wordpos = 'm';
                        else if (syl == "end") l.wordpos = 't';
                        l.text = textOf(c);
                        std::string ticks = txt(c, "ticks_f");
                        if (!ticks.empty()) l.extender = parseFrac(ticks) > Frac(0);
                        else if (c.child("ticks")) l.extender = c.child("ticks").text().as_int(0) > 0;
                        ev.lyrics.push_back(l);
                    } else if (cn == "Articulation") {
                        std::string a = articFromSubtype(txt(c, "subtype"));
                        if (a.empty()) w->add("articulation " + txt(c, "subtype") + " dropped");
                        else ev.artics.push_back(a);
                    } else if (cn == "Spanner") {
                        std::string type = c.attribute("type").as_string();
                        if (type == "Slur") {
                            if (pugi::xml_node next = c.child("next"))
                                slurs.push_back({ev.id, mi, s, v, target(next.child("location"), mi, s, v, tick, 0)});
                        } else {
                            w->add(type + " dropped");
                        }
                    } else if (cn == "BeamMode") {
                        std::string bm = c.text().as_string();
                        if (bm == "no") ev.beamBreak = true;
                        if (bm == "begin") ev.beamStart = true;
                    } else if (cn == "Note") {
                        readNote(c, &ev, mi, s, v, tick, int(ev.notes.size()));
                    } else if (cn == "noStem") {
                        ev.noStem = c.text().as_int() != 0;
                    } else if (cn == "TremoloSingleChord" || cn == "Tremolo" || cn == "TremoloTwoChord") {
                        w->add("tremolos dropped");
                    } else if (cn == "Arpeggio" || cn == "ChordLine" || cn == "Ornament" || cn == "Glissando") {
                        w->add(cn + " dropped");
                    }
                }
                if (ev.kind == Event::Chord && ev.notes.empty()) ev.kind = Event::Rest;
                // An actual length that differs from the written one (the chords
                // of a two-chord tremolo last half their written value)
                if (ev.kind != Event::MRest && e.child("duration") && !ev.grace) {
                    Frac actual = parseFrac(txt(e, "duration"));
                    for (int ti : ev.tuplets) actual = actual * Frac(layer->tuplets[ti].num, layer->tuplets[ti].numbase);
                    bool found = false;
                    for (int d : {-1, 0, 1, 2, 4, 8, 16, 32, 64, 128})
                        for (int k = 0; k <= 3 && !found; ++k)
                            if (durationOf(d, k) == actual) {
                                ev.dur = d;
                                ev.dots = k;
                                found = true;
                            }
                }
                if (ev.kind == Event::Chord && !ev.grace) chordAt[{mi, s, v, tick, 0}] = ev.id;
                Frac len;
                if (ev.kind == Event::MRest) {
                    len = e.child("duration") ? parseFrac(txt(e, "duration")) : measureLength;
                    if (len != measureLength && len > Frac(0)) {
                        // a measure rest that is not the measure's length: write it as rests
                        w->add("measure rest of an unusual length converted");
                        ev.kind = Event::Rest;
                        ev.repeat = false;
                        int dur, dots;
                        bool found = false;
                        for (int d : {1, 2, 4, 8, 16, 32})
                            for (int k = 0; k <= 2 && !found; ++k)
                                if (durationOf(d, k) == len) {
                                    dur = d;
                                    dots = k;
                                    found = true;
                                }
                        if (found) {
                            ev.dur = dur;
                            ev.dots = dots;
                        } else {
                            ev.kind = Event::MRest;
                        }
                    }
                    if (ev.kind == Event::MRest) len = measureLength;
                } else if (!ev.grace) {
                    len = durationOf(ev.dur, ev.dots);
                    for (int ti : ev.tuplets) len = len * Frac(layer->tuplets[ti].numbase, layer->tuplets[ti].num);
                }
                layer->events.push_back(ev);
                tick += len;
                end = tick;
            } else if (name == "Clef") {
                std::string t = txt(e, "concertClefType");
                if (t.empty()) t = txt(e, "subtype");
                if (t.empty()) t = txt(e, "transposingClefType");
                Clef c = clefFromType(t, w);
                if (mi == 0 && tick.zero()) {
                    staves[s].clef = c;
                } else if (tick == measureLength) {
                    pendingClefs[{mi + 1, s}] = c;
                } else if (tick.zero()) {
                    m.clefs[s + 1] = c;
                } else {
                    Event ev;
                    ev.kind = Event::ClefChange;
                    ev.clef = c;
                    layer->events.push_back(ev);
                }
            } else if (name == "KeySig") {
                int k = 0;
                if (e.child("concertKey")) k = e.child("concertKey").text().as_int(0);
                else if (e.child("accidental")) k = e.child("accidental").text().as_int(0);
                else if (e.child("key")) k = e.child("key").text().as_int(0);
                if (e.child("custom") || e.child("CustDef")) w->add("custom key signature dropped");
                if (txt(e, "isCourtesy") == "1") continue;
                if (mi == 0 && tick.zero()) {
                    if (s == 0) score->key = k;
                } else if (s == 0 && k != *key) {
                    if (tick == measureLength) pendingKeys[mi + 1] = k;
                    else {
                        if (!tick.zero()) w->add("key change inside a measure moved to its start");
                        m.key = k;
                    }
                }
                *key = k;
            } else if (name == "TimeSig") {
                // read in readStaff
            } else if (name == "Tuplet") {
                Tuplet t;
                t.num = e.child("actualNotes").text().as_int(3);
                t.numbase = e.child("normalNotes").text().as_int(2);
                layer->tuplets.push_back(t);
                tuplets.push_back(int(layer->tuplets.size()) - 1);
            } else if (name == "endTuplet") {
                if (!tuplets.empty()) tuplets.pop_back();
            } else if (name == "Dynamic") {
                Control c;
                c.kind = Control::Dynam;
                std::string sub = txt(e, "subtype");
                c.text = sub.empty() || sub == "other-dynamics" ? textOf(e) : sub;
                addControl(m, c, s, v, tick);
            } else if (name == "Expression") {
                Control c;
                c.kind = Control::Dynam;
                c.text = textOf(e);
                addControl(m, c, s, v, tick);
            } else if (name == "StaffText" || name == "SystemText" || name == "Text" || name == "RehearsalMark" ||
                       name == "PlayTechAnnotation" || name == "Sticking") {
                Control c;
                c.kind = name == "RehearsalMark" ? Control::Reh : Control::Dir;
                c.text = textOf(e);
                std::string pl = txt(e, "placement");
                c.place = 'a'; // MuseScore puts staff text above by default
                if (pl == "below") c.place = 'b';
                addControl(m, c, s, v, tick);
            } else if (name == "Tempo") {
                Control c;
                c.kind = Control::Tempo;
                c.text = textOf(e);
                double bps = e.child("tempo").text().as_double(0);
                if (bps > 0) {
                    c.mm = std::round(bps * 60.0 * 100.0) / 100.0;
                    c.mmUnit = 4;
                }
                addControl(m, c, s, v, tick);
            } else if (name == "Harmony") {
                Control c;
                c.kind = Control::Harm;
                c.text = harmonyText(e);
                addControl(m, c, s, v, tick);
            } else if (name == "Fermata") {
                std::string sub = txt(e, "subtype");
                fermata = sub.find("Below") != std::string::npos ? 'b' : 'a';
                if (txt(e, "placement") == "below") fermata = 'b';
            } else if (name == "BarLine") {
                std::string sub = txt(e, "subtype");
                bool atEnd = tick == measureLength;
                bool visible = !e.child("visible") || e.child("visible").text().as_bool();
                if (s == 0 && atEnd) {
                    if (!visible) m.right = "invis";
                    else if (sub == "end") m.right = "end";
                    else if (sub == "double") m.right = "dbl";
                    else if (sub == "dashed") m.right = "dashed";
                    else if (sub == "dotted") m.right = "dotted";
                    else if (sub == "heavy") m.right = "heavy";
                    else if (sub == "double-heavy") m.right = "dblheavy";
                    else if (sub == "end-repeat") m.right = "rptend";
                    else if (sub == "end-start-repeat") m.right = "rptboth";
                } else if (s == 0 && tick.zero() && sub == "start-repeat") {
                    m.left = "rptstart";
                } else if (!atEnd && !tick.zero()) {
                    w->add("barline inside a measure dropped");
                }
                if (fermata && !layer->events.empty()) layer->events.back().fermata = fermata;
                fermata = 0;
            } else if (name == "Beam" || name == "eid" || name == "linkedMain" || name == "linked" || name == "Stem" ||
                       name == "StemSlash" || name == "Hook" || name == "Segment") {
            } else if (name == "Spanner") {
                std::string type = e.attribute("type").as_string();
                if (type != "Slur" && type != "Tie" && e.child(type.c_str())) w->add(type + " dropped");
            } else if (name == "Slur") {
                // MuseScore 3 slur definitions are read from the chords
            } else {
                w->add(name + " dropped");
            }
        }
        if (fermata && !layer->events.empty()) layer->events.back().fermata = fermata;
    }

    std::map<std::pair<int, int>, Clef> pendingClefs;
    std::map<int, int> pendingKeys;

    void addControl(Measure &m, Control c, int s, int v, const Frac &tick)
    {
        if (c.text.empty() && c.kind != Control::Tempo) return;
        c.staff = s + 1;
        c.layer = v + 1;
        c.pos = tick;
        m.controls.push_back(c);
    }

    std::string harmonyText(const pugi::xml_node &e)
    {
        auto one = [&](const pugi::xml_node &info) {
            std::string name = txt(info, "name");
            if (!name.empty() && name[0] == '=') name = name.substr(1);
            std::string s;
            if (info.child("root")) s = tpcName(info.child("root").text().as_int(-100));
            s += name;
            pugi::xml_node bass = info.child("bass") ? info.child("bass") : info.child("base");
            if (bass) {
                std::string b = tpcName(bass.text().as_int(-100));
                if (!b.empty()) s += "/" + b;
            }
            return s;
        };
        std::string s;
        if (e.child("harmonyInfo")) {
            for (pugi::xml_node info : e.children("harmonyInfo")) {
                if (!s.empty()) s += " ";
                s += one(info);
            }
        } else {
            s = one(e);
        }
        if (s.empty()) s = textOf(e);
        return s;
    }

    void readNote(const pugi::xml_node &ne, Event *ev, int mi, int s, int v, const Frac &tick, int index)
    {
        Note n;
        n.id = newId("n");
        int pitch = ne.child("pitch").text().as_int(60);
        int tpc = ne.child("tpc").text().as_int(-100);
        if (tpc < -1 || tpc > 33) {
            // no tpc: spell with sharps
            static const int sharpTpc[12] = {14, 21, 16, 23, 18, 13, 20, 15, 22, 17, 24, 19};
            tpc = sharpTpc[((pitch % 12) + 12) % 12];
        }
        static const int stepOfIdx[7] = {3, 0, 4, 1, 5, 2, 6}; // F C G D A E B
        n.step = stepOfIdx[(tpc + 1) % 7];
        n.alter = (tpc + 1) / 7 - 2;
        static const int semis[7] = {0, 2, 4, 5, 7, 9, 11};
        int base = pitch - n.alter - semis[n.step];
        n.oct = int(std::floor(base / 12.0)) - 1;
        if (pugi::xml_node a = ne.child("Accidental")) {
            std::string sub = txt(a, "subtype");
            n.accid = alterAccid(n.alter);
            if (sub == "accidentalNatural" || sub == "natural") n.accid = "n";
            if (a.child("bracket").text().as_int(0) || a.child("role").text().as_int(0) == 1) n.cautionary = a.child("bracket").text().as_int(0) != 0;
            if (n.accid.empty()) w->add("accidental " + sub + " dropped");
            hasAccidentals = true;
        }
        for (pugi::xml_node c : ne.children()) {
            std::string cn = c.name();
            if (cn == "Spanner" && std::string(c.attribute("type").as_string()) == "Tie") {
                if (pugi::xml_node next = c.child("next")) ties.push_back({n.id, target(next.child("location"), mi, s, v, tick, index)});
            } else if (cn == "Tie") {
                oldTies[c.attribute("id").as_string()] = n.id; // MuseScore 3
            } else if (cn == "endSpanner") {
                auto it = oldTies.find(c.attribute("id").as_string());
                if (it != oldTies.end()) oldTieEnds.push_back({it->second, n.id});
            }
        }
        // On a string (MuseScore counts from 0, the top one) and fret
        n.slash = txt(ne, "head") == "slash" || txt(ne, "headGroup") == "slash";
        if (ne.child("fret") && ne.child("string")) {
            n.string = ne.child("string").text().as_int() + 1;
            n.fret = ne.child("fret").text().as_int();
        }
        noteAt[{mi, s, v, tick, index}] = n.id;
        ev->notes.push_back(n);
    }
    std::vector<std::pair<std::string, std::string>> oldTieEnds;
    bool hasAccidentals = false;

    Note *findNote(const std::string &id)
    {
        auto it = noteIndex.find(id);
        if (it == noteIndex.end()) return nullptr;
        const Loc &l = it->second;
        return &score->measures[l.measure].staves[l.staff].layers[l.layer].events[l.event].notes[l.note];
    }
    std::map<std::string, Loc> noteIndex;

    void resolve()
    {
        noteIndex = indexIds(*score);
        auto tie = [&](const std::string &a, const std::string &b) {
            Note *na = findNote(a), *nb = findNote(b);
            if (!na || !nb) return;
            na->tieTo = b;
            nb->tieEnd = true;
        };
        for (const PendingTie &t : ties) {
            auto it = noteAt.find(t.to);
            if (it == noteAt.end()) {
                // try the same pitch in the target chord
                Note *from = findNote(t.from);
                bool done = false;
                for (int k = 0; k < 16 && from && !done; ++k) {
                    Target alt = t.to;
                    alt.note = k;
                    auto a = noteAt.find(alt);
                    if (a == noteAt.end()) continue;
                    Note *to = findNote(a->second);
                    if (to && to->midi() == from->midi()) {
                        tie(t.from, a->second);
                        done = true;
                    }
                }
                if (!done) w->add("tie with an unknown end dropped");
                continue;
            }
            tie(t.from, it->second);
        }
        for (auto &[a, b] : oldTieEnds) tie(a, b);
        for (const PendingSlur &sl : slurs) {
            auto it = chordAt.find({sl.to.measure, sl.to.staff, sl.to.voice, sl.to.onset, 0});
            if (it == chordAt.end()) {
                w->add("slur with an unknown end dropped");
                continue;
            }
            Control c;
            c.kind = Control::Slur;
            c.staff = sl.staff + 1;
            c.layer = sl.layer + 1;
            c.startid = sl.from;
            c.endid = it->second;
            auto loc = noteIndex.find(sl.from);
            if (loc == noteIndex.end()) continue;
            const Loc &l = loc->second;
            c.pos = score->measures[l.measure].staves[l.staff].layers[l.layer].events[l.event].onset;
            score->measures[sl.measure].controls.push_back(c);
        }
        for (auto &[k, c] : pendingClefs)
            if (k.first < int(score->measures.size())) score->measures[k.first].clefs[k.second + 1] = c;
        for (auto &[mi, k] : pendingKeys)
            if (mi < int(score->measures.size())) score->measures[mi].key = k;
    }

    // Written accidentals for files without Accidental elements
    void inferAccidentals()
    {
        int key = score->key;
        static const int sharpOrder[7] = {3, 0, 4, 1, 5, 2, 6};
        auto keyAlter = [&](int step) {
            for (int i = 0; i < 7; ++i) {
                if (key > i && sharpOrder[i] == step) return 1;
                if (key < -i && sharpOrder[6 - i] == step) return -1;
            }
            return 0;
        };
        for (Measure &m : score->measures) {
            if (m.key) key = *m.key;
            for (StaffMeasure &sm : m.staves) {
                // no accidentals on percussion staves
                if (sm.n >= 1 && sm.n <= int(score->staffDefs.size()) && score->staffDefs[sm.n - 1].clef.shape == 'P') continue;
                std::map<std::pair<int, int>, int> mem;
                // all layers share accidentals in a measure; walk by onset
                std::vector<std::pair<Frac, Note *>> notes;
                for (Layer &l : sm.layers)
                    for (Event &e : l.events)
                        for (Note &n : e.notes) notes.push_back({e.onset, &n});
                std::stable_sort(notes.begin(), notes.end(), [](auto &a, auto &b) { return a.first < b.first; });
                for (auto &[t, n] : notes) {
                    auto it = mem.find({n->step, n->oct});
                    int current = it != mem.end() ? it->second : keyAlter(n->step);
                    if (n->tieEnd) {
                        mem[{n->step, n->oct}] = n->alter;
                        continue;
                    }
                    if (n->accid.empty() && n->alter != current) n->accid = alterAccid(n->alter);
                    mem[{n->step, n->oct}] = n->alter;
                }
            }
        }
    }
};

} // namespace

bool readMscx(const std::string &mscx, Score *score, Warnings *w, std::string *error)
{
    pugi::xml_document doc;
    pugi::xml_parse_result res = doc.load_buffer(mscx.data(), mscx.size());
    if (!res) {
        *error = std::string("MuseScore file parse error: ") + res.description() + " at offset " + std::to_string(res.offset);
        return false;
    }
    pugi::xml_node root = doc.child("museScore");
    if (!root) {
        *error = "not a MuseScore file";
        return false;
    }
    double version = root.attribute("version").as_double(0);
    pugi::xml_node sc = root.child("Score");
    // MuseScore 1: no <Score>, and only the accidentals the user set are written
    pugi::xml_document upgraded;
    bool old = !sc && (root.child("Part") || root.child("Staff"));
    if (old) {
        if (!upgradeMscx114(root, &upgraded, w, error)) return false;
        sc = upgraded.child("museScore").child("Score");
    } else if (version < 3.0) {
        w->add("MuseScore files older than 3.0 may not convert well");
    }
    if (!sc) {
        *error = "MuseScore file without a score";
        return false;
    }
    Reader r{score, w};
    for (pugi::xml_node t : sc.children("metaTag")) {
        std::string name = t.attribute("name").as_string();
        std::string value = t.text().as_string();
        if (name == "workTitle") score->title = value;
        else if (name == "composer") score->composer = value;
        else if (name == "lyricist") score->lyricist = value;
        else if (name == "subtitle") score->subtitle = value;
    }
    r.readParts(sc);
    int s = 0;
    for (pugi::xml_node st : sc.children("Staff")) {
        if (s >= int(r.staves.size())) {
            w->add("staff without a part");
            r.staves.push_back({});
        }
        r.readStaff(st, s);
        ++s;
    }
    if (s == 0) {
        *error = "MuseScore file without staves";
        return false;
    }
    r.staves.resize(s);
    for (int i = 0; i < s; ++i) {
        StaffDef d;
        d.n = i + 1;
        d.clef = r.staves[i].clef;
        d.lines = r.staves[i].lines;
        d.label = r.staves[i].label;
        d.labelAbbr = r.staves[i].abbr;
        d.strings = r.staves[i].strings;
        score->staffDefs.push_back(d);
    }
    // Measures some staves lack
    for (Measure &m : score->measures) {
        for (int i = 1; i <= s; ++i) {
            bool found = false;
            for (StaffMeasure &sm : m.staves)
                if (sm.n == i) found = true;
            if (!found) {
                StaffMeasure sm;
                sm.n = i;
                Layer l;
                Event e;
                e.kind = Event::MRest;
                e.id = r.newId("r");
                l.events.push_back(e);
                sm.layers.push_back(l);
                m.staves.push_back(sm);
            }
        }
        std::sort(m.staves.begin(), m.staves.end(), [](auto &a, auto &b) { return a.n < b.n; });
    }
    // Measure numbers, skipping measures excluded from the count
    int n = 1;
    for (Measure &m : score->measures) {
        if (m.irregular) m.n = std::to_string(n - 1);
        else m.n = std::to_string(n++);
    }
    computeTiming(*score);
    for (Measure &m : score->measures)
        for (Control &c : m.controls)
            if (c.kind == Control::Mark && c.pos < Frac(0)) c.pos = m.len;
    r.resolve();
    if (!r.hasAccidentals || old) r.inferAccidentals();
    linkTablature(score, w);
    return true;
}

} // namespace mscz
