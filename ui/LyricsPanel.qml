// Types lyrics one syllable at a time: Next (or Enter) puts the syllable under
// the selected note and moves to the next note. End a syllable with "-" to
// join it to the next one.
import QtQuick

Rectangle {
    id: panel
    color: "white"
    border.width: 3
    visible: false

    property var selection: ({})
    signal lyric(string text, bool advance)

    function open() {
        visible = true
        input.text = selection.lyric || ""
        input.forceActiveFocus()
        Qt.inputMethod.show()
    }

    function close() {
        Qt.inputMethod.hide()
        visible = false
    }

    // The next note's syllable, once the backend has moved on
    onSelectionChanged: if (visible) input.text = selection.lyric || ""

    MouseArea { anchors.fill: parent }

    Column {
        anchors { fill: parent; margins: 24 }
        spacing: 16
        Text {
            text: "Lyrics: end a syllable with - to join it to the next"
            font.pixelSize: 26
        }
        Rectangle {
            width: parent.width
            height: 76
            border.width: 2
            TextInput {
                id: input
                anchors { fill: parent; leftMargin: 16; rightMargin: 16 }
                verticalAlignment: TextInput.AlignVCenter
                font.pixelSize: 34
                clip: true
                // Lyrics aren't sentences
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                onAccepted: panel.lyric(input.text, true)
            }
            TapHandler { onTapped: { input.forceActiveFocus(); Qt.inputMethod.show() } }
        }
        Row {
            spacing: 12
            Chip { text: "Done"; onClicked: { panel.lyric(input.text, false); panel.close() } }
            Chip { text: "Clear"; onClicked: { input.text = ""; panel.lyric("", false) } }
            Chip { text: "Next ▶"; onClicked: panel.lyric(input.text, true) }
        }
    }
}
