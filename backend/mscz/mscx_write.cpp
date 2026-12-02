// Score -> MuseScore .mscx
#include "internal.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>

namespace mscz {

namespace {

pugi::xml_node add(pugi::xml_node parent, const char *name) { return parent.append_child(name); }

pugi::xml_node add(pugi::xml_node parent, const char *name, const std::string &text)
{
    pugi::xml_node n = parent.append_child(name);
    n.append_child(pugi::node_pcdata).set_value(text.c_str());
    return n;
}

pugi::xml_node add(pugi::xml_node parent, const char *name, int value) { return add(parent, name, std::to_string(value)); }

const char *durationType(int dur)
{
    switch (dur) {
    case -1: return "long";
    case 0: return "breve";
    case 1: return "whole";
    case 2: return "half";
    case 4: return "quarter";
    case 8: return "eighth";
    case 16: return "16th";
    case 32: return "32nd";
    case 64: return "64th";
    case 128: return "128th";
    }
    return "quarter";
}

// A length as a MEI dur + dots, if it is one
bool durOf(const Frac &len, int *dur, int *dots)
{
    for (int d : {-1, 0, 1, 2, 4, 8, 16, 32, 64, 128})
        for (int k = 0; k <= 3; ++k)
            if (durationOf(d, k) == len) {
                *dur = d;
                *dots = k;
                return true;
            }
    return false;
}

std::string clefType(const Clef &c, Warnings *w)
{
    std::string base;
    switch (c.shape) {
    case 'G':
        if (c.line == 1) return "G1";
        base = "G";
        break;
    case 'F':
        if (c.line == 3) return "F3";
        if (c.line == 5) return "F5";
        base = "F";
        break;
    case 'C':
        if (c.line >= 1 && c.line <= 5) {
            if (c.line == 4 && c.dis == 8 && !c.disAbove) return "C4_8VB";
            return "C" + std::to_string(c.line);
        }
        return "C3";
    case 'P': return "PERC";
    case 'T': return "TAB";
    }
    if (c.dis == 8) return base + (c.disAbove ? "8va" : "8vb");
    if (c.dis == 15) return base + (c.disAbove ? "15ma" : "15mb");
    if (c.dis) w->add("unsupported clef octave displacement dropped");
    return base;
}

const char *dynamicSym(char c)
{
    switch (c) {
    case 'p': return "dynamicPiano";
    case 'm': return "dynamicMezzo";
    case 'f': return "dynamicForte";
    case 'r': return "dynamicRinforzando";
    case 's': return "dynamicSforzando";
    case 'z': return "dynamicZ";
    case 'n': return "dynamicNiente";
    }
    return nullptr;
}

bool isDynamic(const std::string &t)
{
    static const std::set<std::string> known = {
        "pppppp", "ppppp", "pppp", "ppp", "pp", "p", "mp", "mf", "f", "ff", "fff", "ffff", "fffff", "ffffff",
        "fp", "pf", "sf", "sfz", "sff", "sffz", "sfff", "sfffz", "sfp", "sfpp", "rfz", "rf", "fz", "m", "r", "s", "z", "n"};
    return known.count(t) > 0;
}

// MuseScore text: plain text with a few music symbols as <sym>
void addRichText(pugi::xml_node parent, const std::string &text)
{
    pugi::xml_node t = add(parent, "text");
    static const std::pair<const char *, const char *> syms[] = {
        {"\xE2\x99\xA9", "metNoteQuarterUp"},     // ♩
        {"\xE2\x99\xAA", "metNote8thUp"},         // ♪
        {"\xF0\x9D\x85\x9D", "metNoteWhole"},     // 𝅝
        {"\xF0\x9D\x85\x9E", "metNoteHalfUp"},    // 𝅗𝅥
        {"\xF0\x9D\x85\x9F", "metNoteQuarterUp"}, // 𝅘𝅥
        {"\xF0\x9D\x85\xA0", "metNote8thUp"},     // 𝅘𝅥𝅮
    };
    std::string plain;
    for (size_t i = 0; i < text.size();) {
        bool matched = false;
        for (auto &[utf8, name] : syms) {
            size_t len = std::char_traits<char>::length(utf8);
            if (text.compare(i, len, utf8) == 0) {
                if (!plain.empty()) t.append_child(pugi::node_pcdata).set_value(plain.c_str());
                plain.clear();
                add(t, "sym", name);
                i += len;
                matched = true;
                break;
            }
        }
        if (!matched) plain += text[i++];
    }
    if (!plain.empty()) t.append_child(pugi::node_pcdata).set_value(plain.c_str());
}

int tpcOfName(const std::string &s, size_t *pos)
{
    int step = s.empty() ? -1 : stepFromName(s[0]);
    if (step < 0 || !(s[0] >= 'A' && s[0] <= 'G')) return -100;
    static const int base[7] = {14, 16, 18, 13, 15, 17, 19};
    int tpc = base[step];
    size_t i = 1;
    for (;;) {
        if (s.compare(i, 1, "#") == 0) { tpc += 7; i += 1; }
        else if (s.compare(i, 1, "b") == 0 && !(i + 1 < s.size() && s.compare(i, 2, "b5") == 0 && false)) { tpc -= 7; i += 1; }
        else if (s.compare(i, 3, "\xE2\x99\xAF") == 0) { tpc += 7; i += 3; } // ♯
        else if (s.compare(i, 3, "\xE2\x99\xAD") == 0) { tpc -= 7; i += 3; } // ♭
        else break;
    }
    *pos = i;
    return tpc;
}

struct Writer {
    const Score &score;
    const Options &opt;
    Warnings *w;
    std::map<std::string, Loc> ids;
    std::map<int, int> staffIndex; // MEI staff n -> index in staffDefs
    std::vector<Frac> measureStart; // absolute
    std::vector<Frac> measureLen;   // as written
    std::vector<Meter> measureMeter;
    std::vector<int> measureKey;
    // voice of each (measure, staff index, layer index)
    std::map<std::tuple<int, int, int>, int> voiceOf;
    // events in sorted-note order: event id -> note order
    struct Pos {
        int measure, staff, voice;
        Frac onset;
        int note;
    };

