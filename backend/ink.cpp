#include "ink.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

float staffSpace(const PageStaff &staff)
{
    return staff.lines.size() > 1 ? float(staff.lines.back() - staff.lines.front()) / float(staff.lines.size() - 1) : 10;
}

const PageStaff *staffOf(const std::vector<PageStaff> &staves, const std::string &measure, int n)
{
    for (const PageStaff &staff : staves) {
        if (staff.measure == measure && staff.n == n) {
            return &staff;
        }
    }
    return nullptr;
}

bool isEvent(const std::string &kind)
{
    return kind == "note" || kind == "rest" || kind == "chord" || kind == "mRest";
}

const PageElement *elementOf(const std::vector<PageElement> &elements, const std::string &id)
{
    for (const PageElement &element : elements) {
        if (element.id == id) {
            return &element;
        }
    }
    return nullptr;
}

} // namespace

bool Ink::load(const QString &path)
{
    m_strokes.clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    for (const QJsonValue &value : QJsonDocument::fromJson(file.readAll()).object().value("strokes").toArray()) {
        const QJsonObject object = value.toObject();
        Stroke stroke { object.value("measure").toString().toStdString(), object.value("staff").toInt(1), {},
            object.value("event").toString().toStdString(), {} };
        for (const QJsonValue &number : object.value("points").toArray()) {
            stroke.points.push_back(float(number.toDouble()));
        }
        for (const QJsonValue &number : object.value("offsets").toArray()) {
            stroke.offsets.push_back(float(number.toDouble()));
        }
        if (stroke.points.size() >= 2) {
            m_strokes.push_back(stroke);
        }
    }
    return true;
}

bool Ink::save(const QString &path) const
{
    if (m_strokes.empty()) {
        return !QFile::exists(path) || QFile::remove(path);
    }
    QJsonArray strokes;
    for (const Stroke &stroke : m_strokes) {
        auto rounded = [](const std::vector<float> &values) {
            QJsonArray array;
            for (float value : values) {
                array.append(std::round(double(value) * 1000) / 1000);
            }
            return array;
        };
        QJsonObject object { { "measure", QString::fromStdString(stroke.measure) }, { "staff", stroke.staff }, { "points", rounded(stroke.points) } };
        if (!stroke.event.empty()) {
            object["event"] = QString::fromStdString(stroke.event);
            object["offsets"] = rounded(stroke.offsets);
        }
        strokes.append(object);
    }
    QFile file(path);
    return file.open(QIODevice::WriteOnly)
        && file.write(QJsonDocument(QJsonObject { { "version", 1 }, { "strokes", strokes } }).toJson(QJsonDocument::Compact)) >= 0;
}

bool Ink::add(const std::vector<float> &points, const std::vector<PageStaff> &staves, const std::vector<PageElement> &elements)
{
    if (points.size() < 2 || staves.empty()) {
        return false;
    }
    // The staff under the stroke's middle: within its measure's width, the
    // nearest above or below
    float left = std::numeric_limits<float>::max(), top = left, right = -left, bottom = -left;
    for (size_t i = 0; i + 1 < points.size(); i += 2) {
        left = std::min(left, points[i]);
        right = std::max(right, points[i]);
        top = std::min(top, points[i + 1]);
        bottom = std::max(bottom, points[i + 1]);
    }
    const float x = (left + right) / 2, y = (top + bottom) / 2;
    const PageStaff *best = nullptr;
    float bestDistance = std::numeric_limits<float>::max();
    for (const PageStaff &staff : staves) {
        if (staff.lines.empty()) {
            continue;
        }
        const float dx = std::max({ float(staff.left) - x, 0.0f, x - float(staff.right) });
        const float dy = std::max({ float(staff.lines.front()) - y, 0.0f, y - float(staff.lines.back()) });
        const float distance = dx * 10 + dy; // across measures first
        if (distance < bestDistance) {
            best = &staff;
            bestDistance = distance;
        }
    }
    if (!best) {
        return false;
    }
    const float width = std::max(1.0f, float(best->right - best->left));
    const float space = staffSpace(*best);
    Stroke stroke { best->measure, best->n, {}, {}, {} };
    for (size_t i = 0; i + 1 < points.size(); i += 2) {
        stroke.points.push_back((points[i] - float(best->left)) / width);
        stroke.points.push_back((points[i + 1] - float(best->lines.front())) / space);
    }
    // And the note or rest of that staff nearest across
    const PageElement *event = nullptr;
    float eventDistance = std::numeric_limits<float>::max();
    for (const PageElement &element : elements) {
        if (element.staff == best->id && isEvent(element.kind)) {
            const float distance = std::abs(float(element.rect.center().x()) - x);
            if (distance < eventDistance) {
                event = &element;
                eventDistance = distance;
            }
        }
    }
    if (event) {
        stroke.event = event->id;
        const float eventX = float(event->rect.center().x());
        for (size_t i = 0; i + 1 < points.size(); i += 2) {
            stroke.offsets.push_back((points[i] - eventX) / space);
            stroke.offsets.push_back((points[i + 1] - float(best->lines.front())) / space);
        }
    }
    m_strokes.push_back(stroke);
    return true;
}

std::vector<float> Ink::placed(const Stroke &stroke, const std::vector<PageStaff> &staves, const std::vector<PageElement> &elements) const
{
    const PageStaff *staff = staffOf(staves, stroke.measure, stroke.staff);
    if (!staff) {
        return {};
    }
    const float space = staffSpace(*staff);
    const float top = float(staff->lines.front());
    std::vector<float> points;
    if (const PageElement *event = stroke.event.empty() ? nullptr : elementOf(elements, stroke.event)) {
        const float x = float(event->rect.center().x());
        for (size_t i = 0; i + 1 < stroke.offsets.size(); i += 2) {
            points.push_back(x + stroke.offsets[i] * space);
            points.push_back(top + stroke.offsets[i + 1] * space);
        }
        return points;
    }
    const float width = float(staff->right - staff->left);
    for (size_t i = 0; i + 1 < stroke.points.size(); i += 2) {
        points.push_back(float(staff->left) + stroke.points[i] * width);
        points.push_back(top + stroke.points[i + 1] * space);
    }
    return points;
}

std::vector<std::vector<float>> Ink::place(const std::vector<PageStaff> &staves, const std::vector<PageElement> &elements) const
{
    std::vector<std::vector<float>> all;
    for (const Stroke &stroke : m_strokes) {
        std::vector<float> points = placed(stroke, staves, elements);
        if (!points.empty()) {
            all.push_back(std::move(points));
        }
    }
    return all;
}

bool Ink::erase(const std::vector<float> &points, const std::vector<PageStaff> &staves, const std::vector<PageElement> &elements, float radius)
{
    const size_t before = m_strokes.size();
    std::erase_if(m_strokes, [&](const Stroke &stroke) {
        const std::vector<float> on = placed(stroke, staves, elements);
        for (size_t i = 0; i + 1 < on.size(); i += 2) {
            for (size_t j = 0; j + 1 < points.size(); j += 2) {
                if (std::hypot(on[i] - points[j], on[i + 1] - points[j + 1]) <= radius) {
                    return true;
                }
            }
        }
        return false;
    });
    return m_strokes.size() != before;
}

float Ink::lineWidth(const std::vector<PageStaff> &staves)
{
    // About as thin as a staff line
    return staves.empty() ? 1.5f : std::max(1.0f, staffSpace(staves.front()) * 0.1f);
}
