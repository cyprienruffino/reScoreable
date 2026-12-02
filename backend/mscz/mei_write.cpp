// Score -> MEI 5
#include "internal.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>

namespace mscz {

namespace {

const int kSharpOrder[7] = {3, 0, 4, 1, 5, 2, 6}; // F C G D A E B

int keyAlter(int key, int step)
{
    for (int i = 0; i < 7; ++i) {
        if (key > i && kSharpOrder[i] == step) return 1;
        if (key < -i && kSharpOrder[6 - i] == step) return -1;
    }
    return 0;
}

std::string durString(int dur)
{
    if (dur == 0) return "breve";
    if (dur == -1) return "long";
    return std::to_string(dur);
}

std::string number(double v)
{
    std::ostringstream os;
    os.precision(10);
    os << v;
    return os.str();
}

struct Writer {
    const Score &score;
    Warnings *w;
    std::set<std::string> ids;
    int key = 0;
    Meter meter;

    void setId(pugi::xml_node n, const std::string &id)
    {
        if (!id.empty()) n.append_attribute("xml:id") = id.c_str();
    }

    void clefAttrs(pugi::xml_node n, const Clef &c, const char *prefix)
    {
        std::string p = prefix;
        std::string shape = c.shape == 'P' ? "perc" : c.shape == 'T' ? "TAB" : std::string(1, c.shape);
        n.append_attribute((p + "shape").c_str()) = shape.c_str();
        if (c.shape != 'P') n.append_attribute((p + "line").c_str()) = c.line;
        if (c.dis) {
            n.append_attribute((p + "dis").c_str()) = c.dis;
            n.append_attribute((p + "dis.place").c_str()) = c.disAbove ? "above" : "below";
        }
    }

    void meterAttrs(pugi::xml_node n, const Meter &m)
    {
        n.append_attribute("meter.count") = m.count;
        n.append_attribute("meter.unit") = m.unit;
        if (!m.sym.empty()) n.append_attribute("meter.sym") = m.sym.c_str();
    }

    void staffDef(pugi::xml_node parent, const StaffDef &sd, const Clef &clef)
    {
        pugi::xml_node n = parent.append_child("staffDef");
        n.append_attribute("n") = sd.n;
        n.append_attribute("lines") = sd.lines;
        if (sd.tabOf) {
            // Filled from its staff when read (reScoreable makes it)
            n.append_attribute("type") = ("tab-of-" + std::to_string(sd.tabOf)).c_str();
            n.append_attribute("notationtype") = "tab.guitar";
            n.append_attribute("clef.shape") = "TAB";
            n.append_attribute("clef.line") = sd.lines;
            std::string names;
            for (const std::string &name : sd.strings) names += (names.empty() ? "" : " ") + name;
            n.append_attribute("tab.strings") = names.c_str();
            n.append_attribute("spacing") = 8;
            return;
        }
        clefAttrs(n, clef, "clef.");
        // MuseScore draws no key signature on percussion staves
        if (clef.shape == 'P') n.append_attribute("keysig") = "0";
        // MEI 5 labels are elements (Verovio only reads @label in MEI 3 files)
        if (!sd.label.empty()) n.append_child("label").append_child(pugi::node_pcdata).set_value(sd.label.c_str());
        if (!sd.labelAbbr.empty()) n.append_child("labelAbbr").append_child(pugi::node_pcdata).set_value(sd.labelAbbr.c_str());
    }

    // Staff groups, outermost first
    void staffGrp(pugi::xml_node parent, const std::vector<int> &staves, std::vector<const Group *> groups, const Measure *first)
    {
        for (size_t i = 0; i < staves.size();) {
            int n = staves[i];
            const Group *g = nullptr;
            for (const Group *c : groups) {
                if (c->staves.empty() || c->staves.front() != n) continue;
                // the group's staves must follow in order
                bool contiguous = i + c->staves.size() <= staves.size();
                for (size_t k = 0; contiguous && k < c->staves.size(); ++k)
                    if (staves[i + k] != c->staves[k]) contiguous = false;
                if (contiguous && (!g || c->staves.size() > g->staves.size())) g = c;
            }
            if (g && g->staves.size() < staves.size()) {
                pugi::xml_node grp = parent.append_child("staffGrp");
                if (g->symbol != "none") grp.append_attribute("symbol") = g->symbol.c_str();
                grp.append_attribute("bar.thru") = g->barThru ? "true" : "false";
                std::vector<const Group *> rest;
                for (const Group *c : groups)
                    if (c != g) rest.push_back(c);
                staffGrp(grp, g->staves, rest, first);
                i += g->staves.size();
                continue;
            }
            if (g) { // the group spans all of `staves`: it is the parent
                if (g->symbol != "none") parent.append_attribute("symbol") = g->symbol.c_str();
                parent.append_attribute("bar.thru") = g->barThru ? "true" : "false";
                std::vector<const Group *> rest;
                for (const Group *c : groups)
                    if (c != g) rest.push_back(c);
                groups = rest;
                continue; // retry the same staff with the remaining groups
            }
            for (const StaffDef &sd : score.staffDefs)
                if (sd.n == n) {
                    Clef c = sd.clef;
                    if (first) {
                        auto it = first->clefs.find(n);
                        if (it != first->clefs.end()) c = it->second;
                    }
                    staffDef(parent, sd, c);
                }
            ++i;
        }
    }

