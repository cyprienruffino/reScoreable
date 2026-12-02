#include "engraver.h"

#include "doc.h"
#include "measure.h"
#include "page.h"
#include "pages.h"
#include "system.h"
#include "toolkit.h"

#include <QElapsedTimer>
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

// A toolkit that shows its document, to read the layout's breaks
class LayoutToolkit : public vrv::Toolkit {
public:
    using vrv::Toolkit::Toolkit;
    vrv::Doc &doc() { return m_doc; }
};

vrv::Doc &docOf(vrv::Toolkit &toolkit)
{
    return static_cast<LayoutToolkit &>(toolkit).doc();
}

// The score with a system break before each of these measures, to lay it out
// as before
std::string withBreaks(const std::string &mei, const std::set<std::string> &systemStarts)
{
    pugi::xml_document document;
    if (!document.load_buffer(mei.data(), mei.size())) {
        return mei;
    }
    std::vector<pugi::xml_node> measures;
    for (const pugi::xpath_node &found : document.select_nodes("//*[local-name()='measure']")) {
        measures.push_back(found.node());
    }
    for (pugi::xml_node measure : measures) {
        const std::string id = measure.attribute("xml:id").value();
        if (systemStarts.count(id)) {
            measure.parent().insert_child_before("sb", measure);
        }
    }
    std::ostringstream out;
    document.save(out, "", pugi::format_raw);
    return out.str();
}

// Element classes reported to the frontend
const std::set<std::string> elementKinds = { "note", "rest", "mRest", "chord", "measure", "clef", "keySig",
    "meterSig", "dir", "dynam", "harm", "verse", "syl", "tie", "slur", "space", "mSpace", "tuplet", "mRpt" };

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
    : m_toolkit(std::make_unique<LayoutToolkit>(false))
    , m_spare(std::make_unique<LayoutToolkit>(false))
    , m_window(std::make_unique<LayoutToolkit>(false))
{
    for (vrv::Toolkit *toolkit : { m_toolkit.get(), m_spare.get(), m_window.get() }) {
        toolkit->SetResourcePath(resourcePath);
    }
    m_resourcePath = resourcePath;
    applyOptions(m_width, m_height, m_scale);
}

Engraver::~Engraver()
{
    waitForBackground();
}

// The notation size is the page's size in Verovio's units against the screen:
// a 75% size lays the score out on a page 1/0.75 as large, drawn to fit
void Engraver::applyOptions(vrv::Toolkit &toolkit, int width, int height, int size, bool header)
{
    width = width * 100 / std::max(1, size);
    height = height * 100 / std::max(1, size);
    toolkit.SetOptions(R"({
        "pageWidth": )" + std::to_string(width) + R"(,
        "pageHeight": )" + std::to_string(height) + R"(,
        "scale": 100,
        "font": "Leland",
        "header": ")" + std::string(header ? "encoded" : "none") + R"(",
        "footer": "none",
        "svgViewBox": true,
        "svgRemoveXlink": true,
        "svgAdditionalAttribute": ["staff@n", "layer@n"],
        "lyricSize": )" + std::string(m_tablature ? "6" : "4.5") + R"(
    })");
    // For trying Verovio options while profiling
    if (const char *extra = std::getenv("SCORE_VEROVIO_OPTIONS")) {
        toolkit.SetOptions(extra);
    }
}

void Engraver::applyOptions(int width, int height, int size)
{
    waitForBackground();
    applyOptions(*m_toolkit, width, height, size, true);
    applyOptions(*m_spare, width, height, size, true);
    applyOptions(*m_window, width, height, size, true);
    m_windowPage = 0;
}

bool Engraver::loadMei(const std::string &mei)
{
    waitForBackground();
    QElapsedTimer timer;
    timer.start();
    const bool ok = m_toolkit->LoadData(mei);
    timings.load = timer.nsecsElapsed() / 1e6;
    m_windowPage = 0;
    findPageStarts();
    return ok;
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
    findPageStarts();
}

void Engraver::setTablature(bool tablature)
{
    if (tablature != m_tablature) {
        waitForBackground();
        m_tablature = tablature;
        applyOptions(m_width, m_height, m_scale);
    }
}

void Engraver::setScale(int scale)
{
    m_scale = std::clamp(scale, 50, 200);
    applyOptions(m_width, m_height, m_scale);
    m_toolkit->RedoLayout();
    findPageStarts();
}

