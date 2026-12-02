// Score -> MusicXML 4.0 (partwise), for other apps: a part per staff, the
// notes, rests, chords, voices, tuplets, ties, slurs, articulations,
// fermatas, lyrics, chord symbols, dynamics, texts, tempos, rehearsal marks,
// repeats and barlines.
#include "internal.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cmath>
#include <map>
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

pugi::xml_node add(pugi::xml_node parent, const char *name, int64_t value) { return add(parent, name, std::to_string(value)); }

const char *typeName(int dur)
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

const char *accidentalName(const std::string &accid)
{
    if (accid == "s") return "sharp";
    if (accid == "f") return "flat";
    if (accid == "n") return "natural";
    if (accid == "ss" || accid == "x") return "double-sharp";
    if (accid == "ff") return "flat-flat";
    return nullptr;
}

void writeClef(pugi::xml_node attributes, const Clef &clef)
{
    pugi::xml_node c = add(attributes, "clef");
    if (clef.shape == 'P') {
        add(c, "sign", "percussion");
        return;
    }
    if (clef.shape == 'T') {
        add(c, "sign", "TAB");
        return;
    }
    add(c, "sign", std::string(1, clef.shape));
    add(c, "line", clef.line);
    if (clef.dis) {
        add(c, "clef-octave-change", (clef.dis == 15 ? 2 : 1) * (clef.disAbove ? 1 : -1));
    }
}

void writeTime(pugi::xml_node attributes, const Meter &meter)
{
    pugi::xml_node t = add(attributes, "time");
    if (!meter.sym.empty()) {
        t.append_attribute("symbol") = meter.sym.c_str();
    }
    add(t, "beats", meter.count);
    add(t, "beat-type", meter.unit);
}

// A chord symbol's root and bass: "F#m7/C#" -> F, 1, "m7", C, 1
struct ChordSymbol {
    char root = 0, bass = 0;
    int rootAlter = 0, bassAlter = 0;
    std::string suffix;
};

ChordSymbol parseChord(const std::string &text)
{
    ChordSymbol c;
    size_t at = 0;
    auto note = [&](char *step, int *alter) {
        if (at < text.size() && text[at] >= 'A' && text[at] <= 'G') {
            *step = text[at++];
            while (at < text.size() && (text[at] == '#' || text[at] == 'b')) {
                *alter += text[at++] == '#' ? 1 : -1;
            }
        }
    };
    note(&c.root, &c.rootAlter);
    const size_t slash = text.rfind('/');
    const size_t end = slash != std::string::npos && slash > at ? slash : text.size();
    c.suffix = text.substr(std::min(at, text.size()), end > at ? end - at : 0);
    if (end < text.size()) {
        at = end + 1;
        note(&c.bass, &c.bassAlter);
    }
    return c;
}

// MusicXML's name of a chord's kind, from its spelling (the text keeps how
// it's written)
std::string kindOf(const std::string &suffix)
{
    static const std::vector<std::pair<std::string, std::string>> kinds = {
        { "m7b5", "half-diminished" }, { "-7b5", "half-diminished" }, { "\xc3\xb8", "half-diminished" },
        { "dim7", "diminished-seventh" }, { "\xc2\xb0" "7", "diminished-seventh" }, { "o7", "diminished-seventh" },
        { "mmaj7", "major-minor" }, { "mM7", "major-minor" }, { "-maj7", "major-minor" },
        { "maj13", "major-13th" }, { "maj9", "major-ninth" }, { "maj7", "major-seventh" }, { "M7", "major-seventh" },
        { "\xce\x94", "major-seventh" },
        { "m13", "minor-13th" }, { "m11", "minor-11th" }, { "m9", "minor-ninth" }, { "m7", "minor-seventh" },
        { "-7", "minor-seventh" }, { "m6", "minor-sixth" }, { "m", "minor" }, { "-", "minor" },
        { "dim", "diminished" }, { "\xc2\xb0", "diminished" }, { "o", "diminished" },
        { "aug", "augmented" }, { "+", "augmented" },
        { "sus2", "suspended-second" }, { "7sus4", "suspended-fourth" }, { "sus4", "suspended-fourth" }, { "sus", "suspended-fourth" },
        { "13", "dominant-13th" }, { "11", "dominant-11th" }, { "9", "dominant-ninth" }, { "69", "major-sixth" },
        { "6", "major-sixth" }, { "7", "dominant" },
    };
    if (suffix.empty()) {
        return "major";
    }
    for (const auto &[start, kind] : kinds) {
        if (suffix.rfind(start, 0) == 0) {
            return kind;
        }
    }
    return "other";
}