    int staffIdx(int n) const
    {
        auto it = staffIndex.find(n);
        return it == staffIndex.end() ? -1 : it->second;
    }

    // Order of notes in a chord as MuseScore keeps them: ascending pitch
    static std::vector<int> noteOrder(const Event &ev)
    {
        std::vector<int> o(ev.notes.size());
        for (size_t i = 0; i < o.size(); ++i) o[i] = int(i);
        std::stable_sort(o.begin(), o.end(), [&](int a, int b) { return ev.notes[a].midi() < ev.notes[b].midi(); });
        return o;
    }

    bool posOf(const std::string &id, Pos *p) const
    {
        auto it = ids.find(id);
        if (it == ids.end()) return false;
        const Loc &l = it->second;
        const Measure &m = score.measures[l.measure];
        const StaffMeasure &sm = m.staves[l.staff];
        const Event &ev = sm.layers[l.layer].events[l.event];
        p->measure = l.measure;
        p->staff = staffIdx(sm.n);
        auto v = voiceOf.find({l.measure, l.staff, l.layer});
        if (v == voiceOf.end() || p->staff < 0) return false;
        p->voice = v->second;
        p->onset = ev.onset;
        p->note = 0;
        if (l.note >= 0) {
            std::vector<int> o = noteOrder(ev);
            p->note = int(std::find(o.begin(), o.end(), l.note) - o.begin());
        }
        return true;
    }

    void addLocation(pugi::xml_node parent, const Pos &from, const Pos &to, bool withNotes)
    {
        pugi::xml_node loc = add(parent, "location");
        if (to.staff != from.staff) add(loc, "staves", to.staff - from.staff);
        if (to.voice != from.voice) add(loc, "voices", to.voice - from.voice);
        if (to.measure != from.measure) add(loc, "measures", to.measure - from.measure);
        Frac f = to.onset - from.onset;
        if (!f.zero()) add(loc, "fractions", f.str());
        if (withNotes && to.note != from.note) add(loc, "notes", to.note - from.note);
    }

    void layout()
    {
        for (int i = 0; i < int(score.staffDefs.size()); ++i) staffIndex[score.staffDefs[i].n] = i;
        ids = indexIds(score);
        Meter meter = score.meter;
        int key = score.key;
        Frac t;
        for (int i = 0; i < int(score.measures.size()); ++i) {
            const Measure &m = score.measures[i];
            if (m.meter) meter = *m.meter;
            if (m.key) key = *m.key;
            Frac len = m.len;
            Frac nominal = meter.len();
            bool last = i + 1 == int(score.measures.size());
            if (len < nominal && !(i == 0 || last || m.irregular || !m.metcon)) len = nominal; // padded with rests
            if (len > nominal) w->add("measure " + m.n + " is longer than its time signature");
            measureStart.push_back(t);
            measureLen.push_back(len);
            measureMeter.push_back(meter);
            measureKey.push_back(key);
            t += len;
            for (int s = 0; s < int(m.staves.size()); ++s) {
                const StaffMeasure &sm = m.staves[s];
                std::vector<std::pair<int, int>> order; // (n, layer index)
                for (int l = 0; l < int(sm.layers.size()); ++l) order.push_back({sm.layers[l].n, l});
                std::sort(order.begin(), order.end());
                for (int v = 0; v < int(order.size()); ++v) {
                    if (v >= 4) {
                        w->add("layers beyond the 4th dropped");
                        break;
                    }
                    voiceOf[{i, s, order[v].second}] = v;
                }
            }
        }
    }

    // Rests filling `len` from `onset`, dyadic lengths aligned to their size
    void addRests(pugi::xml_node voice, Frac onset, Frac len, bool visible)
    {
        while (len > Frac(0)) {
            Frac piece;
            for (int d : {1, 2, 4, 8, 16, 32, 64, 128}) {
                Frac p(1, d);
                Frac rel = onset / p;
                if (p <= len && rel.d == 1) {
                    piece = p;
                    break;
                }
            }
            if (piece.zero()) {
                for (int d : {1, 2, 4, 8, 16, 32, 64, 128})
                    if (Frac(1, d) <= len) {
                        piece = Frac(1, d);
                        break;
                    }
            }
            if (piece.zero()) {
                w->add("measure filled with an irregular remainder");
                return;
            }
            pugi::xml_node r = add(voice, "Rest");
            if (!visible) add(r, "visible", 0);
            int dur, dots;
            durOf(piece, &dur, &dots);
            add(r, "durationType", durationType(dur));
            onset += piece;
            len -= piece;
        }
    }