int Engraver::pageCount() const
{
    return m_toolkit->GetPageCount();
}

// Each page's and system's first measure, from the layout
void Engraver::findPageStarts()
{
    m_pageStarts.clear();
    m_systemStarts.clear();
    vrv::Pages *pages = docOf(*m_toolkit).GetPages();
    if (!pages) {
        return;
    }
    for (vrv::Object *page : pages->GetChildren()) {
        std::string pageStart;
        for (vrv::Object *system : page->FindAllDescendantsByType(vrv::SYSTEM, 1)) {
            if (const vrv::Object *measure = system->FindDescendantByType(vrv::MEASURE)) {
                m_systemStarts.insert(measure->GetID());
                if (pageStart.empty()) {
                    pageStart = measure->GetID();
                }
            }
        }
        m_pageStarts.push_back(pageStart);
    }
}

std::pair<std::string, std::string> Engraver::excerptRange(int page) const
{
    if (page < 1 || page > int(m_pageStarts.size()) || m_pageStarts[page - 1].empty()) {
        return {};
    }
    return { m_pageStarts[page - 1], page < int(m_pageStarts.size()) ? m_pageStarts[page] : "" };
}

void Engraver::loadExcerpt(const std::string &mei, int page)
{
    QElapsedTimer timer;
    timer.start();
    // The title only heads the first page
    applyOptions(*m_window, m_width, m_height, m_scale, page == 1);
    // The excerpt's last system is only the score's last on its last page:
    // elsewhere it's justified to the page's width, whatever its length
    const bool lastPage = page >= int(m_pageStarts.size());
    m_window->SetOptions(std::string(R"({"breaks": "encoded", "minLastJustification": )") + (lastPage ? "0.8" : "0") + "}");
    m_windowPage = m_window->LoadData(withBreaks(mei, m_systemStarts)) ? page : 0;
    timings.load = timer.nsecsElapsed() / 1e6;
}

void Engraver::loadMeiInBackground(const std::string &mei)
{
    if (m_workerRunning) {
        m_pendingMei = mei;
        m_hasPending = true;
        return;
    }
    m_workerRunning = true;
    m_workerDone = false;
    m_worker = std::thread([this, mei] {
        m_spare->LoadData(mei);
        m_workerDone = true;
    });
}

bool Engraver::backgroundFinished()
{
    if (!m_workerRunning || !m_workerDone) {
        return false;
    }
    if (m_worker.joinable()) {
        m_worker.join();
    }
    m_workerRunning = false;
    std::swap(m_toolkit, m_spare);
    if (m_hasPending) {
        // A newer score came in meanwhile: lay it out too
        m_hasPending = false;
        loadMeiInBackground(m_pendingMei);
        return false;
    }
    // The excerpt had the previous layout's breaks: whether they still hold
    const std::vector<std::string> pageStarts = m_pageStarts;
    const std::set<std::string> systemStarts = m_systemStarts;
    findPageStarts();
    if (pageStarts == m_pageStarts && systemStarts == m_systemStarts) {
        return false;
    }
    m_windowPage = 0;
    return true;
}

void Engraver::waitForBackground()
{
    while (m_workerRunning) {
        m_worker.join();
        m_workerDone = true;
        backgroundFinished();
    }
}

std::string Engraver::pageSvg(vrv::Toolkit &toolkit, int page)
{
    QElapsedTimer timer;
    timer.start();
    const std::string raw = toolkit.RenderToSVG(page);
    timings.svg = timer.nsecsElapsed() / 1e6;
    timer.restart();
    std::string svg = flattenSvg(raw);
    timings.adapt = timer.nsecsElapsed() / 1e6;
    // For debugging the SVG Qt draws: SCORE_DUMP_SVG names a file to write it
    // to; on the tablet, creating /tmp/score/debug-svg writes the last
    // Verovio SVG and what Qt gets to /tmp/score/page-verovio.svg and page.svg
    if (const char *dump = std::getenv("SCORE_DUMP_SVG")) {
        std::ofstream(dump) << svg;
    }
    if (std::ifstream("/tmp/score/debug-svg").good()) {
        std::ofstream("/tmp/score/page-verovio.svg") << raw;
        std::ofstream("/tmp/score/page.svg") << svg;
    }
    return svg;
}

