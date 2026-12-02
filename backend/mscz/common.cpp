#include "internal.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <tuple>

namespace mscz {

static const int kStepSemitones[7] = {0, 2, 4, 5, 7, 9, 11};
static const int kStepTpc[7] = {14, 16, 18, 13, 15, 17, 19}; // C D E F G A B

int Note::midi() const { return (oct + 1) * 12 + kStepSemitones[step] + alter; }
int Note::tpc() const { return kStepTpc[step] + 7 * alter; }

Frac durationOf(int dur, int dots)
{
    Frac base;
    if (dur == 0)
        base = Frac(2);
    else if (dur == -1)
        base = Frac(4);
    else
        base = Frac(1, dur > 0 ? dur : 4);
    Frac total = base, add = base;
    for (int i = 0; i < dots; ++i) {
        add = add * Frac(1, 2);
        total += add;
    }
    return total;
}

int parseKeySig(const std::string &s, bool *ok)
{
    if (ok) *ok = true;
    if (s.empty() || s == "0" || s == "0s" || s == "0f") return 0;
    char *end = nullptr;
    long n = std::strtol(s.c_str(), &end, 10);
    if (end && *end == 's' && n >= 0 && n <= 7) return int(n);
    if (end && *end == 'f' && n >= 0 && n <= 7) return -int(n);
    if (ok) *ok = false;
    return 0;
}

std::string keySigString(int fifths)
{
    if (fifths == 0) return "0";
    return fifths > 0 ? std::to_string(fifths) + "s" : std::to_string(-fifths) + "f";
}

int stepFromName(char c)
{
    switch (c) {
    case 'c': case 'C': return 0;
    case 'd': case 'D': return 1;
    case 'e': case 'E': return 2;
    case 'f': case 'F': return 3;
    case 'g': case 'G': return 4;
    case 'a': case 'A': return 5;
    case 'b': case 'B': return 6;
    }
    return -1;
}

char stepName(int step) { return "cdefgab"[step % 7]; }

int accidAlter(const std::string &a, bool *ok)
{
    if (ok) *ok = true;
    if (a == "s" || a == "ns" || a == "su" || a == "sd") return 1;
    if (a == "f" || a == "nf" || a == "fu" || a == "fd") return -1;
    if (a == "ss" || a == "x" || a == "xs" || a == "sx") return 2;
    if (a == "ff") return -2;
    if (a == "n" || a == "nu" || a == "nd") return 0;
    if (a == "ts") return 3;
    if (a == "tf") return -3;
    if (ok) *ok = false;
    return 0;
}

std::string alterAccid(int alter)
{
    switch (alter) {
    case 1: return "s";
    case -1: return "f";
    case 2: return "x";
    case -2: return "ff";
    case 0: return "n";
    }
    return "";
}

void Warnings::add(const std::string &w)
{
    for (const auto &e : list)
        if (e == w) return;
    list.push_back(w);
}

std::string Warnings::joined() const
{
    std::string s;
    for (const auto &w : list) {
        if (!s.empty()) s += '\n';
        s += w;
    }
    return s;
}

std::map<std::string, Loc> indexIds(const Score &score)
{
    std::map<std::string, Loc> ids;
    for (int m = 0; m < int(score.measures.size()); ++m) {
        const Measure &measure = score.measures[m];
        for (int s = 0; s < int(measure.staves.size()); ++s) {
            const StaffMeasure &staff = measure.staves[s];
            for (int l = 0; l < int(staff.layers.size()); ++l) {
                const Layer &layer = staff.layers[l];
                for (int e = 0; e < int(layer.events.size()); ++e) {
                    const Event &ev = layer.events[e];
                    if (!ev.id.empty()) ids[ev.id] = Loc{m, s, l, e, -1};
                    for (int n = 0; n < int(ev.notes.size()); ++n)
                        if (!ev.notes[n].id.empty()) ids[ev.notes[n].id] = Loc{m, s, l, e, n};
                }
            }
        }
    }
    return ids;
}

void computeTiming(Score &score)
{
    Meter meter = score.meter;
    for (Measure &measure : score.measures) {
        if (measure.meter) meter = *measure.meter;
        Frac longest;
        for (StaffMeasure &staff : measure.staves) {
            for (Layer &layer : staff.layers) {
                Frac t;
                for (Event &ev : layer.events) {
                    ev.onset = t;
                    if (ev.kind == Event::ClefChange || ev.grace) {
                        ev.len = Frac(0);
                        continue;
                    }
                    if (ev.kind == Event::MRest) {
                        ev.len = Frac(-1); // the measure's length, set below
                        continue;
                    }
                    Frac len = durationOf(ev.dur, ev.dots);
                    for (int ti : ev.tuplets) {
                        const Tuplet &tu = layer.tuplets[ti];
                        if (tu.num > 0 && tu.numbase > 0) len = len * Frac(tu.numbase, tu.num);
                    }
                    ev.len = len;
                    t += len;
                }
                if (t > longest) longest = t;
            }
        }
        if (measure.len.zero()) measure.len = longest.zero() ? meter.len() : longest;
        for (StaffMeasure &staff : measure.staves)
            for (Layer &layer : staff.layers) {
                Frac t;
                for (Event &ev : layer.events) {
                    ev.onset = t;
                    if (ev.kind == Event::MRest) ev.len = measure.len;
                    t += ev.len;
                }
            }
    }
}

} // namespace mscz

