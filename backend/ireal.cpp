#include "ireal.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include <pugixml.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <sstream>

namespace ireal {

namespace {

const char *MUSIC_PREFIX = "1r34LbKcu7";
const std::string DELTA = "\xCE\x94", SLASHED_O = "\xC3\xB8", DEGREE = "\xC2\xB0";

void replaceAll(std::string *text, const std::string &from, const std::string &to)
{
    for (size_t at = text->find(from); at != std::string::npos; at = text->find(from, at + to.size())) {
        text->replace(at, from.size(), to);
    }
}

std::vector<std::string> split(const std::string &text, const std::string &separator)
{
    std::vector<std::string> parts;
    size_t start = 0;
    for (size_t at = text.find(separator); at != std::string::npos; at = text.find(separator, start)) {
        parts.push_back(text.substr(start, at - start));
        start = at + separator.size();
    }
    parts.push_back(text.substr(start));
    return parts;
}

std::string trim(const std::string &text)
{
    const size_t first = text.find_first_not_of(" \t\r\n");
    return first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

// Keys: their fifths, major and minor
const std::map<std::string, int> &majorKeys()
{
    static const std::map<std::string, int> keys = { { "Cb", -7 }, { "Gb", -6 }, { "Db", -5 }, { "Ab", -4 }, { "Eb", -3 },
        { "Bb", -2 }, { "F", -1 }, { "C", 0 }, { "G", 1 }, { "D", 2 }, { "A", 3 }, { "E", 4 }, { "B", 5 }, { "F#", 6 },
        { "C#", 7 } };
    return keys;
}
const std::map<std::string, int> &minorKeys()
{
    static const std::map<std::string, int> keys = { { "Ab", -7 }, { "Eb", -6 }, { "Bb", -5 }, { "F", -4 }, { "C", -3 },
        { "G", -2 }, { "D", -1 }, { "A", 0 }, { "E", 1 }, { "B", 2 }, { "F#", 3 }, { "C#", 4 }, { "G#", 5 }, { "D#", 6 },
        { "A#", 7 } };
    return keys;
}

// iReal Pro's chord qualities to reScoreable's: ^ is Δ, h is ø, o is °
std::string chordFromIreal(const std::string &chord)
{
    std::string text;
    for (size_t i = 0; i < chord.size(); i++) {
        const char c = chord[i];
        // Past the root and its accidental, and not in the bass
        const bool quality = i > 0 && !(i == 1 && (c == 'b' || c == '#')) && chord.rfind('/', i) == std::string::npos;
        if (quality && c == '^') {
            text += DELTA;
        } else if (quality && c == 'h') {
            text += SLASHED_O;
        } else if (quality && c == 'o') {
            text += DEGREE;
        } else {
            text += c;
        }
    }
    return text;
}

// And back
std::string chordToIreal(std::string chord)
{
    if (chord == "N.C." || chord == "NC") {
        return "n";
    }
    replaceAll(&chord, DELTA, "^");
    replaceAll(&chord, SLASHED_O, "h");
    replaceAll(&chord, DEGREE, "o");
    if (chord.empty() || !std::strchr("ABCDEFG", chord[0])) {
        return "";
    }
    size_t root = (chord.size() > 1 && (chord[1] == 'b' || chord[1] == '#')) ? 2 : 1;
    const size_t slash = chord.find('/', root);
    std::string quality = chord.substr(root, slash == std::string::npos ? std::string::npos : slash - root);
    // Written-out qualities, as iReal Pro writes them
    for (const auto &[from, to] : std::vector<std::pair<std::string, std::string>> { { "maj", "^" }, { "Maj", "^" }, { "M7", "^7" },
             { "m7b5", "h7" }, { "min", "-" }, { "dim", "o" }, { "aug", "+" } }) {
        replaceAll(&quality, from, to);
    }
    if (!quality.empty() && quality[0] == 'm') {
        quality[0] = '-';
    }
    return chord.substr(0, root) + quality + (slash == std::string::npos ? "" : chord.substr(slash));
}

// The stage directions iReal Pro writes as text
std::string markOfText(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
    replaceAll(&text, " ", "");
    static const std::map<std::string, std::string> marks = { { "d.c.alcoda", "dcCoda" }, { "d.c.alfine", "dcFine" },
        { "d.s.alcoda", "dsCoda" }, { "d.s.alfine", "dsFine" }, { "fine", "fine" }, { "d.c.", "dc" }, { "d.s.", "ds" },
        { "tocoda", "toCoda" } };
    const auto found = marks.find(text);
    return found == marks.end() ? "" : found->second;
}

const std::map<std::string, std::string> &markTexts()
{
    static const std::map<std::string, std::string> texts = { { "dcCoda", "D.C. al Coda" }, { "dcFine", "D.C. al Fine" },
        { "dsCoda", "D.S. al Coda" }, { "dsFine", "D.S. al Fine" }, { "fine", "Fine" }, { "dc", "D.C." }, { "ds", "D.S." } };
    return texts;
}

// A chart's music, unscrambled, as measures
std::vector<Measure> parseMusic(const std::string &music)
{
    std::vector<Measure> measures;
    Measure current;
    std::vector<std::string> cells; // chords, or "" for a beat without one
    int count = 4, unit = 4;
    bool twoBars = false;
    std::vector<size_t> twoBarRepeats;
    std::string lastChord;
    // Past a closing barline ("}", "]", "Z"), empty cells only pad the
    // chart's rows: no measure
    bool padding = false;

    auto hasContent = [&] {
        const bool chords = std::any_of(cells.begin(), cells.end(), [](const std::string &cell) { return !cell.empty(); });
        return chords || current.repeat || twoBars || !current.marks.empty() || !current.text.empty() || !current.rehearsal.empty()
            || (!cells.empty() && !padding);
    };
    auto close = [&](const std::string &right) {
        // Only directions and text, no beats of its own: iReal Pro's cells
        // before a barline, not a measure. A segno or coda (and a section)
        // starts the next measure; To Coda, D.S… and text end the one before
        const bool chords = std::any_of(cells.begin(), cells.end(), [](const std::string &cell) { return !cell.empty(); });
        if (!chords && !current.repeat && !twoBars && (!current.marks.empty() || !current.text.empty())) {
            std::vector<std::string> next;
            for (const std::string &mark : current.marks) {
                if (mark == "segno" || mark == "coda" || measures.empty()) {
                    next.push_back(mark);
                } else {
                    measures.back().marks.push_back(mark);
                }
            }
            if (!current.text.empty() && !measures.empty()) {
                measures.back().text += (measures.back().text.empty() ? "" : " ") + current.text;
                current.text.clear();
            }
            if (!right.empty() && !measures.empty()) {
                measures.back().right = right;
            }
            current.marks = next;
            cells.clear();
            return;
        }
        if (!hasContent()) {
            // A barline right after another: on the measure before
            if (!right.empty() && !measures.empty()) {
                measures.back().right = right;
            }
            cells.clear();
            padding = right == "rptend" || right == "dbl" || right == "end";
            return;
        }
        padding = right == "rptend" || right == "dbl" || right == "end";
        current.count = count;
        current.unit = unit;
        current.right = right;
        // The chords on the cells' beats
        for (size_t i = 0; i < cells.size(); i++) {
            if (!cells[i].empty()) {
                current.chords.push_back({ 1 + double(i) * count / cells.size(), cells[i] });
            }
        }
        if (twoBars) {
            twoBarRepeats.push_back(measures.size());
        }
        measures.push_back(current);
        current = Measure {};
        cells.clear();
        twoBars = false;
    };

    for (size_t i = 0; i < music.size();) {
        const char c = music[i];
        if (c == '*' && i + 1 < music.size()) {
            // A section
            const char section = music[i + 1];
            current.rehearsal = section == 'i' ? "Intro" : section == 'V' ? "Verse" : std::string(1, section);
            i += 2;
        } else if (c == 'T' && i + 2 < music.size() && std::isdigit((unsigned char)music[i + 1])) {
            static const std::map<std::string, std::pair<int, int>> meters = { { "44", { 4, 4 } }, { "34", { 3, 4 } },
                { "24", { 2, 4 } }, { "54", { 5, 4 } }, { "64", { 6, 4 } }, { "74", { 7, 4 } }, { "22", { 2, 2 } },
                { "32", { 3, 2 } }, { "58", { 5, 8 } }, { "68", { 6, 8 } }, { "78", { 7, 8 } }, { "98", { 9, 8 } },
                { "12", { 12, 8 } } };
            const auto found = meters.find(music.substr(i + 1, 2));
            if (found != meters.end()) {
                count = found->second.first;
                unit = found->second.second;
            }
            i += 3;
        } else if (c == '<') {
            // Text: a stage direction, or anything else
            const size_t end = music.find('>', i);
            std::string text = trim(music.substr(i + 1, end == std::string::npos ? std::string::npos : end - i - 1));
            if (text.size() >= 3 && text[0] == '*' && std::isdigit((unsigned char)text[1])) {
                text = trim(text.substr(3)); // a vertical offset
            }
            const std::string mark = markOfText(text);
            if (!mark.empty()) {
                current.marks.push_back(mark);
            } else if (!text.empty()) {
                current.text += (current.text.empty() ? "" : " ") + text;
            }
            i = end == std::string::npos ? music.size() : end + 1;
        } else if (c == 'N' && i + 1 < music.size() && std::isdigit((unsigned char)music[i + 1])) {
            if (music[i + 1] != '0') {
                current.text = std::string(1, music[i + 1]) + "." + (current.text.empty() ? "" : " " + current.text);
            }
            i += 2;
        } else if (c == '(') {
            // An alternate chord, over the other
            const size_t end = music.find(')', i);
            i = end == std::string::npos ? music.size() : end + 1;
        } else if (c == '{' || c == '[') {
            // An opening: ends a measure only if it has its beats (a section
            // or stage direction before it is the next measure's)
            const bool chords = std::any_of(cells.begin(), cells.end(), [](const std::string &cell) { return !cell.empty(); });
            if (chords || current.repeat || twoBars || (!cells.empty() && !padding)) {
                close("");
            }
            cells.clear();
            padding = true; // blank cells right after it pad the row
            if (c == '{') {
                current.left = "rptstart";
                i++;
                continue;
            }
            if (!measures.empty() && measures.back().right.empty()) {
                measures.back().right = "dbl";
            }
            i++;
        } else if (c == '}' || c == ']' || c == '|' || c == 'Z') {
            close(c == '}' ? "rptend" : c == ']' ? "dbl" : c == 'Z' ? "end" : "");
            i++;
        } else if (c == 'S') {
            current.marks.push_back("segno");
            i++;
        } else if (c == 'Q') {
            // At a measure's start, the coda; after its chords, To Coda
            const bool chords = std::any_of(cells.begin(), cells.end(), [](const std::string &cell) { return !cell.empty(); });
            current.marks.push_back(chords ? "toCoda" : "coda");
            i++;
        } else if (c == 'x') {
            current.repeat = true;
            i++;
        } else if (c == 'r') {
            twoBars = true;
            i++;
        } else if (c == ' ' || c == 'p') {
            cells.push_back("");
            i++;
        } else if (c == 'n') {
            cells.push_back("N.C.");
            i++;
        } else if ((c >= 'A' && c <= 'G') || c == 'W') {
            // A chord: root, quality, bass; W, an invisible root, keeps the last chord
            size_t end = i + 1;
            if (end < music.size() && (music[end] == 'b' || music[end] == '#')) {
                end++;
            }
            std::string custom; // a quality of its own, between asterisks: C*m*
            const bool hasCustom = end < music.size() && music[end] == '*' && music.find('*', end + 1) != std::string::npos;
            if (hasCustom) {
                const size_t close = music.find('*', end + 1);
                custom = trim(music.substr(end + 1, close - end - 1));
                end = close + 1;
            } else {
                while (end < music.size() && music[end] != '\0' && std::strchr("+-^0123456789hobsuadlt#", music[end])) {
                    end++;
                }
            }
            if (end + 1 < music.size() && music[end] == '/' && music[end + 1] >= 'A' && music[end + 1] <= 'G') {
                end += 2;
                if (end < music.size() && (music[end] == 'b' || music[end] == '#')) {
                    end++;
                }
            }
            std::string chord = music.substr(i, end - i);
            if (hasCustom) {
                chord = music.substr(i, music[i + 1] == 'b' || music[i + 1] == '#' ? 2 : 1) + custom + chord.substr(chord.rfind('*') + 1);
            }
            if (c == 'W') {
                const std::string bass = chord.substr(chord.find('/') == std::string::npos ? chord.size() : chord.find('/'));
                chord = lastChord.substr(0, lastChord.find('/')) + bass;
            }
            if (!chord.empty()) {
                cells.push_back(chordFromIreal(chord));
                lastChord = cells.back();
            }
            i = end;
        } else {
            // Spacing, small and large chords, fermatas, commas: nothing to keep
            i++;
        }
    }
    close("end");
    // Two measures again: the two before (their chords, or their %)
    for (size_t at : twoBarRepeats) {
        if (at >= 2) {
            measures[at].chords = measures[at - 2].chords;
            measures[at].repeat = measures[at - 2].repeat;
            if (at + 1 < measures.size() && measures[at + 1].chords.empty() && !measures[at + 1].repeat) {
                measures[at + 1].chords = measures[at - 1].chords;
                measures[at + 1].repeat = measures[at - 1].repeat;
            }
        }
    }
    if (!measures.empty() && measures.back().right.empty()) {
        measures.back().right = "end";
    }
    return measures;
}

Song parseSong(const std::string &data, bool old)
{
    Song song;
    const std::vector<std::string> parts = split(data, "=");
    auto part = [&](size_t i) { return i < parts.size() ? parts[i] : std::string(); };
    std::string music;
    std::string key;
    if (old) {
        song.title = part(0);
        song.composer = part(1);
        song.style = part(2);
        key = part(3);
        music = part(5);
    } else {
        song.title = part(0);
        song.composer = part(1);
        song.style = part(3);
        key = part(4);
        music = part(6);
        song.tempo = std::atoi(part(8).c_str());
        if (music.rfind(MUSIC_PREFIX, 0) == 0) {
            music = scramble(music.substr(std::strlen(MUSIC_PREFIX)));
            replaceAll(&music, "Kcl", "| x");
            replaceAll(&music, "LZ", " |");
            replaceAll(&music, "XyQ", "   ");
        }
    }
    // "Girl From Ipanema, The" and "Jobim Antonio-Carlos", as iReal Pro sorts them
    song.title = trim(song.title);
    if (song.title.size() > 5 && song.title.ends_with(", The")) {
        song.title = "The " + song.title.substr(0, song.title.size() - 5);
    }
    const std::vector<std::string> names = split(trim(song.composer), " ");
    song.composer = names.size() == 2 ? names[1] + " " + names[0] : trim(song.composer);
    song.minor = key.ends_with("-");
    if (song.minor) {
        key.pop_back();
    }
    const auto &keys = song.minor ? minorKeys() : majorKeys();
    song.fifths = keys.count(key) ? keys.at(key) : 0;
    song.measures = parseMusic(music);
    return song;
}

std::string percentEncoded(const std::string &text)
{
    return QUrl::toPercentEncoding(QString::fromStdString(text)).toStdString();
}

} // namespace

// Blocks of 50 characters have their first 5 and last 5 swapped, and 10 to
// 24 with 25 to 39, until fewer than 52 are left
std::string scramble(const std::string &music)
{
    std::string out;
    std::string rest = music;
    while (rest.size() > 51) {
        std::string block = rest.substr(0, 50);
        rest = rest.substr(50);
        std::string swapped = block;
        for (int i = 0; i < 5; i++) {
            swapped[49 - i] = block[i];
            swapped[i] = block[49 - i];
        }
        for (int i = 10; i < 24; i++) {
            swapped[49 - i] = block[i];
            swapped[i] = block[49 - i];
        }
        out += swapped;
    }
    return out + rest;
}

std::vector<std::string> links(const std::string &text)
{
    std::vector<std::string> found;
    for (const char *scheme : { "irealb://", "irealbook://" }) {
        for (size_t at = text.find(scheme); at != std::string::npos; at = text.find(scheme, at + 1)) {
            size_t end = at + std::strlen(scheme);
            while (end < text.size() && !std::strchr("\"'<> \t\r\n", text[end])) {
                end++;
            }
            std::string link = text.substr(at, end - at);
            replaceAll(&link, "&amp;", "&");
            found.push_back(link);
        }
    }
    return found;
}

namespace {

std::string decoded(const std::string &link, bool *old)
{
    *old = link.rfind("irealbook://", 0) == 0;
    return QUrl::fromPercentEncoding(QByteArray::fromStdString(link.substr(link.find("//") + 2))).toStdString();
}

} // namespace

std::string playlistName(const std::string &link)
{
    bool old = false;
    const std::vector<std::string> parts = split(decoded(link, &old), "===");
    return parts.size() > 1 && parts.back().find('=') == std::string::npos ? trim(parts.back()) : "";
}

std::vector<Song> parse(const std::string &text, std::string *error)
{
    std::vector<Song> songs;
    for (const std::string &link : links(text)) {
        bool old = false;
        for (const std::string &song : split(decoded(link, &old), "===")) {
            // The last part of a playlist is its name
            if (song.find('=') != std::string::npos) {
                songs.push_back(parseSong(song, old));
            }
        }
    }
    if (songs.empty() && error) {
        *error = "no iReal Pro chart in it (irealb:// links)";
    }
    return songs;
}

std::string meiOf(const Song &song)
{
    pugi::xml_document doc;
    int ids = 0;
    auto id = [&](pugi::xml_node node) {
        node.append_attribute("xml:id") = ("i" + std::to_string(++ids)).c_str();
        return node;
    };
    pugi::xml_node mei = doc.append_child("mei");
    mei.append_attribute("xmlns") = "http://www.music-encoding.org/ns/mei";
    mei.append_attribute("meiversion") = "5.1";
    pugi::xml_node titleStmt = mei.append_child("meiHead").append_child("fileDesc").append_child("titleStmt");
    titleStmt.append_child("title").text().set(song.title.empty() ? "Untitled" : song.title.c_str());
    if (!song.composer.empty()) {
        titleStmt.append_child("composer").text().set(song.composer.c_str());
    }
    titleStmt.parent().append_child("pubStmt");
    pugi::xml_node score = mei.append_child("music").append_child("body").append_child("mdiv").append_child("score");
    pugi::xml_node scoreDef = score.append_child("scoreDef");
    const int fifths = song.fifths;
    scoreDef.append_attribute("keysig") = fifths == 0 ? "0" : (std::to_string(std::abs(fifths)) + (fifths > 0 ? "s" : "f")).c_str();
    const int count = song.measures.empty() ? 4 : song.measures[0].count;
    const int unit = song.measures.empty() ? 4 : song.measures[0].unit;
    scoreDef.append_attribute("meter.count") = count;
    scoreDef.append_attribute("meter.unit") = unit;
    pugi::xml_node staffDef = scoreDef.append_child("staffGrp").append_child("staffDef");
    staffDef.append_attribute("n") = 1;
    staffDef.append_attribute("lines") = 5;
    staffDef.append_attribute("clef.shape") = "G";
    staffDef.append_attribute("clef.line") = 2;
    pugi::xml_node section = score.append_child("section");

    int lastCount = count, lastUnit = unit;
    int n = 1;
    for (const Measure &m : song.measures) {
        if (m.count != lastCount || m.unit != lastUnit) {
            pugi::xml_node change = section.append_child("scoreDef");
            change.append_attribute("meter.count") = m.count;
            change.append_attribute("meter.unit") = m.unit;
            lastCount = m.count;
            lastUnit = m.unit;
        }
        pugi::xml_node measure = id(section.append_child("measure"));
        measure.append_attribute("n") = n++;
        if (!m.left.empty()) {
            measure.append_attribute("left") = m.left.c_str();
        }
        if (!m.right.empty()) {
            measure.append_attribute("right") = m.right.c_str();
        }
        pugi::xml_node layer = id(id(measure.append_child("staff")).append_child("layer"));
        layer.parent().append_attribute("n") = 1;
        layer.append_attribute("n") = 1;
        if (m.repeat) {
            pugi::xml_node repeat = id(layer.append_child("mRpt"));
            repeat.append_attribute("num.visible") = "false";
        } else {
            // A slash a beat: dotted quarters in compound meters, on the middle line
            const bool compound = m.unit == 8 && m.count % 3 == 0 && m.count > 3;
            for (int beat = 0; beat < (compound ? m.count / 3 : m.count); beat++) {
                pugi::xml_node note = id(layer.append_child("note"));
                note.append_attribute("dur") = compound ? 4 : m.unit;
                if (compound) {
                    note.append_attribute("dots") = 1;
                }
                note.append_attribute("pname") = "b";
                note.append_attribute("oct") = 4;
                note.append_attribute("head.shape") = "slash";
                note.append_attribute("stem.visible") = "false";
            }
        }
        auto tstamp = [](double beat) {
            std::ostringstream text;
            text << beat;
            return text.str();
        };
        for (const Chord &chord : m.chords) {
            pugi::xml_node harm = id(measure.append_child("harm"));
            harm.append_attribute("staff") = 1;
            harm.append_attribute("tstamp") = tstamp(chord.beat).c_str();
            harm.text().set(chord.text.c_str());
        }
        if (!m.rehearsal.empty()) {
            pugi::xml_node reh = id(measure.append_child("reh"));
            reh.append_attribute("staff") = 1;
            reh.append_attribute("tstamp") = 1;
            reh.text().set(m.rehearsal.c_str());
        }
        if (!m.text.empty()) {
            pugi::xml_node dir = id(measure.append_child("dir"));
            dir.append_attribute("staff") = 1;
            dir.append_attribute("tstamp") = 1;
            dir.append_attribute("place") = "above";
            dir.text().set(m.text.c_str());
        }
        // Stage directions, as reScoreable writes them
        static const std::map<std::string, const char *> funcs = { { "segno", "segno" }, { "coda", "coda" }, { "toCoda", "coda" },
            { "fine", "fine" }, { "dc", "daCapo" }, { "dcFine", "daCapoAlFine" }, { "dcCoda", "daCapo" }, { "ds", "dalSegno" },
            { "dsFine", "dalSegno" }, { "dsCoda", "dalSegno" } };
        for (const std::string &mark : m.marks) {
            const bool atStart = mark == "segno" || mark == "coda";
            pugi::xml_node node = id(measure.append_child("repeatMark"));
            node.append_attribute("type") = mark.c_str();
            node.append_attribute("func") = funcs.count(mark) ? funcs.at(mark) : "segno";
            node.append_attribute("staff") = 1;
            node.append_attribute("place") = "above";
            node.append_attribute("tstamp") = atStart ? 1 : m.count + 1;
            if (!atStart) {
                pugi::xml_node rend = node.append_child("rend");
                rend.append_attribute("halign") = "right";
                rend.text().set(mark == "toCoda" ? "To Coda" : markTexts().count(mark) ? markTexts().at(mark).c_str() : "");
            }
        }
    }
    std::ostringstream out;
    doc.save(out, "  ", pugi::format_default, pugi::encoding_utf8);
    return out.str();
}

Song songOf(const std::string &title, const std::string &composer, int fifths, const std::string &gridJson)
{
    Song song;
    song.title = title;
    song.composer = composer;
    song.fifths = fifths;
    song.style = "Medium Swing";
    const QJsonArray grid = QJsonDocument::fromJson(QByteArray::fromStdString(gridJson)).array();
    for (const QJsonValue &value : grid) {
        const QJsonObject object = value.toObject();
        Measure m;
        m.count = object.value("beats").toInt(4);
        m.unit = object.value("unit").toInt(4);
        m.left = object.value("left").toString().toStdString();
        m.right = object.value("right").toString().toStdString();
        m.rehearsal = object.value("rehearsal").toString().toStdString();
        m.repeat = object.value("repeat").toBool();
        m.text = object.value("text").toString().toStdString();
        std::istringstream marks(object.value("marks").toString().toStdString());
        for (std::string mark; marks >> mark;) {
            m.marks.push_back(mark);
        }
        for (const QJsonValue &chord : object.value("chords").toArray()) {
            m.chords.push_back({ chord.toObject().value("beat").toDouble(1), chord.toObject().value("text").toString().toStdString() });
        }
        song.measures.push_back(m);
    }
    return song;
}

namespace {

// A chart's music as iReal Pro writes it, before scrambling
std::string musicOf(const Song &song)
{
    std::string music;
    int count = 0, unit = 0;
    for (size_t i = 0; i < song.measures.size(); i++) {
        const Measure &m = song.measures[i];
        const Measure *previous = i > 0 ? &song.measures[i - 1] : nullptr;
        // Opening: a repeat, or a section after a double barline
        if (m.left == "rptstart") {
            music += "{";
        } else if (i == 0 || (!m.rehearsal.empty() && previous && previous->right == "dbl")) {
            music += "[";
        }
        if (!m.rehearsal.empty()) {
            music += m.rehearsal == "Intro" ? "*i" : m.rehearsal == "Verse" ? "*V" : "*" + m.rehearsal.substr(0, 1);
        }
        if (m.count != count || m.unit != unit) {
            static const std::map<std::pair<int, int>, std::string> meters = { { { 4, 4 }, "44" }, { { 3, 4 }, "34" },
                { { 2, 4 }, "24" }, { { 5, 4 }, "54" }, { { 6, 4 }, "64" }, { { 7, 4 }, "74" }, { { 2, 2 }, "22" },
                { { 3, 2 }, "32" }, { { 5, 8 }, "58" }, { { 6, 8 }, "68" }, { { 7, 8 }, "78" }, { { 9, 8 }, "98" },
                { { 12, 8 }, "12" } };
            const auto found = meters.find({ m.count, m.unit });
            music += "T" + (found == meters.end() ? std::string("44") : found->second);
            count = m.count;
            unit = m.unit;
        }
        // An ending ("1."), then any other text
        std::string text = m.text;
        if (text.size() >= 2 && text[0] >= '1' && text[0] <= '3' && text[1] == '.') {
            music += "N" + text.substr(0, 1);
            text = trim(text.substr(2));
        }
        if (!text.empty()) {
            music += "<" + text + ">";
        }
        for (const std::string &mark : m.marks) {
            if (mark == "segno") {
                music += "S";
            } else if (mark == "coda") {
                music += "Q";
            }
        }
        // Its cells: a beat each (four in 4/4), a chord on its beat; chords
        // side by side are separated by commas, empty cells are spaces
        const int cells = std::max(1, m.count);
        std::vector<std::string> places(cells);
        if (m.repeat) {
            places[0] = "x";
        }
        for (const Chord &chord : m.chords) {
            const int at = std::clamp(int(std::lround((chord.beat - 1) * cells / std::max(1, m.count))), 0, cells - 1);
            const std::string symbol = chordToIreal(chord.text);
            if (!symbol.empty()) {
                places[at] = places[at].empty() ? symbol : places[at] + "," + symbol;
            }
        }
        for (int k = 0; k < cells; k++) {
            if (places[k].empty()) {
                music += " ";
            } else {
                music += places[k];
                if (k + 1 < cells && !places[k + 1].empty() && places[k] != "x") {
                    music += ",";
                }
            }
        }
        for (const std::string &mark : m.marks) {
            if (mark == "toCoda") {
                music += "Q";
            } else if (markTexts().count(mark)) {
                music += "<" + markTexts().at(mark) + ">";
            }
        }
        // Closing
        const Measure *next = i + 1 < song.measures.size() ? &song.measures[i + 1] : nullptr;
        if (m.right == "rptend") {
            music += "}";
        } else if (m.right == "dbl") {
            music += "]";
        } else if (m.right == "end" || !next) {
            music += "Z";
        } else if (next->left != "rptstart") {
            music += "|";
        }
    }
    return music;
}

} // namespace

std::string linkOf(const std::vector<Song> &songs, const std::string &playlist)
{
    std::string data;
    for (const Song &song : songs) {
        // Keys as iReal Pro names them
        std::string key = "C";
        for (const auto &[name, fifths] : song.minor ? minorKeys() : majorKeys()) {
            if (fifths == song.fifths) {
                key = name;
            }
        }
        if (song.minor) {
            key += "-";
        }
        const std::vector<std::string> names = split(song.composer, " ");
        const std::string composer = names.size() == 2 ? names[1] + " " + names[0] : song.composer;
        data += (data.empty() ? "" : "===") + song.title + "=" + composer + "==" + song.style + "=" + key + "==" + MUSIC_PREFIX
            + scramble(musicOf(song)) + "==" + std::to_string(song.tempo) + "=0";
    }
    if (songs.size() > 1) {
        data += "===" + (playlist.empty() ? std::string("reScoreable") : playlist);
    }
    return "irealb://" + percentEncoded(data);
}

std::string htmlOf(const std::vector<Song> &songs, const std::string &playlist)
{
    auto escape = [](std::string text) {
        replaceAll(&text, "&", "&amp;");
        replaceAll(&text, "<", "&lt;");
        replaceAll(&text, ">", "&gt;");
        replaceAll(&text, "\"", "&quot;");
        return text;
    };
    const std::string name = songs.size() == 1 ? songs[0].title : playlist;
    return "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\"><title>" + escape(name) + "</title></head><body>\n"
        + "<h1><a href=\"" + linkOf(songs, playlist) + "\">" + escape(name) + "</a></h1>\n"
        + "<p>Made with reScoreable. Open this page on a device with iReal Pro, and tap the title to import it.</p>\n"
        + "</body></html>\n";
}

} // namespace ireal
