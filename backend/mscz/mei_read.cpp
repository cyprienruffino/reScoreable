// MEI 5 -> Score
#include "internal.h"

#include <pugixml.hpp>

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>
#include <sstream>

namespace mscz {

namespace {

std::string local(const pugi::xml_node &n)
{
    const char *name = n.name();
    const char *colon = std::strchr(name, ':');
    return colon ? colon + 1 : name;
}

bool is(const pugi::xml_node &n, const char *name) { return n.type() == pugi::node_element && local(n) == name; }

pugi::xml_node child(const pugi::xml_node &n, const char *name)
{
    for (pugi::xml_node c : n.children())
        if (is(c, name)) return c;
    return {};
}

pugi::xml_node descendant(const pugi::xml_node &n, const char *name)
{
    for (pugi::xml_node c : n.children()) {
        if (is(c, name)) return c;
        if (pugi::xml_node d = descendant(c, name)) return d;
    }
    return {};
}

std::string attr(const pugi::xml_node &n, const char *name) { return n.attribute(name).as_string(); }

std::string textOf(const pugi::xml_node &n)
{
    std::string s;
    for (pugi::xml_node c : n.children()) {
        if (c.type() == pugi::node_pcdata || c.type() == pugi::node_cdata)
            s += c.value();
        else if (is(c, "lb"))
            s += ' ';
        else if (c.type() == pugi::node_element)
            s += textOf(c);
    }
    return s;
}

std::string trim(const std::string &s)
{
    size_t b = s.find_first_not_of(" \t\r\n"), e = s.find_last_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    std::string t = s.substr(b, e - b + 1);
    // collapse inner whitespace
    std::string out;
    bool space = false;
    for (char c : t) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            space = true;
            continue;
        }
        if (space) out += ' ';
        space = false;
        out += c;
    }
    return out;
}

std::string stripHash(std::string s)
{
    // "#id" or "file.mei#id" or a list "#a #b": take the first
    size_t sp = s.find(' ');
    if (sp != std::string::npos) s = s.substr(0, sp);
    size_t h = s.find('#');
    return h == std::string::npos ? s : s.substr(h + 1);
}

int parseDur(const std::string &s, bool *ok)
{
    *ok = true;
    if (s == "breve") return 0;
    if (s == "long") return -1;
    int d = std::atoi(s.c_str());
    if (d == 1 || d == 2 || d == 4 || d == 8 || d == 16 || d == 32 || d == 64 || d == 128) return d;
    *ok = false;
    return 4;
}

Frac fracFromDouble(double v)
{
    const int64_t den = 3840;
    return Frac(int64_t(std::llround(v * den)), den);
}

const int kSharpOrder[7] = {3, 0, 4, 1, 5, 2, 6}; // F C G D A E B

int keyAlter(int key, int step)
{
    for (int i = 0; i < 7; ++i) {
        if (key > i && kSharpOrder[i] == step) return 1;
        if (key < -i && kSharpOrder[6 - i] == step) return -1;
    }
    return 0;
}

struct Reader {
    Score *score;
    Warnings *w;
    Meter meter;
    int key = 0;
    std::set<std::string> usedIds;
    int idCounter = 0;
    // per staff, measure-scoped accidental memory: (step, oct) -> alter
    std::map<std::pair<int, int>, int> accidMemory;

    std::string newId(const char *prefix)
    {
        for (;;) {
            std::string id = std::string(prefix) + "x" + std::to_string(++idCounter);
            if (!usedIds.count(id)) {
                usedIds.insert(id);
                return id;
            }
        }
    }

    Clef readClef(const pugi::xml_node &n, const char *prefix, bool *found)
    {
        Clef c;
        std::string p = prefix;
        std::string shape = attr(n, (p + "shape").c_str());
        *found = !shape.empty();
        if (shape.empty()) return c;
        c.shape = shape == "perc" ? 'P' : shape == "TAB" ? 'T' : (char)std::toupper(shape[0]);
        if (c.shape != 'G' && c.shape != 'F' && c.shape != 'C' && c.shape != 'P' && c.shape != 'T') {
            w->add("unsupported clef shape " + shape + ", using G");
            c.shape = 'G';
        }
        std::string line = attr(n, (p + "line").c_str());
        c.line = line.empty() ? (c.shape == 'F' ? 4 : c.shape == 'C' ? 3 : 2) : std::atoi(line.c_str());
        c.dis = std::atoi(attr(n, (p + "dis").c_str()).c_str());
        c.disAbove = attr(n, (p + "dis.place").c_str()) == "above";
        return c;
    }