// Where a page's elements and staves are, in a drawing of it of this size
void Engraver::readLayout(const std::string &svg, QSvgRenderer &renderer, double width, double height,
    std::vector<PageElement> *elements, std::vector<PageStaff> *staves)
{
    if (elements || staves) {
        if (elements) {
            elements->clear();
        }
        if (staves) {
            staves->clear();
        }
        const QRectF box = renderer.viewBoxF();
        const double sx = box.width() > 0 ? width / box.width() : 1;
        const double sy = box.height() > 0 ? height / box.height() : 1;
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
                                // Tablature lines come in pieces, broken around the frets
                                const double y = (a.y() - box.y()) * sy;
                                const double left = (std::min(a.x(), b.x()) - box.x()) * sx;
                                const double right = (std::max(a.x(), b.x()) - box.x()) * sx;
                                const bool known = std::any_of(entry.lines.begin(), entry.lines.end(), [&](double line) { return std::abs(line - y) < 0.5; });
                                entry.left = entry.lines.empty() ? left : std::min(entry.left, left);
                                entry.right = entry.lines.empty() ? right : std::max(entry.right, right);
                                if (!known) {
                                    entry.lines.push_back(y);
                                }
                            }
                        }
                        std::sort(entry.lines.begin(), entry.lines.end());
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
}

QImage Engraver::renderPage(int page, std::vector<PageElement> *elements, std::vector<PageStaff> *staves)
{
    // The excerpt's first page if it's this one, else the full layout's
    std::string svg;
    if (m_windowPage == page) {
        svg = pageSvg(*m_window, 1);
    } else {
        waitForBackground();
        svg = pageSvg(*m_toolkit, page);
    }
    QElapsedTimer timer;
    timer.start();
    QSvgRenderer renderer(QByteArray::fromStdString(svg));
    timings.parse = timer.nsecsElapsed() / 1e6;
    timer.restart();
    QImage image(m_width, m_height, QImage::Format_Grayscale8);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter, QRectF(0, 0, m_width, m_height));
    painter.end();
    timings.draw = timer.nsecsElapsed() / 1e6;
    timer.restart();

    readLayout(svg, renderer, m_width, m_height, elements, staves);
    timings.elements = timer.nsecsElapsed() / 1e6;
    return image;
}

int Engraver::pageOf(const std::string &id)
{
    // Elements added since the last full layout aren't in it: 0
    return m_toolkit->GetPageWithElement(id);
}

QByteArray Engraver::midi(const std::string &mei) const
{
    // A toolkit of its own: the layouts stay as they are
    vrv::Toolkit toolkit(false);
    toolkit.SetResourcePath(m_resourcePath);
    if (!toolkit.LoadData(mei)) {
        return {};
    }
    return QByteArray::fromBase64(QByteArray::fromStdString(toolkit.RenderToMIDI()));
}

bool Engraver::exportPdf(const QString &path, const PdfOverlay &overlay)
{
    waitForBackground();
    // A4, in Verovio's tenths of a millimetre
    applyOptions(*m_toolkit, 2100, 2970, 100, true);
    m_toolkit->RedoLayout();

    QPdfWriter writer(path);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageMargins(QMarginsF(0, 0, 0, 0));
    writer.setResolution(300);
    writer.setTitle(QStringLiteral("reScoreable"));
    QPainter painter;
    bool ok = painter.begin(&writer);
    if (ok) {
        const QRectF target(0, 0, writer.width(), writer.height());
        for (int page = 1; page <= m_toolkit->GetPageCount(); page++) {
            if (page > 1) {
                writer.newPage();
            }
            const std::string svg = pageSvg(*m_toolkit, page);
            QSvgRenderer renderer(QByteArray::fromStdString(svg));
            renderer.render(&painter, target);
            if (overlay) {
                std::vector<PageStaff> staves;
                std::vector<PageElement> elements;
                readLayout(svg, renderer, target.width(), target.height(), &elements, &staves);
                overlay(painter, staves, elements);
            }
        }
        ok = painter.end();
    }

    applyOptions(*m_toolkit, m_width, m_height, m_scale, true);
    m_toolkit->RedoLayout();
    m_windowPage = 0;
    return ok;
}
