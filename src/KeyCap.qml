import QtQuick

// A small themed keycap used next to the wordmark. Everything is bound to the
// Theme properties, so an Omarchy theme switch updates it live.
Item {
    id: keyCap

    property string text: "key"
    property color faceColor: theme.accent
    property color textColor: theme.accentForeground
    property int keyRadius: 7
    property int fontSize: 15

    implicitWidth: Math.max(46, capText.implicitWidth + 22)
    implicitHeight: 32

    // The lower plate gives the cap its key-like depth.
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: 3
        height: parent.height - 3
        radius: keyCap.keyRadius
        antialiasing: true
        color: Qt.darker(keyCap.faceColor, 1.35)
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: parent.height - 4
        radius: keyCap.keyRadius
        antialiasing: true
        border.width: 1
        border.color: Qt.darker(keyCap.faceColor, 1.22)
        gradient: Gradient {
            GradientStop { position: 0.0; color: Qt.lighter(keyCap.faceColor, 1.16) }
            GradientStop { position: 1.0; color: Qt.darker(keyCap.faceColor, 1.04) }
        }

        Text {
            id: capText
            anchors.centerIn: parent
            text: keyCap.text
            color: keyCap.textColor
            font.pixelSize: keyCap.fontSize
            font.bold: true
            font.family: "monospace"
            font.letterSpacing: 0.4
        }
    }
}
