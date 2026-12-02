// Picks a fret for a string of the tablature: the note there takes it, or a
// rest becomes a note of the chosen duration.
import QtQuick

Rectangle {
    id: panel
    color: "white"
    border.width: 3
    visible: false

    signal fret(string id, int course, int fret, bool adding)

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
        visible = true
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
    }
}
