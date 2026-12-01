// The list of scores, and the form for a new one.
import QtQuick

Rectangle {
    id: scores
    color: "white"

    property var files: []
    signal open(string path)
    signal create(var options)
    signal quit()
    signal share(bool on)
    property bool sharing: false
    property string shareUrl: ""

    // The new score's settings
    property string instrument: "treble"
    property int fifths: 0
    property var meter: [4, 4]
    property int measures: 16

    readonly property var instruments: [
        { id: "treble", label: "Treble" },
        { id: "bass", label: "Bass" },
        { id: "piano", label: "Piano" },
        { id: "treble8vb", label: "Treble 8vb" },
        { id: "alto", label: "Alto" },
        { id: "tenor", label: "Tenor" }
    ]
    readonly property var meters: [[4, 4], [3, 4], [2, 4], [6, 8], [2, 2], [12, 8]]
    readonly property var majorKeys: ["C♭", "G♭", "D♭", "A♭", "E♭", "B♭", "F", "C", "G", "D", "A", "E", "B", "F♯", "C♯"]

    function keyName(fifths) {
        if (fifths === 0) {
            return "C major, no sharps or flats"
        }
        const count = Math.abs(fifths)
        return majorKeys[fifths + 7] + " major, " + count + (fifths > 0 ? " sharp" : " flat") + (count > 1 ? "s" : "")
    }

    Column {
        anchors { fill: parent; margins: 40 }
        spacing: 28

        Item {
            width: parent.width
            height: 80
            Text { anchors.verticalCenter: parent.verticalCenter; text: "Scores"; font.pixelSize: 56; font.bold: true }
            Chip { anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: "Close"; onClicked: scores.quit() }
        }

        // Saved scores, newest first, then the samples
        Column {
            width: parent.width
            spacing: 0
            Repeater {
                model: scores.files.slice(0, 8)
                delegate: Rectangle {
                    width: parent.width
                    height: 84
                    color: tap.pressed ? "black" : "white"
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: "black" }
                    Text {
                        anchors { left: parent.left; leftMargin: 8; verticalCenter: parent.verticalCenter }
                        text: modelData.title
                        font.pixelSize: 34
                        color: tap.pressed ? "white" : "black"
                    }
                    Text {
                        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: modelData.sample ? "Sample" : modelData.modified.replace("T", " ").slice(0, 16)
                        font.pixelSize: 24
                        color: tap.pressed ? "white" : "#555555"
                    }
                    MouseArea { id: tap; anchors.fill: parent; onClicked: scores.open(modelData.path) }
                }
            }
            Text {
                visible: scores.files.length === 0
                text: "No scores yet"
                font.pixelSize: 30
            }
        }

        Row {
            spacing: 16
            Chip { text: scores.sharing ? "Stop sharing" : "Share over Wi-Fi"; checked: scores.sharing; onClicked: scores.share(!scores.sharing) }
            Text {
                height: 72
                verticalAlignment: Text.AlignVCenter
                visible: scores.sharing
                text: "Open " + scores.shareUrl.replace("http://", "") + "\nin a browser on the same network"
                font.pixelSize: 24
            }
        }

        Rectangle { width: parent.width; height: 3; color: "black" }
        Text { text: "New score"; font.pixelSize: 40; font.bold: true }

        Text { text: "Staff"; font.pixelSize: 26 }
        Flow {
            width: parent.width
            spacing: 12
            Repeater {
                model: scores.instruments
                delegate: Chip { text: modelData.label; checked: scores.instrument === modelData.id; onClicked: scores.instrument = modelData.id }
            }
        }

        Text { text: "Key: " + scores.keyName(scores.fifths); font.pixelSize: 26 }
        Row {
            spacing: 12
            Chip { text: "♭"; width: 90; onClicked: scores.fifths = Math.max(-7, scores.fifths - 1) }
            Chip { text: "C"; width: 90; checked: scores.fifths === 0; onClicked: scores.fifths = 0 }
            Chip { text: "♯"; width: 90; onClicked: scores.fifths = Math.min(7, scores.fifths + 1) }
        }

        Text { text: "Time"; font.pixelSize: 26 }
        Flow {
            width: parent.width
            spacing: 12
            Repeater {
                model: scores.meters
                delegate: Chip {
                    width: 110
                    text: modelData[0] + "/" + modelData[1]
                    checked: scores.meter[0] === modelData[0] && scores.meter[1] === modelData[1]
                    onClicked: scores.meter = modelData
                }
            }
        }

        Text { text: "Measures"; font.pixelSize: 26 }
        Row {
            spacing: 12
            Repeater {
                model: [8, 16, 32, 64]
                delegate: Chip { width: 110; text: modelData; checked: scores.measures === modelData; onClicked: scores.measures = modelData }
            }
        }

        Chip {
            width: 360
            height: 96
            text: "Create"
            onClicked: scores.create({
                title: "Untitled",
                instrument: scores.instrument,
                fifths: scores.fifths,
                beats: scores.meter[0],
                beatUnit: scores.meter[1],
                measures: scores.measures
            })
        }
    }
}
