// Round trips of the sample scores: MEI -> .mscz -> MEI keeps the music.
//
//   mscz-tests <repo root> [output dir]
//
// With an output dir, the converted files are written there for checking
// with MuseScore (tests/mscz/validate-musescore.sh).
#include "internal.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

using namespace mscz;

static int failures = 0;

#define CHECK(cond, msg)                                                                                                       \
    do {                                                                                                                       \
        if (!(cond)) {                                                                                                         \
            std::printf("  FAIL %s: %s\n", name.c_str(), std::string(msg).c_str());                                           \
            ++failures;                                                                                                        \
        }                                                                                                                      \
    } while (0)

static size_t countText(const std::string &text, const std::string &part)
{
    size_t count = 0;
    for (size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) count++;
    return count;
}

static std::string readFile(const std::string &path)
{
    std::ifstream f(path, std::ios::binary);
    std::ostringstream os;
    os << f.rdbuf();
    return os.str();
}

static void writeFile(const std::string &path, const std::string &data)
{
    std::ofstream f(path, std::ios::binary);
    f << data;
}

static std::string clefStr(const Clef &c)
{
    return std::string(1, c.shape) + std::to_string(c.line) + (c.dis ? (c.disAbove ? "+" : "-") + std::to_string(c.dis) : "");
}

// What must survive a round trip, one line per item
static std::vector<std::string> dump(const Score &s)
{
    std::vector<std::string> out;
    auto add = [&](const std::string &l) { out.push_back(l); };
    add("title " + s.title);
    add("composer " + s.composer);
    add("lyricist " + s.lyricist);
    add("key " + std::to_string(s.key));
    add("meter " + std::to_string(s.meter.count) + "/" + std::to_string(s.meter.unit) + s.meter.sym);
    for (const StaffDef &d : s.staffDefs)
        add("staffDef " + std::to_string(d.n) + " lines " + std::to_string(d.lines) + " clef " + clefStr(d.clef) + " label " + d.label);
    for (const Group &g : s.groups) {
        std::string l = "group " + g.symbol;
        for (int n : g.staves) l += " " + std::to_string(n);
        add(l);
    }
    auto ids = indexIds(s);
    auto where = [&](const std::string &id) {
        auto it = ids.find(id);
        if (it == ids.end()) return std::string("?");
        const Loc &l = it->second;
        return "m" + std::to_string(l.measure) + "s" + std::to_string(s.measures[l.measure].staves[l.staff].n) + "l" +
               std::to_string(s.measures[l.measure].staves[l.staff].layers[l.layer].n) + "@" +
               s.measures[l.measure].staves[l.staff].layers[l.layer].events[l.event].onset.str() +
               (l.note >= 0 ? "p" + std::to_string(s.measures[l.measure].staves[l.staff].layers[l.layer].events[l.event].notes[l.note].midi()) : "");
    };
    for (size_t mi = 0; mi < s.measures.size(); ++mi) {
        const Measure &m = s.measures[mi];
        std::string ml = "measure " + std::to_string(mi) + " len " + m.len.str() + " left " + m.left + " right " + m.right;
        if (m.key) ml += " key " + std::to_string(*m.key);
        if (m.meter) ml += " meter " + std::to_string(m.meter->count) + "/" + std::to_string(m.meter->unit);
        for (auto &[n, c] : m.clefs) ml += " clef" + std::to_string(n) + " " + clefStr(c);
        add(ml);
        for (const StaffMeasure &sm : m.staves) {
            for (const Layer &l : sm.layers) {
                for (const Event &e : l.events) {
                    std::string el = "  s" + std::to_string(sm.n) + " l" + std::to_string(l.n) + " @" + e.onset.str() + " ";
                    switch (e.kind) {
                    case Event::Chord: el += "chord"; break;
                    case Event::Rest: el += "rest"; break;
                    case Event::MRest: el += e.visible ? "mrest" : "mspace"; break;
                    case Event::Space: el += "space"; break;
                    case Event::ClefChange: el += "clef " + clefStr(e.clef); break;
                    }
                    if (e.kind != Event::MRest && e.kind != Event::ClefChange)
                        el += " dur " + std::to_string(e.dur) + " dots " + std::to_string(e.dots) + " len " + e.len.str();
                    for (int t : e.tuplets) el += " tuplet " + std::to_string(l.tuplets[t].num) + ":" + std::to_string(l.tuplets[t].numbase);
                    if (e.grace) el += std::string(" grace ") + e.grace;
                    if (e.fermata) el += std::string(" fermata ") + e.fermata;
                    std::vector<std::string> artics = e.artics;
                    std::sort(artics.begin(), artics.end());
                    for (auto &a : artics) el += " artic " + a;
                    add(el);
                    std::vector<const Note *> notes;
                    for (const Note &n : e.notes) notes.push_back(&n);
                    std::stable_sort(notes.begin(), notes.end(), [](auto a, auto b) { return a->midi() < b->midi(); });
                    for (const Note *n : notes)
                        add("    note " + std::string(1, stepName(n->step)) + std::to_string(n->alter) + " oct " + std::to_string(n->oct) +
                            " midi " + std::to_string(n->midi()) + " accid " + n->accid + (n->cautionary ? " (c)" : "") +
                            (n->tieTo.empty() ? "" : " tie-> " + where(n->tieTo)) + (n->tieEnd ? " tied" : ""));
                    for (const Lyric &ly : e.lyrics)
                        add("    lyric " + std::to_string(ly.verse) + " " + ly.text + " " + (ly.wordpos ? std::string(1, ly.wordpos) : "-") +
                            (ly.extender ? " ext" : ""));
                }
            }
        }
        std::vector<std::string> controls;
        for (const Control &c : m.controls) {
            std::string cl = "  control " + std::to_string(int(c.kind)) + " staff " + std::to_string(c.staff) + " @" + c.pos.str() + " " + c.text;
            if (c.kind == Control::Tempo) cl += " mm " + std::to_string(int(c.mm * 4 / c.mmUnit));
            if (c.kind == Control::Slur) cl += " " + where(c.startid) + " -> " + where(c.endid);
            controls.push_back(cl);
        }
        std::sort(controls.begin(), controls.end());
        out.insert(out.end(), controls.begin(), controls.end());
    }
    return out;
}