    bool readMeterKey(const pugi::xml_node &def, std::optional<int> *keyOut, std::optional<Meter> *meterOut)
    {
        std::string ks = attr(def, "keysig");
        if (ks.empty()) ks = attr(def, "key.sig");
        if (ks.empty())
            if (pugi::xml_node k = child(def, "keySig")) ks = attr(k, "sig");
        if (!ks.empty()) {
            bool ok;
            int k = parseKeySig(ks, &ok);
            if (!ok) w->add("unsupported key signature " + ks);
            else *keyOut = k;
        }
        std::string count = attr(def, "meter.count"), unit = attr(def, "meter.unit"), sym = attr(def, "meter.sym");
        if (pugi::xml_node m = child(def, "meterSig")) {
            count = attr(m, "count");
            unit = attr(m, "unit");
            sym = attr(m, "sym");
        }
        if (!count.empty() || !sym.empty()) {
            Meter m;
            if (!count.empty()) {
                if (count.find_first_not_of("0123456789") != std::string::npos)
                    w->add("additive meter " + count + " approximated");
                int total = 0;
                for (size_t i = 0; i < count.size();) {
                    if (std::isdigit((unsigned char)count[i])) {
                        total += std::atoi(count.c_str() + i);
                        while (i < count.size() && std::isdigit((unsigned char)count[i])) ++i;
                    } else
                        ++i;
                }
                m.count = total > 0 ? total : 4;
                m.unit = unit.empty() ? 4 : std::atoi(unit.c_str());
            } else {
                m.count = sym == "cut" ? 2 : 4;
                m.unit = sym == "cut" ? 2 : 4;
            }
            if (sym == "common" || sym == "cut") m.sym = sym;
            *meterOut = m;
        }
        return true;
    }

    StaffDef readStaffDef(const pugi::xml_node &n)
    {
        StaffDef sd;
        sd.n = n.attribute("n").as_int(int(score->staffDefs.size()) + 1);
        sd.lines = n.attribute("lines").as_int(5);
        bool found;
        sd.clef = readClef(n, "clef.", &found);
        if (!found)
            if (pugi::xml_node c = child(n, "clef")) sd.clef = readClef(c, "", &found);
        sd.label = attr(n, "label");
        if (pugi::xml_node l = child(n, "label")) sd.label = trim(textOf(l));
        if (pugi::xml_node l = child(n, "labelAbbr")) sd.labelAbbr = trim(textOf(l));
        if (sd.label.empty() && !attr(n, "label.abbr").empty()) sd.labelAbbr = attr(n, "label.abbr");
        const std::string type = attr(n, "type");
        if (type.rfind("tab-of-", 0) == 0) sd.tabOf = std::atoi(type.c_str() + 7);
        std::istringstream strings(attr(n, "tab.strings"));
        for (std::string name; strings >> name;) sd.strings.push_back(name);
        if (!sd.strings.empty()) sd.clef.shape = 'T';
        return sd;
    }

    void readStaffGrp(const pugi::xml_node &grp, std::vector<int> *members, bool top)
    {
        std::vector<int> mine;
        for (pugi::xml_node c : grp.children()) {
            if (is(c, "staffDef")) {
                StaffDef sd = readStaffDef(c);
                std::optional<int> k;
                std::optional<Meter> m;
                readMeterKey(c, &k, &m);
                if (k && !scoreKeySet) {
                    score->key = *k;
                    key = *k;
                }
                if (m && !scoreMeterSet) {
                    score->meter = *m;
                    meter = *m;
                }
                score->staffDefs.push_back(sd);
                mine.push_back(sd.n);
            } else if (is(c, "staffGrp")) {
                readStaffGrp(c, &mine, false);
            }
        }
        std::string symbol = attr(grp, "symbol");
        bool barThru = attr(grp, "bar.thru") == "true";
        if ((!symbol.empty() && symbol != "none") || (barThru && mine.size() > 1)) {
            Group g;
            g.symbol = symbol.empty() ? "none" : symbol;
            g.barThru = barThru;
            g.staves = mine;
            score->groups.push_back(g);
            std::string label;
            if (pugi::xml_node l = child(grp, "label")) label = trim(textOf(l));
            if (label.empty()) label = attr(grp, "label");
            if (!label.empty()) groupLabels[g.staves.front()] = label;
        }
        (void)top;
        members->insert(members->end(), mine.begin(), mine.end());
    }

