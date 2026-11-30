#include "engraver.h"

#include "toolkit.h"

#include <QPainter>
#include <QPdfWriter>
#include <QSvgRenderer>

#include <regex>
#include <sstream>

#include "pugixml.hpp"

namespace {

// Element classes reported to the frontend
const std::regex elementPattern(R"re(<g id="([^"]+)" class="(note|rest|chord|measure|staff|clef|keySig|meterSig|dir|dynam|harm|verse|syl)[ "])re");

// The first value of an attribute among a node and its descendants
std::string findAttribute(pugi::xml_node node, const char *name)
{
    if (const auto attribute = node.attribute(name)) {
        return attribute.value();
    }
    for (pugi::xml_node child : node.children()) {
        if (std::string value = findAttribute(child, name); !value.empty()) {
            return value;
        }
    }
    return {};
}

// The text of a node, without <title> descriptions
void collectText(pugi::xml_node node, std::string *text)
{
    for (pugi::xml_node child : node.children()) {
        if (child.type() == pugi::node_pcdata) {
            *text += child.value();
        } else if (std::string_view(child.name()) != "title") {
            collectText(child, text);
        }
    }
}

// Adapts Verovio's SVG to Qt's SVG renderer (SVG Tiny), which doesn't handle:
// - nested <svg> elements: Verovio wraps the page in one scaling its units
//   down by 10, which becomes a group
// - nested <tspan>s: each <text> becomes a single run, with the position of
//   its first one and the size of its innermost
// - currentColor
std::string flattenSvg(const std::string &svg)
{
    pugi::xml_document document;
    if (!document.load_buffer(svg.data(), svg.size())) {
        return svg;
    }
    pugi::xml_node root = document.child("svg");
    if (pugi::xml_node inner = root.find_child_by_attribute("svg", "class", "definition-scale")) {
        inner.set_name("g");
        inner.remove_attribute("viewBox");
        inner.append_attribute("transform") = "scale(0.1)";
    }
    std::vector<pugi::xml_node> texts;
    for (const pugi::xpath_node &found : document.select_nodes("//text")) {
        texts.push_back(found.node());
    }
    for (pugi::xml_node text : texts) {
        std::string content;
        collectText(text, &content);
        const std::string x = findAttribute(text, "x");
        const std::string y = findAttribute(text, "y");
        const std::string anchor = findAttribute(text, "text-anchor");
        std::string size;
        for (const pugi::xpath_node &sized : text.select_nodes(".//*[@font-size]")) {
            size = sized.node().attribute("font-size").value();
        }
        const std::string style = findAttribute(text, "font-style");
        const std::string weight = findAttribute(text, "font-weight");
        while (pugi::xml_node child = text.first_child()) {
            text.remove_child(child);
        }
        for (const char *name : { "x", "y", "text-anchor", "font-size", "font-style", "font-weight" }) {
            text.remove_attribute(name);
        }
        auto set = [&](const char *name, const std::string &value) {
            if (!value.empty()) {
                text.append_attribute(name) = value.c_str();
            }
        };
        set("x", x);
        set("y", y);
        set("text-anchor", anchor);
        set("font-size", size);
        set("font-style", style);
        set("font-weight", weight);
        text.append_child(pugi::node_pcdata).set_value(content.c_str());
    }
    std::ostringstream out;
    document.save(out, "", pugi::format_raw);
    std::string result = out.str();
    for (std::size_t at = result.find("currentColor"); at != std::string::npos; at = result.find("currentColor", at)) {
        result.replace(at, 12, "black");
    }
    return result;
}

} // namespace

Engraver::Engraver(const std::string &resourcePath)
    : m_toolkit(std::make_unique<vrv::Toolkit>(false))
{
    m_toolkit->SetResourcePath(resourcePath);
    applyOptions(m_width, m_height, 100);
}

Engraver::~Engraver() = default;

void Engraver::applyOptions(int width, int height, int scale)
{
    m_toolkit->SetOptions(R"({
        "pageWidth": )" + std::to_string(width) + R"(,
        "pageHeight": )" + std::to_string(height) + R"(,
        "scale": )" + std::to_string(scale) + R"(,
        "font": "Leland",
        "footer": "none",
        "svgViewBox": true,
        "svgRemoveXlink": true
    })");
}

bool Engraver::loadMei(const std::string &mei)
{
    return m_toolkit->LoadData(mei);
}

std::string Engraver::mei() const
{
    return m_toolkit->GetMEI();
}

void Engraver::setPageSize(int width, int height)
{
    m_width = width;
    m_height = height;
    applyOptions(width, height, 100);
    m_toolkit->RedoLayout();
}

int Engraver::pageCount() const
{
    return m_toolkit->GetPageCount();
}

std::string Engraver::pageSvg(int page)
{
    return flattenSvg(m_toolkit->RenderToSVG(page));
}

QImage Engraver::renderPage(int page, std::vector<PageElement> *elements)
{
    const std::string svg = pageSvg(page);
    QSvgRenderer renderer(QByteArray::fromStdString(svg));
    QImage image(m_width, m_height, QImage::Format_Grayscale8);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter, QRectF(0, 0, m_width, m_height));
    painter.end();

    if (elements) {
        elements->clear();
        const QRectF box = renderer.viewBoxF();
        const double sx = box.width() > 0 ? m_width / box.width() : 1;
        const double sy = box.height() > 0 ? m_height / box.height() : 1;
        for (auto it = std::sregex_iterator(svg.begin(), svg.end(), elementPattern); it != std::sregex_iterator(); ++it) {
            const QString id = QString::fromStdString((*it)[1]);
            const QRectF bounds = renderer.transformForElement(id).mapRect(renderer.boundsOnElement(id));
            elements->push_back({ (*it)[1], (*it)[2],
                QRectF((bounds.x() - box.x()) * sx, (bounds.y() - box.y()) * sy, bounds.width() * sx, bounds.height() * sy) });
        }
    }
    return image;
}

bool Engraver::exportPdf(const QString &path)
{
    // A4, in Verovio's tenths of a millimetre
    applyOptions(2100, 2970, 100);
    m_toolkit->RedoLayout();

    QPdfWriter writer(path);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageMargins(QMarginsF(0, 0, 0, 0));
    writer.setResolution(300);
    writer.setTitle(QStringLiteral("Score"));
    QPainter painter;
    bool ok = painter.begin(&writer);
    if (ok) {
        const QRectF target(0, 0, writer.width(), writer.height());
        for (int page = 1; page <= m_toolkit->GetPageCount(); page++) {
            if (page > 1) {
                writer.newPage();
            }
            QSvgRenderer renderer(QByteArray::fromStdString(pageSvg(page)));
            renderer.render(&painter, target);
        }
        ok = painter.end();
    }

    applyOptions(m_width, m_height, 100);
    m_toolkit->RedoLayout();
    return ok;
}