static void compare(const std::string &name, const std::vector<std::string> &a, const std::vector<std::string> &b)
{
    size_t n = std::max(a.size(), b.size());
    int shown = 0;
    const char *limitEnv = std::getenv("MSCZ_DIFFS"); // how many differences to show
    int limit = limitEnv ? std::atoi(limitEnv) : 8;
    for (size_t i = 0; i < n; ++i) {
        std::string x = i < a.size() ? a[i] : "<none>", y = i < b.size() ? b[i] : "<none>";
        if (x != y) {
            if (shown++ < limit) std::printf("  FAIL %s: line %zu\n    expected: %s\n    got:      %s\n", name.c_str(), i, x.c_str(), y.c_str());
        }
    }
    if (shown) ++failures;
}

// Voice 1 of every staff fills its measure, or MuseScore calls the file corrupt
static void checkMeasures(const std::string &name, const std::string &mscx)
{
    Score s;
    Warnings w;
    std::string err;
    if (!readMscx(mscx, &s, &w, &err)) {
        CHECK(false, "mscx doesn't read back: " + err);
        return;
    }
    for (size_t mi = 0; mi < s.measures.size(); ++mi)
        for (const StaffMeasure &sm : s.measures[mi].staves) {
            Frac total;
            for (const Event &e : sm.layers.front().events) total += e.len;
            CHECK(total == s.measures[mi].len, "measure " + std::to_string(mi) + " staff " + std::to_string(sm.n) + " voice 1 is " +
                                                   total.str() + ", measure " + s.measures[mi].len.str());
        }
}

