#include "score.h"

#include <algorithm>
#include <map>
#include <ranges>
#include <unordered_set>
#include <cstring>
#include <sstream>
#include <charconv>
#include <cmath>

namespace {

constexpr int WHOLE = 1920; // ticks per whole note
constexpr const char *LETTERS = "cdefgab";
constexpr std::size_t MAX_UNDO = 100;

int durationTicks(int duration, int dots)
{
    if (duration <= 0) {
        return 0;
    }
    int base = WHOLE / duration;
    int total = base;
    for (int i = 0; i < dots; i++) {
        base /= 2;
        total += base;
    }
    return total;
}

// The longest plain duration that fits in ticks
int fittingDuration(int ticks)
{
    for (int duration = 1; duration <= 64; duration *= 2) {
        if (durationTicks(duration, 0) <= ticks) {
            return duration;
        }
    }
    return 64;
}

bool isEvent(std::string_view name)
{
    return name == "note" || name == "rest" || name == "chord" || name == "mRest" || name == "space"
        || name == "tuplet" || name == "mSpace" || name == "mRpt";
}

struct ClefSpec {
    const char *name;
    const char *shape;
    int line;
    int displacement; // octaves down
};

const ClefSpec CLEFS[] = {
    { "treble", "G", 2, 0 },
    { "bass", "F", 4, 0 },
    { "treble8vb", "G", 2, 1 }, // the treble clef an octave down, as for guitar
    { "bass8vb", "F", 4, 1 },   // the bass clef an octave down, as for bass guitar
    { "alto", "C", 3, 0 },
    { "tenor", "C", 4, 0 },
};

const ClefSpec &clefSpec(const std::string &name)
{
    for (const ClefSpec &spec : CLEFS) {
        if (name == spec.name) {
            return spec;
        }
    }
    return CLEFS[0];
}

std::string keysig(int fifths)
{
    if (fifths == 0) {
        return "0";
    }
    return std::to_string(std::abs(fifths)) + (fifths > 0 ? "s" : "f");
}

} // namespace

Score::Score()
{
    create({});
}

// Loading and saving

bool Score::load(const std::string &mei, std::string *error)
{
    pugi::xml_document document;
    const pugi::xml_parse_result result = document.load_buffer(mei.data(), mei.size());
    if (!result || !document.child("mei")) {
        if (error) {
            *error = result ? "Not an MEI file" : result.description();
        }
        return false;
    }
    m_document.reset(document);
    m_undo.clear();
    m_redo.clear();
    // Tablature is made from its staff: what a file holds of it goes
    clearTablature(m_document);
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[@xml:id]")) {
        m_ids.insert(found.node().attribute("xml:id").value());
    }
    // Every element the editor addresses needs an id
    for (const pugi::xpath_node &found : m_document.select_nodes(
             "//*[local-name()='measure' or local-name()='staff' or local-name()='layer' or local-name()='note'"
             " or local-name()='rest' or local-name()='chord' or local-name()='mRest' or local-name()='beam']")) {
        pugi::xml_node node = found.node();
        if (!node.attribute("xml:id")) {
            node.append_attribute("xml:id") = newId().c_str();
        }
    }
    // Older MEI writes the key signature as key.sig
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[@key.sig]")) {
        pugi::xml_node node = found.node();
        if (!node.attribute("keysig")) {
            node.append_attribute("keysig") = node.attribute("key.sig").value();
        }
        node.remove_attribute("key.sig");
    }
    // Composers as persName role="composer" become <composer>, which Verovio
    // prints in the page header
    if (const pugi::xpath_node person = m_document.select_node("//*[local-name()='titleStmt']//*[local-name()='persName'][@role='composer']")) {
        const std::string name = person.node().text().get();
        if (!m_document.select_node("//*[local-name()='titleStmt']/*[local-name()='composer']")) {
            pugi::xml_node titleStmt = m_document.select_node("//*[local-name()='titleStmt']").node();
            pugi::xml_node title = titleStmt.child("title");
            (title ? titleStmt.insert_child_after("composer", title) : titleStmt.append_child("composer")).text().set(name.c_str());
        }
        pugi::xml_node parent = person.node().parent();
        parent.remove_child(person.node());
        if (std::strcmp(parent.name(), "respStmt") == 0 && !parent.first_child()) {
            parent.parent().remove_child(parent);
        }
    }
    beamAll();
    return true;
}

void Score::create(const NewScoreOptions &options)
{
    std::vector<std::string> clefs;
    // Bass and guitar with tablature: notation (an octave up, as usual) and tab
    std::string tuning;
    if (options.instrument == "piano") {
        clefs = { "treble", "bass" };
    } else if (options.instrument == "bass-tab") {
        clefs = { "bass8vb" };
        tuning = "bass4";
    } else if (options.instrument == "guitar-tab") {
        clefs = { "treble8vb" };
        tuning = "guitar6";
    } else {
        clefs = { options.instrument };
    }

    std::ostringstream mei;
    auto escape = [](const std::string &text) {
        std::string out;
        for (char c : text) {
            switch (c) {
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '&': out += "&amp;"; break;
            case '"': out += "&quot;"; break;
            default: out += c;
            }
        }
        return out;
    };
    mei << R"(<?xml version="1.0" encoding="UTF-8"?>)"
        << R"(<mei xmlns="http://www.music-encoding.org/ns/mei" meiversion="5.1"><meiHead><fileDesc><titleStmt>)"
        << "<title>" << escape(options.title) << "</title>";
    if (!options.composer.empty()) {
        mei << "<composer>" << escape(options.composer) << "</composer>";
    }
    mei << "</titleStmt><pubStmt/></fileDesc></meiHead><music><body><mdiv><score>"
        << R"(<scoreDef keysig=")" << keysig(options.fifths) << R"(" meter.count=")" << options.beats
        << R"(" meter.unit=")" << options.beatUnit << R"(">)";
    mei << (clefs.size() > 1 ? R"(<staffGrp symbol="brace" bar.thru="true">)" : "<staffGrp>");
    for (std::size_t i = 0; i < clefs.size(); i++) {
        const ClefSpec &clef = clefSpec(clefs[i]);
        mei << R"(<staffDef n=")" << i + 1 << R"(" lines="5" clef.shape=")" << clef.shape << R"(" clef.line=")"
            << clef.line << '"';
        if (clef.displacement) {
            mei << R"( clef.dis="8" clef.dis.place="below")";
        }
        mei << "/>";
    }
    mei << "</staffGrp></scoreDef><section>";
    // A pickup measure is numbered 0 and as long as its content
    if (options.pickup > 0) {
        mei << R"(<measure n="0" metcon="false">)";
        for (std::size_t i = 0; i < clefs.size(); i++) {
            mei << R"(<staff n=")" << i + 1 << R"("><layer n="1"><rest dur=")" << options.pickup << R"("/></layer></staff>)";
        }
        mei << "</measure>";
    }
    for (int m = 1; m <= std::max(1, options.measures); m++) {
        mei << R"(<measure n=")" << m << '"' << (m == options.measures ? R"( right="end")" : "") << ">";
        for (std::size_t i = 0; i < clefs.size(); i++) {
            mei << R"(<staff n=")" << i + 1 << R"("><layer n="1"><mRest/></layer></staff>)";
        }
        mei << "</measure>";
    }
    mei << "</section></score></mdiv></body></music></mei>";
    load(mei.str());
    if (!tuning.empty()) {
        addTablatureTo(firstEvent(), tuning);
        m_undo.clear();
    }
}

std::string Score::mei(bool withTablature) const
{
    std::ostringstream out;
    if (!withTablature || !hasTablature()) {
        m_document.save(out, "  ", pugi::format_default, pugi::encoding_utf8);
        return out.str();
    }
    // With the tablature staves filled in, for other apps
    pugi::xml_document copy;
    copy.reset(m_document);
    addTablature(copy);
    copy.save(out, "  ", pugi::format_default, pugi::encoding_utf8);
    return out.str();
}

std::string Score::playedMei() const
{
    pugi::xml_document copy;
    copy.reset(m_document);
    // Slashes have no pitch to play
    for (const pugi::xpath_node &found : copy.select_nodes("//*[local-name()='note'][@head.shape='slash']")) {
        pugi::xml_node note = found.node();
        if (std::strcmp(note.parent().name(), "chord") == 0) {
            continue;
        }
        note.set_name("space");
        for (const char *attribute : { "pname", "oct", "accid", "accid.ges", "head.shape", "stem.visible", "tie" }) {
            note.remove_attribute(attribute);
        }
    }
    // A measure repeat plays the measure before (itself perhaps a repeat,
    // already replaced), in document order
    for (const pugi::xpath_node &found : copy.select_nodes("//*[local-name()='mRpt']")) {
        pugi::xml_node staff = ancestor(found.node(), "staff");
        pugi::xml_node previous = ancestor(staff, "measure").previous_sibling("measure");
        pugi::xml_node source = previous ? previous.find_child_by_attribute("staff", "n", staff.attribute("n").value()) : pugi::xml_node();
        if (!source) {
            continue;
        }
        while (pugi::xml_node child = staff.first_child()) {
            staff.remove_child(child);
        }
        for (pugi::xml_node child : source.children("layer")) {
            pugi::xml_node copied = staff.append_copy(child);
            // Ids once each
            for (const pugi::xpath_node &id : copied.select_nodes("descendant-or-self::*[@xml:id]")) {
                id.node().remove_attribute("xml:id");
            }
        }
    }
    std::ostringstream out;
    copy.save(out, "", pugi::format_raw, pugi::encoding_utf8);
    return out.str();
}

std::string Score::title() const
{
    const pugi::xpath_node title = m_document.select_node("//*[local-name()='titleStmt']/*[local-name()='title']");
    const std::string text = title ? title.node().text().get() : "";
    return text.empty() ? "Untitled" : text;
}

// The composer is a <composer> in the title statement, which Verovio prints in
// the page header; older files may have a persName with role="composer"
std::string Score::composer() const
{
    const pugi::xpath_node composer = m_document.select_node(
        "//*[local-name()='titleStmt']//*[local-name()='composer' or @role='composer']");
    return composer ? composer.node().text().get() : "";
}

void Score::setMetadata(const std::string &title, const std::string &composer)
{
    pugi::xml_node titleStmt = m_document.select_node("//*[local-name()='titleStmt']").node();
    if (!titleStmt) {
        return;
    }
    snapshot();
    pugi::xml_node titleNode = titleStmt.child("title");
    if (!titleNode) {
        titleNode = titleStmt.prepend_child("title");
    }
    titleNode.text().set(title.empty() ? "Untitled" : title.c_str());
    // Replace any composer
    for (;;) {
        pugi::xml_node old = titleStmt.find_node([](pugi::xml_node node) {
            return std::strcmp(node.name(), "composer") == 0 || std::string_view(node.attribute("role").value()) == "composer";
        });
        if (!old) {
            break;
        }
        pugi::xml_node parent = old.parent();
        parent.remove_child(old);
        if (std::strcmp(parent.name(), "respStmt") == 0 && !parent.first_child()) {
            parent.parent().remove_child(parent);
        }
    }
    if (!composer.empty()) {
        titleStmt.insert_child_after("composer", titleNode).text().set(composer.c_str());
    }
}

// Undo

void Score::snapshot()
{
    m_undo.push_back(mei());
    if (m_undo.size() > MAX_UNDO) {
        m_undo.erase(m_undo.begin());
    }
    m_redo.clear();
}

bool Score::undo()
{
    if (m_undo.empty()) {
        return false;
    }
    std::string current = mei();
    std::string previous = std::move(m_undo.back());
    m_undo.pop_back();
    auto undo = std::move(m_undo);
    auto redo = std::move(m_redo);
    load(previous);
    m_undo = std::move(undo);
    m_redo = std::move(redo);
    m_redo.push_back(std::move(current));
    return true;
}

bool Score::redo()
{
    if (m_redo.empty()) {
        return false;
    }
    std::string current = mei();
    std::string next = std::move(m_redo.back());
    m_redo.pop_back();
    auto undo = std::move(m_undo);
    auto redo = std::move(m_redo);
    load(next);
    m_undo = std::move(undo);
    m_redo = std::move(redo);
    m_undo.push_back(std::move(current));
    return true;
}

// Elements

std::string Score::newId()
{
    for (;;) {
        std::string id = "e";
        for (int n = m_nextId++; n > 0; n /= 36) {
            id += "0123456789abcdefghijklmnopqrstuvwxyz"[n % 36];
        }
        if (m_ids.insert(id).second) {
            return id;
        }
    }
}

pugi::xml_node Score::byId(const std::string &id) const
{
    if (id.empty()) {
        return {};
    }
    return m_document.find_node([&](pugi::xml_node node) { return id == node.attribute("xml:id").value(); });
}

pugi::xml_node Score::ancestor(pugi::xml_node node, const char *name) const
{
    for (; node; node = node.parent()) {
        if (std::strcmp(node.name(), name) == 0) {
            return node;
        }
    }
    return {};
}

// Time

// The meter in force: the last scoreDef before the measure, or the score's
void Score::meterOf(pugi::xml_node measure, int *meterCount, int *meterUnit) const
{
    int count = 4, unit = 4;
    auto readMeter = [&](pugi::xml_node scoreDef) {
        if (scoreDef.attribute("meter.count")) {
            count = scoreDef.attribute("meter.count").as_int(4);
            unit = scoreDef.attribute("meter.unit").as_int(4);
        } else if (pugi::xml_node sig = scoreDef.find_node([](pugi::xml_node n) { return std::strcmp(n.name(), "meterSig") == 0; })) {
            count = sig.attribute("count").as_int(4);
            unit = sig.attribute("unit").as_int(4);
        }
    };
    if (pugi::xml_node score = ancestor(measure, "score")) {
        readMeter(score.child("scoreDef"));
    }
    for (pugi::xml_node previous = measure.previous_sibling(); previous; previous = previous.previous_sibling()) {
        if (std::strcmp(previous.name(), "scoreDef") == 0 && (previous.attribute("meter.count") || previous.child("meterSig"))) {
            readMeter(previous);
            break;
        }
    }
    *meterCount = count;
    *meterUnit = unit;
}

int Score::measureLength(pugi::xml_node measure) const
{
    int count = 4, unit = 4;
    meterOf(measure, &count, &unit);
    if (std::string_view(measure.attribute("metcon").value()) == "false") {
        // A pickup or free measure: as long as its content
        int longest = 0;
        for (pugi::xml_node staff : measure.children("staff")) {
            for (pugi::xml_node layer : staff.children("layer")) {
                int total = 0;
                for (const Event &event : events(layer)) {
                    if (std::strcmp(event.node.name(), "mRest") != 0 && std::strcmp(event.node.name(), "mRpt") != 0) {
                        total += event.length;
                    }
                }
                longest = std::max(longest, total);
            }
        }
        if (longest > 0) {
            return longest;
        }
    }
    return count * WHOLE / std::max(1, unit);
}