// How many divisions of a quarter note make every length a whole number
int64_t divisionsOf(const Score &score)
{
    int64_t divisions = 1;
    auto need = [&](const Frac &f) {
        const Frac quarters = f * Frac(4);
        divisions = std::lcm(divisions, quarters.d);
    };
    for (const Measure &m : score.measures) {
        need(m.len);
        for (const StaffMeasure &sm : m.staves) {
            for (const Layer &l : sm.layers) {
                for (const Event &e : l.events) {
                    need(e.len);
                    need(e.onset);
                }
            }
        }
        for (const Control &c : m.controls) {
            need(c.pos);
        }
    }
    return std::min<int64_t>(divisions, 100800);
}

class Writer {
public:
    Writer(const Score &score, Warnings *w)
        : m_score(score)
        , m_w(w)
        , m_divisions(divisionsOf(score))
    {
    }

    std::string write()
    {
        pugi::xml_document doc;
        pugi::xml_node decl = doc.prepend_child(pugi::node_declaration);
        decl.append_attribute("version") = "1.0";
        decl.append_attribute("encoding") = "UTF-8";
        pugi::xml_node type = doc.append_child(pugi::node_doctype);
        type.set_value("score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\"");
        pugi::xml_node root = add(doc, "score-partwise");
        root.append_attribute("version") = "4.0";
        if (!m_score.title.empty()) {
            add(add(root, "work"), "work-title", m_score.title);
        }
        pugi::xml_node identification = add(root, "identification");
        if (!m_score.composer.empty()) {
            add(identification, "creator", m_score.composer).append_attribute("type") = "composer";
        }
        if (!m_score.lyricist.empty()) {
            add(identification, "creator", m_score.lyricist).append_attribute("type") = "lyricist";
        }
        add(add(identification, "encoding"), "software", "reScoreable");

        // A part per staff; staff groups as part groups
        pugi::xml_node list = add(root, "part-list");
        int groupNumber = 0;
        for (const StaffDef &sd : m_score.staffDefs) {
            for (const Group &g : m_score.groups) {
                if (!g.staves.empty() && g.staves.front() == sd.n && g.staves.size() > 1) {
                    pugi::xml_node group = add(list, "part-group");
                    group.append_attribute("type") = "start";
                    group.append_attribute("number") = ++groupNumber;
                    if (g.symbol == "brace" || g.symbol == "bracket" || g.symbol == "line") {
                        add(group, "group-symbol", g.symbol);
                    } else if (g.symbol == "bracketsq") {
                        add(group, "group-symbol", "square");
                    }
                    add(group, "group-barline", g.barThru ? "yes" : "no");
                    m_groupEnds[g.staves.back()].push_back(groupNumber);
                }
            }
            pugi::xml_node part = add(list, "score-part");
            part.append_attribute("id") = partId(sd.n).c_str();
            add(part, "part-name", sd.label.empty() ? (sd.strings.empty() ? "Staff " + std::to_string(sd.n) : "Tab") : sd.label);
            if (!sd.labelAbbr.empty()) {
                add(part, "part-abbreviation", sd.labelAbbr);
            }
            for (int number : m_groupEnds[sd.n]) {
                pugi::xml_node group = add(list, "part-group");
                group.append_attribute("type") = "stop";
                group.append_attribute("number") = number;
            }
        }
        for (size_t s = 0; s < m_score.staffDefs.size(); s++) {
            writePart(add(root, "part"), m_score.staffDefs[s], int(s));
        }
        std::ostringstream out;
        doc.save(out, "  ", pugi::format_indent, pugi::encoding_utf8);
        return out.str();
    }

private:
    static std::string partId(int staff) { return "P" + std::to_string(staff); }

    int64_t divisions(const Frac &f) const { return int64_t(std::llround((f * Frac(4 * m_divisions)).toDouble())); }