static void roundTrip(const std::string &root, const std::string &rel, const std::string &outDir)
{
    std::string name = rel;
    std::printf("%s\n", rel.c_str());
    std::string mei = readFile(root + "/" + rel);
    CHECK(!mei.empty(), "cannot read the input");
    if (mei.empty()) return;

    Score a;
    Warnings wa;
    std::string err;
    CHECK(readMei(mei, &a, &wa, &err), "MEI doesn't read: " + err);

    std::string warnings;
    std::string mscx = meiToMscx(mei, &warnings);
    CHECK(!mscx.empty(), "meiToMscx failed: " + warnings);
    if (!warnings.empty()) std::printf("  warnings (MEI -> mscx): %s\n", warnings.c_str());
    pugi::xml_document doc;
    CHECK(doc.load_string(mscx.c_str()), "mscx is not well-formed");
    CHECK(std::string(doc.child("museScore").attribute("version").as_string()) == "4.60", "museScore version");
    checkMeasures(name, mscx);

    std::string zip, back;
    CHECK(writeMsczBytes(&zip, "score.mscx", mscx, &err), "writeMscz: " + err);
    CHECK(readMsczBytes(zip, &back, &err), "readMscz: " + err);
    CHECK(back == mscx, "zip round trip changed the score");

    std::string mei2 = mscxToMei(back, &warnings);
    CHECK(!mei2.empty(), "mscxToMei failed: " + warnings);
    if (!warnings.empty()) std::printf("  warnings (mscx -> MEI): %s\n", warnings.c_str());
    Score b;
    Warnings wb;
    CHECK(readMei(mei2, &b, &wb, &err), "MEI output doesn't read: " + err);
    compare(name, dump(a), dump(b));

    // The second generation is stable
    std::string mscx2 = meiToMscx(mei2, &warnings);
    CHECK(mscx2 == mscx, "MEI -> mscx -> MEI -> mscx is not stable");

    // MusicXML: well formed, every measure of every part, a <note> for each
    // note and rest shown
    std::string xmlWarnings;
    const std::string xml = meiToMusicXml(mei, &xmlWarnings);
    pugi::xml_document xmlDoc;
    CHECK(!xml.empty() && xmlDoc.load_string(xml.c_str()), "MusicXML is missing or not well-formed: " + xmlWarnings);
    size_t notes = 0;
    for (const Measure &m : a.measures)
        for (const StaffMeasure &sm : m.staves)
            for (const Layer &l : sm.layers)
                for (const Event &e : l.events)
                    if (e.visible && (e.kind == Event::Rest || e.kind == Event::MRest)) notes++;
                    else if (e.visible && e.kind == Event::Chord) notes += std::max<size_t>(1, e.notes.size());
    const size_t xmlNotes = xmlDoc.select_nodes("//note").size();
    CHECK(xmlNotes == notes, "MusicXML has " + std::to_string(xmlNotes) + " notes and rests, the score " + std::to_string(notes));
    for (const pugi::xpath_node &part : xmlDoc.select_nodes("//part"))
        CHECK(part.node().select_nodes("measure").size() == a.measures.size(), "a MusicXML part misses measures");

    if (!outDir.empty()) {
        writeFile(outDir + "/" + rel.substr(rel.find_last_of('/') + 1, rel.find_last_of('.') - rel.find_last_of('/') - 1) + ".musicxml", xml);
        std::string base = rel.substr(rel.find_last_of('/') + 1);
        base = base.substr(0, base.find_last_of('.'));
        std::string e;
        writeMscz(outDir + "/" + base + ".mscz", mscx, &e);
        writeFile(outDir + "/" + base + ".roundtrip.mei", mei2);
    }
}

static void zipTests()
{
    std::string name = "zip";
    std::printf("zip\n");
    std::string data(100000, 'a');
    for (size_t i = 0; i < data.size(); i += 7) data[i] = char('a' + i % 26);
    std::string zip, back, err;
    CHECK(writeMsczBytes(&zip, "x.mscx", data, &err), err);
    CHECK(zip.size() < data.size() / 2, "deflate doesn't compress");
    CHECK(readMsczBytes(zip, &back, &err) && back == data, "round trip: " + err);
    std::string bad = zip;
    bad[40] ^= 0x55;
    CHECK(!readMsczBytes(bad, &back, &err), "corrupt archive accepted");
    CHECK(!readMsczBytes("not a zip", &back, &err), "garbage accepted");
}

