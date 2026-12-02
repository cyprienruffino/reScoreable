// Engraves MEI scores with Verovio and draws them with Qt: pages as images for
// the screen, and PDF exports.
#pragma once

#include <QImage>
#include <QRectF>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

class QPainter;
class QSvgRenderer;

namespace vrv {
class Toolkit;
}

// An element drawn on a page, for finding what the pen touches
struct PageElement {
    std::string id;
    std::string kind; // Verovio's class: note, rest, chord, measure…
    std::string measure; // the ids of the measure and staff it's in
    std::string staff;
    int layer = 1;    // the voice
    QRectF rect;      // in image pixels
};

// A staff in a measure: where its lines are, to turn the pen's position into
// a pitch
struct PageStaff {
    std::string id;
    std::string measure;
    int n = 1;            // the staff's number, from the top
    double left = 0;      // in image pixels
    double right = 0;
    std::vector<double> lines; // the lines' heights, top to bottom
};

class Engraver {
public:
    // How long the last load and page took, in milliseconds, for profiling
    struct Timings {
        double load = 0, svg = 0, adapt = 0, parse = 0, draw = 0, elements = 0;
    };
    Timings timings;

    explicit Engraver(const std::string &resourcePath);
    ~Engraver();

    // Lays a score out, now
    bool loadMei(const std::string &mei);
    std::string mei() const;

    // After an edit: the full layout is redone in the background, on another
    // core, while the page being edited is engraved from an excerpt of the
    // score (see Score::excerpt) with the previous layout's system breaks,
    // which is much faster on long scores. Until the background layout is
    // done, page counts and page starts are the previous layout's.
    void loadMeiInBackground(const std::string &mei);
    bool engravingInBackground() const { return m_workerRunning; }
    // Whether a background layout finished since the last call with other
    // breaks than the excerpt's, so the page needs drawing again; check it
    // regularly
    bool backgroundFinished();
    // Waits for the background layout, if one is running
    void waitForBackground();
    // The first measure of a page, and the first of the next page ("" at the
    // end): the excerpt to engrave for the page
    std::pair<std::string, std::string> excerptRange(int page) const;
    std::vector<std::string> pageStarts() const { return m_pageStarts; }
    // Engraves an excerpt holding a page, with the layout's system breaks;
    // renderPage(page) then draws it. Pages are best drawn this way: Verovio
    // spaces notes a little differently with breaks it finds itself than
    // with the same breaks encoded, so pages drawn from the full layout
    // would shift a little when an edit draws them from an excerpt.
    void loadExcerpt(const std::string &mei, int page);
    // Whether renderPage(page) draws from an excerpt
    bool excerptShows(int page) const { return m_windowPage == page; }

    // Lays the score out in pages of this size, in pixels of a 264 dpi screen
    void setPageSize(int width, int height);
    // The notation's size on screen, in percent of Verovio's default
    void setScale(int scale);
    int scale() const { return m_scale; }
    // Scores with tablature get larger fret numbers (Verovio sizes them as
    // lyrics, so lyrics grow too); applies from the next load
    void setTablature(bool tablature);
    int pageCount() const;

    // Draws a page (from 1) at the page size, and lists its elements
    QImage renderPage(int page, std::vector<PageElement> *elements = nullptr, std::vector<PageStaff> *staves = nullptr);
    // The page an element is on, or 0
    int pageOf(const std::string &id);

    // Lays the score out on A4 and writes it as a vector PDF; the screen layout
    // is restored afterwards. The overlay draws over each page, given where
    // its staves and elements are.
    using PdfOverlay = std::function<void(QPainter &, const std::vector<PageStaff> &, const std::vector<PageElement> &)>;
    bool exportPdf(const QString &path, const PdfOverlay &overlay = {});
    // A score as a MIDI file, or empty
    QByteArray midi(const std::string &mei) const;

private:
    std::string pageSvg(vrv::Toolkit &toolkit, int page);
    static void readLayout(const std::string &svg, QSvgRenderer &renderer, double width, double height,
        std::vector<PageElement> *elements, std::vector<PageStaff> *staves);
    void applyOptions(int width, int height, int scale);
    void applyOptions(vrv::Toolkit &toolkit, int width, int height, int scale, bool header);
    void findPageStarts();

    std::unique_ptr<vrv::Toolkit> m_toolkit; // the full layout
    std::unique_ptr<vrv::Toolkit> m_spare;   // where the next full layout is done
    std::unique_ptr<vrv::Toolkit> m_window;  // the excerpt around a page
    int m_windowPage = 0;                     // the page the excerpt shows, or 0
    std::vector<std::string> m_pageStarts;    // each page's first measure
    std::set<std::string> m_systemStarts;     // and each system's
    std::thread m_worker;
    std::atomic<bool> m_workerDone { false };
    bool m_workerRunning = false;
    std::string m_pendingMei;                 // a layout to do after the running one
    bool m_hasPending = false;
    std::string m_resourcePath;
    int m_width = 954;
    int m_height = 1500;
    int m_scale = 100;
    bool m_tablature = false;
};
