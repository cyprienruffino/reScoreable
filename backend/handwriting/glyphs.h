// Handwritten glyph classification for chord symbols. The images are prepared
// the same way for training (tools/prepare_glyphs.cpp) and recognition: like
// MNIST, the ink's bounding box scaled to fit 20x20, centered in 28x28. The
// network (trained by tools/train_glyphs.py) is small enough to run here:
//   conv 3x3, 32 → relu → max pool 2 → conv 3x3, 64 → relu → max pool 2
//   → fully connected 128 → relu → fully connected, one output per class
#pragma once

#include "chordreader.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace glyphs {

constexpr int SIZE = 28;
using Image = std::vector<unsigned char>; // SIZE x SIZE, row by row, ink bright; empty if none

// Turns a grayscale image with bright ink on black into the network's input,
// keeping the ink's shape
inline Image normalize(const std::vector<float> &ink, int width, int height)
{
    int left = width, top = height, right = -1, bottom = -1;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            if (ink[y * width + x] > 0.25f) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    }
    if (right < 0) {
        return {};
    }
    const float boxWidth = right - left + 1;
    const float boxHeight = bottom - top + 1;
    const float scale = 20.0f / std::max(boxWidth, boxHeight);
    const float offsetX = 14 - boxWidth * scale / 2;
    const float offsetY = 14 - boxHeight * scale / 2;
    auto sample = [&](float x, float y) {
        const int ix = int(std::floor(x));
        const int iy = int(std::floor(y));
        if (ix < 0 || iy < 0 || ix >= width || iy >= height) {
            return 0.0f;
        }
        return ink[iy * width + ix];
    };
    // Averages 4x4 samples per pixel, for down- and upscaling alike
    Image image(SIZE * SIZE);
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            float sum = 0;
            for (int sy = 0; sy < 4; sy++) {
                for (int sx = 0; sx < 4; sx++) {
                    const float ox = x + (sx + 0.5f) / 4;
                    const float oy = y + (sy + 0.5f) / 4;
                    sum += sample(left + (ox - offsetX) / scale, top + (oy - offsetY) / scale);
                }
            }
            image[y * SIZE + x] = (unsigned char)std::clamp(sum / 16 * 255.0f, 0.0f, 255.0f);
        }
    }
    return image;
}

// Draws strokes as antialiased ink, about as thick against the glyph as
// EMNIST's, and prepares it
inline Image render(const std::vector<handwriting::Stroke> &strokes)
{
    float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
    for (const handwriting::Stroke &stroke : strokes) {
        for (const handwriting::Point &p : stroke) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            top = std::min(top, p.y);
            bottom = std::max(bottom, p.y);
        }
    }
    if (right < left) {
        return {};
    }
    const float extent = std::max({ right - left, bottom - top, 1.0f });
    const int size = 64;
    const float margin = 6, scale = (size - 2 * margin) / extent;
    const float radius = std::max(1.5f, (size - 2 * margin) * 0.045f);
    std::vector<float> ink(size * size, 0.0f);
    auto stamp = [&](float cx, float cy) {
        const int x0 = std::max(0, int(std::floor(cx - radius - 1)));
        const int x1 = std::min(size - 1, int(std::ceil(cx + radius + 1)));
        const int y0 = std::max(0, int(std::floor(cy - radius - 1)));
        const int y1 = std::min(size - 1, int(std::ceil(cy + radius + 1)));
        for (int y = y0; y <= y1; y++) {
            for (int x = x0; x <= x1; x++) {
                const float distance = std::hypot(x + 0.5f - cx, y + 0.5f - cy);
                ink[y * size + x] = std::max(ink[y * size + x], std::clamp(radius + 0.5f - distance, 0.0f, 1.0f));
            }
        }
    };
    // Centred in the square, keeping its shape
    const float ox = margin + (extent - (right - left)) * scale / 2 - left * scale;
    const float oy = margin + (extent - (bottom - top)) * scale / 2 - top * scale;
    for (const handwriting::Stroke &stroke : strokes) {
        for (size_t i = 0; i < stroke.size(); i++) {
            const handwriting::Point &b = stroke[i];
            const handwriting::Point &a = i > 0 ? stroke[i - 1] : b;
            const float ax = ox + a.x * scale, ay = oy + a.y * scale, bx = ox + b.x * scale, by = oy + b.y * scale;
            const int steps = std::max(1, int(std::ceil(std::hypot(bx - ax, by - ay) * 2)));
            for (int s = 0; s <= steps; s++) {
                const float t = float(s) / steps;
                stamp(ax + (bx - ax) * t, ay + (by - ay) * t);
            }
        }
    }
    return normalize(ink, size, size);
}

