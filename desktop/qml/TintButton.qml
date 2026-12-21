import QtQuick
import QtQuick.Controls.Basic
import Lumeo

// A round icon button: transparent at rest over dark ground (matching the
// bar's downloads icon), or [filled] over raw artwork/video where white
// glyphs need their own subtle backing.
AbstractButton {
    id: button

    required property string glyph
    property string tip
    // Use a soft translucent backing when sitting over un-scrimmed video.
    property bool filled: false

    implicitWidth: 36
    implicitHeight: 36
    focusPolicy: Qt.TabFocus
    opacity: enabled ? 1 : 0.4
    Accessible.name: tip
    ToolTip {
        text: button.tip
        visible: button.hovered && button.tip !== ""
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }

    background: Rectangle {
        radius: width / 2
        color: button.filled
               ? (button.down ? Qt.alpha(Tokens.page, 0.78)
                  : button.hovered ? Qt.alpha(Tokens.page, 0.68)
                  : Qt.alpha(Tokens.page, 0.52))
               : (button.down ? Tokens.tint
                  : button.hovered ? Tokens.hover
                  : "transparent")
        border.width: button.visualFocus ? 2 : button.filled ? 1 : 0
        border.color: button.visualFocus ? Theme.accent : Tokens.rim
    }
    contentItem: Item {
        Glyph {
            anchors.centerIn: parent
            glyph: button.glyph
            size: 20
            color: button.hovered || button.filled ? Tokens.text : Tokens.dim
        }
    }
}