    void addClef(pugi::xml_node voice, const Clef &c, bool header)
    {
        pugi::xml_node e = add(voice, "Clef");
        std::string t = clefType(c, w);
        add(e, "concertClefType", t);
        add(e, "transposingClefType", t);
        if (header) add(e, "isHeader", 1);
    }

    void addTimeSig(pugi::xml_node voice, const Meter &m)
    {
        pugi::xml_node ts = add(voice, "TimeSig");
        if (m.sym == "common") add(ts, "subtype", 1);
        else if (m.sym == "cut") add(ts, "subtype", 2);
        add(ts, "sigN", m.count);
        add(ts, "sigD", m.unit);
    }

    void addAnnotation(pugi::xml_node voice, const Control &c)
    {
        switch (c.kind) {
        case Control::Dynam: {
            if (isDynamic(c.text)) {
                pugi::xml_node d = add(voice, "Dynamic");
                add(d, "subtype", c.text);
                pugi::xml_node t = add(d, "text");
                for (char ch : c.text) add(t, "sym", dynamicSym(ch));
            } else {
                pugi::xml_node d = add(voice, "Expression");
                addRichText(d, c.text);
            }
            break;
        }
        case Control::Harm: {
            pugi::xml_node h = add(voice, "Harmony");
            pugi::xml_node info = add(h, "harmonyInfo");
            size_t pos = 0;
            int root = tpcOfName(c.text, &pos);
            if (root == -100) {
                add(info, "name", c.text);
                break;
            }
            std::string rest = c.text.substr(pos);
            int bass = -100;
            size_t slash = rest.rfind('/');
            if (slash != std::string::npos) {
                size_t bp = 0;
                std::string b = rest.substr(slash + 1);
                bass = tpcOfName(b, &bp);
                if (bass != -100 && bp == b.size()) rest = rest.substr(0, slash);
                else bass = -100;
            }
            if (!rest.empty()) add(info, "name", rest);
            add(info, "root", root);
            if (bass != -100) add(info, "bass", bass);
            break;
        }
        case Control::Mark:
            break; // on the measure
        case Control::Dir:
        case Control::Reh: {
            pugi::xml_node d = add(voice, c.kind == Control::Reh ? "RehearsalMark" : "StaffText");
            if (c.place == 'b') add(d, "placement", "below");
            addRichText(d, c.text);
            break;
        }
        case Control::Tempo: {
            pugi::xml_node d = add(voice, "Tempo");
            double qpm = c.mm > 0 ? c.mm * 4.0 / (c.mmUnit > 0 ? c.mmUnit : 4) : 0;
            bool follow = false;
            if (qpm <= 0) {
                size_t eq = c.text.find('=');
                if (eq != std::string::npos) {
                    qpm = std::atof(c.text.c_str() + eq + 1);
                    follow = qpm > 0;
                }
            }
            if (qpm <= 0) qpm = 120;
            std::ostringstream os;
            os << qpm / 60.0;
            add(d, "tempo", os.str());
            if (follow) add(d, "followText", 1);
            std::string text = c.text;
            if (text.empty()) text = "\xE2\x99\xA9 = " + std::to_string(int(std::lround(qpm)));
            addRichText(d, text);
            break;
        }
        case Control::Slur: break;
        }
    }

    // Articulation subtype for a MEI @artic value
    const char *articSubtype(const std::string &a)
    {
        if (a == "stacc") return "articStaccatoAbove";
        if (a == "acc") return "articAccentAbove";
        if (a == "ten") return "articTenutoAbove";
        if (a == "marc") return "articMarcatoAbove";
        if (a == "stacciss") return "articStaccatissimoAbove";
        if (a == "spicc") return "articStaccatissimoStrokeAbove";
        if (a == "ten-stacc") return "articTenutoStaccatoAbove";
        if (a == "acc-stacc") return "articAccentStaccatoAbove";
        if (a == "marc-stacc") return "articMarcatoStaccatoAbove";
        if (a == "dnbow") return "stringsDownBow";
        if (a == "upbow") return "stringsUpBow";
        if (a == "harm") return "stringsHarmonic";
        if (a == "snap") return "pluckedSnapPizzicatoAbove";
        if (a == "stop") return "brassMuteClosed";
        if (a == "open") return "brassMuteOpen";
        if (a == "acc-soft") return "articSoftAccentAbove";
        return nullptr;
    }

    std::map<std::string, std::vector<const Control *>> slursFrom, slursTo;

