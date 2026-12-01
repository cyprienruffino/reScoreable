// Freehand ink over the score, kept beside it. Each stroke belongs to the
// note or rest nearest its middle, on the staff under it, and is placed
// relative to it in staff spaces; so it follows the music when the score is
// laid out again, after edits or on another page size. If that note is gone,
// the stroke stays where it was across its measure. Strokes aren't drawn
// when their measure or staff isn't.
#pragma once

#include "engraver.h"

#include <QString>

#include <string>
#include <vector>

class Ink {
public:
    struct Stroke {
        std::string measure; // the measure's id
        int staff = 1;       // the staff's number
        std::vector<float> points; // x across the measure (0 to 1), y in staff spaces from its top line
        std::string event;   // the note or rest it's by, "" if none
        std::vector<float> offsets; // from the event's middle, then from the staff's top line, in staff spaces
    };

    bool load(const QString &path);
    bool save(const QString &path) const;
    void clear() { m_strokes.clear(); }
    bool empty() const { return m_strokes.empty(); }

    // A stroke drawn on a page, in its pixels (x, y, x, y…), with the page's
    // staves; false if it's nowhere near a staff
    bool add(const std::vector<float> &points, const std::vector<PageStaff> &staves, const std::vector<PageElement> &elements);
    // Removes the strokes an eraser stroke passes over; whether any were
    bool erase(const std::vector<float> &points, const std::vector<PageStaff> &staves, const std::vector<PageElement> &elements, float radius);
    // The strokes on a page, in its pixels
    std::vector<std::vector<float>> place(const std::vector<PageStaff> &staves, const std::vector<PageElement> &elements) const;
    // How wide to draw strokes on a page, in its pixels
    static float lineWidth(const std::vector<PageStaff> &staves);

private:
    // A stroke's points on a page, or none if it isn't on it
    std::vector<float> placed(const Stroke &stroke, const std::vector<PageStaff> &staves, const std::vector<PageElement> &elements) const;

    std::vector<Stroke> m_strokes;
};
