#include "engraver.h"

#include "toolkit.h"

#include <QPainter>
#include <QPdfWriter>
#include <QSvgRenderer>

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>

#include "pugixml.hpp"

namespace {

// Element classes reported to the frontend
const std::set<std::string> elementKinds = { "note", "rest", "mRest", "chord", "measure", "clef", "keySig",
    "meterSig", "dir", "dynam", "harm", "verse", "syl", "tie", "slur", "space", "mSpace", "tuplet" };

// Numbers in SVG, whatever the locale: Qt sets the C library's to the
// system's, where 0.1 may be written 0,1
std::string number(double value)
{
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value);
    return std::string(buffer, result.ptr);
}

std::vector<double> numbers(std::string_view text)
{
    std::vector<double> values;
    const char *at = text.data();
    const char *end = text.data() + text.size();
    while (at < end) {
        while (at < end && !(std::isdigit(static_cast<unsigned char>(*at)) || *at == '-' || *at == '.')) {
            at++;
        }
        double value = 0;
        const auto result = std::from_chars(at, end, value);
        if (result.ec != std::errc()) {
            break;
        }
        values.push_back(value);
        at = result.ptr;
    }
    return values;
}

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
        // The inner viewBox is the outer one's size in Verovio's units, which
        // depend on the notation size
        const std::vector<double> outer = numbers(root.attribute("viewBox").value());
        const std::vector<double> units = numbers(inner.attribute("viewBox").value());
        const double scale = outer.size() == 4 && units.size() == 4 && units[2] > 0 ? outer[2] / units[2] : 0.1;
        inner.set_name("g");
        inner.remove_attribute("viewBox");
        inner.append_attribute("transform") = ("scale(" + number(scale) + ")").c_str();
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
        // Verovio sizes and spaces text for Times; the fonts Qt falls back to
        // are larger at the same size
        if (const std::vector<double> parsed = numbers(size); !parsed.empty()) {
            size = number(std::round(parsed[0] * 0.85)) + "px";
        }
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
    applyOptions(m_width, m_height, m_scale);
}

Engraver::~Engraver() = default;

// The notation size is the page's size in Verovio's units against the screen:
// a 75% size lays the score out on a page 1/0.75 as large, drawn to fit
void Engraver::applyOptions(int width, int height, int size)
{
    width = width * 100 / std::max(1, size);
    height = height * 100 / std::max(1, size);
    const int scale = 100;
    m_toolkit->SetOptions(R"({
        "pageWidth": )" + std::to_string(width) + R"(,
        "pageHeight": )" + std::to_string(height) + R"(,
        "scale": )" + std::to_string(scale) + R"(,
        "font": "Leland",
        "footer": "none",
        "svgViewBox": true,
        "svgRemoveXlink": true,
        "svgAdditionalAttribute": ["staff@n", "layer@n"]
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
    applyOptions(width, height, m_scale);
    m_toolkit->RedoLayout();
}

void Engraver::setScale(int scale)
{
    m_scale = std::clamp(scale, 50, 200);
    applyOptions(m_width, m_height, m_scale);
    m_toolkit->RedoLayout();
}

int Engraver::pageCount() const
{
    return m_toolkit->GetPageCount();
}

std::string Engraver::pageSvg(int page)
{
    std::string svg = flattenSvg(m_toolkit->RenderToSVG(page));
    // For debugging the SVG Qt draws
    if (const char *dump = std::getenv("SCORE_DUMP_SVG")) {
        std::ofstream(dump) << svg;
    }
    return svg;
}

QImage Engraver::renderPage(int page, std::vector<PageElement> *elements, std::vector<PageStaff> *staves)
{
    const std::string svg = pageSvg(page);
    QSvgRenderer renderer(QByteArray::fromStdString(svg));
    QImage image(m_width, m_height, QImage::Format_Grayscale8);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter, QRectF(0, 0, m_width, m_height));
    painter.end();

    if (elements || staves) {
        if (elements) {
            elements->clear();
        }
        if (staves) {
            staves->clear();
        }
        const QRectF box = renderer.viewBoxF();
        const double sx = box.width() > 0 ? m_width / box.width() : 1;
        const double sy = box.height() > 0 ? m_height / box.height() : 1;
        auto toImage = [&](const QRectF &r) {
            return QRectF((r.x() - box.x()) * sx, (r.y() - box.y()) * sy, r.width() * sx, r.height() * sy);
        };
        pugi::xml_document document;
        document.load_buffer(svg.data(), svg.size());
        // Walks the page's groups, knowing the measure and staff each is in
        auto walk = [&](auto &self, pugi::xml_node node, std::string measure, std::string staff, int layer) -> void {
            for (pugi::xml_node child : node.children("g")) {
                const std::string id = child.attribute("id").value();
                std::string kind = child.attribute("class").value();
                kind = kind.substr(0, kind.find(' '));
                const QString qid = QString::fromStdString(id);
                if (kind == "measure") {
                    measure = id;
                } else if (kind == "layer") {
                    layer = child.attribute("data-n").as_int(1);
                } else if (kind == "staff") {
                    staff = id;
                    if (staves) {
                        // Its lines are its first horizontal paths: "M x1 y L x2 y"
                        PageStaff entry { id, measure, child.attribute("data-n").as_int(1) };
                        const QTransform transform = renderer.transformForElement(qid);
                        for (pugi::xml_node path : child.children("path")) {
                            const std::string_view d = path.attribute("d").value();
                            const std::vector<double> points = numbers(d);
                            if (d.starts_with("M") && d.find('L') != std::string_view::npos && points.size() == 4 && points[1] == points[3]) {
                                const double x1 = points[0], y1 = points[1], x2 = points[2], y2 = points[3];
                                const QPointF a = transform.map(QPointF(x1, y1));
                                const QPointF b = transform.map(QPointF(x2, y2));
                                entry.left = (a.x() - box.x()) * sx;
                                entry.right = (b.x() - box.x()) * sx;
                                entry.lines.push_back((a.y() - box.y()) * sy);
                            }
                        }
                        if (!entry.lines.empty()) {
                            staves->push_back(entry);
                        }
                    }
                }
                if (elements && elementKinds.contains(kind)) {
                    const QRectF bounds = renderer.transformForElement(qid).mapRect(renderer.boundsOnElement(qid));
                    elements->push_back({ id, kind, measure, staff, layer, toImage(bounds) });
                }
                self(self, child, measure, staff, layer);
            }
        };
        walk(walk, document.child("svg"), "", "", 1);
    }
    return image;
}

int Engraver::pageOf(const std::string &id)
{
    return m_toolkit->GetPageWithElement(id);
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

    applyOptions(m_width, m_height, m_scale);
    m_toolkit->RedoLayout();
    return ok;
}