    // Melisma length of a lyric with an extender
    Frac melisma(int mi, int si, int li, int ei, int verse)
    {
        const Measure &m0 = score.measures[mi];
        int staffN = m0.staves[si].n, layerN = m0.staves[si].layers[li].n;
        Frac start = measureStart[mi] + m0.staves[si].layers[li].events[ei].onset;
        Frac lastChord = start;
        bool first = true;
        for (int m = mi; m < int(score.measures.size()); ++m) {
            for (const StaffMeasure &sm : score.measures[m].staves) {
                if (sm.n != staffN) continue;
                for (const Layer &l : sm.layers) {
                    if (l.n != layerN) continue;
                    for (int e = (m == mi ? ei : 0); e < int(l.events.size()); ++e) {
                        const Event &ev = l.events[e];
                        if (first) {
                            first = false;
                            continue;
                        }
                        if (!ev.isChordRest() || ev.grace) continue;
                        if (ev.kind != Event::Chord) return lastChord - start;
                        for (const Lyric &ly : ev.lyrics)
                            if (ly.verse == verse) return lastChord - start;
                        lastChord = measureStart[m] + ev.onset;
                    }
                }
            }
        }
        return lastChord - start;
    }

    void addEvent(pugi::xml_node voice, int mi, int si, int li, int ei, const Event &ev, int voiceIdx)
    {
        if (ev.kind == Event::ClefChange) {
            addClef(voice, ev.clef, false);
            return;
        }
        if (ev.fermata) add(add(voice, "Fermata"), "subtype", ev.fermata == 'b' ? "fermataBelow" : "fermataAbove");
        if (ev.kind == Event::MRest) {
            if (voiceIdx > 0 && !ev.visible) {
                pugi::xml_node loc = add(voice, "location");
                add(loc, "fractions", measureLen[mi].str());
                return;
            }
            if (ev.repeat) {
                pugi::xml_node r = add(voice, "MeasureRepeat");
                add(r, "subtype", 1);
                add(r, "durationType", "measure");
                add(r, "duration", measureLen[mi].str());
                return;
            }
            pugi::xml_node r = add(voice, "Rest");
            if (!ev.visible) add(r, "visible", 0);
            add(r, "durationType", "measure");
            add(r, "duration", measureLen[mi].str());
            return;
        }
        if (ev.kind == Event::Space && voiceIdx > 0) {
            pugi::xml_node loc = add(voice, "location");
            add(loc, "fractions", ev.len.str());
            return;
        }
        pugi::xml_node e = add(voice, ev.kind == Event::Chord ? "Chord" : "Rest");
        if (ev.kind == Event::Space) add(e, "visible", 0);
        if (ev.dots) add(e, "dots", ev.dots);
        add(e, "durationType", durationType(ev.grace ? (ev.dur >= 8 ? ev.dur : 8) : ev.dur));
        if (ev.kind != Event::Chord) return;
        if (ev.noStem) add(e, "noStem", 1);
        if (ev.grace == 'u') add(e, "acciaccatura");
        if (ev.grace == 'a') add(e, "appoggiatura");
        for (const Lyric &l : ev.lyrics) {
            pugi::xml_node ly = add(e, "Lyrics");
            if (l.verse > 1) add(ly, "no", l.verse - 1);
            if (l.wordpos == 'i') add(ly, "syllabic", "begin");
            else if (l.wordpos == 'm') add(ly, "syllabic", "middle");
            else if (l.wordpos == 't') add(ly, "syllabic", "end");
            if (l.extender) {
                Frac f = melisma(mi, si, li, ei, l.verse);
                if (f > Frac(0)) add(ly, "ticks_f", f.str());
            }
            add(ly, "text", l.text);
        }
        for (const std::string &a : ev.artics) {
            const char *sub = articSubtype(a);
            if (!sub) {
                w->add("unsupported articulation " + a + " dropped");
                continue;
            }
            add(add(e, "Articulation"), "subtype", sub);
        }
        Pos here;
        posOf(ev.id, &here);
        for (const Control *c : slursFrom[ev.id]) {
            Pos to;
            if (!posOf(c->endid, &to)) continue;
            pugi::xml_node sp = add(e, "Spanner");
            sp.append_attribute("type") = "Slur";
            add(sp, "Slur");
            addLocation(add(sp, "next"), here, to, false);
        }
        for (const Control *c : slursTo[ev.id]) {
            Pos from;
            if (!posOf(c->startid, &from)) continue;
            pugi::xml_node sp = add(e, "Spanner");
            sp.append_attribute("type") = "Slur";
            addLocation(add(sp, "prev"), here, from, false);
        }
        for (int ni : noteOrder(ev)) {
            const Note &n = ev.notes[ni];
            pugi::xml_node ne = add(e, "Note");
            if (!n.accid.empty()) {
                pugi::xml_node a = add(ne, "Accidental");
                if (n.cautionary) add(a, "bracket", 1);
                if (n.cautionary || userAccidentals.count(n.id)) add(a, "role", 1);
                const char *sub = "accidentalNatural";
                switch (n.alter) {
                case 1: sub = "accidentalSharp"; break;
                case -1: sub = "accidentalFlat"; break;
                case 2: sub = "accidentalDoubleSharp"; break;
                case -2: sub = "accidentalDoubleFlat"; break;
                }
                add(a, "subtype", sub);
            }
            if (!n.tieTo.empty()) {
                Pos from, to;
                if (posOf(n.id, &from) && posOf(n.tieTo, &to)) {
                    pugi::xml_node sp = add(ne, "Spanner");
                    sp.append_attribute("type") = "Tie";
                    add(sp, "Tie");
                    addLocation(add(sp, "next"), from, to, true);
                }
            }
            auto back = tiedFrom.find(n.id);
            if (back != tiedFrom.end()) {
                Pos from, to;
                if (posOf(back->second, &from) && posOf(n.id, &to)) {
                    pugi::xml_node sp = add(ne, "Spanner");
                    sp.append_attribute("type") = "Tie";
                    addLocation(add(sp, "prev"), to, from, true);
                }
            }
            add(ne, "pitch", n.midi());
            add(ne, "tpc", n.tpc());
            if (n.slash) {
                add(ne, "head", "slash");
                add(ne, "play", 0);
            }
            if (n.string > 0 && n.fret >= 0) {
                add(ne, "fret", n.fret);
                add(ne, "string", n.string - 1); // MuseScore's top string is 0
            }
        }
    }

