#include "internal.h"

#include <cstdlib>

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