    bool scoreKeySet = false, scoreMeterSet = false;
    std::map<int, std::string> groupLabels;

    void readScoreDef(const pugi::xml_node &sd)
    {
        std::optional<int> k;
        std::optional<Meter> m;
        readMeterKey(sd, &k, &m);
        if (k) {
            score->key = key = *k;
            scoreKeySet = true;
        }
        if (m) {
            score->meter = meter = *m;
            scoreMeterSet = true;
        }
        if (pugi::xml_node grp = child(sd, "staffGrp")) {
            std::vector<int> all;
            readStaffGrp(grp, &all, true);
        }
        // A brace group's label names the part
        for (auto &[first, label] : groupLabels)
            for (StaffDef &d : score->staffDefs)
                if (d.n == first && d.label.empty()) d.label = label;
    }

    // Mid-score scoreDef / staffDef: changes for the next measure
    std::optional<int> pendingKey;
    std::optional<Meter> pendingMeter;
    std::map<int, Clef> pendingClefs;

    void readChange(const pugi::xml_node &n)
    {
        if (is(n, "scoreDef")) {
            readMeterKey(n, &pendingKey, &pendingMeter);
            for (pugi::xpath_node sd : n.select_nodes(".//*[local-name()='staffDef']")) readStaffChange(sd.node());
        } else {
            readStaffChange(n);
        }
    }

    void readStaffChange(const pugi::xml_node &sd)
    {
        bool found;
        Clef c = readClef(sd, "clef.", &found);
        if (!found)
            if (pugi::xml_node cl = child(sd, "clef")) c = readClef(cl, "", &found);
        if (found) pendingClefs[sd.attribute("n").as_int(1)] = c;
        std::optional<int> k;
        std::optional<Meter> m;
        readMeterKey(sd, &k, &m);
        if (k) pendingKey = k;
        if (m) pendingMeter = m;
    }

    void readNoteAttrs(const pugi::xml_node &n, Note *note, std::string *tie)
    {
        note->id = attr(n, "xml:id");
        if (!note->id.empty()) usedIds.insert(note->id);
        std::string pname = attr(n, "pname");
        note->step = pname.empty() ? 0 : stepFromName(pname[0]);
        if (note->step < 0) note->step = 0;
        if (pname.empty()) w->add("note without pitch read as C");
        note->oct = n.attribute("oct").as_int(4);
        std::string accid = attr(n, "accid"), ges = attr(n, "accid.ges");
        if (pugi::xml_node a = child(n, "accid")) {
            if (accid.empty()) accid = attr(a, "accid");
            if (ges.empty()) ges = attr(a, "accid.ges");
            if (attr(a, "func") == "caution" || attr(a, "enclose") == "paren" || attr(a, "enclose") == "brack")
                note->cautionary = true;
        }
        bool ok = true;
        if (!accid.empty()) {
            note->alter = accidAlter(accid, &ok);
            note->accid = accid;
            accidMemory[{note->step, note->oct}] = note->alter;
        } else if (!ges.empty()) {
            note->alter = accidAlter(ges, &ok);
        } else {
            auto it = accidMemory.find({note->step, note->oct});
            note->alter = it != accidMemory.end() ? it->second : keyAlter(key, note->step);
        }
        if (!ok) w->add("unsupported accidental " + (accid.empty() ? ges : accid));
        if (note->alter > 2 || note->alter < -2) {
            w->add("triple accidentals reduced to double");
            note->alter = note->alter > 0 ? 2 : -2;
        }
        *tie = attr(n, "tie");
        note->slash = attr(n, "head.shape") == "slash";
        note->string = n.attribute("tab.course").as_int(0);
        note->fret = n.attribute("tab.fret").as_int(-1);
    }

