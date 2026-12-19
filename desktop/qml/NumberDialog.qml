import QtQuick
import QtQuick.Controls.Basic
import Lumeo

// Asks for a number between [min] and [max], whole unless [decimals] says
// how many decimal places it may take.
Dialog {
    id: dialog

    property string unit
    property real min
    property real max
    property real initial
    property int decimals: 0
    readonly property real number: Number(field.text.replace(",", "."))

    function textFor(value) {
        if (dialog.decimals > 0)
            return Number(value).toLocaleString(Qt.locale(), "f", dialog.decimals)
                .replace(/[.,]0+$/, "")
        return String(Math.round(value))
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    width: 340
    padding: 24
    topPadding: 8

    onAboutToShow: {
        field.text = textFor(Math.max(min, Math.min(initial, max)))
        field.selectAll()
        field.forceActiveFocus()
    }

    background: Rectangle {
        color: Tokens.floating
        radius: Tokens.radiusFloating
        border.color: Tokens.rim
    }
    header: Text {
        text: dialog.title
        padding: 24
        bottomPadding: 8
        color: Tokens.text
        font.family: Tokens.fontSans
        font.pixelSize: Tokens.textShelf
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
    }

    Column {
        spacing: 8

        Row {
            spacing: 10

            IntValidator {
                id: whole
                bottom: Math.ceil(dialog.min)
                top: Math.floor(dialog.max)
            }
            DoubleValidator {
                id: fractional
                bottom: dialog.min
                top: dialog.max
                decimals: dialog.decimals
                notation: DoubleValidator.StandardNotation
            }
            TextField {
                id: field
                objectName: "number"
                width: 160
                validator: dialog.decimals > 0 ? fractional : whole
                color: Tokens.text
                font.family: Tokens.fontSans
                font.pixelSize: 15
                background: Rectangle {
                    radius: Tokens.radiusControl
                    color: Tokens.surface
                    border.color: field.activeFocus ? Theme.accent : Tokens.line
                }
                onAccepted: if (acceptableInput) dialog.accept()
            }
            Text {
                anchors.verticalCenter: field.verticalCenter
                text: dialog.unit
                color: Tokens.dim
                font.family: Tokens.fontSans
                font.pixelSize: 15
            }
        }
        Text {
            text: qsTrId("settingsNumberRange").arg(dialog.textFor(dialog.min))
                                               .arg(dialog.textFor(dialog.max))
                                               .arg(dialog.unit)
            color: Tokens.muted
            font.family: Tokens.fontSans
            font.pixelSize: 12
        }
    }

    footer: DialogButtonBox {
        padding: 16
        background: null
        QuietButton {
            implicitHeight: 36
            text: qsTrId("commonCancel")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
        QuietButton {
            objectName: "set"
            implicitHeight: 36
            text: qsTrId("commonSet")
            enabled: field.acceptableInput
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
    }
}