static void apiTests()
{
    std::string name = "api";
    std::printf("api\n");
    std::string err;
    CHECK(meiToMscx("<mei", &err).empty() && !err.empty(), "bad MEI accepted");
    CHECK(mscxToMei("<museScore version=\"4.60\"/>", &err).empty() && !err.empty(), "empty mscx accepted");
    std::string mei = "<mei xmlns=\"http://www.music-encoding.org/ns/mei\" meiversion=\"5.1\"><music><body><mdiv><score>"
                      "<scoreDef keysig=\"0\" meter.count=\"4\" meter.unit=\"4\"><staffGrp><staffDef n=\"1\" lines=\"5\" "
                      "clef.shape=\"G\" clef.line=\"2\"/></staffGrp></scoreDef><section><measure n=\"1\"><staff n=\"1\">"
                      "<layer n=\"1\"><note pname=\"c\" oct=\"4\" dur=\"4\"/><bTrem><note pname=\"d\" oct=\"4\" dur=\"4\"/></bTrem>"
                      "</layer></staff><hairpin staff=\"1\" tstamp=\"1\" tstamp2=\"0m+3\" form=\"cres\"/></measure></section>"
                      "</score></mdiv></body></music></mei>";
    std::string mscx = meiToMscx(mei, &err);
    CHECK(!mscx.empty(), "unsupported elements fail the conversion");
    CHECK(err.find("hairpin") != std::string::npos && err.find("tremolo") != std::string::npos, "no warnings: " + err);
    // the incomplete measure is padded with rests
    checkMeasures(name, mscx);
}

// Tablature: strings and frets survive MuseScore and MusicXML, and a
// MuseScore tablature of its own reads as a staff with its tablature
static void tablatureTests(const std::string &root)
{
    std::string name = "tablature";
    std::printf("tablature\n");
    const std::string mei = readFile(root + "/tests/mscz/bass-tab.mei");
    std::string warnings;
    const std::string mscx = meiToMscx(mei, &warnings);
    CHECK(mscx.find(R"(<StaffType group="tablature">)") != std::string::npos, "a MuseScore tablature staff");
    CHECK(mscx.find("<string>28</string>") != std::string::npos, "with the bass's strings");
    CHECK(mscx.find("<fret>10</fret>") != std::string::npos, "and the frets");
    const std::string back = mscxToMei(mscx, &warnings);
    CHECK(back.find(R"(type="tab-of-1")") != std::string::npos && back.find(R"(tab.strings="g2 d2 a1 e1")") != std::string::npos, "reads back linked to its staff: " + back);
    CHECK(back.find(R"(tab.course="2" tab.fret="10")") != std::string::npos, "the staff's notes keep their frets");
    // Its second measure is the first again (%), on both staves
    CHECK(mscx.find("<measureRepeatCount>1</measureRepeatCount>") != std::string::npos && mscx.find("<MeasureRepeat>") != std::string::npos, "a MuseScore measure repeat");
    CHECK(back.find("<mRpt") != std::string::npos, "reads back as a measure repeat");
    // Its third measure is slashes
    CHECK(mscx.find("<head>slash</head>") != std::string::npos && mscx.find("<noStem>1</noStem>") != std::string::npos, "MuseScore slashes");
    CHECK(countText(back, R"(head.shape="slash")") == 4 && countText(back, R"(stem.visible="false")") == 4, "read back as slashes");
    // Stage directions: a segno and D.S. al Coda in measure 4, a coda and Fine in 5
    CHECK(mscx.find("<markerType>segno</markerType>") != std::string::npos && mscx.find("<markerType>codab</markerType>") != std::string::npos
            && mscx.find("<jumpTo>segno</jumpTo>") != std::string::npos, "MuseScore markers and jumps");
    CHECK(back.find(R"(type="segno")") != std::string::npos && back.find(R"(type="dsCoda")") != std::string::npos
            && back.find(R"(type="coda")") != std::string::npos && back.find(R"(type="fine")") != std::string::npos, "read back: " + back);
    const std::string xml = meiToMusicXml(mei, &warnings);
    CHECK(xml.find("<sign>TAB</sign>") != std::string::npos && xml.find("<staff-tuning line=\"1\">") != std::string::npos, "a MusicXML tablature part");
    CHECK(xml.find("<string>2</string>") != std::string::npos && xml.find("<fret>10</fret>") != std::string::npos, "with strings and frets");
    CHECK(xml.find(R"(<measure-repeat type="start">1</measure-repeat>)") != std::string::npos, "a MusicXML measure repeat");
    CHECK(xml.find("<notehead>slash</notehead>") != std::string::npos && xml.find("<stem>none</stem>") != std::string::npos, "MusicXML slashes");
    CHECK(xml.find("<segno />") != std::string::npos && xml.find(R"(dalsegno="segno")") != std::string::npos, "MusicXML segno and D.S.");
    // Without the staff above: the tablature's notes become one
    std::string alone = mscx;
    const size_t part = alone.find("<Part id=\"1\">");
    alone.erase(part, alone.find("</Part>", part) + 7 - part);
    const size_t staff = alone.find("<Staff id=\"1\">", alone.find("</Part>"));
    alone.erase(staff, alone.find("<Staff id=\"2\">", staff) - staff);
    const std::string aloneMei = mscxToMei(alone, &warnings);
    if (aloneMei.empty()) std::printf("  %s\n", warnings.c_str());
    CHECK(aloneMei.find(R"(clef.shape="F")") != std::string::npos && aloneMei.find(R"(type="tab-of-1")") != std::string::npos, "a lone tablature becomes a bass staff with it: " + aloneMei);
}