    void readEventChildren(const pugi::xml_node &n, Event *ev)
    {
        for (pugi::xml_node c : n.children()) {
            if (is(c, "artic")) {
                std::string a = attr(c, "artic");
                size_t p = 0;
                while (p < a.size()) {
                    size_t e = a.find(' ', p);
                    if (e == std::string::npos) e = a.size();
                    if (e > p) ev->artics.push_back(a.substr(p, e - p));
                    p = e + 1;
                }
            } else if (is(c, "verse")) {
                Lyric l;
                l.verse = c.attribute("n").as_int(1);
                bool first = true;
                for (pugi::xml_node s : c.children()) {
                    if (!is(s, "syl")) continue;
                    if (!first) l.text += "‿";
                    l.text += trim(textOf(s));
                    std::string wp = attr(s, "wordpos");
                    if (first && !wp.empty()) l.wordpos = wp[0];
                    if (attr(s, "con") == "u") l.extender = true;
                    first = false;
                }
                if (!first) ev->lyrics.push_back(l);
            } else if (is(c, "syl")) {
                Lyric l;
                l.text = trim(textOf(c));
                std::string wp = attr(c, "wordpos");
                if (!wp.empty()) l.wordpos = wp[0];
                l.extender = attr(c, "con") == "u";
                ev->lyrics.push_back(l);
            }
        }
        std::string a = attr(n, "artic");
        size_t p = 0;
        while (p < a.size()) {
            size_t e = a.find(' ', p);
            if (e == std::string::npos) e = a.size();
            if (e > p) ev->artics.push_back(a.substr(p, e - p));
            p = e + 1;
        }
        std::string f = attr(n, "fermata");
        if (!f.empty()) ev->fermata = f == "below" ? 'b' : 'a';
    }

    void setDur(const pugi::xml_node &n, Event *ev, const pugi::xml_node &fallback = {})
    {
        std::string d = attr(n, "dur");
        if (d.empty() && fallback) d = attr(fallback, "dur");
        std::string dots = attr(n, "dots");
        if (dots.empty() && fallback) dots = attr(fallback, "dots");
        bool ok;
        if (d.empty()) {
            if (ev->kind != Event::MRest) w->add("element without @dur read as a quarter");
            ev->dur = 4;
        } else {
            ev->dur = parseDur(d, &ok);
            if (!ok) w->add("unsupported duration " + d + " read as a quarter");
        }
        ev->dots = std::atoi(dots.c_str());
        if (ev->dots < 0 || ev->dots > 4) ev->dots = 0;
    }

    char graceOf(const pugi::xml_node &n, char inherited)
    {
        std::string g = attr(n, "grace");
        if (g.empty()) return inherited;
        return g == "unacc" ? 'u' : 'a';
    }

    // Pending @tie attributes: note id -> "i"/"m"/"t"
    std::vector<std::pair<std::string, std::string>> tieAttrs;

