import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A button in the theme's colors.
Button {
    id: control
    focusPolicy: Qt.NoFocus
    topInset: 0
    bottomInset: 0
    implicitHeight: 34
    leftPadding: 14
    rightPadding: 14
    background: Rectangle {
        radius: theme.radius
        color: control.highlighted ? (control.down ? Qt.darker(theme.accent, 1.15) : theme.accent)
                                   : Qt.alpha(theme.foreground, control.down ? 0.16 : control.hovered ? 0.1 : 0.05)
        border.color: control.highlighted ? "transparent" : Qt.alpha(theme.foreground, 0.2)
    }
    contentItem: PlainLabel {
        text: control.text
        color: control.highlighted ? theme.accentForeground : theme.foreground
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