    void writePart(pugi::xml_node part, const StaffDef &sd, int staffIndex)
    {
        part.append_attribute("id") = partId(sd.n).c_str();
        m_tab = !sd.strings.empty();
        (void)staffIndex;
        Meter meter = m_score.meter;
        int number = 1;
        bool repeating = false;
        for (size_t mi = 0; mi < m_score.measures.size(); mi++) {
            const Measure &m = m_score.measures[mi];
            if (m.meter) {
                meter = *m.meter;
            }
            pugi::xml_node measure = add(part, "measure");
            const std::string name = m.n.empty() ? std::to_string(number) : m.n;
            measure.append_attribute("number") = name.c_str();
            if (m.irregular) {
                measure.append_attribute("implicit") = "yes";
            } else {
                number++;
            }
            const auto staff = std::find_if(m.staves.begin(), m.staves.end(), [&](const StaffMeasure &s) { return s.n == sd.n; });
            // A measure repeat (%): its measure rest marked as one
            const bool repeat = staff != m.staves.end() && !staff->layers.empty() && staff->layers[0].events.size() == 1
                && staff->layers[0].events[0].repeat;
            if (m.left == "rptstart") {
                pugi::xml_node bar = add(measure, "barline");
                bar.append_attribute("location") = "left";
                add(bar, "bar-style", "heavy-light");
                add(bar, "repeat").append_attribute("direction") = "forward";
            }
            // What starts here: the key, time and clef
            pugi::xml_node attributes;
            auto attributesNode = [&] {
                if (!attributes) {
                    attributes = add(measure, "attributes");
                }
                return attributes;
            };
            if (mi == 0) {
                add(attributesNode(), "divisions", m_divisions);
                add(add(attributesNode(), "key"), "fifths", m.key ? *m.key : m_score.key);
                writeTime(attributesNode(), meter);
                const auto clef = m.clefs.find(sd.n);
                writeClef(attributesNode(), clef != m.clefs.end() ? clef->second : sd.clef);
                if (m_tab) {
                    // Its strings: MusicXML's line 1 is the bottom one
                    pugi::xml_node details = add(attributesNode(), "staff-details");
                    add(details, "staff-lines", int(sd.strings.size()));
                    for (size_t i = 0; i < sd.strings.size(); i++) {
                        const int midi = nameMidi(sd.strings[sd.strings.size() - 1 - i]);
                        static const char *steps[12] = { "C", "C", "D", "D", "E", "F", "F", "G", "G", "A", "A", "B" };
                        pugi::xml_node tuning = add(details, "staff-tuning");
                        tuning.append_attribute("line") = int(i + 1);
                        add(tuning, "tuning-step", steps[midi % 12]);
                        if (midi % 12 == 1 || midi % 12 == 3 || midi % 12 == 6 || midi % 12 == 8 || midi % 12 == 10) {
                            add(tuning, "tuning-alter", 1);
                        }
                        add(tuning, "tuning-octave", midi / 12 - 1);
                    }
                } else if (sd.lines != 5) {
                    add(add(attributesNode(), "staff-details"), "staff-lines", sd.lines);
                }
            } else {
                if (m.key) {
                    add(add(attributesNode(), "key"), "fifths", *m.key);
                }
                if (m.meter) {
                    writeTime(attributesNode(), meter);
                }
                const auto clef = m.clefs.find(sd.n);
                if (clef != m.clefs.end()) {
                    writeClef(attributesNode(), clef->second);
                }
            }

            if (repeat != repeating) {
                pugi::xml_node style = add(add(attributesNode(), "measure-style"), "measure-repeat", repeat ? "1" : "");
                style.append_attribute("type") = repeat ? "start" : "stop";
                repeating = repeat;
            }
            if (staff != m.staves.end()) {
                writeMeasure(measure, m, *staff, sd.n);
            } else {
                pugi::xml_node note = add(measure, "note");
                add(note, "rest").append_attribute("measure") = "yes";
                add(note, "duration", divisions(m.len));
            }
            if (m.right == "rptend" || m.right == "dbl" || m.right == "end" || m.right == "invis") {
                pugi::xml_node bar = add(measure, "barline");
                bar.append_attribute("location") = "right";
                add(bar, "bar-style", m.right == "dbl" ? "light-light" : m.right == "invis" ? "none" : "light-heavy");
                if (m.right == "rptend") {
                    add(bar, "repeat").append_attribute("direction") = "backward";
                }
            }
        }
    }