    void readLayerItems(const pugi::xml_node &parent, Layer *layer, std::vector<int> tuplets, char grace)
    {
        for (pugi::xml_node n : parent.children()) {
            if (n.type() != pugi::node_element) continue;
            std::string name = local(n);
            if (name == "note") {
                Event ev;
                ev.kind = Event::Chord;
                ev.id = newId("c");
                ev.tuplets = tuplets;
                ev.grace = graceOf(n, grace);
                setDur(n, &ev);
                Note note;
                std::string tie;
                readNoteAttrs(n, &note, &tie);
                if (note.id.empty()) note.id = newId("n");
                if (!tie.empty()) tieAttrs.push_back({note.id, tie});
                ev.noStem = attr(n, "stem.visible") == "false";
                ev.notes.push_back(note);
                readEventChildren(n, &ev);
                layer->events.push_back(ev);
            } else if (name == "chord" || name == "tabGrp") {
                Event ev;
                ev.kind = Event::Chord;
                ev.id = attr(n, "xml:id");
                if (ev.id.empty()) ev.id = newId("c");
                else usedIds.insert(ev.id);
                ev.tuplets = tuplets;
                ev.grace = graceOf(n, grace);
                pugi::xml_node firstNote = child(n, "note");
                setDur(n, &ev, firstNote);
                std::string chordTie = attr(n, "tie");
                for (pugi::xml_node c : n.children()) {
                    if (!is(c, "note")) continue;
                    Note note;
                    std::string tie;
                    readNoteAttrs(c, &note, &tie);
                    if (note.id.empty()) note.id = newId("n");
                    if (tie.empty()) tie = chordTie;
                    if (!tie.empty()) tieAttrs.push_back({note.id, tie});
                    ev.notes.push_back(note);
                    readEventChildren(c, &ev); // artic / verse on chord notes
                }
                readEventChildren(n, &ev);
                if (ev.notes.empty()) {
                    w->add("empty chord read as a rest");
                    ev.kind = Event::Rest;
                }
                layer->events.push_back(ev);
            } else if (name == "rest" || name == "space") {
                Event ev;
                ev.kind = name == "rest" ? Event::Rest : Event::Space;
                ev.id = attr(n, "xml:id");
                if (ev.id.empty()) ev.id = newId("r");
                else usedIds.insert(ev.id);
                ev.tuplets = tuplets;
                setDur(n, &ev);
                readEventChildren(n, &ev);
                layer->events.push_back(ev);
            } else if (name == "mRest" || name == "mSpace" || name == "multiRest" || name == "mRpt") {
                Event ev;
                ev.kind = Event::MRest;
                ev.visible = name != "mSpace";
                ev.repeat = name == "mRpt";
                ev.id = attr(n, "xml:id");
                if (ev.id.empty()) ev.id = newId("r");
                else usedIds.insert(ev.id);
                if (name == "multiRest") w->add("multiRest read as a single measure rest");
                readEventChildren(n, &ev);
                layer->events.push_back(ev);
            } else if (name == "beam" || name == "graceGrp" || name == "bTrem" || name == "fTrem") {
                if (name == "bTrem" || name == "fTrem") w->add("tremolos dropped");
                char g = name == "graceGrp" ? graceOf(n, 'a') : grace;
                readLayerItems(n, layer, tuplets, g);
            } else if (name == "tuplet") {
                Tuplet t;
                t.num = n.attribute("num").as_int(3);
                t.numbase = n.attribute("numbase").as_int(0);
                if (t.numbase <= 0) {
                    t.numbase = 1;
                    while (t.numbase * 2 < t.num) t.numbase *= 2;
                }
                layer->tuplets.push_back(t);
                std::vector<int> inner = tuplets;
                inner.push_back(int(layer->tuplets.size()) - 1);
                readLayerItems(n, layer, inner, grace);
            } else if (name == "clef") {
                Event ev;
                ev.kind = Event::ClefChange;
                bool found;
                ev.clef = readClef(n, "", &found);
                if (found) layer->events.push_back(ev);
            } else if (name == "keySig" || name == "meterSig") {
                w->add(name + " inside a layer dropped; use a scoreDef between measures");
            } else if (name == "barLine" || name == "beatRpt" || name == "mRpt" || name == "halfmRpt") {
                w->add(name + " dropped");
            } else if (name == "custos" || name == "annot") {
            } else {
                w->add("unsupported element " + name + " dropped");
            }
        }
    }

    struct PendingControl {
        pugi::xml_node node;
        int measure;
    };
    std::vector<PendingControl> controls;

    void readMeasure(const pugi::xml_node &mn)
    {
        Measure m;
        m.n = attr(mn, "n");
        m.right = attr(mn, "right");
        m.left = attr(mn, "left");
        if (pendingKey) {
            m.key = pendingKey;
            key = *pendingKey;
        }
        if (pendingMeter) {
            m.meter = pendingMeter;
            meter = *pendingMeter;
        }
        m.clefs = pendingClefs;
        pendingKey.reset();
        pendingMeter.reset();
        pendingClefs.clear();
        if (attr(mn, "metcon") == "false") m.metcon = false;
        if (m.n == "0") m.irregular = true;
        int idx = int(score->measures.size());
        for (pugi::xml_node c : mn.children()) {
            if (c.type() != pugi::node_element) continue;
            std::string name = local(c);
            if (name == "staff") {
                StaffMeasure sm;
                sm.n = c.attribute("n").as_int(int(m.staves.size()) + 1);
                accidMemory.clear();
                for (pugi::xml_node l : c.children()) {
                    if (!is(l, "layer")) continue;
                    Layer layer;
                    layer.n = l.attribute("n").as_int(int(sm.layers.size()) + 1);
                    readLayerItems(l, &layer, {}, 0);
                    sm.layers.push_back(layer);
                }
                m.staves.push_back(sm);
            } else {
                controls.push_back({c, idx});
            }
        }
        score->measures.push_back(m);
    }

