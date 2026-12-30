import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: root
    objectName: "cyclingDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(610, parent.width - 24)
    height: Math.min(610, parent.height - 24)
    modal: true
    title: qsTr("Cycling weather")
    standardButtons: Dialog.Close

    background: Rectangle {
        color: "#151518"
        border.color: "#38383d"
        border.width: 1
        radius: 12
    }

    Overlay.modal: Rectangle {
        color: "#99000000"
    }

    property int placeIndex: 0
    property string placeName: ""
    property int durationHours: 2
    property double clockSeconds: Math.floor(Date.now() / 1000)

    readonly property var rideResult: {
        var data = backend.data
        return backend.cyclingForecast(placeIndex, durationHours, clockSeconds)
    }

    readonly property string status: rideResult && rideResult.status ? String(rideResult.status) : ""

    readonly property var windows: rideResult && rideResult.windows ? rideResult.windows : []

    readonly property bool narrow: width < 420

    onOpened: clockSeconds = Math.floor(Date.now() / 1000)

    Timer {
        interval: 60000
        repeat: true
        running: root.visible
        onTriggered: root.clockSeconds = Math.floor(Date.now() / 1000)
    }

    function statusMessage(value) {
        switch (value) {
        case "noForecast":
            return qsTr("No forecast is available. Refresh the forecast, then try again.")
        case "stale":
            return qsTr("The forecast is out of date. Refresh the forecast before riding.")
        case "incomplete":
            return qsTr("The forecast is incomplete. Refresh it, or choose a shorter ride (1 hour).")
        case "ready":
            return ""
        default:
            return qsTr("The forecast is not ready. Refresh it and try again.")
        }
    }

    function gradeText(grade) {
        switch (grade) {
        case "favourable":
            return qsTr("Favourable forecast")
        case "caution":
            return qsTr("Use caution")
        case "unfavourable":
            return qsTr("Unfavourable forecast")
        default:
            return qsTr("Forecast grade unavailable")
        }
    }

    function reasonText(reason) {
        switch (reason) {
        case "hazard":
            return qsTr("Fog, wintry precipitation or thunder possible")
        case "cold":
            return qsTr("Possible ice / cold conditions")
        case "hot":
            return qsTr("Heat")
        case "wind":
            return qsTr("Strong steady wind")
        case "rain":
            return qsTr("Rain likely")
        case "chanceUnknown":
            return qsTr("Rain chance unknown")
        case "limitedSources":
            return qsTr("Only one complete source")
        case "dark":
            return qsTr("Darkness, use lights")
        case "daylightUnknown":
            return qsTr("Daylight unknown")
        default:
            return qsTr("Other: %1").arg(String(reason))
        }
    }

    function reasonsText(reasons) {
        if (!reasons || reasons.length === 0)
            return ""
        var parts = []
        for (var i = 0; i < reasons.length; ++i)
            parts.push(reasonText(reasons[i]))
        return qsTr("Reasons: %1").arg(parts.join(", "))
    }

    function daylightText(value) {
        switch (value) {
        case "daylight":
            return qsTr("daylight")
        case "dark":
            return qsTr("dark")
        case "unknown":
            return qsTr("unknown")
        default:
            return qsTr("unknown")
        }
    }

    function formatOne(value) {
        var n = Number(value)
        return isFinite(n) ? n.toFixed(1) : "—"
    }

    function windValue(maxWind) {
        var n = Number(maxWind)
        if (!isFinite(n))
            return NaN
        return backend.windUnit === "m/s" ? n / 3.6 : n
    }

    function windUnitText() {
        return backend.windUnit === "m/s" ? qsTr("m/s") : qsTr("km/h")
    }

    function chanceText(value) {
        var n = Number(value)
        if (!isFinite(n) || n < 0)
            return qsTr("Chance of precipitation: unknown")
        return qsTr("Highest precipitation chance: %1 %").arg(Math.round(n))
    }

    function localizedDateTime(seconds) {
        const date = new Date(seconds * 1000)
        const locale = Qt.locale(translator.language)
        const day = date.toLocaleDateString(locale, "ddd")
        // Finnish abbreviations are conventionally lower case in Qt.
        // Match the short capitalized weekday shown in the rest of the UI.
        const titleDay = day.charAt(0).toUpperCase() + day.slice(1)
        return titleDay + " " + date.toLocaleString(locale, "d.M. HH:mm")
    }

    function timeRangeText(startSeconds, endSeconds) {
        return qsTr("%1 – %2")
            .arg(localizedDateTime(startSeconds))
            .arg(localizedDateTime(endSeconds))
    }

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: root.placeName
            textFormat: Text.PlainText
            font.bold: true
            font.pointSize: 14
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Best riding windows – next 24 hours")
            textFormat: Text.PlainText
            font.bold: true
            wrapMode: Text.WordWrap
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                Layout.fillWidth: true
                text: qsTr("Ride duration")
                textFormat: Text.PlainText
                font.bold: true
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: [1, 2, 3]

                    delegate: Button {
                        id: durationButton
                        required property int modelData
                        text: qsTr("%1 h").arg(modelData)
                        checkable: true
                        checked: root.durationHours === modelData
                        font.bold: checked
                        Layout.fillWidth: root.narrow
                        onClicked: root.durationHours = modelData
                        background: Rectangle {
                            radius: 6
                            color: durationButton.checked ? "#343a42" : "#1c1c20"
                            border.width: durationButton.checked ? 2 : 1
                            border.color: durationButton.checked ? "#9ad6a1" : "#43434a"
                            implicitHeight: 40
                            implicitWidth: 68
                        }
                    }
                }
            }
        }

        Flickable {
            id: scroll
            objectName: "cyclingResultsScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: width
            contentHeight: resultColumn.implicitHeight
            flickableDirection: Flickable.VerticalFlick
            boundsBehavior: Flickable.StopAtBounds

            ScrollBar.vertical: ScrollBar {
                id: verticalBar
                policy: ScrollBar.AsNeeded
            }

            ColumnLayout {
                id: resultColumn
                width: Math.max(0, scroll.width - verticalBar.width)
                spacing: 12

                Label {
                    Layout.fillWidth: true
                    visible: root.status !== "ready"
                    text: root.statusMessage(root.status)
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                }

                Label {
                    Layout.fillWidth: true
                    visible: root.status === "ready" && root.windows.length === 0
                    text: qsTr("No forecast windows are available for this ride duration. Try a shorter ride.")
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                }

                Repeater {
                    model: root.windows

                    delegate: Frame {
                        id: windowFrame
                        required property var modelData
                        readonly property var row: modelData
                        Layout.fillWidth: true
                        padding: 12
                        Material.elevation: 1
                        background: Rectangle {
                            color: "#202024"
                            border.color: "#44444a"
                            border.width: 1
                            radius: 8
                        }

                        contentItem: ColumnLayout {
                            spacing: 6

                            Label {
                                Layout.fillWidth: true
                                text: root.gradeText(windowFrame.row.grade)
                                color: windowFrame.row.grade === "favourable" ? "#9ad6a1" : windowFrame.row.grade === "caution" ? "#f6d477" : "#ff9b94"
                                textFormat: Text.PlainText
                                font.bold: true
                                wrapMode: Text.WordWrap
                            }

                            Label {
                                Layout.fillWidth: true
                                text: root.timeRangeText(windowFrame.row.start, windowFrame.row.end)
                                textFormat: Text.PlainText
                                wrapMode: Text.WordWrap
                            }

                            GridLayout {
                                Layout.fillWidth: true
                                columns: root.narrow ? 1 : 2
                                columnSpacing: 16
                                rowSpacing: 4

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Temperature: %1–%2 °C")
                                        .arg(root.formatOne(windowFrame.row.minTemp))
                                        .arg(root.formatOne(windowFrame.row.maxTemp))
                                    textFormat: Text.PlainText
                                    wrapMode: Text.WordWrap
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Strongest steady wind: %1 %2")
                                        .arg(root.formatOne(root.windValue(windowFrame.row.maxWind)))
                                        .arg(root.windUnitText())
                                    textFormat: Text.PlainText
                                    wrapMode: Text.WordWrap
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Wettest hour: %1 mm/h").arg(root.formatOne(windowFrame.row.maxMm))
                                    textFormat: Text.PlainText
                                    wrapMode: Text.WordWrap
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: root.chanceText(windowFrame.row.probability)
                                    textFormat: Text.PlainText
                                    wrapMode: Text.WordWrap
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Minimum sources: %1").arg(windowFrame.row.minSources)
                                    textFormat: Text.PlainText
                                    wrapMode: Text.WordWrap
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Daylight conditions: %1").arg(root.daylightText(windowFrame.row.daylight))
                                    textFormat: Text.PlainText
                                    wrapMode: Text.WordWrap
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                visible: text.length > 0
                                text: root.reasonsText(windowFrame.row.reasons)
                                textFormat: Text.PlainText
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Forecast estimate, not road conditions or warnings. Check alerts and ice. Hourly gusts and route-specific headwind are not available.")
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            font.italic: true
        }
    }
}
