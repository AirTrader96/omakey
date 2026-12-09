import QtQuick
import QtQuick.Controls

// A compact icon-only action with a tooltip, matching the profile-row icon
// pattern. The tint is bound to Theme by the caller, so it follows an Omarchy
// theme switch.
Button {
    id: btn

    property string tip: ""
    property int iconSize: 20

    implicitWidth: 34
    implicitHeight: 32
    padding: 0
    hoverEnabled: true
    Accessible.name: tip

    ToolTip.visible: hovered && tip.length > 0
    ToolTip.text: tip
    ToolTip.delay: 350

    background: Rectangle {
        radius: Math.min(6, theme.radius)
        color: btn.down ? theme.lighterBackground
                        : (btn.hovered ? theme.background : "transparent")
        border.width: btn.hovered ? 1 : 0
        border.color: theme.selection
    }

    contentItem: Item {
        Image {
            anchors.centerIn: parent
            source: btn.icon.source
            sourceSize.width: btn.iconSize
            sourceSize.height: btn.iconSize
            fillMode: Image.PreserveAspectFit
            opacity: btn.enabled ? 1.0 : 0.4
        }
    }

    HoverHandler {
        cursorShape: Qt.PointingHandCursor
    }
}