    void readSection(const pugi::xml_node &sec)
    {
        for (pugi::xml_node c : sec.children()) {
            if (c.type() != pugi::node_element) continue;
            std::string name = local(c);
            if (name == "measure")
                readMeasure(c);
            else if (name == "scoreDef" || name == "staffDef")
                readChange(c);
            else if (name == "section" || name == "expansion")
                readSection(c);
            else if (name == "ending") {
                w->add("volta brackets dropped (their measures are kept)");
                readSection(c);
            } else if (name == "sb" || name == "pb" || name == "annot") {
            } else
                w->add("unsupported element " + name + " dropped");
        }
    }

    // Resolve control events now that every id is known
    void resolveControls()
    {
        computeTiming(*score);
        auto ids = indexIds(*score);
        auto eventAt = [&](const std::string &ref, Loc *loc) -> bool {
            auto it = ids.find(stripHash(ref));
            if (it == ids.end()) return false;
            *loc = it->second;
            return true;
        };
        for (const PendingControl &pc : controls) {
            const pugi::xml_node &n = pc.node;
            std::string name = local(n);
            Measure &m = score->measures[pc.measure];
            Meter met = score->meter;
            for (int i = 0; i <= pc.measure; ++i)
                if (score->measures[i].meter) met = *score->measures[i].meter;
            Control c;
            if (name == "dynam") c.kind = Control::Dynam;
            else if (name == "harm") c.kind = Control::Harm;
            else if (name == "dir") c.kind = Control::Dir;
            else if (name == "reh") c.kind = Control::Reh;
            else if (name == "tempo") c.kind = Control::Tempo;
            else if (name == "repeatMark") c.kind = Control::Mark;
            else if (name == "slur" || name == "phrase") c.kind = Control::Slur;
            else if (name == "tie" || name == "fermata") {
            } else {
                w->add("unsupported element " + name + " dropped");
                continue;
            }
            std::string place = attr(n, "place");
            if (place == "above") c.place = 'a';
            if (place == "below") c.place = 'b';
            c.staff = std::atoi(attr(n, "staff").c_str());
            if (c.staff <= 0) c.staff = 1;
            c.layer = std::atoi(attr(n, "layer").c_str());
            if (c.layer <= 0) c.layer = 1;
            Loc start;
            bool hasStart = !attr(n, "startid").empty() && eventAt(attr(n, "startid"), &start);
            const Event *startEv = nullptr;
            if (hasStart) {
                startEv = &score->measures[start.measure].staves[start.staff].layers[start.layer].events[start.event];
            }
            if (name == "tie") {
                Loc end;
                if (!hasStart || attr(n, "endid").empty() || !eventAt(attr(n, "endid"), &end)) {
                    w->add("tie without startid/endid dropped");
                    continue;
                }
                Event &se = score->measures[start.measure].staves[start.staff].layers[start.layer].events[start.event];
                Event &ee = score->measures[end.measure].staves[end.staff].layers[end.layer].events[end.event];
                std::vector<int> sn, en;
                if (start.note >= 0) sn.push_back(start.note);
                else
                    for (int i = 0; i < int(se.notes.size()); ++i) sn.push_back(i);
                if (end.note >= 0) en.push_back(end.note);
                else
                    for (int i = 0; i < int(ee.notes.size()); ++i) en.push_back(i);
                for (int a : sn)
                    for (int b : en)
                        if (se.notes[a].midi() == ee.notes[b].midi() || (sn.size() == 1 && en.size() == 1)) {
                            se.notes[a].tieTo = ee.notes[b].id;
                            ee.notes[b].tieEnd = true;
                        }
                continue;
            }
            if (startEv) {
                c.staff = score->measures[start.measure].staves[start.staff].n;
                c.layer = score->measures[start.measure].staves[start.staff].layers[start.layer].n;
                c.pos = startEv->onset;
                c.startid = startEv->id;
            } else if (!attr(n, "tstamp").empty()) {
                double ts = n.attribute("tstamp").as_double(1.0);
                c.pos = fracFromDouble((ts - 1.0) / met.unit);
                if (c.pos < Frac(0)) c.pos = Frac(0);
                if (c.pos > m.len) c.pos = m.len;
            } else if (name != "slur" && name != "phrase") {
                w->add(name + " without startid or tstamp placed at the start of its measure");
            }
            if (name == "fermata") {
                Event *target = nullptr;
                if (hasStart)
                    target = &score->measures[start.measure].staves[start.staff].layers[start.layer].events[start.event];
                else
                    target = findEventAt(m, c.staff, c.layer, c.pos);
                if (target) target->fermata = c.place == 'b' ? 'b' : 'a';
                else w->add("fermata without a note or rest to attach to dropped");
                continue;
            }
            if (c.kind == Control::Slur) {
                Loc end;
                if (!hasStart || attr(n, "endid").empty() || !eventAt(attr(n, "endid"), &end)) {
                    w->add(name + " without startid/endid dropped");
                    continue;
                }
                const Event &ee = score->measures[end.measure].staves[end.staff].layers[end.layer].events[end.event];
                c.endid = ee.id;
                if (name == "phrase") w->add("phrase marks read as slurs");
            } else if (c.kind == Control::Mark) {
                // From reScoreable's @type, or from the function and text
                const std::string func = attr(n, "func"), text = trim(textOf(n));
                c.mark = attr(n, "type");
                if (markText(c.mark).empty() && c.mark != "segno" && c.mark != "coda") {
                    const std::string after = text.find("Coda") != std::string::npos ? "Coda" : text.find("Fine") != std::string::npos ? "Fine" : "";
                    c.mark = func == "segno" ? "segno" : func == "coda" ? (text.empty() ? "coda" : "toCoda") : func == "fine" ? "fine"
                        : func == "daCapo" ? "dc" + after : func == "daCapoAlFine" ? "dcFine" : func == "dalSegno" ? "ds" + after : "";
                }
                if (c.mark.empty()) {
                    w->add("repeat mark " + func + " dropped");
                    continue;
                }
                c.text = markText(c.mark);
                c.pos = markAtEnd(c.mark) ? m.len : Frac(0);
                c.startid.clear();
            } else if (c.kind == Control::Tempo) {
                c.text = trim(textOf(n));
                c.mm = n.attribute("mm").as_double(0);
                c.mmUnit = n.attribute("mm.unit").as_int(4);
                if (c.mm <= 0 && n.attribute("midi.bpm")) {
                    c.mm = n.attribute("midi.bpm").as_double(0);
                    c.mmUnit = 4;
                }
            } else {
                c.text = trim(textOf(n));
                if (c.text.empty()) continue;
            }
            m.controls.push_back(c);
        }
    }

