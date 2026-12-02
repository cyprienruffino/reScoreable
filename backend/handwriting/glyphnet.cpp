#include "glyphnet.h"
#include "glyphs.h"

#include <iostream>

struct GlyphNet::Network {
    glyphs::Net net;
};

GlyphNet::GlyphNet() = default;
GlyphNet::~GlyphNet() = default;

bool GlyphNet::load(const std::string &path, int classes)
{
    auto network = std::make_unique<Network>();
    if (!network->net.load(path) || network->net.classes() != classes) {
        std::cerr << "Couldn't load " << path << std::endl;
        return false;
    }
    m_net = std::move(network);
    return true;
}

std::vector<float> GlyphNet::classify(const std::vector<handwriting::Stroke> &strokes)
{
    const glyphs::Image image = glyphs::render(strokes);
    if (!m_net || image.empty()) {
        return std::vector<float>(m_net ? size_t(m_net->net.classes()) : handwriting::classes().size(), -10.0f);
    }
    return m_net->net.classify(image);
}
