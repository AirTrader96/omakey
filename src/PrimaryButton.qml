import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// The primary action: filled with the Omarchy accent and text that stays
// readable on it. Uses theme.accent directly so it follows theme switches
// live, instead of relying on Material's highlighted style (whose accent did
// not propagate here, leaving highlighted buttons transparent).
Button {
    id: btn
    Material.elevation: 0

    contentItem: Label {
        text: btn.text
        font: btn.font
        color: btn.enabled ? theme.accentForeground : theme.darkForeground
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        implicitWidth: 64
        implicitHeight: 36
        radius: Math.min(4, theme.radius)
        color: btn.enabled
            ? (btn.down ? Qt.darker(theme.accent, 1.15)
                        : (btn.hovered ? Qt.lighter(theme.accent, 1.08) : theme.accent))
            : theme.darkBackground
    }
}