    // The controls of this staff, by position: written before the first
    // event starting there or after
    void writeDirections(pugi::xml_node measure, const Measure &m, int staff, const Frac &from, const Frac &until,
        std::set<const Control *> *done)
    {
        for (const Control &c : m.controls) {
            if (c.staff != staff || c.kind == Control::Slur || done->count(&c) || c.pos >= until) {
                continue;
            }
            done->insert(&c);
            const int64_t offset = divisions(c.pos) - divisions(from);
            if (c.kind == Control::Harm) {
                const ChordSymbol chord = parseChord(c.text);
                pugi::xml_node harmony = add(measure, "harmony");
                if (!chord.root) {
                    pugi::xml_node root = add(harmony, "root");
                    add(root, "root-step", "C").append_attribute("text") = c.text.c_str();
                    add(harmony, "kind", "none");
                } else {
                    pugi::xml_node root = add(harmony, "root");
                    add(root, "root-step", std::string(1, chord.root));
                    if (chord.rootAlter) {
                        add(root, "root-alter", chord.rootAlter);
                    }
                    add(harmony, "kind", kindOf(chord.suffix)).append_attribute("text") = chord.suffix.c_str();
                    if (chord.bass) {
                        pugi::xml_node bass = add(harmony, "bass");
                        add(bass, "bass-step", std::string(1, chord.bass));
                        if (chord.bassAlter) {
                            add(bass, "bass-alter", chord.bassAlter);
                        }
                    }
                }
                if (offset) {
                    add(harmony, "offset", offset);
                }
                continue;
            }
            pugi::xml_node direction = add(measure, "direction");
            direction.append_attribute("placement") = c.place == 'b' || c.kind == Control::Dynam ? "below" : "above";
            pugi::xml_node type = add(direction, "direction-type");
            static const std::set<std::string> dynamics = { "pppp", "ppp", "pp", "p", "mp", "mf", "f", "ff", "fff", "ffff",
                "sf", "sfz", "sffz", "fp", "rf", "rfz", "fz" };
            if (c.kind == Control::Dynam && dynamics.count(c.text)) {
                add(add(type, "dynamics"), c.text.c_str());
            } else if (c.kind == Control::Reh) {
                add(type, "rehearsal", c.text);
            } else if (c.kind == Control::Mark && (c.mark == "segno" || c.mark == "coda")) {
                add(type, c.mark.c_str());
            } else if (c.kind == Control::Tempo && c.mm > 0) {
                if (!c.text.empty() && c.text.find('=') == std::string::npos) {
                    add(type, "words", c.text);
                    type = add(direction, "direction-type");
                }
                pugi::xml_node metronome = add(type, "metronome");
                add(metronome, "beat-unit", typeName(c.mmUnit > 0 ? c.mmUnit : 4));
                add(metronome, "per-minute", std::to_string(int(std::lround(c.mm))));
            } else {
                add(type, "words", c.text);
            }
            if (offset) {
                add(direction, "offset", offset);
            }
            if (c.kind == Control::Mark) {
                // What it does, for playing
                pugi::xml_node sound = add(direction, "sound");
                if (c.mark == "segno" || c.mark == "coda") sound.append_attribute(c.mark.c_str()) = c.mark.c_str();
                if (c.mark == "toCoda") sound.append_attribute("tocoda") = "coda";
                if (c.mark == "fine") sound.append_attribute("fine") = "yes";
                if (c.mark.rfind("dc", 0) == 0) sound.append_attribute("dacapo") = "yes";
                if (c.mark.rfind("ds", 0) == 0) sound.append_attribute("dalsegno") = "segno";
            }
            if (c.kind == Control::Tempo && c.mm > 0) {
                const double quarters = c.mm * 4.0 / (c.mmUnit > 0 ? c.mmUnit : 4);
                std::ostringstream tempo;
                tempo << quarters;
                add(direction, "sound").append_attribute("tempo") = tempo.str().c_str();
            }
        }
    }