    std::map<std::string, std::string> tiedFrom; // end note id -> start note id
    // Written accidentals MuseScore wouldn't show by itself: they need the
    // user role, or MuseScore drops them
    std::set<std::string> userAccidentals;

    void findUserAccidentals()
    {
        static const int sharpOrder[7] = {3, 0, 4, 1, 5, 2, 6};
        for (size_t mi = 0; mi < score.measures.size(); ++mi) {
            int key = measureKey[mi];
            auto keyAlter = [&](int step) {
                for (int i = 0; i < 7; ++i) {
                    if (key > i && sharpOrder[i] == step) return 1;
                    if (key < -i && sharpOrder[6 - i] == step) return -1;
                }
                return 0;
            };
            for (const StaffMeasure &sm : score.measures[mi].staves) {
                std::vector<std::pair<Frac, const Note *>> notes;
                for (const Layer &l : sm.layers)
                    for (const Event &e : l.events)
                        for (const Note &n : e.notes) notes.push_back({e.onset, &n});
                std::stable_sort(notes.begin(), notes.end(), [](auto &a, auto &b) { return a.first < b.first; });
                std::map<std::pair<int, int>, int> memory;
                for (auto &[t, n] : notes) {
                    auto it = memory.find({n->step, n->oct});
                    int current = it != memory.end() ? it->second : keyAlter(n->step);
                    bool needed = n->alter != current && !n->tieEnd;
                    if (!n->accid.empty() && !needed) userAccidentals.insert(n->id);
                    memory[{n->step, n->oct}] = n->alter;
                }
            }
        }
    }