int Score::eventLength(pugi::xml_node node) const
{
    const std::string_view name = node.name();
    if (name == "mRest" || name == "mSpace" || name == "mRpt") {
        return measureLength(ancestor(node, "measure"));
    }
    if (name == "tuplet" || name == "beam") {
        int total = 0;
        for (pugi::xml_node child : node.children()) {
            total += eventLength(child);
        }
        if (name == "tuplet") {
            const int num = node.attribute("num").as_int(3);
            const int numbase = node.attribute("numbase").as_int(2);
            total = total * numbase / std::max(1, num);
        }
        return total;
    }
    if (name == "note" || name == "rest" || name == "chord" || name == "space") {
        if (name == "note" && std::strcmp(node.parent().name(), "chord") == 0) {
            return 0;
        }
        return durationTicks(node.attribute("dur").as_int(4), node.attribute("dots").as_int(0));
    }
    return 0;
}

// The events of a layer in order, looking inside beams
std::vector<Score::Event> Score::events(pugi::xml_node layer, bool intoTuplets) const
{
    std::vector<Event> list;
    int position = 0;
    auto add = [&](auto &self, pugi::xml_node parent) -> void {
        for (pugi::xml_node child : parent.children()) {
            if (std::strcmp(child.name(), "beam") == 0 || (intoTuplets && std::strcmp(child.name(), "tuplet") == 0)) {
                self(self, child);
            } else if (isEvent(child.name())) {
                const int length = eventLength(child);
                list.push_back({ child, position, length });
                position += length;
            }
        }
    };
    add(add, layer);
    return list;
}

void Score::fillWithRests(pugi::xml_node after, int position, int ticks)
{
    // Each rest is the longest that fits and starts on a multiple of its own
    // length, so rests follow the beats: after a 16th on a beat, a 16th rest
    // then an eighth rest
    pugi::xml_node previous = after;
    while (ticks > 0) {
        int duration = 64;
        for (int candidate = 1; candidate <= 64; candidate *= 2) {
            const int length = durationTicks(candidate, 0);
            if (length <= ticks && position % length == 0) {
                duration = candidate;
                break;
            }
        }
        pugi::xml_node rest = previous.parent().insert_child_after("rest", previous);
        rest.append_attribute("xml:id") = newId().c_str();
        rest.append_attribute("dur") = duration;
        const int length = durationTicks(duration, 0);
        ticks -= length;
        position += length;
        previous = rest;
    }
}

pugi::xml_node Score::replaceEvent(pugi::xml_node event, const char *name, int duration, int dots)
{
    pugi::xml_node layer = ancestor(event, "layer");
    pugi::xml_node measure = ancestor(event, "measure");
    if (!layer || !measure) {
        return {};
    }
    // Inside a tuplet, events keep their length: only what they are changes
    if (ancestor(event.parent(), "tuplet")) {
        pugi::xml_node node = event.parent().insert_child_before(name, event);
        node.append_attribute("xml:id") = newId().c_str();
        node.append_attribute("dur") = event.attribute("dur").as_int(4);
        if (event.attribute("dots").as_int() > 0) {
            node.append_attribute("dots") = event.attribute("dots").as_int();
        }
        const std::string oldRef = std::string("#") + event.attribute("xml:id").value();
        const std::string newRef = std::string("#") + node.attribute("xml:id").value();
        for (const pugi::xpath_node &found : m_document.select_nodes("//*[@startid or @endid]")) {
            for (const char *attributeName : { "startid", "endid" }) {
                if (pugi::xml_attribute attribute = found.node().attribute(attributeName); oldRef == attribute.value()) {
                    attribute.set_value(newRef.c_str());
                }
            }
        }
        event.parent().remove_child(event);
        return node;
    }
    const std::vector<Event> list = events(layer);
    const auto it = std::find_if(list.begin(), list.end(), [&](const Event &e) { return e.node == event; });
    if (it == list.end()) {
        return {};
    }
    const int available = measureLength(measure) - it->start;
    int length = durationTicks(duration, dots);
    if (length > available) {
        duration = fittingDuration(available);
        dots = 0;
        length = durationTicks(duration, 0);
    }

    pugi::xml_node node = event.parent().insert_child_before(name, event);
    node.append_attribute("xml:id") = newId().c_str();
    node.append_attribute("dur") = duration;
    if (dots > 0) {
        node.append_attribute("dots") = dots;
    }
    const int oldLength = it->length;
    // Slurs and dynamics attached to the event now attach to its replacement
    const std::string oldRef = std::string("#") + event.attribute("xml:id").value();
    const std::string newRef = std::string("#") + node.attribute("xml:id").value();
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[@startid or @endid]")) {
        for (const char *name : { "startid", "endid" }) {
            if (pugi::xml_attribute attribute = found.node().attribute(name); oldRef == attribute.value()) {
                attribute.set_value(newRef.c_str());
            }
        }
    }
    event.parent().remove_child(event);

    if (length <= oldLength) {
        fillWithRests(node, it->start + length, oldLength - length);
    } else {
        // Take the time from the following events
        int needed = length - oldLength;
        for (auto next = it + 1; next != list.end() && needed > 0; ++next) {
            const int nextLength = next->length;
            next->node.parent().remove_child(next->node);
            if (nextLength > needed) {
                fillWithRests(node, it->start + length, nextLength - needed);
            }
            needed -= std::min(needed, nextLength);
        }
    }
    return node;
}

// Beams: regrouped by beat after every edit

void Score::unwrapBeams(pugi::xml_node layer)
{
    for (pugi::xml_node beam = layer.child("beam"); beam;) {
        pugi::xml_node next = beam.next_sibling("beam");
        while (pugi::xml_node child = beam.first_child()) {
            layer.insert_move_before(child, beam);
        }
        layer.remove_child(beam);
        beam = next;
    }
}

void Score::beam(pugi::xml_node layer)
{
    unwrapBeams(layer);
    // Triplets of eighths or shorter are beamed together
    for (pugi::xml_node tuplet : layer.children("tuplet")) {
        unwrapBeams(tuplet);
        bool beamable = std::distance(tuplet.children().begin(), tuplet.children().end()) >= 2;
        for (pugi::xml_node child : tuplet.children()) {
            const std::string_view name = child.name();
            beamable = beamable && (name == "note" || name == "chord") && child.attribute("dur").as_int(4) >= 8;
        }
        if (beamable) {
            pugi::xml_node beamNode = tuplet.prepend_child("beam");
            beamNode.append_attribute("xml:id") = newId().c_str();
            while (beamNode.next_sibling()) {
                beamNode.append_move(beamNode.next_sibling());
            }
        }
    }
    pugi::xml_node measure = ancestor(layer, "measure");
    int count = 4, unit = 4;
    if (pugi::xml_node score = ancestor(measure, "score")) {
        count = score.child("scoreDef").attribute("meter.count").as_int(4);
        unit = score.child("scoreDef").attribute("meter.unit").as_int(4);
    }
    // Compound meters group eighths by three
    const int beat = (unit == 8 && count % 3 == 0) ? 3 * WHOLE / 8 : WHOLE / std::max(1, unit);

    std::vector<pugi::xml_node> group;
    int groupBeat = -1;
    auto flush = [&] {
        if (group.size() >= 2) {
            pugi::xml_node beamNode = layer.insert_child_before("beam", group.front());
            beamNode.append_attribute("xml:id") = newId().c_str();
            for (pugi::xml_node node : group) {
                beamNode.append_move(node);
            }
        }
        group.clear();
    };
    for (const Event &event : events(layer)) {
        const std::string_view name = event.node.name();
        const bool beamable = (name == "note" || name == "chord") && event.node.attribute("dur").as_int(4) >= 8
            && event.node.parent() == layer;
        const int eventBeat = event.start / beat;
        const bool fits = event.start + event.length <= (eventBeat + 1) * beat;
        if (!beamable || !fits || eventBeat != groupBeat) {
            flush();
        }
        if (beamable && fits) {
            group.push_back(event.node);
            groupBeat = eventBeat;
        } else {
            groupBeat = -1;
        }
    }
    flush();
}

void Score::beamAll()
{
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[local-name()='layer']")) {
        beam(found.node());
    }
    removeOrphans(m_document);
}

// Slurs and dynamics whose notes are gone go too. The ids are gathered once:
// looking each up walks the whole document
void Score::removeOrphans(pugi::xml_node root)
{
    std::unordered_set<std::string> ids;
    for (const pugi::xpath_node &found : root.select_nodes("//*[@xml:id]")) {
        ids.insert(found.node().attribute("xml:id").value());
    }
    std::vector<pugi::xml_node> orphans;
    for (const pugi::xpath_node &found : root.select_nodes("//*[@startid or @endid]")) {
        for (const char *name : { "startid", "endid" }) {
            const std::string ref = found.node().attribute(name).value();
            if (!ref.empty() && ref[0] == '#' && !ids.contains(ref.substr(1))) {
                orphans.push_back(found.node());
                break;
            }
        }
    }
    for (pugi::xml_node orphan : orphans) {
        orphan.parent().remove_child(orphan);
    }
}

// Verovio's automatic header puts the title on the first page and page
// numbers on the others; an encoded one keeps excerpts laid out like the full
// score: the excerpt of a later page has no header, as that page has none
void Score::addPageHeader(pugi::xml_node root)
{
    pugi::xml_node scoreDef = root.select_node("//*[local-name()='score']/*[local-name()='scoreDef']").node();
    if (!scoreDef || scoreDef.child("pgHead")) {
        return;
    }
    const pugi::xpath_node title = root.select_node("//*[local-name()='titleStmt']/*[local-name()='title']");
    const pugi::xpath_node composer = root.select_node("//*[local-name()='titleStmt']//*[local-name()='composer' or @role='composer']");
    pugi::xml_node head = scoreDef.prepend_child("pgHead");
    head.append_attribute("func") = "first";
    pugi::xml_node centre = head.append_child("rend");
    centre.append_attribute("halign") = "center";
    centre.append_attribute("valign") = "top";
    pugi::xml_node large = centre.append_child("rend");
    large.append_attribute("fontsize") = "x-large";
    large.text().set(title ? title.node().text().get() : "");
    if (composer && *composer.node().text().get()) {
        pugi::xml_node right = head.append_child("rend");
        right.append_attribute("halign") = "right";
        right.append_attribute("valign") = "bottom";
        right.text().set(composer.node().text().get());
    }
}

std::string Score::engravingMei() const
{
    pugi::xml_document copy;
    copy.reset(m_document);
    addPageHeader(copy);
    addTablature(copy);
    transposeStaves(copy);
    hideParts(copy);
    joinRests(copy);
    std::ostringstream out;
    copy.save(out, "", pugi::format_raw, pugi::encoding_utf8);
    return out.str();
}

std::vector<std::string> Score::measureIds() const
{
    std::vector<std::string> ids;
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[local-name()='measure']")) {
        ids.push_back(found.node().attribute("xml:id").value());
    }
    return ids;
}

std::string Score::excerpt(const std::string &firstMeasure, const std::string &endMeasure) const
{
    pugi::xml_document copy;
    copy.reset(m_document);
    addTablature(copy); // from the score's start: a fret follows the previous one
    pugi::xml_node section = copy.select_node("//*[local-name()='section']").node();
    pugi::xml_node scoreDef = copy.select_node("//*[local-name()='score']/*[local-name()='scoreDef']").node();
    if (!section || !scoreDef) {
        return mei();
    }
    auto staffDefOf = [&](const std::string &n) {
        return scoreDef.find_node([&](pugi::xml_node node) {
            return std::strcmp(node.name(), "staffDef") == 0 && n == node.attribute("n").value();
        });
    };
    auto setAttribute = [](pugi::xml_node node, const char *name, const char *value) {
        node.remove_attribute(name);
        node.append_attribute(name) = value;
    };
    // Carries what changes before the excerpt into its scoreDef
    auto carry = [&](pugi::xml_node node) {
        const std::string_view name = node.name();
        if (name == "scoreDef") {
            for (pugi::xml_attribute attribute : node.attributes()) {
                if (std::string_view(attribute.name()) != "xml:id") {
                    setAttribute(scoreDef, attribute.name(), attribute.value());
                }
            }
            for (const pugi::xpath_node &found : node.select_nodes(".//*[local-name()='staffDef']")) {
                pugi::xml_node def = found.node();
                if (pugi::xml_node target = staffDefOf(def.attribute("n").value())) {
                    for (pugi::xml_attribute attribute : def.attributes()) {
                        if (std::string_view(attribute.name()) != "xml:id") {
                            setAttribute(target, attribute.name(), attribute.value());
                        }
                    }
                }
            }
            return;
        }
        if (name == "measure") {
            // The last clef of each staff
            for (pugi::xml_node staff : node.children("staff")) {
                for (const pugi::xpath_node &found : staff.select_nodes(".//*[local-name()='clef']")) {
                    pugi::xml_node clef = found.node();
                    if (pugi::xml_node target = staffDefOf(staff.attribute("n").value())) {
                        target.remove_child("clef");
                        for (const char *attribute : { "clef.shape", "clef.line", "clef.dis", "clef.dis.place" }) {
                            target.remove_attribute(attribute);
                        }
                        setAttribute(target, "clef.shape", clef.attribute("shape").value());
                        setAttribute(target, "clef.line", clef.attribute("line").value());
                        if (clef.attribute("dis")) {
                            setAttribute(target, "clef.dis", clef.attribute("dis").value());
                            setAttribute(target, "clef.dis.place", clef.attribute("dis.place").value());
                        }
                    }
                }
            }
        }
    };
    // Before the excerpt: carried, then removed; after it: removed
    bool inside = false;
    bool after = false;
    bool atStart = true;   // the excerpt starts the score
    bool meterChange = false; // a new meter where the excerpt starts
    std::vector<pugi::xml_node> removed;
    for (pugi::xml_node child : section.children()) {
        const bool isMeasure = std::strcmp(child.name(), "measure") == 0;
        const std::string id = child.attribute("xml:id").value();
        if (isMeasure && id == firstMeasure) {
            inside = true;
        }
        if (isMeasure && !endMeasure.empty() && id == endMeasure) {
            after = true;
        }
        if (!inside) {
            if (isMeasure) {
                atStart = false;
                meterChange = false;
            } else if (std::strcmp(child.name(), "scoreDef") == 0 && (child.attribute("meter.count") || child.child("meterSig"))) {
                meterChange = true;
            }
            carry(child);
            removed.push_back(child);
        } else if (after) {
            removed.push_back(child);
        }
    }
    for (pugi::xml_node node : removed) {
        section.remove_child(node);
    }
    // The meter is only shown where it starts or changes, as in the score;
    // the page header only on the first page
    if (!atStart) {
        if (!meterChange) {
            // Verovio draws a hidden meter at the start of an excerpt anyway:
            // the excerpt goes without (its measures don't need it to lay out)
            for (const char *name : { "meter.count", "meter.unit", "meter.sym", "meter.form", "meter.visible" }) {
                scoreDef.remove_attribute(name);
            }
            while (pugi::xml_node sig = scoreDef.find_node([](pugi::xml_node n) { return std::strcmp(n.name(), "meterSig") == 0; })) {
                sig.parent().remove_child(sig);
            }
        }
        scoreDef.remove_child("pgHead");
        // Staves are named in full on the score's first system only, the
        // others have the short names
        std::vector<pugi::xml_node> labels;
        for (const pugi::xpath_node &found : scoreDef.select_nodes(".//*[local-name()='label' or local-name()='labelAbbr']")) {
            labels.push_back(found.node());
        }
        for (pugi::xml_node label : labels) {
            if (std::strcmp(label.name(), "label") == 0) {
                label.parent().remove_child(label);
            } else {
                label.set_name("label");
            }
        }
    } else {
        addPageHeader(copy);
    }
    // Ties from or into measures left out
    for (const pugi::xpath_node &found : copy.select_nodes("//*[@tie]")) {
        pugi::xml_node note = found.node();
        const std::string tie = note.attribute("tie").value();
        if (tie == "t") {
            note.remove_attribute("tie");
        } else if (tie == "m") {
            note.attribute("tie").set_value("i");
        }
    }
    transposeStaves(copy);
    hideParts(copy);
    joinRests(copy);
    removeOrphans(copy);
    std::ostringstream out;
    copy.save(out, "", pugi::format_raw, pugi::encoding_utf8);
    return out.str();
}