    // Beat grouping for automatic beams
    Frac beatGroup() const
    {
        if (meter.unit == 8 && meter.count % 3 == 0 && meter.count > 3) return Frac(3, 8);
        if (meter.unit == 8 && meter.count <= 3) return Frac(meter.count, 8);
        if (meter.unit == 2) return Frac(1, 2);
        if (meter.unit == 16) return Frac(meter.count % 3 == 0 ? 3 : 2, 16);
        return Frac(1, 4);
    }

    static bool beamable(const Event &e) { return e.kind == Event::Chord && !e.grace && e.dur >= 8; }

    void writeNote(pugi::xml_node n, const Note &note, std::map<std::pair<int, int>, int> &memory, bool inChord)
    {
        setId(n, note.id);
        n.append_attribute("pname") = std::string(1, stepName(note.step)).c_str();
        n.append_attribute("oct") = note.oct;
        if (!note.accid.empty()) {
            if (note.cautionary) {
                pugi::xml_node a = n.append_child("accid");
                a.append_attribute("accid") = note.accid.c_str();
                a.append_attribute("func") = "caution";
            } else {
                n.append_attribute("accid") = note.accid.c_str();
            }
        } else {
            auto it = memory.find({note.step, note.oct});
            int implied = it != memory.end() ? it->second : keyAlter(key, note.step);
            if (note.alter != 0 || implied != 0) n.append_attribute("accid.ges") = alterAccid(note.alter).c_str();
        }
        memory[{note.step, note.oct}] = note.alter;
        if (!note.tieTo.empty() && note.tieEnd) n.append_attribute("tie") = "m";
        else if (!note.tieTo.empty()) n.append_attribute("tie") = "i";
        else if (note.tieEnd) n.append_attribute("tie") = "t";
        if (note.slash) n.append_attribute("head.shape") = "slash";
        if (note.string > 0 && note.fret >= 0) {
            n.append_attribute("tab.course") = note.string;
            n.append_attribute("tab.fret") = note.fret;
        }
        (void)inChord;
    }

    void writeLyrics(pugi::xml_node n, const Event &ev)
    {
        for (const Lyric &l : ev.lyrics) {
            pugi::xml_node v = n.append_child("verse");
            v.append_attribute("n") = l.verse;
            pugi::xml_node s = v.append_child("syl");
            if (l.wordpos) s.append_attribute("wordpos") = std::string(1, l.wordpos).c_str();
            if (l.extender) s.append_attribute("con") = "u";
            else if (l.wordpos == 'i' || l.wordpos == 'm') s.append_attribute("con") = "d";
            s.append_child(pugi::node_pcdata).set_value(l.text.c_str());
        }
    }

    bool inTab = false; // writing a tablature staff

