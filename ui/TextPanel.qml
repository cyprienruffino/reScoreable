// A text for the selected note or rest, typed with xochitl's keyboard: a
// tempo marking or staff text.
import QtQuick

Rectangle {
    id: panel
    color: "white"
    border.width: 3
    visible: false

    property string kind: "tempo"
    property string label: "Tempo"
    property bool removable: true // what's typed can be removed
    signal apply(string kind, string text)

    function open(kind, label, current) {
        panel.kind = kind
        panel.label = label
        input.text = current
        visible = true
        input.forceActiveFocus()
        Qt.inputMethod.show()
    }

    function close() {
        Qt.inputMethod.hide()
        visible = false
    }

    MouseArea { anchors.fill: parent }

    Column {
        anchors { fill: parent; margins: 24 }
        spacing: 16
        Text { text: panel.label; font.pixelSize: 26 }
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
                onAccepted: { panel.apply(panel.kind, input.text); panel.close() }
            }
            TapHandler { onTapped: { input.forceActiveFocus(); Qt.inputMethod.show() } }
        }
        Row {
            spacing: 12
            Chip { text: "Cancel"; onClicked: panel.close() }
            Chip { text: "Remove"; visible: panel.removable; onClicked: { panel.apply(panel.kind, ""); panel.close() } }
            Chip { text: "Apply"; onClicked: { panel.apply(panel.kind, input.text); panel.close() } }
        }
    }
}