namespace mscz {

std::string midiName(int midi)
{
    static const char *names[12] = { "c", "cs", "d", "ds", "e", "f", "fs", "g", "gs", "a", "as", "b" };
    return names[((midi % 12) + 12) % 12] + std::to_string(midi / 12 - 1);
}

int nameMidi(const std::string &name)
{
    if (name.empty() || stepFromName(name[0]) < 0) return -1;
    size_t i = 1;
    int alter = 0;
    for (; i < name.size() && !std::isdigit((unsigned char)name[i]) && name[i] != '-'; ++i)
        alter += name[i] == 's' || name[i] == '#' ? 1 : name[i] == 'f' || name[i] == 'b' ? -1 : 0;
    return (std::atoi(name.c_str() + i) + 1) * 12 + kStepSemitones[stepFromName(name[0])] + alter;
}

namespace {

// The notes of a staff, by measure, onset and pitch
using NoteKey = std::tuple<size_t, int64_t, int64_t, int>;

std::map<NoteKey, Note *> notesOf(Score *score, int staff)
{
    std::map<NoteKey, Note *> notes;
    for (size_t mi = 0; mi < score->measures.size(); ++mi)
        for (StaffMeasure &sm : score->measures[mi].staves)
            if (sm.n == staff)
                for (Layer &l : sm.layers)
                    for (Event &e : l.events)
                        if (e.kind == Event::Chord && !e.grace)
                            for (Note &n : e.notes) notes.emplace(NoteKey { mi, e.onset.n, e.onset.d, n.midi() }, &n);
    return notes;
}

} // namespace

void linkTablature(Score *score, Warnings *w)
{
    for (size_t i = 0; i < score->staffDefs.size(); ++i) {
        if (score->staffDefs[i].clef.shape != 'T' && !score->staffDefs[i].tabOf) continue;
        StaffDef &tab = score->staffDefs[i];
        if (tab.strings.empty()) {
            w->add("tablature without its strings read as a staff");
            tab.clef = Clef {};
            tab.lines = 5;
            continue;
        }
        const std::map<NoteKey, Note *> tabNotes = notesOf(score, tab.n);
        // The staff above, if it has the same notes
        if (!tab.tabOf && i > 0 && score->staffDefs[i - 1].clef.shape != 'T' && !tabNotes.empty()) {
            const std::map<NoteKey, Note *> above = notesOf(score, score->staffDefs[i - 1].n);
            size_t same = 0;
            for (const auto &entry : tabNotes) same += above.count(entry.first);
            if (same * 10 >= tabNotes.size() * 8) tab.tabOf = score->staffDefs[i - 1].n;
        }
        if (tab.tabOf) {
            std::map<NoteKey, Note *> source = notesOf(score, tab.tabOf);
            for (const auto &[key, note] : tabNotes) {
                auto found = source.find(key);
                if (found != source.end() && found->second->string == 0 && note->string > 0) {
                    found->second->string = note->string;
                    found->second->fret = note->fret;
                }
            }
            continue;
        }
        // A tablature of its own: its notes become a staff, the tablature
        // shows them under it
        StaffDef shown = tab;
        int lowest = 127;
        for (const std::string &name : tab.strings) lowest = std::min(lowest, nameMidi(name));
        tab.clef = lowest < 40 ? Clef { 'F', 4, 8, false } : Clef { 'G', 2, 8, false };
        tab.lines = 5;
        tab.strings.clear();
        int highest = 0;
        for (const StaffDef &d : score->staffDefs) highest = std::max(highest, d.n);
        shown.n = highest + 1;
        shown.tabOf = tab.n;
        shown.label.clear();
        shown.labelAbbr.clear();
        for (Group &g : score->groups) {
            auto at = std::find(g.staves.begin(), g.staves.end(), tab.n);
            if (at != g.staves.end()) g.staves.insert(at + 1, shown.n);
        }
        for (Measure &m : score->measures) {
            auto clef = m.clefs.find(tab.n);
            if (clef != m.clefs.end() && clef->second.shape == 'T') m.clefs.erase(clef);
        }
        score->staffDefs.insert(score->staffDefs.begin() + long(i) + 1, shown);
        ++i;
    }
}

std::string markText(const std::string &mark)
{
    static const std::map<std::string, std::string> texts = { { "toCoda", "To Coda" }, { "fine", "Fine" }, { "dc", "D.C." },
        { "dcFine", "D.C. al Fine" }, { "dcCoda", "D.C. al Coda" }, { "ds", "D.S." }, { "dsFine", "D.S. al Fine" },
        { "dsCoda", "D.S. al Coda" } };
    const auto found = texts.find(mark);
    return found == texts.end() ? "" : found->second;
}

bool markAtEnd(const std::string &mark) { return mark != "segno" && mark != "coda"; }

} // namespace mscz
