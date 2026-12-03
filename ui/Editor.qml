// The editor: a page of the score, and the palette.
//
// The pen writes: touching a staff with it puts a note of the palette's
// duration at that pitch, in place of the nearest note or rest; its eraser
// end turns what it touches into a rest (the backend knows which end is
// down, from the digitizer). Fingers
// select (tap a note) and turn pages (swipe, or tap the page's left or right
// edge).
// Palette buttons act on the selected note, or set the duration to write.
import QtQuick

Rectangle {
    id: editor
    color: "white"

    property var state: ({})
    property var layout: ({ elements: [], staves: [] })
    property string status: ""
    signal command(string action, var args)
    signal close()
    signal exportPdf()

    readonly property alias pageWidth: pageArea.width
    readonly property alias pageHeight: pageArea.height

    // What the pen writes
    property int duration: 4
    property int dots: 0
    property bool chordMode: false
    property int voice: 1
    // With the select tool, the pen selects like a finger instead of writing;
    // with the ink tool, it draws freehand. One at a time.
    property bool selecting: false
    property bool inking: false
    onSelectingChanged: if (selecting) inking = false
    onInkingChanged: {
        if (inking) {
            selecting = false
        }
        updateInking()
    }
    // The backend sends the pen's strokes for the ink tool, the grid and the
    // fret pad
    function updateInking() {
        command("inking", { on: inking || gridShown || fretPad.visible || tabWriting })
    }
    function fretStroke(message) {
        fretPad.penStroke(message)
    }
    readonly property bool fretPadOpen: fretPad.visible
    // The page's ink: {strokes: [[x, y, …]], width}, in page pixels
    property var ink: ({ strokes: [], width: 1.5 })
    onInkChanged: inkLayer.requestPaint()

    // The chord grid, from the backend: shown instead of the pages
    property bool gridShown: false
    property var grid: []
    signal exportGrid()
    signal exportFile(string format, string folder)
    signal chooseExportFolder()
    // The folder exports go to; the backend's until another is chosen
    property string exportFolder: ""
    onGridShownChanged: {
        if (gridShown) {
            command("grid", {})
        }
        // The grid reads the pen's strokes too
        updateInking()
    }
    function gridStroke(message) {
        gridView.penStroke(message)
    }

    // A chord from the chord panel: on the selection, or on a beat of the
    // grid's measure
    function setChord(symbol) {
        if (chords.measure) {
            command("gridChord", { measure: chords.measure.id, beat: chords.beat, symbol: symbol })
        } else {
            command("chordSymbol", { id: state.selected, symbol: symbol })
        }
    }

    // A stroke from the backend, in screen pixels: drawn ink is shown at once
    // and sent back placed on the page; the eraser end removes the strokes it
    // passes over
    function inkStroke(stroke) {
        if (!inking) {
            // Maybe a fret written on the tablature
            const points = []
            for (let i = 0; i + 1 < stroke.points.length; i += 2) {
                const point = pageArea.mapFromGlobal(stroke.points[i], stroke.points[i + 1])
                points.push(point.x, point.y)
            }
            const area = tabAreas.findIndex(a => points[0] >= a.left - 10 && points[0] <= a.right + 10 && points[1] >= a.top && points[1] <= a.bottom)
            if (tabStroke(points, stroke.eraser) && tabInk.itemAt(area)) {
                tabInk.itemAt(area).addScreenStroke(stroke.points, false)
            }
            return
        }
        if (stroke.eraser) {
            const points = []
            for (let i = 0; i + 1 < stroke.points.length; i += 2) {
                const point = inkInput.mapFromGlobal(stroke.points[i], stroke.points[i + 1])
                points.push(point.x, point.y)
            }
            command("ink", { points: points, eraser: true })
        } else {
            inkInput.addScreenStroke(stroke.points, false)
        }
    }
    // Reading: the page fills the screen, taps turn pages
    property bool reading: false
    onReadingChanged: Qt.callLater(() => command("size", { width: Math.round(pageArea.width), height: Math.round(pageArea.height),
        screenWidth: Math.round(editor.width), screenHeight: Math.round(editor.height) }))
    // Palette durations change the selection only after selecting it (with a
    // finger or the select tool), so they don't change what the pen just wrote
    property bool selectedNotWritten: false

    readonly property var selection: state.selection || ({})
    readonly property bool hasEvent: ["note", "chord", "rest", "mRest", "mRpt"].indexOf(selection.kind) >= 0
    readonly property bool hasNote: selection.kind === "note"

    readonly property var durationNames: ({ 1: "Whole", 2: "Half", 4: "Quarter", 8: "Eighth", 16: "16th", 32: "32nd", 64: "64th" })
    readonly property var accidentalSigns: ({ s: "♯", f: "♭", n: "♮", ss: "𝄪", ff: "𝄫" })

    function describe(s) {
        if (!s || !s.kind) {
            return ""
        }
        const rhythm = s.dur ? (s.dots ? "Dotted " + durationNames[s.dur].toLowerCase() : durationNames[s.dur]) : ""
        let text = ""
        if (s.kind === "note" && s.slash) {
            text = rhythm + " slash"
        } else if (s.kind === "note") {
            const accidental = accidentalSigns[s.accid] || accidentalSigns[s.accidGes] || ""
            text = rhythm + (s.inChord ? " chord, " : " note ") + s.pname.toUpperCase() + accidental + s.oct
            if (s.tie) {
                text += ", tied"
            }
        } else if (s.kind === "rest") {
            text = rhythm + " rest"
        } else if (s.kind === "mRest") {
            text = "Measure rest"
        } else if (s.kind === "mRpt") {
            text = "Measure repeat"
        } else {
            text = s.kind
        }
        return s.measureN ? text + " · measure " + s.measureN : text
    }

    function elementById(id) {
        const elements = layout.elements || []
        for (let i = 0; i < elements.length; i++) {
            if (elements[i].id === id) {
                return elements[i]
            }
        }
        return null
    }

    // The staff a point is on or near, and its position on it
    function staffAt(x, y) {
        let best = null
        let bestDistance = Infinity
        for (const staff of layout.staves || []) {
            if (x < staff.left - 10 || x > staff.right + 10 || staff.lines.length < 5 || staff.id.endsWith("-tab")) {
                continue
            }
            const top = staff.lines[0]
            const bottom = staff.lines[staff.lines.length - 1]
            const distance = y < top ? top - y : (y > bottom ? y - bottom : 0)
            if (distance < bestDistance) {
                best = staff
                bestDistance = distance
            }
        }
        if (!best) {
            return null
        }
        const gap = (best.lines[best.lines.length - 1] - best.lines[0]) / (best.lines.length - 1)
        // Up to five ledger lines above and below
        if (bestDistance > 5.5 * gap) {
            return null
        }
        return { staff: best, steps: Math.round((y - best.lines[0]) / (gap / 2)) }
    }

    // The tablature string a point is on: its staff and course (1 the top one)
    function tabAt(x, y) {
        for (const staff of layout.staves || []) {
            if (!staff.id.endsWith("-tab") || x < staff.left - 10 || x > staff.right + 10 || staff.lines.length < 2) {
                continue
            }
            const gap = (staff.lines[staff.lines.length - 1] - staff.lines[0]) / (staff.lines.length - 1)
            const course = Math.round((y - staff.lines[0]) / gap) + 1
            if (course >= 1 && course <= staff.lines.length && Math.abs(y - staff.lines[course - 1]) < gap * 0.6) {
                return { staff: staff, course: course }
            }
        }
        return null
    }

    // Writes a fret on a string of the tablature: on the note there, or the
    // staff's event at that point
    function fretAt(target, x) {
        const fret = fretTarget(target, x)
        if (fret) {
            fretPad.open(fret.id, fret.course, fret.name, -1, fret.adding)
        }
    }

    // What a fret on a string at x goes on: {id, course, name, adding}
    function fretTarget(target, x) {
        const names = target.staff.lines.length === 4 ? ["G", "D", "A", "E"] : ["E", "B", "G", "D", "A", "E"]
        const name = names[target.course - 1] || ("" + target.course)
        const line = target.staff.lines[target.course - 1]
        for (const element of layout.elements || []) {
            if (element.staff === target.staff.id && element.kind === "note"
                    && x >= element.x - 15 && x <= element.x + element.w + 15
                    && line >= element.y - 5 && line <= element.y + element.h + 5) {
                return { id: element.id, course: target.course, name: name, adding: false }
            }
        }
        const source = (layout.staves || []).find(s => s.id === target.staff.id.slice(0, -4))
        const event = source ? eventNear(source, x, 1) : null
        // A note elsewhere on the strings moves here, unless making chords
        return event ? { id: event.id, course: target.course, name: name, adding: chordMode && (event.kind === "note" || event.kind === "chord") } : null
    }

    // Writing frets straight on the tablature: the pen writes with
    // xochitl's ink over each tablature staff of the page (one area a
    // system); a tap there opens the fret pad, a number written is read
    // after a pause, on the string and beat it's written on
    readonly property var tabAreas: {
        const areas = []
        for (const staff of layout.staves || []) {
            if (!staff.id.endsWith("-tab") || staff.lines.length < 2) {
                continue
            }
            const gap = (staff.lines[staff.lines.length - 1] - staff.lines[0]) / (staff.lines.length - 1)
            const top = staff.lines[0] - gap * 0.7, bottom = staff.lines[staff.lines.length - 1] + gap * 0.7
            const area = areas.find(a => Math.abs(a.top - top) < 1)
            if (area) {
                area.left = Math.min(area.left, staff.left)
                area.right = Math.max(area.right, staff.right)
            } else {
                areas.push({ left: staff.left, right: staff.right, top: top, bottom: bottom })
            }
        }
        return areas
    }
    readonly property bool tabWriting: tabAreas.length > 0 && !reading && !gridShown && !inking && !selecting && !fretPad.visible
    onTabWritingChanged: updateInking()
    property var tabPending: [] // strokes being written, in page pixels
    onLayoutChanged: {
        for (let i = 0; i < tabInk.count; i++) {
            if (tabInk.itemAt(i)) {
                tabInk.itemAt(i).strokes = []
            }
        }
    }

    // A stroke on the page, in its pixels
    function tabStroke(points, eraser) {
        if (!tabWriting || eraser || points.length < 2) {
            return false
        }
        const area = tabAreas.findIndex(a => points[0] >= a.left - 10 && points[0] <= a.right + 10 && points[1] >= a.top && points[1] <= a.bottom)
        if (area < 0) {
            return false
        }
        let left = Infinity, top = Infinity, right = -Infinity, bottom = -Infinity
        for (let i = 0; i + 1 < points.length; i += 2) {
            left = Math.min(left, points[i]); right = Math.max(right, points[i])
            top = Math.min(top, points[i + 1]); bottom = Math.max(bottom, points[i + 1])
        }
        if (right - left < 8 && bottom - top < 8) {
            tabReadTimer.stop()
            tabPending = []
            const target = tabAt(points[0], points[1])
            if (target) {
                selectedNotWritten = false
                fretAt(target, points[0])
            }
            return false
        }
        tabPending = tabPending.concat([points])
        tabReadTimer.restart()
        return true
    }

    function readTab() {
        const strokes = tabPending
        tabPending = []
        let left = Infinity, top = Infinity, right = -Infinity, bottom = -Infinity
        for (const points of strokes) {
            for (let i = 0; i + 1 < points.length; i += 2) {
                left = Math.min(left, points[i]); right = Math.max(right, points[i])
                top = Math.min(top, points[i + 1]); bottom = Math.max(bottom, points[i + 1])
            }
        }
        // The string nearest the number's middle, in the measure under it
        const x = (left + right) / 2, y = (top + bottom) / 2
        const staff = (layout.staves || []).find(s => s.id.endsWith("-tab") && x >= s.left && x <= s.right
            && y >= s.lines[0] - 40 && y <= s.lines[s.lines.length - 1] + 40)
        if (!staff) {
            return
        }
        let course = 1
        for (let i = 1; i < staff.lines.length; i++) {
            if (Math.abs(y - staff.lines[i]) < Math.abs(y - staff.lines[course - 1])) {
                course = i + 1
            }
        }
        const fret = fretTarget({ staff: staff, course: course }, x)
        if (fret) {
            selectedNotWritten = false
            command("fretWrite", { id: fret.id, course: fret.course, strokes: strokes, adding: fret.adding, dur: duration, dots: dots })
        }
    }

    Timer {
        id: tabReadTimer
        interval: 900
        onTriggered: editor.readTab()
    }

    // The note, chord or rest of a staff nearest to x, in a voice
    function eventNear(staff, x, voice) {
        let best = null
        let bestDistance = Infinity
        for (const element of layout.elements || []) {
            if (element.staff !== staff.id || ["note", "chord", "rest", "mRest", "space", "mSpace", "mRpt"].indexOf(element.kind) < 0
                    || (element.layer || 1) !== voice) {
                continue
            }
            const distance = Math.abs(element.x + element.w / 2 - x)
            if (distance < bestDistance) {
                best = element
                bestDistance = distance
            }
        }
        return best
    }

    function readingTap(x) {
        turn(x < pageArea.width / 3 ? -1 : 1)
    }

    // A page on or back; in a setlist, past the score's last or first page
    // to the next or previous score
    property string setlistText: "" // "2/5", while playing a setlist
    signal readPast(int direction)
    function turn(direction) {
        const page = (state.page || 1) + direction
        if (reading && setlistText && (page < 1 || page > (state.pages || 1))) {
            readPast(direction)
        } else {
            command("page", { page: page })
        }
    }

    function penTap(x, y) {
        if (reading) {
            readingTap(x)
            return
        }
        if (selecting) {
            selectAt(x, y)
            return
        }
        const tab = tabAt(x, y)
        if (tab) {
            selectedNotWritten = false
            fretAt(tab, x)
            return
        }
        const target = staffAt(x, y)
        if (!target) {
            return
        }
        selectedNotWritten = false
        // Chords take notes from anywhere: only the pitch counts
        if (chordMode && (hasNote || selection.kind === "chord")) {
            command("chordNote", { id: state.selected, steps: target.steps })
            return
        }
        // In voice 2, a measure without it starts it from its voice 1
        const event = eventNear(target.staff, x, voice) || eventNear(target.staff, x, 1)
        if (event) {
            command("note", { id: event.id, steps: target.steps, dur: duration, dots: dots, voice: voice, layer: event.layer || 1 })
        }
    }

    function fingerTap(x, y) {
        if (reading) {
            readingTap(x)
            return
        }
        if (x < pageArea.width * 0.12) {
            command("page", { page: (state.page || 1) - 1 })
            return
        }
        if (x > pageArea.width * 0.88) {
            command("page", { page: (state.page || 1) + 1 })
            return
        }
        selectAt(x, y)
    }

    // Selects the smallest note or rest under the pen or finger, or near it
    function selectAt(x, y) {
        let best = null
        let bestDistance = 60
        for (const element of layout.elements || []) {
            if (["note", "chord", "rest", "mRest", "mRpt"].indexOf(element.kind) < 0) {
                continue
            }
            const dx = Math.max(element.x - x, 0, x - element.x - element.w)
            const dy = Math.max(element.y - y, 0, y - element.y - element.h)
            const distance = Math.sqrt(dx * dx + dy * dy) + (element.kind === "chord" ? 5 : 0)
            if (distance < bestDistance) {
                best = element
                bestDistance = distance
            }
        }
        if (best) {
            selectedNotWritten = true
            command("select", { id: best.id })
        }
    }

    function chooseDuration(value) {
        duration = value
        if (selectedNotWritten && hasEvent) {
            command("duration", { id: state.selected, dur: value, dots: dots })
        }
    }

    function toggleDot() {
        dots = dots ? 0 : 1
        if (selectedNotWritten && hasEvent && selection.dur) {
            command("duration", { id: state.selected, dur: selection.dur, dots: dots })
        }
    }

    function accidental(value) {
        if (hasNote) {
            command("accidental", { id: state.selected, accid: selection.accid === value ? "" : value })
        }
    }

    // Top bar
    Rectangle {
        id: topBar
        anchors { top: parent.top; left: parent.left; right: parent.right }
        height: editor.reading ? 0 : 96
        visible: !editor.reading
        Row {
            anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 8
            Chip { width: 130; text: "Scores"; onClicked: editor.close() }
        }
        Text {
            anchors { left: parent.left; leftMargin: 156; right: pageControls.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
            text: editor.state.title || ""
            elide: Text.ElideRight
            font.pixelSize: 30
            font.bold: true
            font.underline: true
            TapHandler { onTapped: info.open(editor.state.title || "", editor.state.composer || "") }
        }
        Row {
            id: pageControls
            anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 8
            PaletteButton { width: 56; height: 76; text: "‹"; enabled: (editor.state.page || 1) > 1; onClicked: editor.command("page", { page: editor.state.page - 1 }) }
            Text {
                width: 70; height: 76
                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                text: (editor.state.page || 1) + "/" + (editor.state.pages || 1)
                font.pixelSize: 28
            }
            PaletteButton { width: 56; height: 76; text: "›"; enabled: (editor.state.page || 1) < (editor.state.pages || 1); onClicked: editor.command("page", { page: editor.state.page + 1 }) }
            PaletteButton { width: 70; height: 76; icon: "undo"; enabled: !!editor.state.canUndo; onClicked: editor.command("undo", {}) }
            PaletteButton { width: 70; height: 76; icon: "redo"; enabled: !!editor.state.canRedo; onClicked: editor.command("redo", {}) }
            Chip { width: 80; text: "Grid"; onClicked: editor.gridShown = true }
            Chip { width: 84; text: "Read"; onClicked: editor.reading = true }
            Chip { width: 118; text: "Export"; onClicked: exportPanel.visible = true }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 3; color: "black" }
    }

    // The page
    Item {
        id: pageArea
        anchors { top: topBar.bottom; left: parent.left; right: parent.right; bottom: statusBar.top }
        clip: true

        Image {
            anchors { left: parent.left; top: parent.top }
            source: editor.state.image ? "file://" + editor.state.image : ""
            cache: false
            smooth: false
        }

        // The ink, thin, over the music
        Canvas {
            id: inkLayer
            anchors.fill: parent
            onPaint: {
                const ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                ctx.strokeStyle = "black"
                ctx.lineWidth = editor.ink.width || 1.5
                ctx.lineCap = "round"
                ctx.lineJoin = "round"
                for (const stroke of editor.ink.strokes || []) {
                    ctx.beginPath()
                    ctx.moveTo(stroke[0], stroke[1])
                    for (let i = 2; i + 1 < stroke.length; i += 2) {
                        ctx.lineTo(stroke[i], stroke[i + 1])
                    }
                    if (stroke.length === 2) {
                        ctx.lineTo(stroke[0] + 0.5, stroke[1] + 0.5)
                    }
                    ctx.stroke()
                }
            }
        }
        // While inking, the pen writes with xochitl's own ink, as fast as in a
        // notebook; each finished stroke goes to the backend, which places it
        NativeInk {
            id: inkInput
            anchors.fill: parent
            visible: editor.inking && !editor.reading && !editor.gridShown
            lineWidth: editor.ink.width || 1.5
            nativeLineThickness: 1
            onStrokesEdited: {
                if (strokes.length === 0) {
                    return
                }
                const drawn = strokes
                strokes = []
                for (const points of drawn) {
                    editor.command("ink", { points: points, eraser: false })
                }
            }
        }

        // The pen's ink over the tablature, for writing frets
        Repeater {
            id: tabInk
            model: editor.tabWriting ? editor.tabAreas : []
            delegate: NativeInk {
                required property var modelData
                x: modelData.left - 10
                y: modelData.top
                width: modelData.right - modelData.left + 20
                height: modelData.bottom - modelData.top
                lineWidth: 2.5
                nativeLineThickness: 1.5
                onStrokesEdited: {
                    // On a PC: the mouse draws
                    if (!isNative && strokes.length > 0) {
                        const last = strokes[strokes.length - 1]
                        const points = []
                        for (let i = 0; i + 1 < last.length; i += 2) {
                            points.push(last[i] + x, last[i + 1] + y)
                        }
                        if (!editor.tabStroke(points, false)) {
                            strokes = strokes.slice(0, -1)
                        }
                    }
                }
            }
        }

        // The selection
        Rectangle {
            readonly property var element: editor.elementById(editor.state.selected || "")
            visible: element !== null && !editor.reading
            x: element ? element.x - 8 : 0
            y: element ? element.y - 8 : 0
            width: element ? element.w + 16 : 0
            height: element ? element.h + 16 : 0
            color: "transparent"
            border.width: 4
            radius: 6
        }

        // The pen arrives as mouse events, fingers as touches
        TapHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.Stylus
            enabled: !editor.inking
            onTapped: point => editor.penTap(point.position.x, point.position.y)
        }
        TapHandler {
            acceptedDevices: PointerDevice.TouchScreen
            onTapped: point => editor.fingerTap(point.position.x, point.position.y)
        }
        // Swiping a finger left or right turns the page. A passive handler:
        // it only watches where the finger lands and lifts, so taps still work
        PointHandler {
            id: swipe
            acceptedDevices: PointerDevice.TouchScreen
            property real dx: 0
            property real dy: 0
            onTranslationChanged: {
                dx = translation.x
                dy = translation.y
            }
            onActiveChanged: {
                if (!active) {
                    if (Math.abs(dx) > 120 && Math.abs(dx) > 2 * Math.abs(dy)) {
                        editor.turn(dx < 0 ? 1 : -1)
                    }
                }
                dx = 0
                dy = 0
            }
        }
    }

    // What's selected, and messages
    Rectangle {
        id: statusBar
        anchors { left: parent.left; right: parent.right; bottom: palette.top }
        height: editor.reading ? 0 : 56
        visible: !editor.reading
        Rectangle { anchors.top: parent.top; width: parent.width; height: 3; color: "black" }
        Text {
            anchors { left: parent.left; leftMargin: 16; right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
            text: editor.status || editor.describe(editor.selection)
            elide: Text.ElideRight
            font.pixelSize: 26
        }
    }

    // Where in the setlist
    Text {
        anchors { left: parent.left; top: parent.top; margins: 12 }
        visible: editor.reading && !!editor.setlistText
        text: editor.setlistText
        font.pixelSize: 24
        color: "#555"
    }

    // Back to editing
    Chip {
        anchors { right: parent.right; top: parent.top; margins: 8 }
        visible: editor.reading
        width: 120
        height: 56
        text: "Edit"
        onClicked: editor.reading = false
    }

    ChordGrid {
        id: gridView
        anchors.fill: parent
        z: 5 // over the page and the palette
        visible: editor.gridShown
        measures: editor.grid
        title: editor.state.title || ""
        canUndo: !!editor.state.canUndo
        canRedo: !!editor.state.canRedo
        size: editor.state.gridScale || 100
        onResize: size => editor.command("gridScale", { size: size })
        onBack: { chords.visible = false; editor.gridShown = false }
        onEdit: measure => chords.openMeasure(measure)
        onCommand: (action, args) => editor.command(action, args)
        onExportPdf: editor.exportGrid()
    }

    MorePanel {
        id: more
        anchors { left: parent.left; right: parent.right; bottom: statusBar.top }
        height: Math.min(contentHeight, statusBar.y - topBar.height)
        selection: editor.selection
        fifths: editor.state.fifths || 0
        canPaste: !!editor.state.canPaste
        copied: editor.state.copied || 0
        scale: editor.state.scale || 100
        staves: editor.state.staves || []
        chordSymbolsShown: editor.state.chordSymbolsShown !== false
        multiRests: !!editor.state.multiRests
        onCommand: (action, args) => editor.command(action, Object.assign({ id: editor.state.selected }, args || {}))
        onChordSymbol: { visible = false; chords.open(editor.selection.chord || "") }
        onLyrics: { visible = false; lyricsPanel.open() }
        onRead: { visible = false; editor.reading = true }
        onText: (kind, label, current) => { visible = false; textPanel.open(kind, label, current) }
    }

    TextPanel {
        id: textPanel
        z: 6
        anchors { left: parent.left; right: parent.right }
        y: editor.height - Math.max(Qt.inputMethod.keyboardRectangle.height, 450) - height
        height: 280
        onApply: (kind, text) => kind === "harm"
            ? editor.setChord(text)
            : editor.command("text", { id: editor.state.selected, kind: kind, text: text })
    }

    LyricsPanel {
        id: lyricsPanel
        // Just above the keyboard, so the music being written for stays visible
        anchors { left: parent.left; right: parent.right }
        y: editor.height - Math.max(Qt.inputMethod.keyboardRectangle.height, 450) - height
        height: 280
        selection: editor.selection
        onLyric: (text, advance) => editor.command("lyric", { id: editor.state.selected, text: text, advance: advance })
    }

    ExportPanel {
        id: exportPanel
        z: 6
        anchors { left: parent.left; right: parent.right; bottom: statusBar.top }
        height: 600
        folder: editor.exportFolder || editor.state.exportFolder || ""
        onPdf: editor.exportPdf()
        onGridPdf: editor.exportGrid()
        onFile: format => editor.exportFile(format, folder)
        onChangeFolder: editor.chooseExportFolder()
    }

    FretPad {
        id: fretPad
        z: 6
        anchors { left: parent.left; right: parent.right; bottom: statusBar.top }
        height: 760
        onVisibleChanged: editor.updateInking()
        onFret: (id, course, fret, adding) => editor.command("fret", { id: id, course: course, fret: fret, adding: adding, dur: editor.duration, dots: editor.dots })
        onWritten: (id, course, strokes, adding) => editor.command("fretWrite", { id: id, course: course, strokes: strokes, adding: adding, dur: editor.duration, dots: editor.dots })
    }

    ChordPanel {
        id: chords
        z: 6
        anchors { left: parent.left; right: parent.right; bottom: statusBar.top }
        height: measure ? 900 : 760
        onApply: symbol => editor.setChord(symbol)
        onType: symbol => textPanel.open("harm", "Chord symbol, as it should read (like B7alt or C7#9)", symbol)
    }

    InfoPanel {
        id: info
        anchors { left: parent.left; right: parent.right; top: topBar.bottom }
        height: 480
        onDone: (title, composer) => editor.command("metadata", { title: title, composer: composer })
    }

    // The palette
    Column {
        id: palette
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; bottomMargin: editor.reading ? 0 : 12 }
        spacing: 8
        visible: !editor.reading
        height: editor.reading ? 0 : implicitHeight

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8
            PaletteButton { icon: "select"; checked: editor.selecting; onClicked: editor.selecting = !editor.selecting }
            PaletteButton { icon: "ink"; checked: editor.inking; onClicked: editor.inking = !editor.inking }
            PaletteButton { icon: "whole"; checked: editor.duration === 1; onClicked: editor.chooseDuration(1) }
            PaletteButton { icon: "half"; checked: editor.duration === 2; onClicked: editor.chooseDuration(2) }
            PaletteButton { icon: "quarter"; checked: editor.duration === 4; onClicked: editor.chooseDuration(4) }
            PaletteButton { icon: "eighth"; checked: editor.duration === 8; onClicked: editor.chooseDuration(8) }
            PaletteButton { icon: "sixteenth"; checked: editor.duration === 16; onClicked: editor.chooseDuration(16) }
            PaletteButton { icon: "thirtysecond"; checked: editor.duration === 32; onClicked: editor.chooseDuration(32) }
            PaletteButton { icon: "dot"; checked: editor.dots > 0; onClicked: editor.toggleDot() }
            PaletteButton { icon: "rest"; enabled: editor.hasEvent; onClicked: editor.command("rest", { id: editor.state.selected }) }
            PaletteButton { text: "⋯"; checked: more.visible; onClicked: more.visible = !more.visible }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8
            PaletteButton { icon: "sharp"; enabled: editor.hasNote; checked: editor.selection.accid === "s"; onClicked: editor.accidental("s") }
            PaletteButton { icon: "flat"; enabled: editor.hasNote; checked: editor.selection.accid === "f"; onClicked: editor.accidental("f") }
            PaletteButton { icon: "natural"; enabled: editor.hasNote; checked: editor.selection.accid === "n"; onClicked: editor.accidental("n") }
            PaletteButton { text: "tie"; enabled: editor.hasNote; checked: !!editor.selection.tie; onClicked: editor.command("tie", { id: editor.state.selected }) }
            PaletteButton { text: "+♪"; checked: editor.chordMode; onClicked: editor.chordMode = !editor.chordMode }
            PaletteButton { text: "V" + editor.voice; checked: editor.voice === 2; onClicked: editor.voice = editor.voice === 1 ? 2 : 1 }
            PaletteButton { text: "▲"; enabled: editor.hasNote; onClicked: editor.command("transpose", { id: editor.state.selected, steps: 1 }) }
            PaletteButton { text: "▼"; enabled: editor.hasNote; onClicked: editor.command("transpose", { id: editor.state.selected, steps: -1 }) }
            PaletteButton { text: "◀"; onClicked: editor.command("move", { id: editor.state.selected, direction: -1 }) }
            PaletteButton { text: "▶"; onClicked: editor.command("move", { id: editor.state.selected, direction: 1 }) }
        }
    }
}
