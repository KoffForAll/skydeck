import QtQuick
import QtQuick.Controls
import QtQml.Models

Button {
    id: control
    objectName: "languageButton"
    property bool compact: false
    leftPadding: compact ? 2 : 12
    rightPadding: compact ? 2 : 12
    topPadding: compact ? 2 : 8
    bottomPadding: compact ? 2 : 8
    text: (compact ? "" : qsTr("Language") + " · ") + translator.language.toUpperCase()
    contentItem: Text {
        text: control.text
        color: "#f2f4f8"
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        font: control.font
        elide: Text.ElideRight
    }
    Accessible.name: qsTr("Language") + " / Language"
    ToolTip.visible: hovered
    ToolTip.text: qsTr("Language") + " / Language"
    onClicked: languageMenu.open()
    function openMenu() { languageMenu.open() }
    Menu {
        id: languageMenu
        y: control.height
        width: 220
        background: Rectangle { color: "#24262c"; radius: 6; border.color: "#50535b" }
        Instantiator {
            model: translator.languages
            onObjectAdded: (index, object) => languageMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => languageMenu.removeItem(object)
            MenuItem {
                required property var modelData
                objectName: "language-option-" + modelData.code
                text: (translator.overrideCode === modelData.code ? "✓  " : "     ") + (modelData.code === "auto" ? qsTr("System / Auto") : modelData.code === "fi" ? "Suomi" : modelData.name)
                onTriggered: translator.setLanguage(modelData.code)
            }
        }
    }
}
