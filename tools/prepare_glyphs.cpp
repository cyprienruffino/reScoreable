// Prepares the glyphs tools/train_glyphs.py trains the chord symbols' glyph
// recognizer on: EMNIST's handwritten letters and digits, and generated #,
// +, / and - glyphs, prepared as the app prepares pen strokes.
//
// Download EMNIST (https://www.nist.gov/itl/products-and-services/emnist-dataset,
// the "gzip" archive), and gunzip its four emnist-byclass files into a
// directory, then:
//     build-pc/prepare_glyphs [--digits] <emnist directory> <output prefix> [glyphs per class]
// writes <output prefix>-train.bin and -test.bin. With --digits, only the
// digits 0 to 9, for the tablature's frets.
#include "handwriting/glyphs.h"

#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <tuple>

namespace {

bool digitsOnly = false;

std::vector<unsigned char> readFile(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Can't read " + path);
    }
    return std::vector<unsigned char>(std::istreambuf_iterator<char>(in), {});
}

uint32_t bigEndian(const std::vector<unsigned char> &data, size_t at)
{
    return uint32_t(data[at]) << 24 | uint32_t(data[at + 1]) << 16 | uint32_t(data[at + 2]) << 8 | data[at + 3];
}

// EMNIST's byclass labels: 0-9, A-Z, a-z
std::string emnistName(unsigned label)
{
    if (label < 10) {
        return std::string(1, char('0' + label));
    }
    if (label < 36) {
        return std::string(1, char('A' + label - 10));
    }
    return std::string(1, char('a' + label - 36));
}

// The class an EMNIST glyph trains, or -1: capitals and small letters that
// look alike (O and o, S and s…) count as the small one where only it is used
int classOf(const std::string &name)
{
    static const std::map<std::string, std::string> alike = { { "O", "o" }, { "0", "o" }, { "S", "s" }, { "U", "u" } };
    const auto found = alike.find(name);
    const std::string glyph = found != alike.end() ? found->second : name;
    const std::vector<std::string> &classes = handwriting::classes();
    const auto at = std::find(classes.begin(), classes.end(), glyph);
    return at == classes.end() ? -1 : int(at - classes.begin());
}

void loadEmnist(const std::string &dir, const std::string &part, size_t perClass, std::vector<glyphs::Image> *images,
    std::vector<unsigned long> *labels)
{
    const std::vector<unsigned char> pixels = readFile(dir + "/emnist-byclass-" + part + "-images-idx3-ubyte");
    const std::vector<unsigned char> names = readFile(dir + "/emnist-byclass-" + part + "-labels-idx1-ubyte");
    const uint32_t count = bigEndian(names, 4);
    std::map<int, size_t> taken;
    for (uint32_t i = 0; i < count; i++) {
        const int label = digitsOnly ? (names[8 + i] < 10 ? int(names[8 + i]) : -1) : classOf(emnistName(names[8 + i]));
        if (label < 0 || taken[label] >= perClass) {
            continue;
        }
        // EMNIST's images are transposed
        std::vector<float> ink(28 * 28);
        for (int y = 0; y < 28; y++) {
            for (int x = 0; x < 28; x++) {
                ink[y * 28 + x] = pixels[16 + size_t(i) * 784 + x * 28 + y] / 255.0f;
            }
        }
        glyphs::Image image = glyphs::normalize(ink, 28, 28);
        if (image.empty()) {
            continue;
        }
        images->push_back(image);
        labels->push_back(label);
        taken[label]++;
    }
}