    void writeEvent(pugi::xml_node parent, const Event &ev, std::map<std::pair<int, int>, int> &memory)
    {
        switch (ev.kind) {
        case Event::ClefChange: {
            pugi::xml_node c = parent.append_child("clef");
            clefAttrs(c, ev.clef, "");
            return;
        }
        case Event::MRest: {
            pugi::xml_node r = parent.append_child(ev.repeat ? "mRpt" : ev.visible && !inTab ? "mRest" : "mSpace");
            setId(r, ev.id);
            if (ev.repeat) r.append_attribute("num.visible") = "false";
            return;
        }
        case Event::Rest:
        case Event::Space: {
            pugi::xml_node r = parent.append_child(ev.kind == Event::Rest && !inTab ? "rest" : "space");
            setId(r, ev.id);
            r.append_attribute("dur") = durString(ev.dur).c_str();
            if (ev.dots) r.append_attribute("dots") = ev.dots;
            return;
        }
        case Event::Chord: break;
        }
        // Notes from the top, as MEI editors usually write them? Keep ascending.
        std::vector<int> order(ev.notes.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return ev.notes[a].midi() < ev.notes[b].midi(); });
        pugi::xml_node c;
        if (inTab) {
            // Frets: a group of notes on strings
            c = parent.append_child("tabGrp");
            setId(c, ev.id);
            c.append_attribute("dur") = durString(ev.dur).c_str();
            if (ev.dots) c.append_attribute("dots") = ev.dots;
            for (int i : order) writeNote(c.append_child("note"), ev.notes[i], memory, true);
        } else if (ev.notes.size() == 1) {
            c = parent.append_child("note");
            c.append_attribute("dur") = durString(ev.dur).c_str();
            if (ev.dots) c.append_attribute("dots") = ev.dots;
            if (ev.grace) c.append_attribute("grace") = ev.grace == 'u' ? "unacc" : "acc";
            writeNote(c, ev.notes[0], memory, false);
            if (ev.noStem) c.append_attribute("stem.visible") = "false";
            for (const std::string &a : ev.artics) c.append_child("artic").append_attribute("artic") = a.c_str();
            writeLyrics(c, ev);
        } else {
            c = parent.append_child("chord");
            setId(c, ev.id);
            c.append_attribute("dur") = durString(ev.dur).c_str();
            if (ev.dots) c.append_attribute("dots") = ev.dots;
            if (ev.grace) c.append_attribute("grace") = ev.grace == 'u' ? "unacc" : "acc";
            for (const std::string &a : ev.artics) c.append_child("artic").append_attribute("artic") = a.c_str();
            bool first = true;
            for (int i : order) {
                pugi::xml_node n = c.append_child("note");
                writeNote(n, ev.notes[i], memory, true);
                if (first) writeLyrics(n, ev);
                first = false;
            }
        }
    }

    // Events [b, e) at tuplet depth `depth`
    void writeSeq(pugi::xml_node parent, const Layer &layer, int b, int e, int depth, std::map<std::pair<int, int>, int> &memory)
    {
        Frac group = beatGroup();
        for (int i = b; i < e;) {
            const Event &ev = layer.events[i];
            if (int(ev.tuplets.size()) > depth) {
                int ti = ev.tuplets[depth];
                int j = i;
                while (j < e && int(layer.events[j].tuplets.size()) > depth && layer.events[j].tuplets[depth] == ti) ++j;
                const Tuplet &tu = layer.tuplets[ti];
                pugi::xml_node t = parent.append_child("tuplet");
                t.append_attribute("num") = tu.num;
                t.append_attribute("numbase") = tu.numbase;
                // beam the tuplet's own content when it is all beamable
                bool all = true;
                int count = 0;
                for (int k = i; k < j; ++k) {
                    if (int(layer.events[k].tuplets.size()) != depth + 1 || !beamable(layer.events[k])) all = false;
                    ++count;
                }
                if (all && count > 1) {
                    pugi::xml_node beam = t.append_child("beam");
                    for (int k = i; k < j; ++k) writeEvent(beam, layer.events[k], memory);
                } else {
                    writeSeq(t, layer, i, j, depth + 1, memory);
                }
                i = j;
                continue;
            }
            // a beam: consecutive beamable events in the same beat group
            if (beamable(ev) && depth == 0) {
                Frac g0 = Frac((ev.onset / group).n / (ev.onset / group).d) * group;
                int j = i + 1;
                while (j < e) {
                    const Event &n = layer.events[j];
                    if (!beamable(n) || int(n.tuplets.size()) > depth || n.beamBreak || n.beamStart) break;
                    Frac gn = Frac((n.onset / group).n / (n.onset / group).d) * group;
                    if (gn != g0) break;
                    ++j;
                }
                if (j - i > 1) {
                    pugi::xml_node beam = parent.append_child("beam");
                    for (int k = i; k < j; ++k) writeEvent(beam, layer.events[k], memory);
                    i = j;
                    continue;
                }
            } else if (beamable(ev) && depth > 0) {
                int j = i + 1;
                while (j < e && beamable(layer.events[j]) && int(layer.events[j].tuplets.size()) == depth) ++j;
                if (j - i > 1) {
                    pugi::xml_node beam = parent.append_child("beam");
                    for (int k = i; k < j; ++k) writeEvent(beam, layer.events[k], memory);
                    i = j;
                    continue;
                }
            }
            writeEvent(parent, ev, memory);
            ++i;
        }
    }

    std::string tstamp(const Frac &pos) const { return number(pos.toDouble() * meter.unit + 1.0); }