    void writeMeasure(pugi::xml_node measure, const Measure &m, const StaffMeasure &sm, int staff)
    {
        // Slurs, by the events they start and end on
        std::map<std::string, int> slurStarts, slurEnds;
        int slurNumber = 0;
        for (const Control &c : m.controls) {
            if (c.kind == Control::Slur && c.staff == staff) {
                slurNumber = slurNumber % 6 + 1;
                slurStarts[c.startid] = slurNumber;
                m_slurEnds[c.endid] = slurNumber;
            }
        }
        std::set<const Control *> done;
        Frac position;
        for (size_t li = 0; li < sm.layers.size(); li++) {
            const Layer &layer = sm.layers[li];
            if (li > 0) {
                // Back to the measure's start for the next voice
                if (divisions(position) > 0) {
                    add(add(measure, "backup"), "duration", divisions(position));
                }
                position = Frac();
            }
            for (size_t ei = 0; ei < layer.events.size(); ei++) {
                const Event &e = layer.events[ei];
                if (li == 0) {
                    writeDirections(measure, m, staff, e.onset, e.onset + Frac(1, 1 << 20), &done);
                }
                if (e.onset > position && e.kind != Event::ClefChange) {
                    add(add(measure, "forward"), "duration", divisions(e.onset - position));
                    position = e.onset;
                }
                if (e.kind == Event::ClefChange) {
                    writeClef(add(measure, "attributes"), e.clef);
                    continue;
                }
                if (e.kind == Event::Space || !e.visible) {
                    if (!e.len.zero()) {
                        add(add(measure, "forward"), "duration", divisions(e.len));
                        position += e.len;
                    }
                    continue;
                }
                writeEvent(measure, layer, ei, int(li) + 1, m, slurStarts);
                position += e.len;
            }
        }
        // Controls after the last event
        writeDirections(measure, m, staff, position, m.len + Frac(1), &done);
    }