// MuseScore's own files: whatever they hold, the MEI reads back
static void museScoreFiles(const std::string &root)
{
    std::string name = "musescore";
    std::string dir = root + "/tests/mscz/musescore";
    std::ifstream list(dir + "/files.txt");
    std::string line;
    while (std::getline(list, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::string file = line, expected;
        size_t sp = line.find(' ');
        if (sp != std::string::npos) {
            file = line.substr(0, sp);
            expected = line.substr(sp + 1);
        }
        name = file;
        std::printf("%s\n", file.c_str());
        std::string mscx, err;
        bool ok = file.size() > 5 && file.substr(file.size() - 5) == ".mscz" ? readMscz(dir + "/" + file, &mscx, &err)
                                                                              : !(mscx = readFile(dir + "/" + file)).empty();
        CHECK(ok, "cannot read: " + err);
        if (!ok) continue;
        std::string warnings;
        std::string mei = mscxToMei(mscx, &warnings);
        CHECK(!mei.empty(), "mscxToMei failed: " + warnings);
        if (!warnings.empty()) std::printf("  warnings: %s\n", warnings.c_str());
        Score s;
        Warnings w;
        CHECK(readMei(mei, &s, &w, &err), "MEI output doesn't read: " + err);
        CHECK(!s.measures.empty(), "no measures");
        if (!expected.empty()) {
            // an MEI file, or another MuseScore file of this directory (MuseScore's own conversion)
            std::string ext = expected.substr(expected.find_last_of('.') + 1), expectedMei;
            if (ext == "mscx" || ext == "mscz") {
                std::string other;
                bool read = ext == "mscz" ? readMscz(dir + "/" + expected, &other, &err) : !(other = readFile(dir + "/" + expected)).empty();
                CHECK(read, "cannot read " + expected);
                expectedMei = mscxToMei(other, &err);
            } else {
                expectedMei = readFile(root + "/" + expected);
            }
            Score e;
            CHECK(readMei(expectedMei, &e, &w, &err), "cannot read " + expected);
            compare(name + " vs " + expected, dump(e), dump(s));
        }
        // and survives a second trip
        std::string mscx2 = meiToMscx(mei, &warnings);
        checkMeasures(name, mscx2);
        std::string mei2 = mscxToMei(mscx2, &warnings);
        Score s2;
        readMei(mei2, &s2, &w, &err);
        compare(name, dump(s), dump(s2));
    }
}

int main(int argc, char **argv)
{
    // mscz-tests --compare a.mei b.mei: the music of two MEI files
    if (argc == 4 && std::string(argv[1]) == "--compare") {
        Score a, b;
        Warnings w;
        std::string err;
        if (!readMei(readFile(argv[2]), &a, &w, &err) || !readMei(readFile(argv[3]), &b, &w, &err)) {
            std::printf("cannot read: %s\n", err.c_str());
            return 1;
        }
        compare(argv[3], dump(a), dump(b));
        return failures ? 1 : 0;
    }
    std::string root = argc > 1 ? argv[1] : ".";
    std::string outDir = argc > 2 ? argv[2] : "";
    zipTests();
    apiTests();
    for (const char *f : {"samples/Ode to Joy.mei", "tests/scores/piano-100.mei", "tests/scores/melody-64.mei", "tests/mscz/ties-slurs.mei",
                          "tests/mscz/tuplets-lyrics.mei", "tests/mscz/harmony-dynamics.mei", "tests/mscz/instruments-voices.mei",
                          "tests/mscz/lead-sheet-114.mei", "tests/mscz/bass-tab.mei"})
        roundTrip(root, f, outDir);
    museScoreFiles(root);
    tablatureTests(root);
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