    const Event *eventAt(const Measure &m, int staff, int layer, const Frac &pos) const
    {
        const Event *any = nullptr;
        for (const StaffMeasure &s : m.staves) {
            if (s.n != staff) continue;
            for (const Layer &l : s.layers)
                for (const Event &e : l.events)
                    if (e.isChordRest() && !e.grace && e.kind != Event::Space && e.onset == pos) {
                        if (l.n == layer) return &e;
                        if (!any) any = &e;
                    }
        }
        return any;
    }

    std::string run()
    {
        pugi::xml_document doc;
        pugi::xml_node decl = doc.append_child(pugi::node_declaration);
        decl.append_attribute("version") = "1.0";
        decl.append_attribute("encoding") = "UTF-8";
        pugi::xml_node mei = doc.append_child("mei");
        mei.append_attribute("xmlns") = "http://www.music-encoding.org/ns/mei";
        mei.append_attribute("meiversion") = "5.1";
        pugi::xml_node head = mei.append_child("meiHead");
        pugi::xml_node fd = head.append_child("fileDesc");
        pugi::xml_node ts = fd.append_child("titleStmt");
        ts.append_child("title").append_child(pugi::node_pcdata).set_value(score.title.c_str());
        if (!score.subtitle.empty()) {
            pugi::xml_node t = ts.append_child("title");
            t.append_attribute("type") = "subtitle";
            t.append_child(pugi::node_pcdata).set_value(score.subtitle.c_str());
        }
        if (!score.composer.empty() || !score.lyricist.empty()) {
            pugi::xml_node rs = ts.append_child("respStmt");
            if (!score.composer.empty()) {
                pugi::xml_node p = rs.append_child("persName");
                p.append_attribute("role") = "composer";
                p.append_child(pugi::node_pcdata).set_value(score.composer.c_str());
            }
            if (!score.lyricist.empty()) {
                pugi::xml_node p = rs.append_child("persName");
                p.append_attribute("role") = "lyricist";
                p.append_child(pugi::node_pcdata).set_value(score.lyricist.c_str());
            }
        }
        fd.append_child("pubStmt");
        pugi::xml_node sc = mei.append_child("music").append_child("body").append_child("mdiv").append_child("score");
        pugi::xml_node sd = sc.append_child("scoreDef");
        key = score.key;
        meter = score.meter;
        sd.append_attribute("keysig") = keySigString(key).c_str();
        meterAttrs(sd, meter);
        std::vector<int> staves;
        for (const StaffDef &d : score.staffDefs) staves.push_back(d.n);
        std::vector<const Group *> groups;
        for (const Group &g : score.groups) groups.push_back(&g);
        staffGrp(sd.append_child("staffGrp"), staves, groups, score.measures.empty() ? nullptr : &score.measures[0]);

        pugi::xml_node section = sc.append_child("section");
        for (size_t mi = 0; mi < score.measures.size(); ++mi) {
            const Measure &m = score.measures[mi];
            bool keyChange = mi > 0 && m.key && *m.key != key;
            bool meterChange = mi > 0 && m.meter && *m.meter != meter;
            if (keyChange || meterChange) {
                pugi::xml_node change = section.append_child("scoreDef");
                if (keyChange) {
                    key = *m.key;
                    change.append_attribute("keysig") = keySigString(key).c_str();
                }
                if (meterChange) {
                    meter = *m.meter;
                    meterAttrs(change, meter);
                }
            }
            pugi::xml_node mn = section.append_child("measure");
            mn.append_attribute("xml:id") = ("m" + std::to_string(mi + 1)).c_str();
            mn.append_attribute("n") = m.n.empty() ? std::to_string(mi + 1).c_str() : m.n.c_str();
            if (m.len != meter.len()) mn.append_attribute("metcon") = "false";
            if (!m.left.empty()) mn.append_attribute("left") = m.left.c_str();
            if (!m.right.empty()) mn.append_attribute("right") = m.right.c_str();
            for (const StaffMeasure &s : m.staves) {
                inTab = std::any_of(score.staffDefs.begin(), score.staffDefs.end(), [&](const StaffDef &d) { return d.n == s.n && d.tabOf; });
                pugi::xml_node st = mn.append_child("staff");
                st.append_attribute("n") = s.n;
                std::map<std::pair<int, int>, int> memory; // shared by the layers
                bool firstLayer = true;
                for (const Layer &l : s.layers) {
                    pugi::xml_node ln = st.append_child("layer");
                    ln.append_attribute("n") = l.n;
                    if (firstLayer && mi > 0) {
                        auto it = m.clefs.find(s.n);
                        if (it != m.clefs.end()) clefAttrs(ln.append_child("clef"), it->second, "");
                    }
                    firstLayer = false;
                    writeSeq(ln, l, 0, int(l.events.size()), 0, memory);
                }
            }
            for (const Control &c : m.controls) writeControl(mn, m, c);
            for (const StaffMeasure &s : m.staves)
                for (const Layer &l : s.layers)
                    for (const Event &e : l.events)
                        if (e.fermata) {
                            pugi::xml_node f = mn.append_child("fermata");
                            f.append_attribute("staff") = s.n;
                            f.append_attribute("startid") = ("#" + firstNoteOrId(e)).c_str();
                            if (e.fermata == 'b') {
                                f.append_attribute("place") = "below";
                                f.append_attribute("form") = "inv";
                            }
                        }
        }
        std::ostringstream os;
        doc.save(os, "  ", pugi::format_default, pugi::encoding_utf8);
        return os.str();
    }