    void addVoice(pugi::xml_node measureNode, int mi, int si /*staffDefs index*/, int smi /*index in measure.staves or -1*/,
                  int li, int voiceIdx)
    {
        const Measure &m = score.measures[mi];
        const StaffDef &sd = score.staffDefs[si];
        pugi::xml_node voice = add(measureNode, "voice");
        Frac len = measureLen[mi];
        if (voiceIdx == 0) {
            if (mi == 0) {
                Clef c = sd.clef;
                auto it = m.clefs.find(sd.n);
                if (it != m.clefs.end()) c = it->second;
                addClef(voice, c, true);
            }
            if (mi == 0 || measureKey[mi] != measureKey[mi - 1]) add(add(voice, "KeySig"), "concertKey", measureKey[mi]);
            if (mi == 0 || measureMeter[mi] != measureMeter[mi - 1]) addTimeSig(voice, measureMeter[mi]);
        }
        // Annotations of this voice, by position
        std::vector<const Control *> annotations;
        if (smi >= 0 || voiceIdx == 0) {
            int layerN = smi >= 0 && li >= 0 ? m.staves[smi].layers[li].n : 1;
            for (const Control &c : m.controls) {
                if (c.kind == Control::Slur || c.staff != sd.n) continue;
                bool here = c.layer == layerN;
                if (!here && voiceIdx == 0) {
                    // controls on a layer that doesn't exist go to the first voice
                    bool exists = false;
                    if (smi >= 0)
                        for (const Layer &l : m.staves[smi].layers)
                            if (l.n == c.layer) exists = true;
                    here = !exists;
                }
                if (here) annotations.push_back(&c);
            }
        }
        const Layer *layer = smi >= 0 && li >= 0 ? &m.staves[smi].layers[li] : nullptr;
        size_t nextAnn = 0;
        std::stable_sort(annotations.begin(), annotations.end(), [](const Control *a, const Control *b) { return a->pos < b->pos; });
        // Annotations at the onset of a note or rest go before it; the others
        // (e.g. chord symbols over a measure rest) are placed with
        // <location> moves at the end of the voice, as MuseScore does
        std::vector<Frac> onsets;
        if (layer)
            for (const Event &ev : layer->events)
                if (ev.isChordRest() && !ev.grace && !(ev.kind == Event::Space && voiceIdx > 0)) onsets.push_back(ev.onset);
        if (onsets.empty()) onsets.push_back(Frac(0)); // the measure rest
        std::vector<const Control *> aligned, floating;
        for (const Control *c : annotations)
            (std::find(onsets.begin(), onsets.end(), c->pos) != onsets.end() ? aligned : floating).push_back(c);
        annotations = aligned;
        auto emitAnnotationsAt = [&](const Frac &onset) {
            while (nextAnn < annotations.size() && annotations[nextAnn]->pos <= onset) addAnnotation(voice, *annotations[nextAnn++]);
        };

        Frac t;
        std::vector<int> open; // open tuplets
        auto closeTo = [&](const std::vector<int> &target) {
            // close tuplets not in target's prefix
            size_t common = 0;
            while (common < open.size() && common < target.size() && open[common] == target[common]) ++common;
            while (open.size() > common) {
                add(voice, "endTuplet");
                open.pop_back();
            }
        };
        if (layer) {
            for (int ei = 0; ei < int(layer->events.size()); ++ei) {
                const Event &ev = layer->events[ei];
                if (ev.isChordRest() && !ev.grace) emitAnnotationsAt(ev.onset);
                if (ev.kind != Event::ClefChange) {
                    closeTo(ev.tuplets);
                    while (open.size() < ev.tuplets.size()) {
                        int ti = ev.tuplets[open.size()];
                        addTuplet(voice, *layer, ti, int(open.size()));
                        open.push_back(ti);
                    }
                }
                addEvent(voice, mi, smi, li, ei, ev, voiceIdx);
                if (ev.kind != Event::ClefChange && !ev.grace) t = ev.onset + ev.len;
            }
            closeTo({});
        }
        if (voiceIdx == 0) {
            if (t.zero() && (!layer || layer->events.empty() ||
                             std::all_of(layer->events.begin(), layer->events.end(), [](const Event &e) { return e.kind == Event::ClefChange; }))) {
                emitAnnotationsAt(Frac(0));
                pugi::xml_node r = add(voice, "Rest");
                add(r, "durationType", "measure");
                add(r, "duration", len.str());
                t = len;
            } else if (t < len) {
                addRests(voice, t, len - t, true);
                t = len;
            }
        }
        while (nextAnn < annotations.size()) addAnnotation(voice, *annotations[nextAnn++]);
        if (!floating.empty()) {
            Frac at = t;
            for (const Control *c : floating) {
                if (c->pos != at) add(add(voice, "location"), "fractions", (c->pos - at).str());
                at = c->pos;
                addAnnotation(voice, *c);
            }
            if (voiceIdx == 0 && at != t) add(add(voice, "location"), "fractions", (t - at).str());
        }
        if (voiceIdx == 0) {
            // Clef change at the start of the next measure
            if (mi + 1 < int(score.measures.size())) {
                auto it = score.measures[mi + 1].clefs.find(sd.n);
                if (it != score.measures[mi + 1].clefs.end()) addClef(voice, it->second, false);
            }
            std::string right = m.right;
            const char *bar = nullptr;
            if (right == "end") bar = "end";
            else if (right == "dbl") bar = "double";
            else if (right == "dashed") bar = "dashed";
            else if (right == "dotted") bar = "dotted";
            else if (right == "heavy") bar = "heavy";
            else if (right == "dblheavy") bar = "double-heavy";
            else if (right == "invis") bar = "normal";
            if (bar) {
                pugi::xml_node b = add(voice, "BarLine");
                add(b, "subtype", bar);
                if (right == "invis") add(b, "visible", 0);
            } else if (!right.empty() && right != "single" && right != "rptend" && right != "rptboth" && right != "rptstart") {
                w->add("unsupported barline " + right);
            }
        }
    }

    void addTuplet(pugi::xml_node voice, const Layer &layer, int ti, int depth)
    {
        const Tuplet &tu = layer.tuplets[ti];
        // Nominal length of the tuplet's content
        Frac total;
        for (const Event &ev : layer.events) {
            if (ev.grace || !ev.isChordRest() || ev.kind == Event::MRest) continue;
            if (int(ev.tuplets.size()) <= depth || ev.tuplets[depth] != ti) continue;
            Frac len = durationOf(ev.dur, ev.dots);
            for (size_t k = depth + 1; k < ev.tuplets.size(); ++k) {
                const Tuplet &inner = layer.tuplets[ev.tuplets[k]];
                len = len * Frac(inner.numbase, inner.num);
            }
            total += len;
        }
        Frac base = total / Frac(tu.num);
        int dur = 8, dots = 0;
        if (!durOf(base, &dur, &dots)) {
            w->add("tuplet with an irregular content approximated");
            dur = 8;
            dots = 0;
            for (int d : {1, 2, 4, 8, 16, 32, 64, 128})
                if (Frac(1, d) <= base) {
                    dur = d;
                    break;
                }
        }
        pugi::xml_node t = add(voice, "Tuplet");
        add(t, "normalNotes", tu.numbase);
        add(t, "actualNotes", tu.num);
        add(t, "baseNote", durationType(dur));
        if (dots) add(t, "baseDots", dots);
        pugi::xml_node num = add(t, "Number");
        add(num, "style", "tuplet");
        add(num, "text", std::to_string(tu.num));
    }