    void writeEvent(pugi::xml_node measure, const Layer &layer, size_t index, int voice, const Measure &m,
        const std::map<std::string, int> &slurStarts)
    {
        const Event &e = layer.events[index];
        // Which tuplets start and stop here
        std::vector<std::pair<int, const char *>> tupletMarks;
        for (int t : e.tuplets) {
            const bool first = index == 0 || std::find(layer.events[index - 1].tuplets.begin(), layer.events[index - 1].tuplets.end(), t) == layer.events[index - 1].tuplets.end();
            const bool last = index + 1 == layer.events.size()
                || std::find(layer.events[index + 1].tuplets.begin(), layer.events[index + 1].tuplets.end(), t) == layer.events[index + 1].tuplets.end();
            if (first) {
                tupletMarks.push_back({ t, "start" });
            }
            if (last) {
                tupletMarks.push_back({ t, "stop" });
            }
        }
        const size_t count = e.kind == Event::Chord ? std::max<size_t>(1, e.notes.size()) : 1;
        for (size_t ni = 0; ni < count; ni++) {
            pugi::xml_node note = add(measure, "note");
            if (e.grace) {
                pugi::xml_node grace = add(note, "grace");
                if (e.grace == 'u') {
                    grace.append_attribute("slash") = "yes";
                }
            }
            if (ni > 0) {
                add(note, "chord");
            }
            const Note *n = e.kind == Event::Chord && ni < e.notes.size() ? &e.notes[ni] : nullptr;
            if (n) {
                pugi::xml_node pitch = add(note, "pitch");
                add(pitch, "step", std::string(1, char(std::toupper(stepName(n->step)))));
                if (n->alter) {
                    add(pitch, "alter", n->alter);
                }
                add(pitch, "octave", n->oct);
            } else {
                pugi::xml_node rest = add(note, "rest");
                if (e.kind == Event::MRest) {
                    rest.append_attribute("measure") = "yes";
                }
            }
            if (!e.grace) {
                add(note, "duration", divisions(e.kind == Event::MRest ? m.len : e.len));
            }
            if (n && !n->tieTo.empty()) {
                add(note, "tie").append_attribute("type") = "start";
            }
            if (n && n->tieEnd) {
                add(note, "tie").append_attribute("type") = "stop";
            }
            add(note, "voice", voice);
            if (e.kind != Event::MRest) {
                add(note, "type", typeName(e.dur));
                for (int d = 0; d < e.dots; d++) {
                    add(note, "dot");
                }
            }
            if (n && accidentalName(n->accid)) {
                pugi::xml_node accidental = add(note, "accidental", accidentalName(n->accid));
                if (n->cautionary) {
                    accidental.append_attribute("cautionary") = "yes";
                }
            }
            if (!e.tuplets.empty()) {
                // The tuplets' combined ratio
                int actual = 1, normal = 1;
                for (int t : e.tuplets) {
                    actual *= layer.tuplets[t].num;
                    normal *= layer.tuplets[t].numbase;
                }
                pugi::xml_node modification = add(note, "time-modification");
                add(modification, "actual-notes", actual);
                add(modification, "normal-notes", normal);
            }
            if (e.kind == Event::Chord && e.noStem) {
                add(note, "stem", "none");
            }
            if (n && n->slash) {
                add(note, "notehead", "slash");
            }
            pugi::xml_node notations;
            auto notationsNode = [&] {
                if (!notations) {
                    notations = add(note, "notations");
                }
                return notations;
            };
            if (n && m_tab && n->string > 0 && n->fret >= 0) {
                pugi::xml_node technical = add(notationsNode(), "technical");
                add(technical, "string", n->string);
                add(technical, "fret", n->fret);
            }
            if (n && !n->tieTo.empty()) {
                add(notationsNode(), "tied").append_attribute("type") = "start";
            }
            if (n && n->tieEnd) {
                add(notationsNode(), "tied").append_attribute("type") = "stop";
            }
            if (ni == 0) {
                for (const auto &[t, type] : tupletMarks) {
                    pugi::xml_node tuplet = add(notationsNode(), "tuplet");
                    tuplet.append_attribute("type") = type;
                    tuplet.append_attribute("number") = t + 1;
                }
                const auto start = slurStarts.find(e.id);
                if (start != slurStarts.end()) {
                    pugi::xml_node slur = add(notationsNode(), "slur");
                    slur.append_attribute("type") = "start";
                    slur.append_attribute("number") = start->second;
                }
                const auto end = m_slurEnds.find(e.id);
                if (end != m_slurEnds.end()) {
                    pugi::xml_node slur = add(notationsNode(), "slur");
                    slur.append_attribute("type") = "stop";
                    slur.append_attribute("number") = end->second;
                }
                pugi::xml_node articulations;
                for (const std::string &a : e.artics) {
                    static const std::map<std::string, const char *> names = { { "stacc", "staccato" }, { "acc", "accent" },
                        { "ten", "tenuto" }, { "marc", "strong-accent" }, { "stacciss", "staccatissimo" }, { "spicc", "spiccato" } };
                    const auto name = names.find(a);
                    if (name == names.end()) {
                        m_w->add("articulation " + a + " left out of MusicXML");
                        continue;
                    }
                    if (!articulations) {
                        articulations = add(notationsNode(), "articulations");
                    }
                    add(articulations, name->second);
                }
                if (e.fermata) {
                    add(notationsNode(), "fermata").append_attribute("type") = e.fermata == 'b' ? "inverted" : "upright";
                }
                for (const Lyric &l : e.lyrics) {
                    pugi::xml_node lyric = add(note, "lyric");
                    lyric.append_attribute("number") = l.verse;
                    add(lyric, "syllabic", l.wordpos == 'i' ? "begin" : l.wordpos == 'm' ? "middle" : l.wordpos == 't' ? "end" : "single");
                    add(lyric, "text", l.text);
                    if (l.extender) {
                        add(lyric, "extend");
                    }
                }
            }
        }
    }

    const Score &m_score;
    Warnings *m_w;
    int64_t m_divisions;
    std::map<int, std::vector<int>> m_groupEnds;
    bool m_tab = false; // writing a tablature part
    std::map<std::string, int> m_slurEnds; // across measures: an event's id -> slur number
};

} // namespace

std::string writeMusicXml(const Score &score, Warnings *warnings)
{
    return Writer(score, warnings).write();
}

std::string meiToMusicXml(const std::string &mei, std::string *error)
{
    Score score;
    Warnings w;
    std::string err;
    if (!readMei(mei, &score, &w, &err)) {
        if (error) *error = err;
        return "";
    }
    std::string out = writeMusicXml(score, &w);
    if (error) *error = w.joined();
    return out;
}

} // namespace mscz