    // Single notes are written as <note>, which carry the note's id
    static std::string firstNoteOrId(const Event &e)
    {
        if (e.kind == Event::Chord && e.notes.size() == 1) return e.notes[0].id;
        return e.id;
    }

    std::string refOf(const std::string &eventId) const
    {
        auto it = index.find(eventId);
        if (it == index.end()) return eventId;
        const Loc &l = it->second;
        const Event &e = score.measures[l.measure].staves[l.staff].layers[l.layer].events[l.event];
        return firstNoteOrId(e);
    }

    std::map<std::string, Loc> index;

    void writeControl(pugi::xml_node mn, const Measure &m, const Control &c)
    {
        const char *name = nullptr;
        switch (c.kind) {
        case Control::Dynam: name = "dynam"; break;
        case Control::Harm: name = "harm"; break;
        case Control::Dir: name = "dir"; break;
        case Control::Reh: name = "reh"; break;
        case Control::Tempo: name = "tempo"; break;
        case Control::Slur: name = "slur"; break;
        case Control::Mark: name = "repeatMark"; break;
        }
        if (c.kind == Control::Mark) {
            static const std::map<std::string, const char *> funcs = { { "segno", "segno" }, { "coda", "coda" }, { "toCoda", "coda" },
                { "fine", "fine" }, { "dc", "daCapo" }, { "dcFine", "daCapoAlFine" }, { "dcCoda", "daCapo" }, { "ds", "dalSegno" },
                { "dsFine", "dalSegno" }, { "dsCoda", "dalSegno" } };
            pugi::xml_node n = mn.append_child(name);
            n.append_attribute("type") = c.mark.c_str();
            n.append_attribute("func") = funcs.count(c.mark) ? funcs.at(c.mark) : "segno";
            n.append_attribute("staff") = c.staff;
            n.append_attribute("place") = "above";
            n.append_attribute("tstamp") = tstamp(markAtEnd(c.mark) ? m.len : Frac(0)).c_str();
            if (!markText(c.mark).empty()) {
                pugi::xml_node rend = n.append_child("rend");
                if (markAtEnd(c.mark)) rend.append_attribute("halign") = "right";
                rend.append_child(pugi::node_pcdata).set_value(markText(c.mark).c_str());
            }
            return;
        }
        if (c.kind == Control::Slur) {
            if (!index.count(c.startid) || !index.count(c.endid)) return;
            pugi::xml_node n = mn.append_child(name);
            n.append_attribute("staff") = c.staff;
            n.append_attribute("startid") = ("#" + refOf(c.startid)).c_str();
            n.append_attribute("endid") = ("#" + refOf(c.endid)).c_str();
            return;
        }
        pugi::xml_node n = mn.append_child(name);
        n.append_attribute("staff") = c.staff;
        if (c.place == 'a') n.append_attribute("place") = "above";
        if (c.place == 'b') n.append_attribute("place") = "below";
        std::string start = c.startid;
        if (start.empty() || !index.count(start)) {
            const Event *e = eventAt(m, c.staff, c.layer, c.pos);
            start = e ? e->id : "";
        }
        if (!start.empty()) n.append_attribute("startid") = ("#" + refOf(start)).c_str();
        else n.append_attribute("tstamp") = tstamp(c.pos).c_str(); // Verovio warns about both
        if (c.kind == Control::Tempo && c.mm > 0) {
            n.append_attribute("mm") = number(c.mm).c_str();
            n.append_attribute("mm.unit") = c.mmUnit;
        }
        n.append_child(pugi::node_pcdata).set_value(c.text.c_str());
    }
};

} // namespace

std::string writeMei(const Score &score, Warnings *warnings)
{
    Writer wr{score, warnings};
    wr.index = indexIds(score);
    return wr.run();
}

} // namespace mscz