// Glyphs EMNIST hasn't: drawn with a shaky hand
void generate(size_t perClass, unsigned seed, std::vector<glyphs::Image> *images, std::vector<unsigned long> *labels)
{
    std::mt19937 random(seed);
    std::normal_distribution<float> jitter(0, 0.04f);
    std::uniform_real_distribution<float> uniform(-1, 1);
    auto line = [&](float x1, float y1, float x2, float y2) {
        handwriting::Stroke stroke;
        const float bend = jitter(random) * 2;
        for (int i = 0; i <= 12; i++) {
            const float t = i / 12.0f;
            const float curve = bend * std::sin(t * 3.14159f);
            stroke.push_back({ x1 + (x2 - x1) * t - (y2 - y1) * curve + jitter(random) * 0.3f,
                y1 + (y2 - y1) * t + (x2 - x1) * curve + jitter(random) * 0.3f });
        }
        return stroke;
    };
    // Upright strokes, as l (or 1, or i without its dot: alike to the reader)
    for (size_t n = 0; n < perClass / 2; n++) {
        std::vector<handwriting::Stroke> strokes { line(0.5f + 0.08f * uniform(random), 0, 0.5f + 0.08f * uniform(random), 1) };
        glyphs::Image image = glyphs::render(strokes);
        if (!image.empty()) {
            images->push_back(image);
            labels->push_back(classOf("l"));
        }
    }
    // Circles, as o (a degree sign, or diminished): without a slash, unlike ø
    for (size_t n = 0; n < perClass / 2; n++) {
        handwriting::Stroke circle;
        const float wide = 0.3f + 0.08f * uniform(random), start = 3.14f * uniform(random);
        for (int i = 0; i <= 24; i++) {
            const float a = start + i / 24.0f * 6.4f;
            circle.push_back({ 0.5f + wide * std::cos(a) + jitter(random) * 0.3f, 0.5f + 0.35f * std::sin(a) + jitter(random) * 0.3f });
        }
        glyphs::Image image = glyphs::render({ circle });
        if (!image.empty()) {
            images->push_back(image);
            labels->push_back(classOf("o"));
        }
    }
    for (const char *name : { "#", "+", "/", "-", "^", "%" }) {
        const int label = classOf(name);
        for (size_t n = 0; n < perClass; n++) {
            std::vector<handwriting::Stroke> strokes;
            const float slant = 0.25f * uniform(random), j = 0.08f;
            auto shaky = [&](float x1, float y1, float x2, float y2) {
                strokes.push_back(line(x1 + j * uniform(random) + slant * (1 - y1), y1 + j * uniform(random),
                    x2 + j * uniform(random) + slant * (1 - y2), y2 + j * uniform(random)));
            };
            const std::string glyph = name;
            if (glyph == "#") {
                const float gap = 0.3f + 0.15f * uniform(random);
                shaky(0.5f - gap / 2, 0, 0.45f - gap / 2, 1);
                shaky(0.5f + gap / 2, 0, 0.45f + gap / 2, 1);
                shaky(0.1f, 0.35f, 0.9f, 0.3f);
                shaky(0.1f, 0.7f, 0.9f, 0.65f);
            } else if (glyph == "+") {
                shaky(0.5f, 0, 0.5f, 1);
                shaky(0, 0.5f, 1, 0.5f);
            } else if (glyph == "/") {
                // Clearly slanted: upright strokes are l, 1 or i
                const float lean = 0.55f + 0.25f * uniform(random);
                shaky(0.5f - lean / 2, 1, 0.5f + lean / 2, 0);
            } else if (glyph == "^") {
                // A triangle, in one stroke or three
                const float top = 0.5f + 0.15f * uniform(random);
                if (uniform(random) > 0) {
                    handwriting::Stroke tri;
                    for (const auto &[x1, y1, x2, y2] : { std::tuple { 0.0f, 1.0f, top, 0.0f }, { top, 0.0f, 1.0f, 1.0f }, { 1.0f, 1.0f, 0.0f, 1.0f } }) {
                        const handwriting::Stroke side = line(x1 + j * uniform(random), y1 + j * uniform(random), x2 + j * uniform(random), y2 + j * uniform(random));
                        tri.insert(tri.end(), side.begin(), side.end());
                    }
                    strokes.push_back(tri);
                } else {
                    shaky(0, 1, top, 0);
                    shaky(top, 0, 1, 1);
                    shaky(1, 1, 0, 1);
                }
            } else if (glyph == "%") {
                // A circle with a slash through it
                handwriting::Stroke circle;
                const float wobble = 0.05f * uniform(random);
                for (int i = 0; i <= 24; i++) {
                    const float a = i / 24.0f * 6.4f;
                    circle.push_back({ 0.5f + (0.35f + wobble) * std::cos(a) + jitter(random) * 0.3f, 0.5f + 0.35f * std::sin(a) + jitter(random) * 0.3f });
                }
                strokes.push_back(circle);
                shaky(0.05f, 0.95f, 0.95f, 0.05f);
            } else {
                shaky(0, 0.5f, 1, 0.5f + 0.05f * uniform(random));
            }
            glyphs::Image image = glyphs::render(strokes);
            if (!image.empty()) {
                images->push_back(image);
                labels->push_back(label);
            }
        }
    }
}

// Writes glyphs for tools/train_glyphs.py: "GLYPHSET1", their count, then
// each one's class and its 28x28 image
void save(const std::string &path, const std::vector<glyphs::Image> &images, const std::vector<unsigned long> &labels)
{
    std::ofstream out(path, std::ios::binary);
    out.write("GLYPHSET1", 9);
    const uint32_t count = uint32_t(images.size());
    out.write(reinterpret_cast<const char *>(&count), 4);
    for (size_t i = 0; i < images.size(); i++) {
        const unsigned char label = (unsigned char)labels[i];
        out.write(reinterpret_cast<const char *>(&label), 1);
        out.write(reinterpret_cast<const char *>(images[i].data()), std::streamsize(images[i].size()));
    }
    if (!out) {
        throw std::runtime_error("Can't write " + path);
    }
}

} // namespace

int main(int argc, char *argv[]) try
{
    if (argc > 1 && std::string(argv[1]) == "--digits") {
        digitsOnly = true;
        argv++;
        argc--;
    }
    if (argc < 3 || argc > 4) {
        std::cerr << "Usage: " << argv[0] << " [--digits] <emnist directory> <output prefix> [glyphs per class]" << std::endl;
        return 1;
    }
    std::vector<glyphs::Image> trainImages, testImages;
    std::vector<unsigned long> trainLabels, testLabels;
    const size_t perClass = argc > 3 ? std::stoul(argv[3]) : 8000;
    loadEmnist(argv[1], "train", perClass, &trainImages, &trainLabels);
    loadEmnist(argv[1], "test", 500, &testImages, &testLabels);
    if (!digitsOnly) {
        generate(perClass, 1, &trainImages, &trainLabels);
        generate(500, 2, &testImages, &testLabels);
    }
    save(std::string(argv[2]) + "-train.bin", trainImages, trainLabels);
    save(std::string(argv[2]) + "-test.bin", testImages, testLabels);
    std::cout << trainImages.size() << " training and " << testImages.size() << " test glyphs" << std::endl;
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
