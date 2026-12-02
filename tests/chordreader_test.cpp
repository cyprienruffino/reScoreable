// Checks the chord reader's layout and spelling with a stand-in classifier:
// glyphs are small boxes, each "seen" as the class written for it.
#include "handwriting/chordreader.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

using namespace handwriting;

static int failures = 0;

static void check(const std::vector<std::string> &got, const std::vector<std::string> &expected, const char *what)
{
    if (got != expected) {
        std::string text;
        for (const std::string &chord : got) {
            text += "[" + chord + "]";
        }
        std::printf("FAIL: %s: got %s\n", what, text.c_str());
        failures++;
    }
}

// What the stand-in classifier sees, by the glyph's left edge: its likely
// classes and their probabilities
static std::map<int, std::map<std::string, float>> seen;

static std::vector<float> classify(const std::vector<Stroke> &strokes)
{
    float left = 1e9;
    for (const Stroke &stroke : strokes) {
        for (const Point &p : stroke) {
            left = std::min(left, p.x);
        }
    }
    const std::map<std::string, float> &likely = seen[int(std::lround(left))];
    std::vector<float> out;
    float rest = 1;
    for (const auto &[name, p] : likely) {
        rest -= p;
    }
    for (const std::string &name : classes()) {
        const auto found = likely.find(name);
        out.push_back(std::log(found != likely.end() ? found->second : std::max(0.001f, rest) / classes().size()));
    }
    return out;
}

// Writes glyphs from x, on a line at y: each a box, small letters smaller
static void write(std::vector<Stroke> *strokes, float x, float y, const std::vector<std::map<std::string, float>> &glyphs)
{
    for (const auto &likely : glyphs) {
        const std::string top = std::max_element(likely.begin(), likely.end(), [](auto &a, auto &b) { return a.second < b.second; })->first;
        const bool small = top.size() == 1 && std::islower((unsigned char)top[0]) && top != "b" && top != "d" && top != "l" && top != "t";
        const float h = small ? 16 : 26, w = 16;
        strokes->push_back({ { x, y - h }, { x + w, y - h }, { x + w, y }, { x, y } });
        seen[int(std::lround(x))] = likely;
        x += 24;
    }
}

static std::vector<std::map<std::string, float>> sure(const std::string &text)
{
    std::vector<std::map<std::string, float>> out;
    for (char c : text) {
        out.push_back({ { std::string(1, c), 0.9f } });
    }
    return out;
}

int main()
{
    ChordReader reader(classify);
    const float W = 230, H = 140;
    {
        std::vector<Stroke> strokes;
        write(&strokes, 20, 80, sure("Cm7"));
        check(reader.read(strokes, W, H), { "Cm7" }, "a chord");
    }
    {
        seen.clear();
        std::vector<Stroke> strokes;
        // C, then a glyph that looks more like a u than an m, then 7
        write(&strokes, 20, 80, { { { "C", 0.9f } }, { { "u", 0.5f }, { "m", 0.3f } }, { { "7", 0.9f } } });
        check(reader.read(strokes, W, H), { "Cm7" }, "a misread glyph, set right by the spelling");
    }
    {
        seen.clear();
        std::vector<Stroke> strokes;
        write(&strokes, 10, 80, sure("F#m7b5"));
        check(reader.read(strokes, W, H), { "F#m7b5" }, "a long chord");
    }
    {
        seen.clear();
        std::vector<Stroke> strokes;
        write(&strokes, 10, 80, sure("C/G"));
        check(reader.read(strokes, W, H), { "C/G" }, "a slash chord");
    }
    {
        seen.clear();
        std::vector<Stroke> strokes;
        write(&strokes, 20, 80, sure("C"));
        strokes.push_back({ { 110, 10 }, { 111, 130 } }); // |
        write(&strokes, 140, 80, sure("G7"));
        check(reader.read(strokes, W, H), { "C", "G7" }, "two chords with a bar between");
    }
    {
        seen.clear();
        std::vector<Stroke> strokes;
        strokes.push_back({ { 5, 135 }, { 225, 5 } }); // the diagonal
        write(&strokes, 20, 45, sure("Am"));
        write(&strokes, 140, 125, sure("D7"));
        check(reader.read(strokes, W, H), { "Am", "D7" }, "a chord in each half of the diagonal");
    }
    {
        seen.clear();
        std::vector<Stroke> strokes;
        write(&strokes, 60, 50, sure("C"));
        strokes.push_back({ { 50, 65 }, { 100, 66 } }); // the line
        write(&strokes, 64, 110, sure("G"));
        check(reader.read(strokes, W, H), { "C/G" }, "a bass under the chord");
    }
    {
        seen.clear();
        std::vector<Stroke> strokes;
        write(&strokes, 20, 80, sure("C-7"));
        check(reader.read(strokes, W, H), { "C-7" }, "a minus for minor, as written");
    }
    {
        seen.clear();
        std::vector<Stroke> strokes;
        write(&strokes, 20, 80, sure("Bbmaj7"));
        check(reader.read(strokes, W, H), { "Bbmaj7" }, "a flat and maj7");
    }
    check(reader.read({}, W, H), {}, "an empty box");
    // Frets: digits, read as the likeliest fret there is
    {
        auto digits = [](const std::vector<Stroke> &glyph) {
            const std::vector<float> all = classify(glyph);
            std::vector<float> out;
            for (int d = 0; d < 10; d++) {
                // The chord glyphs have no 0 or 8: those are unlikely here
                const auto at = std::find(classes().begin(), classes().end(), std::to_string(d));
                out.push_back(at != classes().end() ? all[at - classes().begin()] : std::log(0.001f));
            }
            return out;
        };
        auto fret = [&](const std::vector<std::map<std::string, float>> &glyphs) {
            seen.clear();
            std::vector<Stroke> strokes;
            write(&strokes, 20, 80, glyphs);
            return readFret(strokes, digits, 24);
        };
        auto expect = [](int got, int expected, const char *what) {
            if (got != expected) {
                std::printf("FAIL: %s: got %d\n", what, got);
                failures++;
            }
        };
        expect(fret(sure("7")), 7, "a fret");
        expect(fret(sure("12")), 12, "two digits");
        expect(fret({ { { "5", 0.6f }, { "2", 0.3f } }, { { "3", 0.9f } } }), 23, "no fret 53: the likeliest up to 24");
        expect(fret(sure("123")), -1, "three digits are no fret");
    }
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