    Event *findEventAt(Measure &m, int staff, int layer, const Frac &pos)
    {
        for (StaffMeasure &s : m.staves) {
            if (s.n != staff) continue;
            for (Layer &l : s.layers) {
                if (l.n != layer) continue;
                Event *best = nullptr;
                for (Event &e : l.events)
                    if (e.isChordRest() && !e.grace && e.onset <= pos) best = &e;
                return best;
            }
        }
        return nullptr;
    }

    void resolveTieAttrs()
    {
        std::map<std::string, std::string> tie(tieAttrs.begin(), tieAttrs.end());
        // Walk each staff/layer n in score order
        std::map<std::pair<int, int>, std::vector<Event *>> streams;
        for (Measure &m : score->measures)
            for (StaffMeasure &s : m.staves)
                for (Layer &l : s.layers)
                    for (Event &e : l.events)
                        if (e.kind == Event::Chord) streams[{s.n, l.n}].push_back(&e);
        for (auto &[key, events] : streams) {
            for (size_t i = 0; i < events.size(); ++i) {
                for (Note &note : events[i]->notes) {
                    auto it = tie.find(note.id);
                    if (it == tie.end() || it->second == "t" || !note.tieTo.empty()) continue;
                    bool done = false;
                    for (size_t j = i + 1; j < events.size() && j <= i + 1 && !done; ++j) {
                        for (Note &other : events[j]->notes) {
                            if (other.midi() == note.midi()) {
                                note.tieTo = other.id;
                                other.tieEnd = true;
                                done = true;
                                break;
                            }
                        }
                    }
                    if (!done) w->add("tie without a matching next note dropped");
                }
            }
        }
    }
};

} // namespace