// The network, read from tools/train_glyphs.py's file: "GLYPHNET1", then
// each layer's weights and biases as 32-bit floats, PyTorch's order
class Net {
public:
    bool load(const std::string &path)
    {
        std::ifstream in(path, std::ios::binary);
        char magic[9];
        if (!in.read(magic, 9) || std::string(magic, 9) != "GLYPHNET1") {
            return false;
        }
        auto read = [&](std::vector<float> &values, size_t count) {
            values.resize(count);
            return bool(in.read(reinterpret_cast<char *>(values.data()), std::streamsize(count * sizeof(float))));
        };
        uint32_t classes = 0;
        in.read(reinterpret_cast<char *>(&classes), 4);
        m_classes = int(classes);
        return in && read(m_conv1, C1 * 9) && read(m_bias1, C1) && read(m_conv2, C2 * C1 * 9) && read(m_bias2, C2)
            && read(m_fc1, F1 * C2 * 49) && read(m_biasF1, F1) && read(m_fc2, size_t(m_classes) * F1) && read(m_biasF2, m_classes);
    }

    bool loaded() const { return m_classes > 0; }
    int classes() const { return m_classes; }

    // Log-probabilities of each class
    std::vector<float> classify(const Image &image) const
    {
        std::vector<float> input(SIZE * SIZE);
        for (int i = 0; i < SIZE * SIZE; i++) {
            input[i] = image[i] / 255.0f;
        }
        const std::vector<float> a = pool(conv(input, 1, SIZE, m_conv1, m_bias1, C1), C1, SIZE);           // 32 x 14 x 14
        const std::vector<float> b = pool(conv(a, C1, SIZE / 2, m_conv2, m_bias2, C2), C2, SIZE / 2);      // 64 x 7 x 7
        std::vector<float> hidden(F1);
        for (int o = 0; o < F1; o++) {
            float sum = m_biasF1[o];
            const float *w = &m_fc1[size_t(o) * b.size()];
            for (size_t i = 0; i < b.size(); i++) {
                sum += w[i] * b[i];
            }
            hidden[o] = std::max(0.0f, sum);
        }
        std::vector<float> out(m_classes);
        float top = -1e30f;
        for (int o = 0; o < m_classes; o++) {
            float sum = m_biasF2[o];
            for (int i = 0; i < F1; i++) {
                sum += m_fc2[size_t(o) * F1 + i] * hidden[i];
            }
            out[o] = sum;
            top = std::max(top, sum);
        }
        float total = 0;
        for (float value : out) {
            total += std::exp(value - top);
        }
        for (float &value : out) {
            value = value - top - std::log(total);
        }
        return out;
    }

private:
    static constexpr int C1 = 32, C2 = 64, F1 = 128;

    // 3x3, padded, with relu
    static std::vector<float> conv(const std::vector<float> &in, int channels, int size, const std::vector<float> &weights,
        const std::vector<float> &bias, int filters)
    {
        std::vector<float> out(size_t(filters) * size * size);
        for (int f = 0; f < filters; f++) {
            for (int y = 0; y < size; y++) {
                for (int x = 0; x < size; x++) {
                    float sum = bias[f];
                    for (int c = 0; c < channels; c++) {
                        const float *w = &weights[(size_t(f) * channels + c) * 9];
                        const float *plane = &in[size_t(c) * size * size];
                        for (int ky = -1; ky <= 1; ky++) {
                            const int yy = y + ky;
                            if (yy < 0 || yy >= size) {
                                continue;
                            }
                            for (int kx = -1; kx <= 1; kx++) {
                                const int xx = x + kx;
                                if (xx >= 0 && xx < size) {
                                    sum += w[(ky + 1) * 3 + kx + 1] * plane[yy * size + xx];
                                }
                            }
                        }
                    }
                    out[(size_t(f) * size + y) * size + x] = std::max(0.0f, sum);
                }
            }
        }
        return out;
    }

    static std::vector<float> pool(const std::vector<float> &in, int channels, int size)
    {
        const int half = size / 2;
        std::vector<float> out(size_t(channels) * half * half);
        for (int c = 0; c < channels; c++) {
            for (int y = 0; y < half; y++) {
                for (int x = 0; x < half; x++) {
                    const float *p = &in[(size_t(c) * size + y * 2) * size + x * 2];
                    out[(size_t(c) * half + y) * half + x] = std::max({ p[0], p[1], p[size], p[size + 1] });
                }
            }
        }
        return out;
    }

    int m_classes = 0;
    std::vector<float> m_conv1, m_bias1, m_conv2, m_bias2, m_fc1, m_biasF1, m_fc2, m_biasF2;
};

} // namespace glyphs