// What's shown

void Score::setHidden(const std::set<int> &staves, bool chordSymbols)
{
    m_hiddenStaves = staves;
    m_chordSymbolsHidden = chordSymbols;
    // Never all of them
    if (int(m_hiddenStaves.size()) >= int(staffList().size())) {
        m_hiddenStaves.clear();
    }
}

bool Score::onHiddenStaff(const std::string &id) const
{
    pugi::xml_node staff = ancestor(byId(id), "staff");
    return staff && m_hiddenStaves.count(staff.attribute("n").as_int());
}

std::vector<std::pair<int, std::string>> Score::staffList() const
{
    static const std::map<std::string, std::string> clefNames = { { "treble", "Treble" }, { "bass", "Bass" },
        { "treble8vb", "Treble 8vb" }, { "bass8vb", "Bass 8vb" }, { "alto", "Alto" }, { "tenor", "Tenor" } };
    std::vector<std::pair<int, std::string>> list;
    pugi::xml_node firstMeasure = m_document.select_node("//*[local-name()='measure']").node();
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[local-name()='score']/*[local-name()='scoreDef']//*[local-name()='staffDef']")) {
        pugi::xml_node def = found.node();
        const int n = def.attribute("n").as_int();
        std::string name = def.child("label").text().get();
        if (name.empty()) {
            name = def.attribute("label").value();
        }
        if (name.empty()) {
            name = def.child("labelAbbr").text().get();
        }
        if (name.empty()) {
            const std::string shape = def.child("clef") ? def.child("clef").attribute("shape").value() : def.attribute("clef.shape").value();
            pugi::xml_node staff = firstMeasure.find_child_by_attribute("staff", "n", def.attribute("n").value());
            const auto clef = clefNames.find(staff ? clefOf(staff) : "");
            name = shape == "perc" ? "Percussion" : shape == "TAB" ? "Tab" : clef != clefNames.end() ? clef->second : "Staff";
        }
        list.emplace_back(n, name);
    }
    // Two staves of the same name are told apart by their number
    for (auto &[n, name] : list) {
        int same = 0;
        for (const auto &other : list) {
            same += other.second == name;
        }
        if (same > 1) {
            name += " " + std::to_string(n);
        }
    }
    return list;
}

// The beat a control event (a chord symbol…) is on, from 1, or 0 if unknown
double Score::beatOf(pugi::xml_node measure, pugi::xml_node control) const
{
    if (control.attribute("tstamp")) {
        return control.attribute("tstamp").as_double();
    }
    const std::string start = std::string(control.attribute("startid").value()).substr(control.attribute("startid") ? 1 : 0);
    if (start.empty()) {
        return 0;
    }
    int count = 4, unit = 4;
    meterOf(measure, &count, &unit);
    for (pugi::xml_node staff : measure.children("staff")) {
        for (pugi::xml_node layer : staff.children("layer")) {
            for (const Event &event : events(layer, true)) {
                if (start == event.node.attribute("xml:id").value() || event.node.find_child_by_attribute("xml:id", start.c_str())) {
                    return 1 + double(event.start) * unit / WHOLE;
                }
            }
        }
    }
    return 0;
}

std::string Score::chordShownAt(const std::string &eventId) const
{
    const std::string own = textOf(eventId, "harm");
    if (!own.empty() || m_hiddenStaves.empty() || m_chordSymbolsHidden) {
        return own;
    }
    // One lent by a hidden staff, at the same beat
    pugi::xml_node event = eventOf(byId(eventId));
    pugi::xml_node measure = ancestor(event, "measure");
    if (!measure) {
        return "";
    }
    int source = 0;
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[local-name()='harm']")) {
        const int n = found.node().attribute("staff").as_int();
        if (m_hiddenStaves.count(n) && (!source || n < source)) {
            source = n;
        }
    }
    int count = 4, unit = 4;
    meterOf(measure, &count, &unit);
    double beat = 0;
    for (const Event &e : events(event.parent(), true)) {
        if (e.node == event) {
            beat = 1 + double(e.start) * unit / WHOLE;
        }
    }
    for (pugi::xml_node harm : measure.children("harm")) {
        if (harm.attribute("staff").as_int() == source && std::abs(beatOf(measure, harm) - beat) < 0.01) {
            return harm.text().get();
        }
    }
    return "";
}

std::vector<std::pair<double, pugi::xml_node>> Score::chordsShown(pugi::xml_node measure) const
{
    int source = 0; // the top hidden staff with chord symbols
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[local-name()='harm']")) {
        const int n = found.node().attribute("staff").as_int();
        if (m_hiddenStaves.count(n) && (!source || n < source)) {
            source = n;
        }
    }
    std::vector<std::pair<int, pugi::xml_node>> candidates; // by preference
    for (pugi::xml_node harm : measure.children("harm")) {
        const int n = harm.attribute("staff").as_int();
        if (!m_hiddenStaves.count(n)) {
            candidates.push_back({ n, harm });
        } else if (n == source) {
            candidates.push_back({ 1000 + n, harm });
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    std::vector<std::pair<double, pugi::xml_node>> shown;
    for (const auto &[rank, harm] : candidates) {
        const double beat = beatOf(measure, harm);
        if (beat <= 0) {
            continue;
        }
        if (std::none_of(shown.begin(), shown.end(), [&](const auto &other) { return std::abs(other.first - beat) < 0.01; })) {
            shown.push_back({ beat, harm });
        }
    }
    std::sort(shown.begin(), shown.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    return shown;
}

std::string Score::chordGrid() const
{
    auto escaped = [](const std::string &text) {
        std::string out;
        for (char c : text) {
            if (c == '"' || c == '\\') {
                out += '\\';
            }
            out += c;
        }
        return out;
    };
    auto number = [](double value) {
        char text[32];
        return std::string(text, std::to_chars(text, text + sizeof text, value).ptr);
    };
    std::ostringstream out;
    out << "[";
    bool first = true;
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[local-name()='measure']")) {
        pugi::xml_node measure = found.node();
        int count = 4, unit = 4;
        meterOf(measure, &count, &unit);
        // The beats it holds: a pickup or free measure, as long as its content
        const int beats = std::max(1, int(std::lround(double(measureLength(measure)) * unit / WHOLE)));
        std::string rehearsal, text;
        for (pugi::xml_node reh : measure.children("reh")) {
            rehearsal = reh.text().get();
        }
        // Its text, such as an ending's number
        for (pugi::xml_node dir : measure.children("dir")) {
            text += (text.empty() ? "" : " ") + std::string(dir.text().get());
        }
        out << (first ? "" : ",") << R"({"id":")" << measure.attribute("xml:id").value() << R"(","n":")"
            << escaped(measure.attribute("n").value()) << R"(","beats":)" << beats << R"(,"unit":)" << unit
            << R"(,"marks":")" << stageMarksOf(measure) << R"(","left":")"
            << measure.attribute("left").value() << R"(","right":")" << measure.attribute("right").value()
            << R"(","rehearsal":")" << escaped(rehearsal) << R"(","text":")" << escaped(text) << R"(","chords":[)";
        bool firstChord = true;
        for (const auto &[beat, harm] : chordsShown(measure)) {
            out << (firstChord ? "" : ",") << R"({"beat":)" << number(beat) << R"(,"text":")" << escaped(harm.text().get()) << R"("})";
            firstChord = false;
        }
        // The staves shown all repeat the measure before (%)
        bool repeat = false, other = false;
        for (pugi::xml_node staff : measure.children("staff")) {
            if (!m_hiddenStaves.count(staff.attribute("n").as_int())) {
                (staff.child("layer").child("mRpt") ? repeat : other) = true;
            }
        }
        out << R"(],"repeat":)" << (repeat && !other ? "true" : "false") << "}";
        first = false;
    }
    out << "]";
    return out.str();
}

std::string Score::setChordAt(const std::string &measureId, double beat, const std::string &symbol)
{
    pugi::xml_node measure = byId(measureId);
    if (!measure || std::strcmp(measure.name(), "measure") != 0 || beat < 1) {
        return "";
    }
    snapshot();
    return placeChord(measure, beat, symbol);
}

std::string Score::setChordsIn(const std::string &measureId, const std::vector<std::string> &chords)
{
    pugi::xml_node measure = byId(measureId);
    if (!measure || std::strcmp(measure.name(), "measure") != 0) {
        return "";
    }
    snapshot();
    std::string selected = measureId;
    for (const auto &[beat, harm] : chordsShown(measure)) {
        measure.remove_child(harm);
    }
    int count = 4, unit = 4;
    meterOf(measure, &count, &unit);
    const int beats = std::max(1, int(std::lround(double(measureLength(measure)) * unit / WHOLE)));
    for (size_t i = 0; i < chords.size(); i++) {
        const double beat = 1 + std::floor(double(i) * beats / chords.size());
        const std::string id = placeChord(measure, beat, chords[i]);
        if (i == 0) {
            selected = id;
        }
    }
    return selected;
}

std::string Score::placeChord(pugi::xml_node measure, double beat, const std::string &symbol)
{
    const std::string measureId = measure.attribute("xml:id").value();
    // The chord symbol shown there, and the staff it's on
    pugi::xml_node replaced;
    for (const auto &[at, harm] : chordsShown(measure)) {
        if (std::abs(at - beat) < 0.01) {
            replaced = harm;
        }
    }
    int staffN = replaced ? replaced.attribute("staff").as_int() : 0;
    if (!staffN) {
        for (const auto &[n, name] : staffList()) {
            if (!m_hiddenStaves.count(n)) {
                staffN = n;
                break;
            }
        }
    }
    int count = 4, unit = 4;
    meterOf(measure, &count, &unit);
    // On the event starting on that beat, if there's one
    std::string selected;
    pugi::xml_node event;
    if (pugi::xml_node staff = measure.find_child_by_attribute("staff", "n", std::to_string(staffN).c_str())) {
        for (const Event &e : events(staff.child("layer"), true)) {
            const double at = 1 + double(e.start) * unit / WHOLE;
            if (selected.empty()) {
                selected = e.node.attribute("xml:id").value();
            }
            if (std::abs(at - beat) < 0.01 && std::strcmp(e.node.name(), "space") != 0) {
                event = e.node;
                selected = e.node.attribute("xml:id").value();
            }
        }
    }
    if (replaced) {
        measure.remove_child(replaced);
    }
    if (!symbol.empty()) {
        pugi::xml_node harm = measure.append_child("harm");
        harm.append_attribute("xml:id") = newId().c_str();
        harm.append_attribute("staff") = staffN;
        if (event) {
            harm.append_attribute("startid") = (std::string("#") + event.attribute("xml:id").value()).c_str();
        } else {
            char text[32];
            harm.append_attribute("tstamp") = std::string(text, std::to_chars(text, text + sizeof text, beat).ptr).c_str();
        }
        harm.text().set(symbol.c_str());
    }
    return selected.empty() ? measureId : selected;
}

// Takes the hidden staves out of an engraving copy, with what's attached to
// them alone. Chord symbols, tempos and rehearsal marks of a hidden staff go
// to the top staff shown, at the same beat, unless chord symbols are hidden,
// or the staves shown have their own.
// Transposing instruments: semitones written above concert pitch
namespace {
int transposition(const std::string &instrument)
{
    static const std::map<std::string, int> semitones = { { "Bb", 2 }, { "Eb", 9 }, { "F", 7 }, { "A", 3 } };
    const auto found = semitones.find(instrument);
    return found == semitones.end() ? 0 : found->second;
}

// The interval's letter names, for each number of semitones: a minor third
// moves C to E♭, not D♯
constexpr int INTERVAL_STEPS[12] = { 0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6 };

// The alteration a key gives a letter
int keyAlter(char letter, int fifths)
{
    const char *sharps = "fcgdaeb", *flats = "beadgcf";
    if (fifths > 0) {
        return std::strchr(sharps, letter) && std::strchr(sharps, letter) - sharps < fifths ? 1 : 0;
    }
    return fifths < 0 && std::strchr(flats, letter) && std::strchr(flats, letter) - flats < -fifths ? -1 : 0;
}
} // namespace

void Score::setTransposed(int staff, const std::string &instrument)
{
    if (transposition(instrument)) {
        m_transposed[staff] = instrument;
    } else {
        m_transposed.erase(staff);
    }
}

std::string Score::transposedOf(int staff) const
{
    const auto found = m_transposed.find(staff);
    return found == m_transposed.end() ? "" : found->second;
}

int Score::writtenSteps(pugi::xml_node staff) const
{
    return INTERVAL_STEPS[transposition(transposedOf(staff.attribute("n").as_int()))];
}

// Transposed staves, written for their instrument: their notes, key and
// chord symbols
void Score::transposeStaves(pugi::xml_node root) const
{
    if (m_transposed.empty()) {
        return;
    }
    static const char *accidentals[5] = { "ff", "f", "n", "s", "ss" };
    static const int naturals[7] = { 0, 2, 4, 5, 7, 9, 11 };
    static const char *roots[12] = { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    auto alterOf = [](std::string_view accid) {
        return accid == "s" ? 1 : accid == "f" ? -1 : accid == "ss" || accid == "x" ? 2 : accid == "ff" ? -2 : 0;
    };
    const int concertKey = keyFifths();
    for (const auto &[n, instrument] : m_transposed) {
        const int semitones = transposition(instrument);
        const int steps = INTERVAL_STEPS[semitones];
        int fifths = ((concertKey + 7 * semitones) % 12 + 12) % 12;
        if (fifths > 6) {
            fifths -= 12;
        }
        const std::string number = std::to_string(n);
        for (const pugi::xpath_node &found : root.select_nodes("//*[local-name()='staffDef']")) {
            if (number == found.node().attribute("n").value()) {
                found.node().remove_attribute("keysig");
                found.node().append_attribute("keysig") = keysig(fifths).c_str();
            }
        }
        for (const pugi::xpath_node &found : root.select_nodes("//*[local-name()='staff']")) {
            if (number != found.node().attribute("n").value()) {
                continue;
            }
            for (const pugi::xpath_node &noteFound : found.node().select_nodes(".//*[local-name()='note']")) {
                pugi::xml_node note = noteFound.node();
                const int midi = midiOf(note) + semitones;
                const int step = noteStep(note) + steps;
                const char letter = LETTERS[step % 7];
                const int alter = std::clamp(midi - ((step / 7 + 1) * 12 + naturals[step % 7]), -2, 2);
                const bool shown = note.attribute("accid") || alter != keyAlter(letter, fifths);
                for (const char *attribute : { "pname", "oct", "accid", "accid.ges" }) {
                    note.remove_attribute(attribute);
                }
                note.append_attribute("pname") = std::string(1, letter).c_str();
                note.append_attribute("oct") = step / 7;
                note.append_attribute(shown ? "accid" : "accid.ges") = accidentals[alter + 2];
            }
        }
        // Its chord symbols
        auto moveRoot = [&](const std::string &symbol, std::size_t at, std::string *out) -> std::size_t {
            if (at >= symbol.size() || !std::strchr("ABCDEFG", symbol[at])) {
                return at;
            }
            int value = naturals[std::strchr(LETTERS, std::tolower(symbol[at])) - LETTERS];
            std::size_t end = at + 1;
            if (end < symbol.size() && (symbol[end] == '#' || symbol[end] == 'b')) {
                value += symbol[end] == '#' ? 1 : -1;
                end++;
            }
            *out += roots[(value + semitones + 12) % 12];
            return end;
        };
        for (const pugi::xpath_node &found : root.select_nodes("//*[local-name()='harm']")) {
            pugi::xml_node harm = found.node();
            if (number != harm.attribute("staff").value()) {
                continue;
            }
            const std::string symbol = harm.text().get();
            std::string out;
            std::size_t at = moveRoot(symbol, 0, &out);
            const std::size_t slash = symbol.find('/', at);
            out += symbol.substr(at, slash == std::string::npos ? std::string::npos : slash + 1 - at);
            if (slash != std::string::npos) {
                const std::size_t end = moveRoot(symbol, slash + 1, &out);
                out += symbol.substr(end);
            }
            harm.text().set(out.c_str());
        }
    }
}

// Measures of rest on every staff shown, in a row, with nothing written on
// them, as one measure with a rest counting them; it keeps the first one's
// ids, so taps on it reach the first measure
void Score::joinRests(pugi::xml_node root) const
{
    if (!m_multiRests) {
        return;
    }
    auto resting = [](pugi::xml_node measure) {
        if (measure.attribute("left") || std::string_view(measure.attribute("metcon").value()) == "false") {
            return false;
        }
        bool rest = false;
        for (pugi::xml_node child : measure.children()) {
            if (std::strcmp(child.name(), "staff") != 0) {
                return false; // a chord symbol, a dynamic…
            }
            for (pugi::xml_node layer : child.children("layer")) {
                for (pugi::xml_node event : layer.children()) {
                    const std::string_view name = event.name();
                    if (name != "mRest" && name != "mSpace") {
                        return false;
                    }
                    rest = rest || name == "mRest";
                }
            }
        }
        return rest;
    };
    for (const pugi::xpath_node &found : root.select_nodes("//*[local-name()='section']")) {
        pugi::xml_node measure = found.node().child("measure");
        while (measure) {
            std::vector<pugi::xml_node> run;
            pugi::xml_node next = measure;
            // Consecutive measures, none ending on a barline but the last
            while (next && std::strcmp(next.name(), "measure") == 0 && resting(next)) {
                run.push_back(next);
                const bool barline = bool(next.attribute("right"));
                next = next.next_sibling();
                if (barline) {
                    break;
                }
            }
            if (run.size() >= 2) {
                for (const pugi::xpath_node &rest : run.front().select_nodes(".//*[local-name()='mRest']")) {
                    rest.node().set_name("multiRest");
                    rest.node().append_attribute("num") = int(run.size());
                }
                if (pugi::xml_attribute right = run.back().attribute("right")) {
                    run.front().append_attribute("right") = right.value();
                }
                for (size_t i = 1; i < run.size(); i++) {
                    run[i].parent().remove_child(run[i]);
                }
            }
            if (run.empty()) {
                measure = measure.next_sibling("measure");
            } else if (next && std::strcmp(next.name(), "measure") == 0) {
                measure = next;
            } else {
                measure = next ? next.next_sibling("measure") : pugi::xml_node(); // past a change of key or meter
            }
        }
    }
}

void Score::hideParts(pugi::xml_node root) const
{
    if (m_hiddenStaves.empty() && !m_chordSymbolsHidden) {
        return;
    }
    auto hidden = [&](const char *staves) {
        std::istringstream in(staves);
        bool any = false;
        for (int n; in >> n;) {
            if (!m_hiddenStaves.count(n)) {
                return false;
            }
            any = true;
        }
        return any;
    };
    int topShown = 0;
    for (const auto &[n, name] : staffList()) {
        if (!m_hiddenStaves.count(n)) {
            topShown = n;
            break;
        }
    }
    // Where each of those comes from: the top hidden staff that has some lends
    // them, except at the beats where a staff shown has its own. Parts often
    // repeat the chord symbols, transposed: only one set is shown.
    std::map<std::string, int> source;
    for (const char *kind : { "harm", "tempo", "reh" }) {
        for (const pugi::xpath_node &found : root.select_nodes((std::string("//*[local-name()='") + kind + "']").c_str())) {
            std::istringstream in(found.node().attribute("staff").value());
            for (int n; in >> n;) {
                if (m_hiddenStaves.count(n) && (!source[kind] || n < source[kind])) {
                    source[kind] = n;
                }
            }
        }
    }
    auto fromSource = [&](pugi::xml_node node) {
        std::istringstream in(node.attribute("staff").value());
        int n = 0;
        in >> n;
        return n == source[node.name()];
    };
    std::vector<pugi::xml_node> removed;
    for (const pugi::xpath_node &found : root.select_nodes("//*[local-name()='staffDef']")) {
        if (m_hiddenStaves.count(found.node().attribute("n").as_int())) {
            removed.push_back(found.node());
        }
    }
    for (const pugi::xpath_node &found : root.select_nodes("//*[local-name()='measure']")) {
        pugi::xml_node measure = found.node();
        // The beats where staves shown have their own
        std::set<std::pair<std::string, int>> taken;
        for (pugi::xml_node child : measure.children()) {
            const std::string_view name = child.name();
            if ((name == "harm" || name == "tempo" || name == "reh") && !hidden(child.attribute("staff").value())) {
                taken.insert({ std::string(name), int(std::lround(beatOf(measure, child) * 100)) });
            }
        }
        for (pugi::xml_node child : measure.children()) {
            const std::string_view name = child.name();
            const bool shared = name == "harm" || name == "tempo" || name == "reh" || name == "repeatMark";
            if (name == "harm" && m_chordSymbolsHidden) {
                removed.push_back(child);
            } else if (name == "staff" && m_hiddenStaves.count(child.attribute("n").as_int())) {
                removed.push_back(child);
            } else if (shared && hidden(child.attribute("staff").value())) {
                // Chord symbols, tempos and rehearsal marks are for everyone:
                // at their event's beat, on the top staff shown
                const double beat = beatOf(measure, child);
                if (!fromSource(child) || beat <= 0 || taken.count({ std::string(name), int(std::lround(beat * 100)) })) {
                    removed.push_back(child);
                    continue;
                }
                child.remove_attribute("startid");
                child.remove_attribute("tstamp");
                char text[32];
                const auto end = std::to_chars(text, text + sizeof text, beat).ptr;
                child.append_attribute("tstamp") = std::string(text, end).c_str();
                child.attribute("staff").set_value(topShown);
            } else if (name != "staff" && child.attribute("staff") && hidden(child.attribute("staff").value())) {
                removed.push_back(child);
            }
        }
    }
    for (pugi::xml_node node : removed) {
        node.parent().remove_child(node);
    }
    // Staff groups left with nothing in them
    for (bool again = true; again;) {
        again = false;
        for (const pugi::xpath_node &found : root.select_nodes("//*[local-name()='staffGrp']")) {
            if (!found.node().find_child([](pugi::xml_node n) { return std::strcmp(n.name(), "staffDef") == 0 || std::strcmp(n.name(), "staffGrp") == 0; })
                && std::strcmp(found.node().parent().name(), "scoreDef") != 0) {
                found.node().parent().remove_child(found.node());
                again = true;
                break;
            }
        }
    }
}

// Tablature

namespace {

// Tunings, from the top string (course 1), as sounding pitches
const std::map<std::string, std::vector<std::string>> &tunings()
{
    static const std::map<std::string, std::vector<std::string>> list = {
        { "bass4", { "g2", "d2", "a1", "e1" } },
        { "guitar6", { "e4", "b3", "g3", "d3", "a2", "e2" } },
    };
    return list;
}

constexpr int NATURALS[7] = { 0, 2, 4, 5, 7, 9, 11 };
constexpr int HIGHEST_FRET = 24;

// "g2" -> its MIDI number
int midiOfName(const std::string &name)
{
    const char *letter = std::strchr(LETTERS, name.empty() ? 'x' : name[0]);
    if (!letter || name.size() < 2) {
        return 0;
    }
    return (std::atoi(name.c_str() + 1) + 1) * 12 + NATURALS[letter - LETTERS];
}

std::vector<int> openStrings(pugi::xml_node staffDef)
{
    std::vector<int> strings;
    std::istringstream in(staffDef.attribute("tab.strings").value());
    for (std::string name; in >> name;) {
        strings.push_back(midiOfName(name));
    }
    return strings;
}

// The staff a tablature staff shows, or 0
int tabSource(pugi::xml_node staffDef)
{
    const std::string_view type = staffDef.attribute("type").value();
    return type.starts_with("tab-of-") ? std::atoi(type.data() + 7) : 0;
}

} // namespace

int Score::midiOf(pugi::xml_node note) const
{
    auto alterOf = [](std::string_view accid) {
        return accid == "s" ? 1 : accid == "f" ? -1 : accid == "ss" || accid == "x" ? 2 : accid == "ff" ? -2 : 0;
    };
    const std::string_view written = note.attribute("accid").value();
    const int step = noteStep(note);
    return (step / 7 + 1) * 12 + NATURALS[step % 7] + alterOf(written.empty() ? note.attribute("accid.ges").value() : written);
}

bool Score::hasTablature() const
{
    return m_document.find_node([](pugi::xml_node n) { return std::strcmp(n.name(), "staffDef") == 0 && tabSource(n) > 0; });
}

void Score::clearTablature(pugi::xml_node root)
{
    std::set<std::string> tabs;
    for (const pugi::xpath_node &found : root.select_nodes("//*[local-name()='staffDef']")) {
        if (tabSource(found.node())) {
            tabs.insert(found.node().attribute("n").value());
        }
    }
    std::vector<pugi::xml_node> removed;
    for (const pugi::xpath_node &found : root.select_nodes("//*[local-name()='measure']/*[local-name()='staff']")) {
        if (tabs.count(found.node().attribute("n").value())) {
            removed.push_back(found.node());
        }
    }
    for (pugi::xml_node node : removed) {
        node.parent().remove_child(node);
    }
}

// Fills the tablature staves of a copy from their staves' first voice: the
// same rhythm, each note on a string and fret. A position set on a note
// (tab.course and tab.fret) is kept if it still gives its pitch; others go
// near the previous note, low on the neck.
void Score::addTablature(pugi::xml_node root) const
{
    clearTablature(root);
    for (const pugi::xpath_node &foundDef : root.select_nodes("//*[local-name()='staffDef']")) {
        pugi::xml_node def = foundDef.node();
        const int source = tabSource(def);
        const std::vector<int> strings = openStrings(def);
        if (!source || strings.empty()) {
            continue;
        }
        int lastFret = -1, lastCourse = 0;
        // The positions of a chord's notes (or a note), on different strings
        auto place = [&](std::vector<pugi::xml_node> notes) {
            std::sort(notes.begin(), notes.end(), [&](pugi::xml_node a, pugi::xml_node b) { return midiOf(a) > midiOf(b); });
            std::vector<std::pair<int, int>> positions; // course, fret, by note
            std::set<int> used;
            for (pugi::xml_node note : notes) {
                const int midi = midiOf(note);
                int course = note.attribute("tab.course").as_int(0), fret = note.attribute("tab.fret").as_int(-1);
                const bool kept = course >= 1 && course <= int(strings.size()) && fret >= 0 && strings[course - 1] + fret == midi && !used.count(course);
                if (!kept) {
                    course = 0;
                    double best = 1e9;
                    for (int c = 1; c <= int(strings.size()); c++) {
                        const int f = midi - strings[c - 1];
                        if (f < 0 || f > HIGHEST_FRET || used.count(c)) {
                            continue;
                        }
                        double cost = lastFret < 0 ? f : std::abs(f - lastFret) + (f > 12 ? 3 : 0) - (c == lastCourse ? 0.5 : 0);
                        cost += f == 0 ? -0.25 : 0; // open strings are easy
                        if (cost < best) {
                            best = cost;
                            course = c;
                            fret = f;
                        }
                    }
                }
                positions.push_back({ course, fret });
                if (course) {
                    used.insert(course);
                }
            }
            for (size_t i = 0; i < notes.size(); i++) {
                notes[i].remove_attribute("tab.course");
                notes[i].remove_attribute("tab.fret");
                if (positions[i].first) {
                    notes[i].append_attribute("tab.course") = positions[i].first;
                    notes[i].append_attribute("tab.fret") = positions[i].second;
                }
            }
            if (!positions.empty() && positions.front().first) {
                lastCourse = positions.front().first;
                lastFret = positions.front().second;
            }
        };
        // The layer, as tablature: notes and chords become groups of frets
        auto convert = [&](auto &self, pugi::xml_node from, pugi::xml_node to) -> void {
            for (pugi::xml_node child : from.children()) {
                const std::string_view name = child.name();
                const std::string id = child.attribute("xml:id").value();
                if (name == "beam" || name == "tuplet") {
                    pugi::xml_node group = to.append_copy(child);
                    while (group.first_child()) {
                        group.remove_child(group.first_child());
                    }
                    group.attribute("xml:id").set_value((id + "-tab").c_str());
                    self(self, child, group);
                } else if (name == "note" && isSlash(child)) {
                    // Slashes leave the strings to the player
                    pugi::xml_node space = to.append_child("space");
                    space.append_attribute("xml:id") = (id + "-tab").c_str();
                    for (const char *attribute : { "dur", "dots" }) {
                        if (child.attribute(attribute)) {
                            space.append_attribute(attribute) = child.attribute(attribute).value();
                        }
                    }
                } else if (name == "note" || name == "chord") {
                    pugi::xml_node group = to.append_child("tabGrp");
                    group.append_attribute("xml:id") = (id + "-tab").c_str();
                    for (const char *attribute : { "dur", "dots" }) {
                        if (child.attribute(attribute)) {
                            group.append_attribute(attribute) = child.attribute(attribute).value();
                        }
                    }
                    // No rhythm stems: the notation above shows the rhythm
                    std::vector<pugi::xml_node> notes;
                    if (name == "note") {
                        notes.push_back(child);
                    } else {
                        for (pugi::xml_node note : child.children("note")) {
                            notes.push_back(note);
                        }
                    }
                    place(notes);
                    for (pugi::xml_node note : notes) {
                        if (!note.attribute("tab.course")) {
                            continue; // out of the strings' range
                        }
                        pugi::xml_node tabNote = group.append_child("note");
                        tabNote.append_attribute("xml:id") = (std::string(note.attribute("xml:id").value()) + "-tab").c_str();
                        tabNote.append_attribute("tab.course") = note.attribute("tab.course").value();
                        tabNote.append_attribute("tab.fret") = note.attribute("tab.fret").value();
                        for (const char *attribute : { "pname", "oct", "accid.ges", "accid" }) {
                            if (note.attribute(attribute)) {
                                tabNote.append_attribute(attribute) = note.attribute(attribute).value();
                            }
                        }
                    }
                } else if (name == "mRpt") {
                    to.append_copy(child).attribute("xml:id").set_value((id + "-tab").c_str());
                } else if (name == "rest" || name == "mRest" || name == "space" || name == "mSpace") {
                    // Rests left blank, as in printed tab
                    pugi::xml_node copy = to.append_copy(child);
                    copy.set_name(name == "rest" || name == "space" ? "space" : "mSpace");
                    copy.attribute("xml:id").set_value((id + "-tab").c_str());
                }
            }
        };
        for (const pugi::xpath_node &foundMeasure : root.select_nodes("//*[local-name()='measure']")) {
            pugi::xml_node measure = foundMeasure.node();
            pugi::xml_node staff = measure.find_child_by_attribute("staff", "n", std::to_string(source).c_str());
            if (!staff) {
                continue;
            }
            pugi::xml_node tabStaff = measure.insert_child_after("staff", staff);
            tabStaff.append_attribute("xml:id") = (std::string(staff.attribute("xml:id").value()) + "-tab").c_str();
            tabStaff.append_attribute("n") = def.attribute("n").value();
            pugi::xml_node layer = tabStaff.append_child("layer");
            layer.append_attribute("n") = 1;
            if (pugi::xml_node first = staff.child("layer")) {
                layer.append_attribute("xml:id") = (std::string(first.attribute("xml:id").value()) + "-tab").c_str();
                convert(convert, first, layer);
            }
        }
    }
}

std::string Score::addTablatureTo(const std::string &eventId, const std::string &tuning)
{
    pugi::xml_node staff = ancestor(byId(eventId), "staff");
    const auto strings = tunings().find(tuning);
    if (!staff || strings == tunings().end()) {
        return "";
    }
    const std::string n = staff.attribute("n").value();
    pugi::xml_node score = ancestor(staff, "score");
    pugi::xml_node def = score.find_node([&](pugi::xml_node node) { return std::strcmp(node.name(), "staffDef") == 0 && n == node.attribute("n").value(); });
    if (!def || tabSource(def)) {
        return "";
    }
    // Already has one: changes its tuning
    pugi::xml_node tab = score.find_node([&](pugi::xml_node node) { return std::strcmp(node.name(), "staffDef") == 0 && tabSource(node) == std::atoi(n.c_str()); });
    snapshot();
    if (!tab) {
        int highest = 0;
        for (const pugi::xpath_node &found : score.select_nodes(".//*[local-name()='staffDef']")) {
            highest = std::max(highest, found.node().attribute("n").as_int());
        }
        tab = def.parent().insert_child_after("staffDef", def);
        tab.append_attribute("xml:id") = newId().c_str();
        tab.append_attribute("n") = highest + 1;
        tab.append_attribute("type") = ("tab-of-" + n).c_str();
        tab.append_attribute("notationtype") = "tab.guitar";
        tab.append_attribute("clef.shape") = "TAB";
        tab.append_attribute("lines") = 0;
        tab.append_attribute("clef.line") = 0;
        tab.append_attribute("tab.strings") = "";
        tab.append_attribute("spacing") = 8; // close under its staff, a pair
    }
    std::string names;
    for (const std::string &name : strings->second) {
        names += (names.empty() ? "" : " ") + name;
    }
    tab.attribute("lines").set_value(int(strings->second.size()));
    tab.attribute("clef.line").set_value(int(strings->second.size()));
    tab.attribute("tab.strings").set_value(names.c_str());
    // Positions chosen for the old tuning don't hold
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[local-name()='note'][@tab.course]")) {
        if (ancestor(found.node(), "staff").attribute("n").value() == n) {
            found.node().remove_attribute("tab.course");
            found.node().remove_attribute("tab.fret");
        }
    }
    return eventId;
}

std::string Score::removeTablature(const std::string &eventId)
{
    pugi::xml_node staff = ancestor(byId(sourceId(eventId)), "staff");
    if (!staff) {
        return "";
    }
    const int n = staff.attribute("n").as_int();
    pugi::xml_node tab = m_document.find_node([&](pugi::xml_node node) { return std::strcmp(node.name(), "staffDef") == 0 && tabSource(node) == n; });
    if (!tab) {
        return "";
    }
    snapshot();
    m_hiddenStaves.erase(tab.attribute("n").as_int());
    tab.parent().remove_child(tab);
    return sourceId(eventId);
}

std::string Score::sourceId(const std::string &id)
{
    return id.ends_with("-tab") ? id.substr(0, id.size() - 4) : id;
}

std::string Score::setFret(const std::string &noteId, int course, int fret)
{
    pugi::xml_node note = byId(sourceId(noteId));
    pugi::xml_node staff = ancestor(note, "staff");
    if (!note || std::strcmp(note.name(), "note") != 0 || !staff || fret < 0 || fret > HIGHEST_FRET) {
        return "";
    }
    const int n = staff.attribute("n").as_int();
    pugi::xml_node tab = m_document.find_node([&](pugi::xml_node node) { return std::strcmp(node.name(), "staffDef") == 0 && tabSource(node) == n; });
    const std::vector<int> strings = openStrings(tab);
    if (course < 1 || course > int(strings.size())) {
        return "";
    }
    snapshot();
    setMidi(note, strings[course - 1] + fret);
    note.remove_attribute("tab.course");
    note.remove_attribute("tab.fret");
    note.append_attribute("tab.course") = course;
    note.append_attribute("tab.fret") = fret;
    return note.attribute("xml:id").value();
}

std::string Score::writeFret(const std::string &eventId, int course, int fret, int duration, int dots, bool adding)
{
    pugi::xml_node event = byId(sourceId(eventId));
    if (!event || !ancestor(event, "staff")) {
        return "";
    }
    const std::string name = event.name();
    std::string note;
    if (name == "note" && !adding) {
        return setFret(event.attribute("xml:id").value(), course, fret);
    } else if (name == "note" || name == "chord") {
        note = addToChord(event.attribute("xml:id").value(), -40); // a pitch it hasn't, set next
    } else {
        note = setNote(event.attribute("xml:id").value(), 0, duration, dots);
    }
    const size_t steps = m_undo.size();
    if (note.empty() || setFret(note, course, fret).empty()) {
        return note;
    }
    if (m_undo.size() > steps) {
        m_undo.pop_back(); // one step with making the note
    }
    return note;
}

// Spells a MIDI pitch as the key would: sharps in sharp keys, flats in flat ones
void Score::setMidi(pugi::xml_node note, int midi)
{
    const int fifths = keyFifths();
    const int pitch = ((midi % 12) + 12) % 12;
    int letter = -1, alter = 0;
    for (int l = 0; l < 7 && letter < 0; l++) {
        if (NATURALS[l] == pitch && keyAccidental(LETTERS[l]).empty()) {
            letter = l;
        }
    }
    if (letter < 0) {
        // The key's own accidental first, then sharps or flats as the key goes
        for (int l = 0; l < 7 && letter < 0; l++) {
            const std::string accid = keyAccidental(LETTERS[l]);
            const int a = accid == "s" ? 1 : accid == "f" ? -1 : 0;
            if (a && (NATURALS[l] + a + 12) % 12 == pitch) {
                letter = l;
                alter = a;
            }
        }
    }
    for (int l = 0; l < 7 && letter < 0; l++) {
        const int a = fifths < 0 ? -1 : 1;
        if ((NATURALS[l] + a + 12) % 12 == pitch) {
            letter = l;
            alter = a;
        }
    }
    for (int l = 0; l < 7 && letter < 0; l++) {
        if (NATURALS[l] == pitch) {
            letter = l;
        }
    }
    const int octave = (midi - NATURALS[letter] - alter) / 12 - 1;
    setPitch(note, octave * 7 + letter);
    // setPitch gave the key's accidental: the one needed, if another
    const std::string keyAccid = keyAccidental(LETTERS[letter]);
    const int keyAlter = keyAccid == "s" ? 1 : keyAccid == "f" ? -1 : 0;
    note.remove_attribute("accid");
    if (alter != keyAlter) {
        note.append_attribute("accid") = alter == 1 ? "s" : alter == -1 ? "f" : "n";
    }
}

// Pitch

std::string Score::clefOf(pugi::xml_node staff) const
{
    const std::string n = staff.attribute("n").value();
    pugi::xml_node score = ancestor(staff, "score");
    pugi::xml_node staffDef = score.find_node([&](pugi::xml_node node) {
        return std::strcmp(node.name(), "staffDef") == 0 && n == node.attribute("n").value();
    });
    std::string shape = staffDef.attribute("clef.shape").value();
    int line = staffDef.attribute("clef.line").as_int(2);
    if (pugi::xml_node clef = staffDef.child("clef")) {
        shape = clef.attribute("shape").value();
        line = clef.attribute("line").as_int(2);
    }
    const bool down = std::string_view(staffDef.attribute("clef.dis.place").value()) == "below"
        || std::string_view(staffDef.child("clef").attribute("dis.place").value()) == "below";
    if (shape == "F") {
        return down ? "bass8vb" : "bass";
    }
    if (shape == "C") {
        return line == 4 ? "tenor" : "alto";
    }
    return down ? "treble8vb" : "treble";
}

// From the staff's clef: its shape, line and octave shift (a small 8 or 15
// above or below it)
int Score::topLineStep(pugi::xml_node staff) const
{
    const std::string n = staff.attribute("n").value();
    pugi::xml_node staffDef = ancestor(staff, "score").find_node([&](pugi::xml_node node) {
        return std::strcmp(node.name(), "staffDef") == 0 && n == node.attribute("n").value();
    });
    std::string shape = staffDef.attribute("clef.shape").value();
    int line = staffDef.attribute("clef.line").as_int(0);
    int dis = staffDef.attribute("clef.dis").as_int(0);
    std::string place = staffDef.attribute("clef.dis.place").value();
    if (pugi::xml_node clef = staffDef.child("clef")) {
        shape = clef.attribute("shape").value();
        line = clef.attribute("line").as_int(0);
        dis = clef.attribute("dis").as_int(0);
        place = clef.attribute("dis.place").value();
    }
    // The pitch on the clef's line: G4, F3 or C4 (octave * 7 + letter)
    int clefStep = 4 * 7 + 4;
    if (shape == "F") {
        clefStep = 3 * 7 + 3;
        line = line ? line : 4;
    } else if (shape == "C") {
        clefStep = 4 * 7 + 0;
        line = line ? line : 3;
    } else {
        line = line ? line : 2;
    }
    const int shift = dis == 8 ? 7 : dis == 15 ? 14 : dis == 22 ? 21 : 0;
    return clefStep + (5 - line) * 2 + (place == "above" ? shift : -shift);
}

int Score::keyFifths() const
{
    const pugi::xpath_node scoreDef = m_document.select_node("//*[local-name()='scoreDef']");
    const std::string sig = scoreDef ? scoreDef.node().attribute("keysig").value() : "";
    if (sig.empty() || sig == "0") {
        return 0;
    }
    const int count = std::atoi(sig.c_str());
    return sig.back() == 'f' ? -count : count;
}

std::string Score::keyAccidental(char pname) const
{
    const int fifths = keyFifths();
    if (fifths > 0 && std::strchr(std::string("fcgdaeb").substr(0, fifths).c_str(), pname)) {
        return "s";
    }
    if (fifths < 0 && std::strchr(std::string("beadgcf").substr(0, -fifths).c_str(), pname)) {
        return "f";
    }
    return "";
}

void Score::applyKey(pugi::xml_node note)
{
    note.remove_attribute("accid.ges");
    if (note.attribute("accid")) {
        return;
    }
    const std::string accidental = keyAccidental(note.attribute("pname").value()[0]);
    if (!accidental.empty()) {
        note.append_attribute("accid.ges") = accidental.c_str();
    }
}

void Score::setPitch(pugi::xml_node note, int step)
{
    step = std::clamp(step, 0, 9 * 7 + 6);
    note.remove_attribute("pname");
    note.remove_attribute("oct");
    note.remove_attribute("accid");
    note.append_attribute("pname") = std::string(1, LETTERS[step % 7]).c_str();
    note.append_attribute("oct") = step / 7;
    applyKey(note);
}

int Score::noteStep(pugi::xml_node note) const
{
    const char *letter = std::strchr(LETTERS, note.attribute("pname").value()[0]);
    return note.attribute("oct").as_int(4) * 7 + (letter ? int(letter - LETTERS) : 0);
}

// Editing

std::string Score::setNote(const std::string &eventId, int stepsFromTopLine, int duration, int dots)
{
    pugi::xml_node event = byId(eventId);
    if (std::strcmp(event.parent().name(), "chord") == 0) {
        event = event.parent();
    }
    pugi::xml_node staff = ancestor(event, "staff");
    if (!event || !staff || !isEvent(event.name())) {
        return "";
    }
    snapshot();
    const int step = topLineStep(staff) - stepsFromTopLine - writtenSteps(staff);
    pugi::xml_node note;
    if (std::strcmp(event.name(), "note") == 0 && event.attribute("dur").as_int() == duration
        && event.attribute("dots").as_int() == dots) {
        note = event; // same rhythm: only the pitch changes
        note.remove_attribute("tie");
    } else {
        note = replaceEvent(event, "note", duration, dots);
    }
    if (!note) {
        m_undo.pop_back();
        return "";
    }
    setPitch(note, step);
    beamAll();
    return note.attribute("xml:id").value();
}

std::string Score::voiceEvent(const std::string &eventId, int voice)
{
    pugi::xml_node staff = ancestor(byId(eventId), "staff");
    if (!staff || voice < 1 || voice > 4) {
        return "";
    }
    pugi::xml_node layer;
    for (pugi::xml_node l : staff.children("layer")) {
        if (l.attribute("n").as_int(1) == voice) {
            layer = l;
        }
    }
    if (!layer) {
        snapshot();
        layer = staff.append_child("layer");
        layer.append_attribute("xml:id") = newId().c_str();
        layer.append_attribute("n") = voice;
        pugi::xml_node space = layer.append_child("mSpace");
        space.append_attribute("xml:id") = newId().c_str();
    }
    const std::vector<Event> list = events(layer, true);
    return list.empty() ? "" : list.front().node.attribute("xml:id").value();
}

std::string Score::addToChord(const std::string &noteId, int stepsFromTopLine)
{
    pugi::xml_node note = byId(noteId);
    if (std::strcmp(note.name(), "chord") == 0) {
        note = note.child("note"); // a chord's notes all take more
    }
    pugi::xml_node staff = ancestor(note, "staff");
    if (!note || !staff || std::strcmp(note.name(), "note") != 0) {
        return "";
    }
    const int step = topLineStep(staff) - stepsFromTopLine - writtenSteps(staff);
    pugi::xml_node chord = note.parent();
    if (std::strcmp(chord.name(), "chord") == 0) {
        for (pugi::xml_node existing : chord.children("note")) {
            if (noteStep(existing) == step) {
                return existing.attribute("xml:id").value();
            }
        }
        snapshot();
    } else {
        if (noteStep(note) == step) {
            return noteId;
        }
        snapshot();
        chord = note.parent().insert_child_before("chord", note);
        chord.append_attribute("xml:id") = newId().c_str();
        for (const char *name : { "dur", "dots" }) {
            if (pugi::xml_attribute attribute = note.attribute(name)) {
                chord.append_attribute(name) = attribute.value();
                note.remove_attribute(name);
            }
        }
        chord.append_move(note);
    }
    pugi::xml_node added = chord.append_child("note");
    added.append_attribute("xml:id") = newId().c_str();
    setPitch(added, step);
    beamAll();
    return added.attribute("xml:id").value();
}

std::string Score::setDuration(const std::string &eventId, int duration, int dots)
{
    pugi::xml_node event = byId(eventId);
    if (std::strcmp(event.parent().name(), "chord") == 0) {
        event = event.parent();
    }
    const std::string name = event.name();
    if (name != "note" && name != "chord" && name != "rest" && name != "mRest" && name != "mRpt") {
        return "";
    }
    snapshot();
    // The new node keeps the old one's content: pitch, or a chord's notes
    pugi::xml_document saved;
    saved.append_copy(event);
    pugi::xml_node node = replaceEvent(event, name == "mRest" || name == "mRpt" ? "rest" : name.c_str(), duration, dots);
    if (!node) {
        m_undo.pop_back();
        return "";
    }
    pugi::xml_node old = saved.first_child();
    for (pugi::xml_attribute attribute : old.attributes()) {
        const std::string_view key = attribute.name();
        if (key != "xml:id" && key != "dur" && key != "dots" && key != "tie") {
            node.append_attribute(attribute.name()) = attribute.value();
        }
    }
    for (pugi::xml_node child : old.children()) {
        node.append_copy(child).remove_attribute("tie");
    }
    beamAll();
    return name == "chord" ? node.first_child().attribute("xml:id").value() : node.attribute("xml:id").value();
}

std::string Score::makeRest(const std::string &eventId)
{
    pugi::xml_node event = byId(eventId);
    if (std::strcmp(event.parent().name(), "chord") == 0) {
        pugi::xml_node chord = event.parent();
        // Removing a note from a chord keeps the chord's other notes
        if (std::distance(chord.children("note").begin(), chord.children("note").end()) > 1) {
            snapshot();
            pugi::xml_node remaining = event.previous_sibling("note") ? event.previous_sibling("note") : event.next_sibling("note");
            chord.remove_child(event);
            beamAll();
            return remaining.attribute("xml:id").value();
        }
        event = chord;
    }
    const std::string name = event.name();
    if (name != "note" && name != "chord") {
        return "";
    }
    snapshot();
    pugi::xml_node rest = replaceEvent(event, "rest", event.attribute("dur").as_int(4), event.attribute("dots").as_int(0));
    if (!rest) {
        m_undo.pop_back();
        return "";
    }
    beamAll();
    return rest.attribute("xml:id").value();
}

std::string Score::setAccidental(const std::string &noteId, const std::string &accidental)
{
    pugi::xml_node note = byId(noteId);
    if (std::strcmp(note.name(), "note") != 0) {
        return "";
    }
    snapshot();
    note.remove_attribute("accid");
    if (!accidental.empty()) {
        note.append_attribute("accid") = accidental.c_str();
    }
    applyKey(note);
    return noteId;
}

std::string Score::transpose(const std::string &noteId, int steps)
{
    pugi::xml_node note = byId(noteId);
    if (std::strcmp(note.name(), "note") != 0) {
        return "";
    }
    snapshot();
    setPitch(note, noteStep(note) + steps);
    return noteId;
}

std::string Score::toggleTie(const std::string &noteId)
{
    pugi::xml_node note = byId(noteId);
    if (std::strcmp(note.name(), "note") != 0) {
        return "";
    }
    // The note of the same pitch in the next event
    pugi::xml_node event = std::strcmp(note.parent().name(), "chord") == 0 ? note.parent() : note;
    pugi::xml_node next = byId(nextEvent(event.attribute("xml:id").value(), 1));
    pugi::xml_node target;
    if (std::strcmp(next.name(), "note") == 0 && noteStep(next) == noteStep(note)) {
        target = next;
    } else if (std::strcmp(next.name(), "chord") == 0) {
        for (pugi::xml_node candidate : next.children("note")) {
            if (noteStep(candidate) == noteStep(note)) {
                target = candidate;
            }
        }
    }
    const std::string tie = note.attribute("tie").value();
    const bool tied = tie == "i" || tie == "m";
    if (!tied && !target) {
        return "";
    }
    snapshot();
    auto set = [](pugi::xml_node n, const std::string &value) {
        n.remove_attribute("tie");
        if (!value.empty()) {
            n.append_attribute("tie") = value.c_str();
        }
    };
    if (tied) {
        set(note, tie == "m" ? "t" : "");
        if (target) {
            const std::string targetTie = target.attribute("tie").value();
            set(target, targetTie == "m" ? "i" : "");
        }
    } else {
        set(note, tie == "t" ? "m" : "i");
        const std::string targetTie = target.attribute("tie").value();
        set(target, targetTie == "i" ? "m" : "t");
    }
    return noteId;
}

// Numbers measures from 1, or from 0 after a pickup
void Score::renumber(pugi::xml_node section)
{
    pugi::xml_node first = section.child("measure");
    int n = std::string_view(first.attribute("metcon").value()) == "false" ? 0 : 1;
    for (pugi::xml_node m : section.children("measure")) {
        m.remove_attribute("n");
        m.append_attribute("n") = n++;
    }
}

pugi::xml_node Score::eventOf(pugi::xml_node node) const
{
    return std::strcmp(node.parent().name(), "chord") == 0 ? node.parent() : node;
}

// A measure of rests with the staves of another, placed before a measure (or
// at the end of the section if there's none)
pugi::xml_node Score::newMeasure(pugi::xml_node like, pugi::xml_node before, std::string *first)
{
    pugi::xml_node section = like.parent();
    pugi::xml_node measure = before ? section.insert_child_before("measure", before) : section.insert_child_after("measure", like);
    measure.append_attribute("xml:id") = newId().c_str();
    for (pugi::xml_node staff : like.children("staff")) {
        pugi::xml_node newStaff = measure.append_child("staff");
        newStaff.append_attribute("xml:id") = newId().c_str();
        newStaff.append_attribute("n") = staff.attribute("n").value();
        pugi::xml_node layer = newStaff.append_child("layer");
        layer.append_attribute("xml:id") = newId().c_str();
        layer.append_attribute("n") = 1;
        pugi::xml_node rest = layer.append_child("mRest");
        rest.append_attribute("xml:id") = newId().c_str();
        if (first && first->empty()) {
            *first = rest.attribute("xml:id").value();
        }
    }
    renumber(section);
    return measure;
}

std::string Score::appendMeasure()
{
    pugi::xml_node section = m_document.select_node("//*[local-name()='section']").node();
    pugi::xml_node last = section.last_child();
    while (last && std::strcmp(last.name(), "measure") != 0) {
        last = last.previous_sibling();
    }
    if (!last) {
        return "";
    }
    snapshot();
    std::string first;
    pugi::xml_node measure = newMeasure(last, {}, &first);
    const std::string right = last.attribute("right").value();
    if (!right.empty()) {
        measure.append_attribute("right") = right.c_str();
        last.remove_attribute("right");
    }
    return first;
}

std::string Score::insertMeasureBefore(const std::string &measureId)
{
    pugi::xml_node measure = ancestor(byId(measureId), "measure");
    if (!measure) {
        return "";
    }
    snapshot();
    std::string first;
    newMeasure(measure, measure, &first);
    return first;
}

std::string Score::deleteMeasure(const std::string &measureId)
{
    pugi::xml_node measure = ancestor(byId(measureId), "measure");
    if (!measure) {
        return "";
    }
    pugi::xml_node section = measure.parent();
    if (std::distance(section.children("measure").begin(), section.children("measure").end()) <= 1) {
        return "";
    }
    snapshot();
    pugi::xml_node neighbour = measure.next_sibling("measure") ? measure.next_sibling("measure") : measure.previous_sibling("measure");
    const std::string right = measure.attribute("right").value();
    if (!right.empty() && !measure.next_sibling("measure")) {
        neighbour.remove_attribute("right");
        neighbour.append_attribute("right") = right.c_str();
    }
    section.remove_child(measure);
    renumber(section);
    beamAll();
    pugi::xml_node layer = neighbour.child("staff").child("layer");
    const std::vector<Event> list = events(layer);
    return list.empty() ? "" : list.front().node.attribute("xml:id").value();
}

bool Score::copyMeasure(const std::string &id, bool extending)
{
    pugi::xml_node last = ancestor(byId(sourceId(id)), "measure");
    pugi::xml_node first = extending && !m_clipboardFirst.empty() ? byId(m_clipboardFirst) : last;
    if (!last || !first) {
        return false;
    }
    // From the first through the last, in either order
    std::vector<pugi::xml_node> measures;
    for (pugi::xml_node m = first; m; m = m.next_sibling("measure")) {
        measures.push_back(m);
        if (m == last) {
            break;
        }
    }
    if (measures.back() != last) {
        measures.clear();
        for (pugi::xml_node m = last; m; m = m.next_sibling("measure")) {
            measures.push_back(m);
            if (m == first) {
                break;
            }
        }
        first = last;
    }
    std::ostringstream out;
    out << "<clip>";
    for (pugi::xml_node m : measures) {
        m.print(out, "", pugi::format_raw);
    }
    out << "</clip>";
    m_clipboard = out.str();
    m_clipboardFirst = first.attribute("xml:id").value();
    m_clipboardCount = int(measures.size());
    return true;
}

std::string Score::pasteMeasure(const std::string &id)
{
    pugi::xml_node target = ancestor(byId(sourceId(id)), "measure");
    pugi::xml_document copied;
    if (!target || m_clipboard.empty() || !copied.load_string(m_clipboard.c_str())) {
        return "";
    }
    const auto staves = [](pugi::xml_node m) { return std::distance(m.children("staff").begin(), m.children("staff").end()); };
    pugi::xml_node clip = copied.first_child();
    for (pugi::xml_node source : clip.children("measure")) {
        if (staves(source) != staves(target)) {
            return "";
        }
    }
    snapshot();
    // New ids everywhere, and references to them updated
    std::map<std::string, std::string> renamed;
    for (pugi::xml_node node : clip.select_nodes(".//*[@xml:id]") | std::views::transform([](const pugi::xpath_node &n) { return n.node(); })) {
        const std::string fresh = newId();
        renamed[node.attribute("xml:id").value()] = fresh;
        node.attribute("xml:id").set_value(fresh.c_str());
    }
    for (const pugi::xpath_node &found : clip.select_nodes(".//*[@startid or @endid]")) {
        for (const char *name : { "startid", "endid" }) {
            if (pugi::xml_attribute attribute = found.node().attribute(name)) {
                const std::string old = std::string(attribute.value()).substr(1);
                if (renamed.count(old)) {
                    attribute.set_value(("#" + renamed[old]).c_str());
                }
            }
        }
    }
    pugi::xml_node first = target;
    for (pugi::xml_node source : clip.children("measure")) {
        if (!target) {
            pugi::xml_node last = first;
            while (last.next_sibling("measure")) {
                last = last.next_sibling("measure");
            }
            target = newMeasure(last, pugi::xml_node(), nullptr);
            // The final barline moves to the new end
            if (std::string_view(last.attribute("right").value()) == "end") {
                last.remove_attribute("right");
                target.append_attribute("right") = "end";
            }
        }
        // The target keeps its own id, number and barlines
        while (pugi::xml_node child = target.first_child()) {
            target.remove_child(child);
        }
        for (pugi::xml_node child : source.children()) {
            target.append_copy(child);
        }
        target = target.next_sibling("measure");
    }
    beamAll(); // also drops markings pointing outside the copy, like slurs to the next measure
    pugi::xml_node layer = first.child("staff").child("layer");
    const std::vector<Event> list = events(layer, true);
    return list.empty() ? "" : list.front().node.attribute("xml:id").value();
}

std::string Score::setBarline(const std::string &id, const std::string &barline)
{
    pugi::xml_node measure = ancestor(byId(id), "measure");
    if (!measure) {
        return "";
    }
    snapshot();
    if (barline == "rptstart") {
        const bool had = std::string_view(measure.attribute("left").value()) == "rptstart";
        measure.remove_attribute("left");
        if (!had) {
            measure.append_attribute("left") = "rptstart";
        }
        return id;
    }
    const std::string current = measure.attribute("right").value();
    measure.remove_attribute("right");
    if (!barline.empty() && barline != current) {
        measure.append_attribute("right") = barline.c_str();
    }
    return id;
}

// Staff and key

std::string Score::setClef(const std::string &eventId, const std::string &clef)
{
    pugi::xml_node staff = ancestor(byId(eventId), "staff");
    pugi::xml_node score = ancestor(staff, "score");
    if (!staff || !score) {
        return "";
    }
    const std::string n = staff.attribute("n").value();
    pugi::xml_node staffDef = score.find_node([&](pugi::xml_node node) {
        return std::strcmp(node.name(), "staffDef") == 0 && n == node.attribute("n").value();
    });
    if (!staffDef) {
        return "";
    }
    snapshot();
    const ClefSpec &spec = clefSpec(clef);
    staffDef.remove_child("clef");
    for (const char *name : { "clef.shape", "clef.line", "clef.dis", "clef.dis.place" }) {
        staffDef.remove_attribute(name);
    }
    staffDef.append_attribute("clef.shape") = spec.shape;
    staffDef.append_attribute("clef.line") = spec.line;
    if (spec.displacement) {
        staffDef.append_attribute("clef.dis") = 8;
        staffDef.append_attribute("clef.dis.place") = "below";
    }
    return eventId;
}

std::string Score::setKey(const std::string &eventId, int fifths)
{
    pugi::xml_node scoreDef = m_document.select_node("//*[local-name()='scoreDef']").node();
    if (!scoreDef) {
        return "";
    }
    snapshot();
    scoreDef.remove_attribute("keysig");
    scoreDef.remove_child("keySig");
    scoreDef.append_attribute("keysig") = keysig(std::clamp(fifths, -7, 7)).c_str();
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[local-name()='note']")) {
        applyKey(found.node());
    }
    return eventId.empty() ? firstEvent() : eventId;
}

std::string Score::transposeScore(const std::string &eventId, int semitones)
{
    if (semitones == 0) {
        return "";
    }
    // The interval's letter names, for each number of semitones: a minor
    // third moves C to E♭, not D♯
    static const int letters[12] = { 0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6 };
    static const int naturals[7] = { 0, 2, 4, 5, 7, 9, 11 };
    const int octaves = semitones >= 0 ? semitones / 12 : -((-semitones + 11) / 12);
    const int within = semitones - octaves * 12;
    const int steps = letters[within] + octaves * 7;

    snapshot();
    int fifths = keyFifths() + 7 * within;
    fifths = ((fifths % 12) + 12) % 12;
    if (fifths > 6) {
        fifths -= 12;
    }
    pugi::xml_node scoreDef = m_document.select_node("//*[local-name()='scoreDef']").node();
    scoreDef.remove_attribute("keysig");
    scoreDef.append_attribute("keysig") = keysig(fifths).c_str();

    auto alterOf = [](const std::string &accid) {
        if (accid == "s") return 1;
        if (accid == "f") return -1;
        if (accid == "ss" || accid == "x") return 2;
        if (accid == "ff") return -2;
        return 0;
    };
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[local-name()='note']")) {
        pugi::xml_node note = found.node();
        const char *letter = std::strchr(LETTERS, note.attribute("pname").value()[0]);
        if (!letter) {
            continue;
        }
        const int step = noteStep(note);
        const std::string written = note.attribute("accid").value();
        const int alter = alterOf(written.empty() ? note.attribute("accid.ges").value() : written);
        const int midi = (step / 7) * 12 + naturals[step % 7] + alter + semitones;
        const int newStep = step + steps;
        const int natural = (newStep / 7) * 12 + naturals[newStep % 7];
        const int newAlter = std::clamp(midi - natural, -2, 2);
        static const char *accidentals[5] = { "ff", "f", "n", "s", "ss" };
        note.remove_attribute("pname");
        note.remove_attribute("oct");
        note.remove_attribute("accid");
        note.remove_attribute("accid.ges");
        note.append_attribute("pname") = std::string(1, LETTERS[newStep % 7]).c_str();
        note.append_attribute("oct") = newStep / 7;
        // Written only where the new key doesn't give it
        if (newAlter != alterOf(keyAccidental(LETTERS[newStep % 7]))) {
            note.append_attribute("accid") = accidentals[newAlter + 2];
        }
        applyKey(note);
    }
    // Chord symbols move too
    static const char *roots[12] = { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    auto moveRoot = [&](const std::string &symbol, std::size_t at, std::string *out) -> std::size_t {
        if (at >= symbol.size() || !std::strchr("ABCDEFG", symbol[at])) {
            return at;
        }
        int value = naturals[std::strchr(LETTERS, std::tolower(symbol[at])) - LETTERS];
        std::size_t end = at + 1;
        if (end < symbol.size() && (symbol[end] == '#' || symbol[end] == 'b')) {
            value += symbol[end] == '#' ? 1 : -1;
            end++;
        }
        *out += roots[(((value + semitones) % 12) + 12) % 12];
        return end;
    };
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[local-name()='harm']")) {
        const std::string symbol = found.node().text().get();
        std::string moved;
        std::size_t at = moveRoot(symbol, 0, &moved);
        const std::size_t slash = symbol.find('/', at);
        moved += symbol.substr(at, slash == std::string::npos ? std::string::npos : slash - at);
        if (slash != std::string::npos) {
            moved += "/";
            const std::size_t end = moveRoot(symbol, slash + 1, &moved);
            moved += symbol.substr(end);
        }
        found.node().text().set(moved.c_str());
    }
    return eventId.empty() ? firstEvent() : eventId;
}

// Markings

std::string Score::toggleArticulation(const std::string &eventId, const std::string &artic)
{
    pugi::xml_node event = eventOf(byId(eventId));
    const std::string name = event.name();
    if (name != "note" && name != "chord") {
        return "";
    }
    snapshot();
    // @artic holds a space-separated list; imported scores may have <artic>
    // elements instead
    std::istringstream in(event.attribute("artic").value());
    std::vector<std::string> list;
    bool had = false;
    for (std::string item; in >> item;) {
        if (item == artic) {
            had = true;
        } else {
            list.push_back(item);
        }
    }
    for (pugi::xml_node element = event.child("artic"); element;) {
        pugi::xml_node next = element.next_sibling("artic");
        if (artic == element.attribute("artic").value()) {
            had = true;
            event.remove_child(element);
        }
        element = next;
    }
    if (!had) {
        list.push_back(artic);
    }
    event.remove_attribute("artic");
    if (!list.empty()) {
        std::string value;
        for (const std::string &item : list) {
            value += (value.empty() ? "" : " ") + item;
        }
        event.append_attribute("artic") = value.c_str();
    }
    return eventId;
}

std::string Score::toggleFermata(const std::string &eventId)
{
    pugi::xml_node event = eventOf(byId(eventId));
    if (!isEvent(event.name())) {
        return "";
    }
    snapshot();
    if (event.attribute("fermata")) {
        event.remove_attribute("fermata");
    } else {
        event.append_attribute("fermata") = "above";
    }
    return eventId;
}

std::string Score::setDynamic(const std::string &eventId, const std::string &dynamic)
{
    pugi::xml_node event = eventOf(byId(eventId));
    pugi::xml_node measure = ancestor(event, "measure");
    pugi::xml_node staff = ancestor(event, "staff");
    if (!measure || !staff || !isEvent(event.name())) {
        return "";
    }
    snapshot();
    const std::string start = std::string("#") + event.attribute("xml:id").value();
    std::string existing;
    for (pugi::xml_node dynam = measure.child("dynam"); dynam;) {
        pugi::xml_node next = dynam.next_sibling("dynam");
        if (start == dynam.attribute("startid").value()) {
            existing = dynam.text().get();
            measure.remove_child(dynam);
        }
        dynam = next;
    }
    if (!dynamic.empty() && dynamic != existing) {
        pugi::xml_node dynam = measure.append_child("dynam");
        dynam.append_attribute("xml:id") = newId().c_str();
        dynam.append_attribute("staff") = staff.attribute("n").value();
        dynam.append_attribute("startid") = start.c_str();
        dynam.text().set(dynamic.c_str());
    }
    return eventId;
}

std::string Score::toggleSlur(const std::string &eventId)
{
    pugi::xml_node event = eventOf(byId(eventId));
    pugi::xml_node measure = ancestor(event, "measure");
    pugi::xml_node staff = ancestor(event, "staff");
    const std::string name = event.name();
    if (!measure || !staff || (name != "note" && name != "chord")) {
        return "";
    }
    const std::string start = std::string("#") + event.attribute("xml:id").value();
    // Slurs are control events of the measure they start in
    for (pugi::xml_node slur : measure.children("slur")) {
        if (start == slur.attribute("startid").value()) {
            snapshot();
            measure.remove_child(slur);
            return eventId;
        }
    }
    pugi::xml_node next = eventOf(byId(nextEvent(event.attribute("xml:id").value(), 1)));
    if (std::strcmp(next.name(), "note") != 0 && std::strcmp(next.name(), "chord") != 0) {
        return "";
    }
    snapshot();
    pugi::xml_node slur = measure.append_child("slur");
    slur.append_attribute("xml:id") = newId().c_str();
    slur.append_attribute("staff") = staff.attribute("n").value();
    slur.append_attribute("startid") = start.c_str();
    slur.append_attribute("endid") = (std::string("#") + next.attribute("xml:id").value()).c_str();
    return eventId;
}

// Empties a staff's measure for new content: text on its events goes to
// its beat; the new, empty first layer
pugi::xml_node Score::emptyStaffMeasure(pugi::xml_node staff)
{
    pugi::xml_node measure = ancestor(staff, "measure");
    for (pugi::xml_node control : measure.children()) {
        const std::string_view name = control.name();
        if (!control.attribute("startid") || (name != "harm" && name != "tempo" && name != "reh" && name != "dir" && name != "dynam")) {
            continue;
        }
        if (ancestor(byId(std::string(control.attribute("startid").value()).substr(1)), "staff") != staff) {
            continue;
        }
        const double beat = beatOf(measure, control);
        control.remove_attribute("startid");
        char text[32];
        control.append_attribute("tstamp") = std::string(text, std::to_chars(text, text + sizeof text, beat > 0 ? beat : 1).ptr).c_str();
    }
    while (pugi::xml_node layer = staff.child("layer")) {
        staff.remove_child(layer);
    }
    pugi::xml_node layer = staff.append_child("layer");
    layer.append_attribute("xml:id") = newId().c_str();
    layer.append_attribute("n") = 1;
    return layer;
}

std::string Score::toggleMeasureRepeat(const std::string &eventId)
{
    pugi::xml_node staff = ancestor(byId(sourceId(eventId)), "staff");
    pugi::xml_node measure = ancestor(staff, "measure");
    pugi::xml_node previous = measure.previous_sibling("measure");
    if (!staff || !previous) {
        return ""; // nothing to repeat
    }
    snapshot();
    const bool repeating = bool(staff.child("layer").child("mRpt"));
    pugi::xml_node layer = emptyStaffMeasure(staff);
    pugi::xml_node event = layer.append_child(repeating ? "mRest" : "mRpt");
    event.append_attribute("xml:id") = newId().c_str();
    if (!repeating) {
        event.append_attribute("num.visible") = "false"; // Verovio counts them otherwise
    }
    beamAll(); // drops slurs and ties into what was there
    return event.attribute("xml:id").value();
}

bool Score::isSlash(pugi::xml_node note)
{
    return std::string_view(note.attribute("head.shape").value()) == "slash";
}

std::string Score::toggleSlashes(const std::string &eventId)
{
    pugi::xml_node staff = ancestor(byId(sourceId(eventId)), "staff");
    pugi::xml_node measure = ancestor(staff, "measure");
    if (!staff) {
        return "";
    }
    bool slashes = true, any = false;
    for (const Event &event : events(staff.child("layer"), true)) {
        any = true;
        slashes = slashes && std::strcmp(event.node.name(), "note") == 0 && isSlash(event.node);
    }
    slashes = slashes && any;
    snapshot();
    pugi::xml_node layer = emptyStaffMeasure(staff);
    if (slashes) {
        pugi::xml_node rest = layer.append_child("mRest");
        rest.append_attribute("xml:id") = newId().c_str();
        return rest.attribute("xml:id").value();
    }
    // A slash a beat, on the middle line: dotted quarters in 6/8, 9/8, 12/8
    int count = 4, unit = 4;
    meterOf(measure, &count, &unit);
    const bool compound = unit == 8 && count % 3 == 0 && count > 3;
    const int beats = compound ? count / 3 : count;
    std::string first;
    for (int i = 0; i < beats; i++) {
        pugi::xml_node note = layer.append_child("note");
        note.append_attribute("xml:id") = newId().c_str();
        note.append_attribute("dur") = compound ? 4 : unit;
        if (compound) {
            note.append_attribute("dots") = 1;
        }
        setPitch(note, topLineStep(staff) - 4);
        note.append_attribute("head.shape") = "slash";
        note.append_attribute("stem.visible") = "false";
        if (first.empty()) {
            first = note.attribute("xml:id").value();
        }
    }
    beamAll();
    return first;
}

std::string Score::toggleTriplet(const std::string &eventId)
{
    pugi::xml_node event = eventOf(byId(eventId));
    if (pugi::xml_node tuplet = ancestor(event.parent(), "tuplet")) {
        // Back to a rest as long as the triplet
        const int length = eventLength(tuplet);
        snapshot();
        pugi::xml_node rest = tuplet.parent().insert_child_before("rest", tuplet);
        rest.append_attribute("xml:id") = newId().c_str();
        int duration = 1;
        while (duration < 64 && durationTicks(duration, 0) > length) {
            duration *= 2;
        }
        rest.append_attribute("dur") = duration;
        tuplet.parent().remove_child(tuplet);
        beamAll();
        return rest.attribute("xml:id").value();
    }
    const std::string name = event.name();
    const int duration = event.attribute("dur").as_int(0);
    if ((name != "note" && name != "chord" && name != "rest") || duration <= 0 || duration >= 64
        || event.attribute("dots").as_int() > 0) {
        return "";
    }
    snapshot();
    pugi::xml_node tuplet = event.parent().insert_child_before("tuplet", event);
    tuplet.append_attribute("xml:id") = newId().c_str();
    tuplet.append_attribute("num") = 3;
    tuplet.append_attribute("numbase") = 2;
    std::string first;
    for (int i = 0; i < 3; i++) {
        pugi::xml_node rest = tuplet.append_child("rest");
        rest.append_attribute("xml:id") = newId().c_str();
        rest.append_attribute("dur") = duration * 2;
        if (first.empty()) {
            first = rest.attribute("xml:id").value();
        }
    }
    event.parent().remove_child(event);
    beamAll();
    return first;
}

std::string Score::setChordSymbol(const std::string &eventId, const std::string &symbol)
{
    pugi::xml_node event = eventOf(byId(eventId));
    pugi::xml_node measure = ancestor(event, "measure");
    pugi::xml_node staff = ancestor(event, "staff");
    if (!measure || !staff || !isEvent(event.name())) {
        return "";
    }
    snapshot();
    const std::string start = std::string("#") + event.attribute("xml:id").value();
    for (pugi::xml_node harm = measure.child("harm"); harm;) {
        pugi::xml_node next = harm.next_sibling("harm");
        if (start == harm.attribute("startid").value()) {
            measure.remove_child(harm);
        }
        harm = next;
    }
    if (!symbol.empty()) {
        pugi::xml_node harm = measure.append_child("harm");
        harm.append_attribute("xml:id") = newId().c_str();
        harm.append_attribute("staff") = staff.attribute("n").value();
        harm.append_attribute("startid") = start.c_str();
        harm.text().set(symbol.c_str());
    }
    return eventId;
}

std::string Score::textOf(const std::string &eventId, const std::string &kind) const
{
    pugi::xml_node event = eventOf(byId(eventId));
    pugi::xml_node measure = ancestor(event, "measure");
    const std::string start = std::string("#") + event.attribute("xml:id").value();
    for (pugi::xml_node text : measure.children(kind.c_str())) {
        if (start == text.attribute("startid").value()) {
            return text.text().get();
        }
    }
    return "";
}

// Stage directions: name -> MEI repeatMark function, text (none: the
// symbol), and whether it goes at the measure's end
namespace {
struct StageMark {
    const char *func;
    const char *text;
    bool atEnd;
};
const std::map<std::string, StageMark> &stageMarks()
{
    static const std::map<std::string, StageMark> marks = {
        { "segno", { "segno", "", false } },
        { "coda", { "coda", "", false } },
        { "toCoda", { "coda", "To Coda", true } },
        { "fine", { "fine", "Fine", true } },
        { "dc", { "daCapo", "D.C.", true } },
        { "dcFine", { "daCapoAlFine", "D.C. al Fine", true } },
        { "dcCoda", { "daCapo", "D.C. al Coda", true } },
        { "ds", { "dalSegno", "D.S.", true } },
        { "dsFine", { "dalSegno", "D.S. al Fine", true } },
        { "dsCoda", { "dalSegno", "D.S. al Coda", true } },
    };
    return marks;
}
} // namespace

std::string Score::toggleStageMark(const std::string &eventId, const std::string &mark)
{
    pugi::xml_node event = eventOf(byId(sourceId(eventId)));
    pugi::xml_node measure = ancestor(event, "measure");
    pugi::xml_node staff = ancestor(event, "staff");
    const auto found = stageMarks().find(mark);
    if (!measure || !staff || found == stageMarks().end()) {
        return "";
    }
    snapshot();
    // Off if it's there; one at each end of the measure
    const StageMark &kind = found->second;
    bool removed = false;
    for (pugi::xml_node node = measure.child("repeatMark"); node;) {
        pugi::xml_node next = node.next_sibling("repeatMark");
        const auto other = stageMarks().find(node.attribute("type").value());
        if (other != stageMarks().end() && other->second.atEnd == kind.atEnd) {
            removed = removed || other->first == mark;
            measure.remove_child(node);
        }
        node = next;
    }
    if (!removed) {
        int count = 4, unit = 4;
        meterOf(measure, &count, &unit);
        pugi::xml_node node = measure.append_child("repeatMark");
        node.append_attribute("xml:id") = newId().c_str();
        node.append_attribute("type") = mark.c_str();
        node.append_attribute("func") = kind.func;
        node.append_attribute("staff") = staff.attribute("n").value();
        node.append_attribute("place") = "above";
        // At the end: right-aligned on the barline
        const double beats = double(measureLength(measure)) * unit / WHOLE;
        char text[32];
        node.append_attribute("tstamp") = std::string(text, std::to_chars(text, text + sizeof text, kind.atEnd ? beats + 1 : 1.0).ptr).c_str();
        if (*kind.text) {
            pugi::xml_node rend = node.append_child("rend");
            if (kind.atEnd) {
                rend.append_attribute("halign") = "right";
            }
            rend.text().set(kind.text);
        }
    }
    return eventId;
}

std::string Score::stageMarksOf(pugi::xml_node measure) const
{
    std::string marks = " ";
    for (pugi::xml_node node : measure.children("repeatMark")) {
        marks += std::string(node.attribute("type").value()) + " ";
    }
    return marks;
}

std::string Score::setText(const std::string &eventId, const std::string &kind, const std::string &text)
{
    pugi::xml_node event = eventOf(byId(eventId));
    pugi::xml_node measure = ancestor(event, "measure");
    pugi::xml_node staff = ancestor(event, "staff");
    if (!measure || !staff || !isEvent(event.name()) || (kind != "tempo" && kind != "dir")) {
        return "";
    }
    snapshot();
    const std::string start = std::string("#") + event.attribute("xml:id").value();
    for (pugi::xml_node node = measure.child(kind.c_str()); node;) {
        pugi::xml_node next = node.next_sibling(kind.c_str());
        if (start == node.attribute("startid").value()) {
            measure.remove_child(node);
        }
        node = next;
    }
    if (!text.empty()) {
        pugi::xml_node node = measure.append_child(kind.c_str());
        node.append_attribute("xml:id") = newId().c_str();
        node.append_attribute("staff") = staff.attribute("n").value();
        node.append_attribute("startid") = start.c_str();
        node.append_attribute("place") = "above";
        node.text().set(text.c_str());
    }
    return eventId;
}

std::string Score::lyricOf(const std::string &noteId) const
{
    pugi::xml_node event = eventOf(byId(noteId));
    pugi::xml_node syl = event.child("verse").child("syl");
    if (!syl) {
        return "";
    }
    std::string text = syl.text().get();
    if (std::string_view(syl.attribute("con").value()) == "d") {
        text += "-";
    }
    return text;
}

std::string Score::setLyric(const std::string &noteId, const std::string &input)
{
    pugi::xml_node event = eventOf(byId(noteId));
    const std::string name = event.name();
    if (name != "note" && name != "chord") {
        return "";
    }
    snapshot();
    event.remove_child("verse");
    std::string text = input;
    const bool continues = !text.empty() && text.back() == '-';
    if (continues) {
        text.pop_back();
    }
    if (!text.empty()) {
        pugi::xml_node verse = event.append_child("verse");
        verse.append_attribute("xml:id") = newId().c_str();
        verse.append_attribute("n") = 1;
        pugi::xml_node syl = verse.append_child("syl");
        syl.append_attribute("xml:id") = newId().c_str();
        syl.text().set(text.c_str());
        if (continues) {
            syl.append_attribute("con") = "d";
        }
    }
    // Word positions, from whether the syllables before and after join
    auto joinedFrom = [&](pugi::xml_node e) {
        pugi::xml_node previous = eventOf(byId(nextEvent(e.attribute("xml:id").value(), -1)));
        return std::string_view(previous.child("verse").child("syl").attribute("con").value()) == "d";
    };
    auto setPosition = [&](pugi::xml_node e) {
        pugi::xml_node syl = e.child("verse").child("syl");
        if (!syl) {
            return;
        }
        const bool from = joinedFrom(e);
        const bool to = std::string_view(syl.attribute("con").value()) == "d";
        syl.remove_attribute("wordpos");
        if (from || to) {
            syl.append_attribute("wordpos") = from ? (to ? "m" : "t") : "i";
        }
    };
    setPosition(event);
    setPosition(eventOf(byId(nextEvent(event.attribute("xml:id").value(), 1))));
    return noteId;
}

// Navigation

std::string Score::nextEvent(const std::string &eventId, int direction) const
{
    pugi::xml_node event = byId(eventId);
    if (std::strcmp(event.parent().name(), "chord") == 0) {
        event = event.parent();
    }
    pugi::xml_node staff = ancestor(event, "staff");
    pugi::xml_node layer = ancestor(event, "layer");
    if (!staff || !layer) {
        return "";
    }
    const std::string staffN = staff.attribute("n").value();
    const std::string layerN = layer.attribute("n").value();
    std::vector<pugi::xml_node> all;
    for (const pugi::xpath_node &found : m_document.select_nodes("//*[local-name()='measure']")) {
        for (pugi::xml_node s : found.node().children("staff")) {
            if (staffN != s.attribute("n").value()) {
                continue;
            }
            for (pugi::xml_node l : s.children("layer")) {
                if (layerN == l.attribute("n").value()) {
                    for (const Event &e : events(l, true)) {
                        all.push_back(e.node);
                    }
                }
            }
        }
    }
    const auto it = std::find(all.begin(), all.end(), event);
    if (it == all.end()) {
        return "";
    }
    const auto index = (it - all.begin()) + direction;
    if (index < 0 || index >= std::ptrdiff_t(all.size())) {
        return "";
    }
    pugi::xml_node found = all[index];
    if (std::strcmp(found.name(), "chord") == 0 && found.child("note")) {
        found = found.child("note");
    }
    return found.attribute("xml:id").value();
}

std::string Score::firstEvent() const
{
    // In the first staff shown
    pugi::xml_node layer;
    for (const pugi::xpath_node &found : m_document.select_nodes("(//*[local-name()='measure'])[1]/*[local-name()='staff']/*[local-name()='layer']")) {
        if (!m_hiddenStaves.count(found.parent().attribute("n").as_int())) {
            layer = found.node();
            break;
        }
    }
    if (!layer) {
        return "";
    }
    const std::vector<Event> list = events(layer, true);
    return list.empty() ? "" : list.front().node.attribute("xml:id").value();
}

std::string Score::describe(const std::string &id) const
{
    pugi::xml_node node = byId(id);
    if (!node) {
        return "{}";
    }
    pugi::xml_node rhythm = std::strcmp(node.parent().name(), "chord") == 0 ? node.parent() : node;
    pugi::xml_node staff = ancestor(node, "staff");
    pugi::xml_node measure = ancestor(node, "measure");
    std::ostringstream out;
    out << R"({"id":")" << id << R"(","kind":")" << node.name() << '"';
    if (rhythm.attribute("dur")) {
        out << R"(,"dur":)" << rhythm.attribute("dur").as_int() << R"(,"dots":)" << rhythm.attribute("dots").as_int();
    }
    if (std::strcmp(node.name(), "note") == 0) {
        out << R"(,"pname":")" << node.attribute("pname").value() << R"(","oct":)" << node.attribute("oct").as_int()
            << R"(,"accid":")" << node.attribute("accid").value() << R"(","accidGes":")" << node.attribute("accid.ges").value()
            << R"(","tie":")" << node.attribute("tie").value() << R"(","inChord":)" << (rhythm != node ? "true" : "false")
            << R"(,"slash":)" << (isSlash(node) ? "true" : "false");
        std::string lyric;
        for (char c : lyricOf(id)) {
            if (c == '"' || c == '\\') {
                lyric += '\\';
            }
            lyric += c;
        }
        out << R"(,"lyric":")" << lyric << '"';
    }
    auto escaped = [](const std::string &text) {
        std::string out;
        for (char c : text) {
            if (c == '"' || c == '\\') {
                out += '\\';
            }
            out += c;
        }
        return out;
    };
    out << R"(,"tempo":")" << escaped(textOf(id, "tempo")) << R"(","text":")" << escaped(textOf(id, "dir")) << '"';
    // The markings, so the palette shows which are on
    pugi::xml_node event = eventOf(node);
    std::string artics = event.attribute("artic").value();
    for (pugi::xml_node element : event.children("artic")) {
        artics += std::string(" ") + element.attribute("artic").value();
    }
    const std::string start = std::string("#") + event.attribute("xml:id").value();
    bool slur = false;
    for (pugi::xml_node found : measure.children("slur")) {
        slur = slur || start == found.attribute("startid").value();
    }
    out << R"(,"artic":")" << escaped(" " + artics + " ") << R"(","fermata":)" << (event.attribute("fermata") ? "true" : "false")
        << R"(,"slur":)" << (slur ? "true" : "false") << R"(,"triplet":)" << (ancestor(event.parent(), "tuplet") ? "true" : "false")
        << R"(,"dynamic":")" << escaped(textOf(id, "dynam")) << R"(","chord":")" << escaped(chordShownAt(id)) << '"';
    if (measure) {
        out << R"(,"barLeft":")" << measure.attribute("left").value() << R"(","barRight":")" << measure.attribute("right").value()
            << R"(","marks":")" << stageMarksOf(measure) << '"';
    }
    if (staff) {
        out << R"(,"staff":)" << staff.attribute("n").as_int() << R"(,"clef":")" << clefOf(staff) << '"';
        // Its tablature's tuning, if it has one
        const int n = staff.attribute("n").as_int();
        pugi::xml_node tab = m_document.find_node([&](pugi::xml_node def) { return std::strcmp(def.name(), "staffDef") == 0 && tabSource(def) == n; });
        std::string tuning = tab ? "other" : "";
        for (const auto &[name, strings] : tunings()) {
            std::string names;
            for (const std::string &string : strings) {
                names += (names.empty() ? "" : " ") + string;
            }
            if (tab && names == tab.attribute("tab.strings").value()) {
                tuning = name;
            }
        }
        out << R"(,"tablature":")" << tuning << R"(","transposed":")" << transposedOf(n) << '"';
    }
    if (measure) {
        out << R"(,"measure":")" << measure.attribute("xml:id").value() << R"(","measureN":)" << measure.attribute("n").as_int();
    }
    out << "}";
    return out.str();
}
