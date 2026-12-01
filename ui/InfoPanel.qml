// The score's title and composer, edited with xochitl's on-screen keyboard.
import QtQuick

Rectangle {
    id: panel
    color: "white"
    border.width: 3
    visible: false

    signal done(string title, string composer)

    function open(title, composer) {
        titleField.text = title
        composerField.text = composer
        visible = true
        titleField.forceActiveFocus()
        Qt.inputMethod.show()
    }

    function close() {
        Qt.inputMethod.hide()
        visible = false
    }

    // Keeps taps from reaching the page behind
    MouseArea { anchors.fill: parent }

    Column {
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 32 }
        spacing: 20

        Text { text: "Title"; font.pixelSize: 26 }
        Field { id: titleField; width: parent.width; onAccepted: composerField.forceActiveFocus() }
        Text { text: "Composer"; font.pixelSize: 26 }
        Field { id: composerField; width: parent.width; onAccepted: panel.finish() }

        Row {
            spacing: 16
            Chip { text: "Cancel"; onClicked: panel.close() }
            Chip { text: "Done"; onClicked: panel.finish() }
        }
    }

    function finish() {
        done(titleField.text, composerField.text)
        close()
    }

    component Field: Rectangle {
        property alias text: input.text
        signal accepted()
        function forceActiveFocus() {
            input.forceActiveFocus()
            Qt.inputMethod.show()
        }
        height: 76
        border.width: 2
        TextInput {
            id: input
            anchors { fill: parent; leftMargin: 16; rightMargin: 16 }
            verticalAlignment: TextInput.AlignVCenter
            font.pixelSize: 34
            clip: true
            onAccepted: parent.accepted()
        }
        TapHandler { onTapped: parent.forceActiveFocus() }
    }
}
