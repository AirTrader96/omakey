import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A neutral, solid button that matches omakey's dark theme. Material's default
// non-highlighted button renders translucent with an elevation shadow, which
// reads as a "white frame" on dark backgrounds; this gives it a real fill and
// border so it looks like the primary button, just without the accent.
Button {
    id: btn
    Material.elevation: 0
    background: Rectangle {
        implicitWidth: 64
        implicitHeight: 36
        radius: Math.min(4, theme.radius)
        color: btn.enabled
            ? (btn.down ? Qt.darker(theme.lighterBackground, 1.2)
                        : (btn.hovered ? Qt.lighter(theme.lighterBackground, 1.15) : theme.lighterBackground))
            : theme.background
        border.color: theme.selection
        border.width: 1
    }
}
