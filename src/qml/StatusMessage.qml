import QtQuick
import QtQuick.Controls
import "Theme.js" as Theme

/* Missatge temporal d'estat (èxit / error) compartit per les pàgines. */
Label {
    property bool ok: true

    color: ok ? Theme.success : Theme.danger
    font.bold: true
    visible: text !== ""
    wrapMode: Text.WordWrap
}
