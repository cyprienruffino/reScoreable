// Picks a fret for a string of the tablature, tapped or written by hand: the
// note there takes it, or a rest becomes a note of the chosen duration.
import QtQuick

Rectangle {
    id: panel
    color: "white"
    border.width: 3
    visible: false

    signal fret(string id, int course, int fret, bool adding)
    // Handwriting, in the writing area's pixels
    signal written(string id, int course, var strokes, bool adding)

    property string eventId: ""
    property int course: 1
    property string stringName: ""
    property int current: -1
    property bool adding: false

    function open(id, course, name, current, adding) {
        eventId = id
        panel.course = course
        stringName = name
        panel.current = current
        panel.adding = adding
        pending = []
        writing.strokes = []
        visible = true
    }

    property var pending: []

    // A pen stroke from the backend, in screen pixels, with native ink
    function penStroke(message) {
        const points = []
        let inside = false
        for (let i = 0; i + 1 < message.points.length; i += 2) {
            const point = writing.mapFromGlobal(message.points[i], message.points[i + 1])
            points.push(point.x, point.y)
            inside = inside || (point.x >= 0 && point.y >= 0 && point.x <= writing.width && point.y <= writing.height)
        }
        if (inside && !message.eraser) {
            writing.strokes = writing.strokes.concat([points])
            pending = pending.concat([points])
            readTimer.restart()
        }
    }

    Timer {
        id: readTimer
        interval: 900
        onTriggered: {
            if (panel.pending.length > 0) {
                panel.visible = false
                panel.written(panel.eventId, panel.course, panel.pending, panel.adding)
                panel.pending = []
            }
        }
    }

    // Keeps taps from reaching the page behind
    MouseArea { anchors.fill: parent }

    Column {
        anchors { fill: parent; margins: 24 }
        spacing: 14

        Row {
            width: parent.width
            Text {
                width: parent.width - closeButton.width
                height: closeButton.height
                verticalAlignment: Text.AlignVCenter
                text: "Fret on the " + panel.stringName + " string" + (panel.adding ? ", added" : "")
                font.pixelSize: 32
                font.bold: true
                elide: Text.ElideRight
            }
            Chip { id: closeButton; text: "Cancel"; onClicked: panel.visible = false }
        }

        Grid {
            id: frets
            columns: 7
            spacing: 8
            readonly property real cell: (parent.width - spacing * (columns - 1)) / columns
            Repeater {
                model: 25
                delegate: Chip {
                    minimumWidth: 0
                    width: frets.cell
                    height: 80
                    text: index
                    checked: index === panel.current
                    onClicked: {
                        panel.visible = false
                        panel.fret(panel.eventId, panel.course, index, panel.adding)
                    }
                }
            }
        }

        // Or written with the pen
        Rectangle {
            width: parent.width
            height: parent.height - y
            border.width: 2
            radius: 8
            Text {
                anchors.centerIn: parent
                visible: writing.strokes.length === 0
                text: "or write the fret here"
                font.pixelSize: 26
                color: "#888"
            }
            NativeInk {
                id: writing
                anchors.fill: parent
                visible: panel.visible
                lineWidth: 3
                nativeLineThickness: 2
                onStrokesEdited: {
                    // On a PC: the mouse draws
                    if (!isNative && strokes.length > 0) {
                        panel.pending = panel.pending.concat([strokes[strokes.length - 1]])
                        readTimer.restart()
                    }
                }
            }
        }
    }
}