bool readMei(const std::string &mei, Score *score, Warnings *w, std::string *error)
{
    pugi::xml_document doc;
    pugi::xml_parse_result res = doc.load_buffer(mei.data(), mei.size());
    if (!res) {
        *error = std::string("MEI parse error: ") + res.description() + " at offset " + std::to_string(res.offset);
        return false;
    }
    pugi::xml_node root = doc.document_element();
    if (local(root) != "mei") {
        *error = "not an MEI file (root element " + std::string(root.name()) + ")";
        return false;
    }
    Reader r{score, w};
    // usedIds: collect every xml:id first so generated ones don't collide
    for (pugi::xml_node n = root; n; ) {
        if (pugi::xml_attribute id = n.attribute("xml:id")) r.usedIds.insert(id.value());
        if (n.first_child()) n = n.first_child();
        else {
            while (n && !n.next_sibling() && n != root) n = n.parent();
            if (!n || n == root) break;
            n = n.next_sibling();
        }
    }

    if (pugi::xml_node head = child(root, "meiHead")) {
        pugi::xml_node ts = descendant(head, "titleStmt");
        if (ts) {
            for (pugi::xml_node t : ts.children()) {
                if (!is(t, "title")) continue;
                std::string type = attr(t, "type");
                if (type == "subtitle") {
                    if (score->subtitle.empty()) score->subtitle = trim(textOf(t));
                } else if (score->title.empty())
                    score->title = trim(textOf(t));
            }
            for (pugi::xpath_node x : ts.select_nodes(".//*[local-name()='persName' or local-name()='name' or local-name()='corpName']")) {
                std::string role = x.node().attribute("role").as_string();
                if (role.empty()) role = x.node().parent().attribute("role").as_string();
                if (role == "composer" && score->composer.empty()) score->composer = trim(textOf(x.node()));
                if (role == "lyricist" && score->lyricist.empty()) score->lyricist = trim(textOf(x.node()));
            }
            if (score->composer.empty())
                if (pugi::xml_node c = child(ts, "composer")) score->composer = trim(textOf(c));
            if (score->lyricist.empty())
                if (pugi::xml_node c = child(ts, "lyricist")) score->lyricist = trim(textOf(c));
        }
    }
    pugi::xml_node sc = descendant(child(root, "music"), "score");
    if (!sc) {
        *error = "MEI file without a score";
        return false;
    }
    if (pugi::xml_node sd = child(sc, "scoreDef")) r.readScoreDef(sd);
    else {
        *error = "MEI score without a scoreDef";
        return false;
    }
    if (score->staffDefs.empty()) {
        *error = "MEI scoreDef without staffDefs";
        return false;
    }
    bool hasSection = false;
    for (pugi::xml_node c : sc.children()) {
        if (is(c, "section")) {
            r.readSection(c);
            hasSection = true;
        } else if (is(c, "ending")) {
            w->add("volta brackets dropped (their measures are kept)");
            r.readSection(c);
        }
    }
    if (!hasSection && score->measures.empty()) w->add("score without sections");
    r.resolveControls();
    r.resolveTieAttrs();
    // A clef at the very start of a layer is a change at the start of the measure
    for (Measure &m : score->measures)
        for (StaffMeasure &s : m.staves)
            for (Layer &l : s.layers)
                if (!l.events.empty() && l.events.front().kind == Event::ClefChange) {
                    m.clefs[s.n] = l.events.front().clef;
                    l.events.erase(l.events.begin());
                }
    computeTiming(*score);
    linkTablature(score, w);
    return true;
}

} // namespace mscz