    std::string run()
    {
        layout();
        for (const Measure &m : score.measures)
            for (const Control &c : m.controls)
                if (c.kind == Control::Slur) {
                    if (!ids.count(c.startid) || !ids.count(c.endid)) continue;
                    auto isChord = [&](const std::string &id) {
                        const Loc &l = ids[id];
                        return score.measures[l.measure].staves[l.staff].layers[l.layer].events[l.event].kind == Event::Chord;
                    };
                    if (!isChord(c.startid) || !isChord(c.endid)) {
                        w->add("slur on a rest dropped");
                        continue;
                    }
                    slursFrom[c.startid].push_back(&c);
                    slursTo[c.endid].push_back(&c);
                }
        for (const Measure &m : score.measures)
            for (const StaffMeasure &s : m.staves)
                for (const Layer &l : s.layers)
                    for (const Event &e : l.events)
                        for (const Note &n : e.notes)
                            if (!n.tieTo.empty()) tiedFrom[n.tieTo] = n.id;
        findUserAccidentals();

        pugi::xml_document doc;
        pugi::xml_node decl = doc.append_child(pugi::node_declaration);
        decl.append_attribute("version") = "1.0";
        decl.append_attribute("encoding") = "UTF-8";
        pugi::xml_node root = add(doc, "museScore");
        root.append_attribute("version") = opt.museScoreVersion.c_str();
        add(root, "programVersion", opt.programVersion);
        add(root, "programRevision", "");
        pugi::xml_node sc = add(root, "Score");
        add(sc, "Division", 480);
        auto meta = [&](const char *name, const std::string &value) {
            pugi::xml_node t = add(sc, "metaTag", value);
            t.append_attribute("name") = name;
        };
        meta("arranger", "");
        meta("composer", score.composer);
        meta("copyright", "");
        meta("lyricist", score.lyricist);
        meta("movementNumber", "");
        meta("movementTitle", "");
        meta("source", "");
        meta("subtitle", score.subtitle);
        meta("translator", "");
        meta("workNumber", "");
        meta("workTitle", score.title);

        // Parts: the staves of a brace group make one part
        std::vector<std::vector<int>> parts; // staffDefs indices
        std::vector<bool> taken(score.staffDefs.size());
        for (int i = 0; i < int(score.staffDefs.size()); ++i) {
            if (taken[i]) continue;
            std::vector<int> part{i};
            taken[i] = true;
            for (const Group &g : score.groups) {
                if (g.symbol != "brace" || g.staves.empty() || g.staves.front() != score.staffDefs[i].n) continue;
                for (size_t k = 1; k < g.staves.size(); ++k) {
                    int si = staffIdx(g.staves[k]);
                    if (si > i && !taken[si]) {
                        part.push_back(si);
                        taken[si] = true;
                    }
                }
                break;
            }
            parts.push_back(part);
        }
        int partId = 0;
        for (const auto &part : parts) {
            pugi::xml_node p = add(sc, "Part");
            p.append_attribute("id") = ++partId;
            for (int k = 0; k < int(part.size()); ++k) {
                int si = part[k];
                const StaffDef &sd = score.staffDefs[si];
                pugi::xml_node st = add(p, "Staff");
                st.append_attribute("id") = si + 1;
                pugi::xml_node type = add(st, "StaffType");
                if (!sd.strings.empty()) {
                    // As MuseScore writes a tablature of its own
                    type.append_attribute("group") = "tablature";
                    add(type, "name", sd.strings.size() == 4 ? "tab4StrCommon" : "tab6StrCommon");
                    add(type, "lines", int(sd.strings.size()));
                    add(type, "lineDistance", "1.5");
                    add(type, "durations", 0);
                    add(type, "fretUseTextStyle", 1);
                    add(type, "fretTextStyle", "tab_fret_number");
                    add(type, "linesThrough", 0);
                    add(type, "minimStyle", 1);
                    add(type, "onLines", 1);
                    add(type, "showRests", 0);
                    add(type, "stemsDown", 1);
                    add(type, "stemsThrough", 0);
                    add(type, "upsideDown", 0);
                    add(type, "useNumbers", 1);
                } else {
                    type.append_attribute("group") = "pitched";
                    add(type, "name", "stdNormal");
                    if (sd.lines != 5) add(type, "lines", sd.lines);
                    if (sd.clef.shape == 'P' || sd.clef.shape == 'T')
                        w->add("percussion and tablature staves written as normal staves");
                }
                int col = 0;
                for (const Group &g : score.groups) {
                    if (g.staves.empty() || g.staves.front() != sd.n) continue;
                    int type = g.symbol == "brace" ? 1 : g.symbol == "bracket" ? 0 : g.symbol == "bracketsq" ? 2 : g.symbol == "line" ? 3 : -1;
                    if (type < 0) continue;
                    pugi::xml_node b = add(st, "bracket");
                    b.append_attribute("type") = type;
                    b.append_attribute("span") = int(g.staves.size());
                    b.append_attribute("col") = col++;
                    b.append_attribute("visible") = 1;
                }
                for (const Group &g : score.groups) {
                    if (!g.barThru) continue;
                    auto it = std::find(g.staves.begin(), g.staves.end(), sd.n);
                    if (it != g.staves.end() && it + 1 != g.staves.end()) {
                        add(st, "barLineSpan", 1);
                        break;
                    }
                }
            }
            const StaffDef &first = score.staffDefs[part.front()];
            std::string name = first.label.empty() && !first.strings.empty() ? "Tab" : first.label;
            add(p, "trackName", name.empty() ? "Piano" : name);
            pugi::xml_node ins = add(p, "Instrument");
            ins.append_attribute("id") = "piano";
            if (!name.empty()) add(ins, "longName", name);
            if (!first.labelAbbr.empty()) add(ins, "shortName", first.labelAbbr);
            add(ins, "trackName", name.empty() ? "Piano" : name);
            add(ins, "minPitchP", 21);
            add(ins, "maxPitchP", 108);
            add(ins, "minPitchA", 21);
            add(ins, "maxPitchA", 108);
            add(ins, "instrumentId", "keyboard.piano");
            if (!first.strings.empty()) {
                pugi::xml_node strings = add(ins, "StringData");
                add(strings, "frets", 24);
                for (auto name = first.strings.rbegin(); name != first.strings.rend(); ++name) add(strings, "string", nameMidi(*name));
            }
            for (int k = 0; k < int(part.size()); ++k) {
                const Clef &c = score.staffDefs[part[k]].clef;
                std::string t = clefType(c, w);
                if (t != "G") add(ins, "clef", t).append_attribute("staff") = k + 1;
            }
            pugi::xml_node ch = add(ins, "Channel");
            add(ch, "program").append_attribute("value") = 0;
        }

        for (int si = 0; si < int(score.staffDefs.size()); ++si) {
            const StaffDef &sd = score.staffDefs[si];
            pugi::xml_node st = add(sc, "Staff");
            st.append_attribute("id") = si + 1;
            if (si == 0 && (!score.title.empty() || !score.composer.empty() || !score.subtitle.empty() || !score.lyricist.empty())) {
                pugi::xml_node box = add(st, "VBox");
                add(box, "height", 10);
                auto text = [&](const char *style, const std::string &value) {
                    if (value.empty()) return;
                    pugi::xml_node t = add(box, "Text");
                    add(t, "style", style);
                    add(t, "text", value);
                };
                text("title", score.title);
                text("subtitle", score.subtitle);
                text("composer", score.composer);
                text("poet", score.lyricist); // MuseScore's name for the lyricist style
            }
            for (int mi = 0; mi < int(score.measures.size()); ++mi) {
                const Measure &m = score.measures[mi];
                pugi::xml_node mn = add(st, "Measure");
                if (measureLen[mi] != measureMeter[mi].len()) mn.append_attribute("len") = measureLen[mi].str().c_str();
                if (si == 0) {
                    bool startRepeat = m.left == "rptstart" || m.left == "rptboth" ||
                                       (mi > 0 && score.measures[mi - 1].right == "rptboth");
                    if (startRepeat) add(mn, "startRepeat");
                    // Stage directions, as MuseScore's markers and jumps
                    for (const Control &c : m.controls) {
                        if (c.kind != Control::Mark) continue;
                        if (c.mark.rfind("dc", 0) == 0 || c.mark.rfind("ds", 0) == 0) {
                            pugi::xml_node j = add(mn, "Jump");
                            add(j, "text", c.text);
                            add(j, "jumpTo", c.mark[1] == 'c' ? "start" : "segno");
                            const bool toCoda = c.mark.ends_with("Coda"), toFine = c.mark.ends_with("Fine");
                            add(j, "style", "repeat_right");
                            add(j, "playUntil", toFine ? "fine" : toCoda ? "coda" : "end");
                            add(j, "continueAt", toCoda ? "codab" : "");
                        } else {
                            pugi::xml_node k = add(mn, "Marker");
                            const std::string type = c.mark == "coda" ? "codab" : c.mark == "toCoda" ? "coda" : c.mark;
                            add(k, "markerType", type);
                            // The segno and coda at the start, the others at the end
                            add(k, "style", c.mark == "segno" || c.mark == "coda" ? "repeat_left" : "repeat_right");
                            if (c.mark == "segno" || c.mark == "coda") add(add(k, "text"), "sym", c.mark);
                            else add(k, "text", c.text);
                            add(k, "label", type);
                        }
                    }
                    if (m.right == "rptend" || m.right == "rptboth") add(mn, "endRepeat", 2);
                    bool pickup = mi == 0 && measureLen[mi] < measureMeter[mi].len();
                    if (pickup || m.irregular)
                        add(mn, "irregular", 1);
                }
                int smi = -1;
                for (int k = 0; k < int(m.staves.size()); ++k)
                    if (m.staves[k].n == sd.n) smi = k;
                std::vector<std::pair<int, int>> voices; // (voice, layer index)
                if (smi >= 0)
                    for (int li = 0; li < int(m.staves[smi].layers.size()); ++li) {
                        auto v = voiceOf.find({mi, smi, li});
                        if (v != voiceOf.end()) voices.push_back({v->second, li});
                    }
                std::sort(voices.begin(), voices.end());
                if (voices.empty() || voices.front().first != 0) voices.insert(voices.begin(), {0, -1});
                // A measure repeat (%) is counted on the measure, before its voices
                if (smi >= 0 && !m.staves[smi].layers.empty() && m.staves[smi].layers[0].events.size() == 1
                    && m.staves[smi].layers[0].events[0].repeat)
                    add(mn, "measureRepeatCount", 1);
                for (auto [v, li] : voices) addVoice(mn, mi, si, smi, li, v);
            }
        }
        std::ostringstream os;
        doc.save(os, "  ", pugi::format_default, pugi::encoding_utf8);
        return os.str();
    }
};

} // namespace

std::string writeMscx(const Score &score, const Options &options, Warnings *warnings)
{
    Writer wr{score, options, warnings};
    return wr.run();
}

} // namespace mscz
