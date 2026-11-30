// Engraves MEI scores with Verovio and draws them with Qt: pages as images for
// the screen, and PDF exports.
#pragma once

#include <QImage>
#include <QRectF>
#include <QString>

#include <memory>
#include <string>
#include <vector>

namespace vrv {
class Toolkit;
}

// An element drawn on a page, for finding what the pen touches
struct PageElement {
    std::string id;
    std::string kind; // Verovio's class: note, rest, chord, measure, staff…
    QRectF rect;      // in image pixels
};

class Engraver {
public:
    explicit Engraver(const std::string &resourcePath);
    ~Engraver();

    bool loadMei(const std::string &mei);
    std::string mei() const;

    // Lays the score out in pages of this size, in pixels of a 264 dpi screen
    void setPageSize(int width, int height);
    int pageCount() const;

    // Draws a page (from 1) at the page size, and lists its elements
    QImage renderPage(int page, std::vector<PageElement> *elements = nullptr);

    // Lays the score out on A4 and writes it as a vector PDF; the screen layout
    // is restored afterwards
    bool exportPdf(const QString &path);

private:
    std::string pageSvg(int page);
    void applyOptions(int width, int height, int scale);

    std::unique_ptr<vrv::Toolkit> m_toolkit;
    int m_width = 954;
    int m_height = 1500;
};
