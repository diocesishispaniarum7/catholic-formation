import QtQuick
import QtQuick.Controls
import "Theme.js" as Theme

Button {
    id: control

    property string variant: "primary"
    property color baseColor: variant === "warning" ? Theme.warning
                              : variant === "danger" ? Theme.danger
                              : variant === "secondary" ? Theme.buttonSecondary
                              : Theme.primary
    property color hoverColor: variant === "warning" ? Theme.warningDark
                               : variant === "danger" ? Theme.dangerDark
                               : variant === "secondary" ? Theme.buttonSecondaryHover
                               : Theme.primaryDark
    property color labelColor: variant === "secondary" ? Theme.buttonSecondaryText
                                                        : Theme.textOnPrimary

    implicitHeight: 34
    leftPadding: 14
    rightPadding: 14
    font.bold: true
    font.pointSize: 10

    contentItem: Text {
        text: control.text
        font: control.font
        color: control.enabled ? control.labelColor : Theme.textDisabled
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: 6
        color: !control.enabled
               ? Theme.buttonDisabledBackground
               : control.down
                 ? Qt.darker(control.baseColor, 1.15)
                 : control.hovered
                   ? control.hoverColor
                   : control.baseColor
    }
}
