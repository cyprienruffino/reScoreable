#include "chordreader.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <set>

namespace handwriting {

const std::vector<std::string> &classes()
{
    static const std::vector<std::string> list = {
        "A", "B", "C", "D", "E", "F", "G", "M",
        "a", "b", "d", "g", "i", "j", "l", "m", "o", "s", "t", "u",
        "1", "2", "3", "4", "5", "6", "7", "9",
        "#", "+", "/", "-",
        "^", "%", // a triangle (major 7) and a slashed circle (half-diminished)
    };
    return list;
}

namespace {

struct Box {
    float left = std::numeric_limits<float>::max(), top = left, right = -left, bottom = -left;
    float width() const { return right - left; }
    float height() const { return bottom - top; }
    float centerX() const { return (left + right) / 2; }
    float centerY() const { return (top + bottom) / 2; }
    void add(const Point &p)
    {
        left = std::min(left, p.x);
        right = std::max(right, p.x);
        top = std::min(top, p.y);
        bottom = std::max(bottom, p.y);
    }
};

Box boxOf(const Stroke &stroke)
{
    Box box;
    for (const Point &p : stroke) {
        box.add(p);
    }
    return box;
}

Box boxOf(const std::vector<Stroke> &strokes)
{
    Box box;
    for (const Stroke &stroke : strokes) {
        for (const Point &p : stroke) {
            box.add(p);
        }
    }
    return box;
}

// The spellings a chord may have after its root: qualities, extensions,
// alterations, suspensions. The minus and circle stand for minor and
// diminished, as often handwritten.
const std::vector<std::string> &suffixes()
{
    static const std::vector<std::string> list = [] {
        std::set<std::string> all;
        const std::vector<std::string> qualities = { "", "m", "-", "M", "maj", "min", "dim", "o", "aug", "+", "^" };
        const std::vector<std::string> extensions = { "", "6", "7", "9", "11", "13", "69", "add9", "add2", "add11" };
        const std::vector<std::string> alterations = { "", "b5", "#5", "b9", "#9", "#11", "b13", "b9b13", "#9b13", "b5b9", "alt" };
        const std::vector<std::string> suspensions = { "", "sus", "sus2", "sus4" };
        for (const std::string &quality : qualities) {
            for (const std::string &extension : extensions) {
                for (const std::string &alteration : alterations) {
                    for (const std::string &suspension : suspensions) {
                        // Alterations and suspensions go with seventh chords and the like
                        if (!alteration.empty() && (extension.empty() || extension.starts_with("add") || extension == "69")
                            && quality.empty() && alteration != "alt") {
                            continue;
                        }
                        if (alteration == "alt" && (extension != "7" && extension != "") ) {
                            continue;
                        }
                        if (!suspension.empty() && !quality.empty()) {
                            continue;
                        }
                        if ((quality == "dim" || quality == "o" || quality == "aug" || quality == "+")
                            && !(extension.empty() || extension == "7") ) {
                            continue;
                        }
                        all.insert(quality + extension + alteration + suspension);
                    }
                }
            }
        }
        // Half-diminished, minor-major
        for (const std::string &s : { "m7b5", "-7b5", "mmaj7", "mM7", "-maj7", "-M7", "7sus4", "9sus4", "7sus", "13sus4",
                 "%", "%7", "-^", "-^7", "m^7", "^#11", "^7#11", "^9#11" }) {
            all.insert(s);
        }
        return std::vector<std::string>(all.begin(), all.end());
    }();
    return list;
}

// How usual a spelling after the root is, as a log-probability: when the
// glyphs are unclear, the usual chord wins
float usual(const std::string &suffix)
{
    static const std::set<std::string> common = { "", "m", "-", "7", "m7", "-7", "maj7", "M7", "6", "m6", "9", "m9",
        "maj9", "11", "m11", "13", "dim", "dim7", "o", "o7", "aug", "+", "sus", "sus2", "sus4", "7sus4", "m7b5", "-7b5",
        "7b9", "7#9", "7#11", "7b13", "7alt", "alt", "add9", "69", "7b5", "7#5", "9sus4", "13sus4",
        "^", "^7", "^9", "^#11", "^7#11", "%", "%7", "-^7" };
    static const std::set<std::string> rare = { "mM7", "mmaj7", "-M7", "-maj7", "min", "add2", "add11" };
    return common.count(suffix) ? 0.0f : rare.count(suffix) ? -3.0f : -1.5f;
}

// The spelling after the root of a chord ("Bbm7/F" -> "m7")
std::string suffixOf(const std::string &chord)
{
    const std::string main = chord.substr(0, chord.find('/'));
    const size_t root = main.size() > 1 && (main[1] == '#' || main[1] == 'b') ? 2 : 1;
    return main.substr(std::min(root, main.size()));
}

// A trie of the spellings, to score them all against the glyphs at once
struct Trie {
    std::map<std::string, std::unique_ptr<Trie>> next; // by glyph class
    std::string word;                                  // the spelling ending here, if any
    bool terminal = false;
};

// Splits a spelling into glyph classes ("maj7" -> m, a, j, 7; "11" -> 1, 1)
std::vector<std::string> glyphsOfText(const std::string &text)
{
    std::vector<std::string> out;
    for (char c : text) {
        out.push_back(std::string(1, c));
    }
    return out;
}

void insert(Trie &trie, const std::string &word)
{
    Trie *node = &trie;
    for (const std::string &glyph : glyphsOfText(word)) {
        std::unique_ptr<Trie> &child = node->next[glyph];
        if (!child) {
            child = std::make_unique<Trie>();
        }
        node = child.get();
    }
    node->terminal = true;
    node->word = word;
}

// The chords, without their bass; the notes, for a bass ("/G") or alone
const Trie &chordTrie()
{
    static const Trie trie = [] {
        Trie trie;
        for (const char *root : { "A", "B", "C", "D", "E", "F", "G" }) {
            for (const char *accidental : { "", "#", "b" }) {
                for (const std::string &suffix : suffixes()) {
                    insert(trie, std::string(root) + accidental + suffix);
                }
            }
        }
        return trie;
    }();
    return trie;
}

const Trie &noteTrie(bool slash)
{
    auto build = [](const std::string &before) {
        Trie trie;
        for (const char *root : { "A", "B", "C", "D", "E", "F", "G" }) {
            for (const char *accidental : { "", "#", "b" }) {
                insert(trie, before + root + accidental);
            }
        }
        return trie;
    };
    static const Trie notes = build(""), slashed = build("/");
    return slash ? slashed : notes;
}

int classIndex(const std::string &name)
{
    const std::vector<std::string> &list = classes();
    return int(std::find(list.begin(), list.end(), name) - list.begin());
}

// How it's shown: as written, the triangle, slashed circle and small circle
// drawn as such (Δ, ø, °)
std::string displayed(const std::string &spelling)
{
    std::string out = spelling;
    const size_t slash = out.find('/');
    const std::string main = out.substr(0, slash);
    std::string rest = slash == std::string::npos ? "" : out.substr(slash);
    size_t root = 1 + (main.size() > 1 && (main[1] == '#' || main[1] == 'b') ? 1 : 0);
    std::string suffix = main.substr(std::min(root, main.size()));
    // The symbols as written: a triangle, a slashed circle, a small circle
    std::string shown;
    for (char c : suffix) {
        shown += c == '^' ? "\u0394" : c == '%' ? "\u00f8" : c == 'o' ? "\u00b0" : std::string(1, c);
    }
    return main.substr(0, root) + shown + rest;
}

} // namespace

std::vector<std::vector<Stroke>> glyphsOf(const std::vector<Stroke> &strokes)
{
    std::vector<Stroke> sorted;
    for (const Stroke &stroke : strokes) {
        if (!stroke.empty()) {
            sorted.push_back(stroke);
        }
    }
    std::sort(sorted.begin(), sorted.end(), [](const Stroke &a, const Stroke &b) { return boxOf(a).left < boxOf(b).left; });
    std::vector<std::vector<Stroke>> glyphs;
    std::vector<Box> boxes;
    // A margin, so a straight stroke (no width) still overlaps what it touches
    float tallest = 0;
    for (const Stroke &stroke : sorted) {
        tallest = std::max(tallest, boxOf(stroke).height());
    }
    const float margin = std::max(2.0f, 0.04f * tallest);
    for (const Stroke &stroke : sorted) {
        const Box box = boxOf(stroke);
        // Joins the last glyph if they overlap enough across: the strokes of
        // a B, a #, a +, a t, a 4, the dot of an i
        if (!glyphs.empty()) {
            Box &last = boxes.back();
            const float overlap = std::min(last.right, box.right) - std::max(last.left, box.left) + 2 * margin;
            const float narrower = std::min(last.width(), box.width()) + 2 * margin;
            if (overlap > 0.45f * narrower) {
                glyphs.back().push_back(stroke);
                for (const Point &p : stroke) {
                    last.add(p);
                }
                continue;
            }
        }
        glyphs.push_back({ stroke });
        boxes.push_back(box);
    }
    return glyphs;
}

ChordReader::ChordReader(Classifier classifier)
    : m_classify(std::move(classifier))
{
}

std::string ChordReader::decode(const std::vector<std::vector<Stroke>> &glyphs, bool bassOnly) const
{
    const int count = int(glyphs.size());
    if (count == 0) {
        return "";
    }
    // Each glyph, and each pair of neighbours as one (a glyph split in two)
    std::vector<std::vector<float>> single(count), pair(count);
    std::vector<float> heights(count);
    for (int i = 0; i < count; i++) {
        single[i] = m_classify(glyphs[i]);
        heights[i] = boxOf(glyphs[i]).height();
        if (i + 1 < count) {
            std::vector<Stroke> both = glyphs[i];
            both.insert(both.end(), glyphs[i + 1].begin(), glyphs[i + 1].end());
            pair[i] = m_classify(both);
        }
    }
    // Small letters are small: against the root's height
    const float rootHeight = std::max(1.0f, heights[0]);
    // Glyphs alike once scaled to the same size count as one for the
    // classifier: an m is a small M; l, 1 and i are strokes. Their size, and
    // the spelling, tell them apart.
    auto alike = [](const std::string &glyph) -> std::vector<std::string> {
        if (glyph == "m" || glyph == "M") {
            return { "m", "M" };
        }
        if (glyph == "l" || glyph == "1" || glyph == "i") {
            return { "l", "1", "i" };
        }
        return { glyph };
    };
    auto score = [&](int i, int length, const std::string &glyph) {
        const std::vector<float> &probabilities = length == 1 ? single[i] : pair[i];
        float sum = 0;
        for (const std::string &other : alike(glyph)) {
            sum += std::exp(probabilities[classIndex(other)]);
        }
        float value = std::log(std::max(sum, 1e-12f)) + (length == 2 ? -3.0f : 0.0f);
        const float relative = (length == 1 ? heights[i] : std::max(heights[i], heights[i + 1])) / rootHeight;
        if (glyph == "M") {
            value -= relative < 0.75f ? 3.0f : 0.0f;
        } else if (glyph == "m" || glyph == "o") {
            value -= relative > 0.85f ? 3.0f : 0.0f;
        }
        // A degree sign is small, a slashed circle as tall as the letters
        if (glyph == "%" && relative < 0.6f) {
            value -= 3;
        } else if (glyph == "o" && relative < 0.6f) {
            value += 1;
        }
        return value;
    };
    const float none = -std::numeric_limits<float>::infinity();
    std::string best;
    float bestScore = none;
    // Walks the spellings, keeping for each node the best score having read
    // each number of glyphs; after a whole chord, a slash and a bass may
    // follow
    auto walk = [&](auto &self, const Trie &node, const std::vector<float> &read, const std::string &before, bool inBass) -> void {
        if (node.terminal) {
            const float total = read[count] + (bassOnly ? 0.0f : usual(suffixOf(before + node.word)));
            if (total > bestScore) {
                bestScore = total;
                best = before + node.word;
            }
            if (!inBass && !bassOnly) {
                self(self, noteTrie(true), read, before + node.word, true);
            }
        }
        if (*std::max_element(read.begin(), read.end()) <= bestScore) {
            return; // can't do better
        }
        for (const auto &[glyph, child] : node.next) {
            std::vector<float> next(count + 1, none);
            for (int j = 1; j <= count; j++) {
                if (read[j - 1] > none) {
                    next[j] = std::max(next[j], read[j - 1] + score(j - 1, 1, glyph));
                }
                if (j >= 2 && read[j - 2] > none) {
                    next[j] = std::max(next[j], read[j - 2] + score(j - 2, 2, glyph));
                }
            }
            if (*std::max_element(next.begin(), next.end()) > none) {
                self(self, *child, next, before, inBass);
            }
        }
    };
    std::vector<float> start(count + 1, none);
    start[0] = 0;
    walk(walk, bassOnly ? noteTrie(false) : chordTrie(), start, "", bassOnly);
    return displayed(best);
}

std::string ChordReader::readChord(const std::vector<Stroke> &strokes) const
{
    if (strokes.empty()) {
        return "";
    }
    // A bass under the chord, with a line between: a long flat stroke with
    // ink above and below
    const Box all = boxOf(strokes);
    for (size_t i = 0; i < strokes.size(); i++) {
        const Box line = boxOf(strokes[i]);
        if (line.width() < 0.5f * all.width() || line.height() > 0.25f * line.width()) {
            continue;
        }
        std::vector<Stroke> above, below;
        for (size_t j = 0; j < strokes.size(); j++) {
            if (j != i) {
                (boxOf(strokes[j]).centerY() < line.centerY() ? above : below).push_back(strokes[j]);
            }
        }
        if (!above.empty() && !below.empty()) {
            const std::string chord = decode(glyphsOf(above), false);
            const std::string bass = decode(glyphsOf(below), true);
            if (!chord.empty() && !bass.empty()) {
                return chord.substr(0, chord.find('/')) + "/" + bass;
            }
        }
    }
    return decode(glyphsOf(strokes), false);
}

std::vector<std::string> ChordReader::read(const std::vector<Stroke> &strokes, float boxWidth, float boxHeight) const
{
    std::vector<Stroke> ink;
    for (const Stroke &stroke : strokes) {
        if (!stroke.empty()) {
            ink.push_back(stroke);
        }
    }
    if (ink.empty()) {
        return {};
    }
    // A diagonal across the box splits it: a chord on each side
    const float diagonal = std::hypot(boxWidth, boxHeight);
    for (size_t i = 0; i < ink.size(); i++) {
        const Point a = ink[i].front(), b = ink[i].back();
        const float length = std::hypot(b.x - a.x, b.y - a.y);
        const bool rising = (b.x - a.x) * (b.y - a.y) < 0; // bottom left to top right
        if (length > 0.6f * diagonal && rising && std::abs(b.x - a.x) > 0.4f * boxWidth) {
            std::vector<Stroke> first, second;
            for (size_t j = 0; j < ink.size(); j++) {
                if (j == i) {
                    continue;
                }
                const Box box = boxOf(ink[j]);
                // Which side of the line its middle is on
                const float side = (b.x - a.x) * (box.centerY() - a.y) - (b.y - a.y) * (box.centerX() - a.x);
                ((side < 0) == (b.x > a.x) ? first : second).push_back(ink[j]);
            }
            std::vector<std::string> chords;
            for (const std::vector<Stroke> *half : { &first, &second }) {
                const std::string chord = readChord(*half);
                if (!chord.empty()) {
                    chords.push_back(chord);
                }
            }
            return chords;
        }
    }
    // Tall vertical strokes separate chords one after the other
    std::vector<float> heights;
    for (const Stroke &stroke : ink) {
        heights.push_back(boxOf(stroke).height());
    }
    std::vector<float> sortedHeights = heights;
    std::sort(sortedHeights.begin(), sortedHeights.end());
    const float typical = sortedHeights[sortedHeights.size() / 2];
    std::vector<float> separators;
    std::vector<Stroke> rest;
    for (size_t i = 0; i < ink.size(); i++) {
        const Box box = boxOf(ink[i]);
        if (box.height() > 0.55f * boxHeight && box.height() > 1.3f * typical && box.width() < 0.25f * box.height()) {
            separators.push_back(box.centerX());
        } else {
            rest.push_back(ink[i]);
        }
    }
    std::sort(separators.begin(), separators.end());
    std::vector<std::vector<Stroke>> parts(separators.size() + 1);
    for (const Stroke &stroke : rest) {
        const float x = boxOf(stroke).centerX();
        parts[std::upper_bound(separators.begin(), separators.end(), x) - separators.begin()].push_back(stroke);
    }
    std::vector<std::string> chords;
    for (const std::vector<Stroke> &part : parts) {
        const std::string chord = readChord(part);
        if (!chord.empty()) {
            chords.push_back(chord);
        }
    }
    return chords;
}

int readFret(const std::vector<Stroke> &strokes, const std::function<std::vector<float>(const std::vector<Stroke> &)> &digits, int highest)
{
    const std::vector<std::vector<Stroke>> glyphs = glyphsOf(strokes);
    if (glyphs.empty() || glyphs.size() > 2) {
        return -1;
    }
    std::vector<std::vector<float>> scores;
    for (const std::vector<Stroke> &glyph : glyphs) {
        scores.push_back(digits(glyph));
        if (scores.back().size() < 10) {
            return -1;
        }
    }
    // The likeliest number of that many digits up to the highest fret
    int best = -1;
    float bestScore = -1e30f;
    for (int fret = 0; fret <= highest; fret++) {
        if ((fret >= 10) != (glyphs.size() == 2)) {
            continue;
        }
        const float score = glyphs.size() == 2 ? scores[0][fret / 10] + scores[1][fret % 10] : scores[0][fret];
        if (score > bestScore) {
            bestScore = score;
            best = fret;
        }
    }
    return best;
}

} // namespace handwriting
