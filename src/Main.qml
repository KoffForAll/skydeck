import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1100
    height: 720
    minimumWidth: 760
    minimumHeight: 520
    visible: true
    title: qsTr("Skydeck")
    color: "#0e0e10"

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    // 0…n-1 picks one of the saved places.
    property int selected: 0
    property bool helpVisible: false

    readonly property var forecast: backend.data
    readonly property var places: forecast.locations ? forecast.locations : []
    // A place that was just added or promoted only exists in the forecast once
    // the next fetch lands, so the jump is held until then.
    property int pendingSelect: -1
    readonly property bool hasForecast: places.length > 0
    readonly property var place: selected >= 0 && selected < places.length ? places[selected] : null
    readonly property var now: place && place.ok ? place.current : null
    readonly property var todayRange: place && place.daily && place.daily.length > 0
        ? { min: place.daily[0].min, max: place.daily[0].max }
        : null
    readonly property bool typing: addPopup.opened

    function fmtTemp(value) {
        if (value === undefined || value === null || isNaN(value)) return "–"
        return Math.round(value) + "°"
    }

    function fmtWind(value) {
        if (value === undefined || value === null || isNaN(value)) return "–"
        const shown = backend.windUnit === "m/s" ? value / 3.6 : value
        return (backend.windUnit === "m/s" ? Math.round(shown * 10) / 10 : Math.round(shown))
                + " " + backend.windUnit
    }

    function fmtTime(seconds) {
        return Qt.formatTime(new Date(seconds * 1000), "HH:mm")
    }

    // Yr and FMI have no sunrise or sunset, so a place forecast that came only
    // from them leaves the field at zero.
    function fmtSun(seconds) {
        if (!seconds || seconds <= 0) return "–"
        return fmtTime(seconds)
    }

    function fmtDay(date) {
        const day = new Date(date + "T12:00:00")
        const locale = Qt.locale(translator.language)
        const weekday = day.toLocaleDateString(locale, "ddd")
        return weekday.charAt(0).toUpperCase() + weekday.slice(1) + " " + day.toLocaleDateString(locale, "d.M.")
    }

    // Adding a place has to show the place: the popup closes either way, so
    // without the jump the screen looks unchanged and the same result gets
    // picked again.
    function addPlace(index) {
        const at = backend.addPlace(index)
        addPopup.close()
        if (at < 0) return
        if (at < places.length) selected = at
        else pendingSelect = at
    }

    function cycle(step) {
        if (places.length === 0) return
        selected = ((selected + step) % places.length + places.length) % places.length
    }

    // The place list lives on disk, so the home place is known before the first
    // forecast arrives. Reading it from `places` instead opens on a stale index
    // whenever the saved forecast still describes the previous list.
    Component.onCompleted: {
        const saved = backend.locations
        selected = 0
        for (let i = 0; i < saved.length; i++) {
            if (saved[i].home) {
                selected = i
                break
            }
        }
    }

    onPlacesChanged: {
        if (places.length === 0) return
        if (pendingSelect >= 0) {
            // Wait for the list to grow into the index instead of clamping to
            // the old end, which would land on the wrong town.
            if (pendingSelect < places.length) {
                selected = pendingSelect
                pendingSelect = -1
                return
            }
        } else if (selected >= places.length) {
            // Deleting a tab must not leave the view pointing past the end.
            selected = places.length - 1
        } else if (selected < 0) {
            selected = 0
        }
    }

    function hours() {
        const source = place ? (place.hourly || []) : []
        const cutoff = Date.now() / 1000 - 1800
        return source.filter(function (h) { return h.time >= cutoff }).slice(0, 24).map(function (h) {
            return {
                time: h.time,
                temp: h.temp,
                icon: h.icon,
                precip: h.precip
            }
        })
    }

    function conditionText(code, fallback) {
        const lang = translator.language
        if (code === undefined || code === null) return translator.text(fallback || "")
        if (code === 0) return qsTr("Clear sky")
        if (code === 1) return qsTr("Mainly clear")
        if (code === 2) return qsTr("Partly cloudy")
        if (code === 3) return qsTr("Overcast")
        if ([45,48].includes(code)) return qsTr("Fog")
        if ([51,53,55,56,57].includes(code)) return qsTr("Drizzle")
        if ([61,63,65,66,67].includes(code)) return qsTr("Rain")
        if ([71,73,75,77].includes(code)) return qsTr("Snow")
        if ([80,81,82].includes(code)) return qsTr("Rain showers")
        if ([85,86].includes(code)) return qsTr("Snow showers")
        if (code === 95) return qsTr("Thunderstorm")
        if ([96,99].includes(code)) return qsTr("Thunderstorm with hail")
        return qsTr("Unknown")
    }

    function days() {
        const source = place ? (place.daily || []) : []
        return source.map(function (d) {
            return {
                date: d.date,
                max: d.max,
                min: d.min,
                icon: d.icon,
                code: d.code,
                label: d.label,
                sunrise: d.sunrise,
                sunset: d.sunset
            }
        })
    }

    // Shared scale for the 7-day range bars, so every row reads against the same axis.
    readonly property real weekMin: {
        let low = 1e9
        days().forEach(function (d) { low = Math.min(low, d.min) })
        return days().length ? low : 0
    }
    readonly property real weekMax: {
        let high = -1e9
        days().forEach(function (d) { high = Math.max(high, d.max) })
        return days().length ? high : 1
    }

    Shortcut { sequence: "?"; context: Qt.ApplicationShortcut; enabled: !win.typing; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "Q"; context: Qt.ApplicationShortcut; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "Space"; context: Qt.ApplicationShortcut; enabled: !win.typing; onActivated: backend.primaryAction() }
    Shortcut { sequence: "Left"; context: Qt.ApplicationShortcut; enabled: !win.typing; onActivated: win.cycle(-1) }
    Shortcut { sequence: "Right"; context: Qt.ApplicationShortcut; enabled: !win.typing; onActivated: win.cycle(1) }
    Shortcut { sequence: "A"; context: Qt.ApplicationShortcut; enabled: !win.typing; onActivated: addPopup.open() }
    Shortcut {
        sequence: "H"
        context: Qt.ApplicationShortcut
        enabled: !win.typing && win.place !== null
        onActivated: {
            // Home moves to the front, so the view follows it.
            backend.setHome(win.selected)
            win.pendingSelect = 0
        }
    }
    Shortcut {
        sequences: ["Delete", "Backspace"]
        context: Qt.ApplicationShortcut
        enabled: !win.typing && win.place !== null
        // The tab list shrinks; onPlacesChanged keeps the selection inside it.
        onActivated: backend.removeLocation(win.selected)
    }
    Shortcut { sequence: "Escape"; context: Qt.ApplicationShortcut; onActivated: win.helpVisible = false }

    // The window mirrors for right-to-left languages; the Translator sets the layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Label {
                    text: qsTr("Skydeck")
                    font.pixelSize: 22
                    font.bold: true
                    color: theme.accent
                }

                Label {
                    Layout.fillWidth: true
                    text: forecast.updated
                        ? (backend.stale ? qsTr("Old forecast · %1") : qsTr("Updated %1"))
                            .arg(Qt.formatDateTime(new Date(forecast.updated * 1000), "d.M. HH:mm"))
                        : qsTr("Not updated yet")
                    color: backend.stale ? "#e3b341" : "#9a9aa2"
                    elide: Text.ElideRight
                }

                BusyIndicator {
                    running: backend.busy
                    visible: backend.busy
                    implicitWidth: 28
                    implicitHeight: 28
                }

                LanguageChoice { }
                Button {
                    text: qsTr("Refresh")
                    enabled: !backend.busy
                    onClicked: backend.primaryAction()
                }
                Button {
                    objectName: "cyclingButton"
                    text: qsTr("Cycling")
                    onClicked: cyclingDialog.open()
                }
                Button {
                    text: backend.windUnit
                    onClicked: backend.toggleWindUnit()
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Toggle wind unit")
                }
                Button {
                    text: qsTr("Add place")
                    onClicked: addPopup.open()
                }
            }

            Label {
                Layout.fillWidth: true
                visible: backend.error !== ""
                text: backend.error
                color: "#ff7b72"
                wrapMode: Text.WordWrap
            }

            Label {
                Layout.fillWidth: true
                visible: backend.notice !== ""
                text: backend.notice
                color: "#e3b341"
                wrapMode: Text.WordWrap
            }

            // One tab per saved place; the home place is marked with ⌂.
            Flow {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: win.places.map(function (p) { return p.home ? p.name + " ⌂" : p.name })
                    delegate: Button {
                        required property int index
                        required property string modelData
                        text: modelData
                        checkable: true
                        checked: win.selected === index
                        flat: !checked
                        onClicked: win.selected = index
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 16
                visible: win.hasForecast

                // Current conditions for the view that is selected.
                Rectangle {
                    Layout.preferredWidth: 300
                    Layout.fillHeight: true
                    radius: theme.radius + 6
                    color: "#17171a"

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 18
                        spacing: 6

                        Label {
                            Layout.fillWidth: true
                            text: win.place ? win.place.name : ""
                            font.pixelSize: 18
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: win.place !== null && win.place.sources !== undefined
                                     && win.place.sources.length > 0
                            text: win.place && win.place.sources
                                ? qsTr("Sources: %1").arg(win.place.sources.join(", ")) : ""
                            color: "#70707a"
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                        Label {
                            text: win.now && win.now.icon ? win.now.icon : ""
                            font.pixelSize: 44
                            color: theme.accent
                        }
                        Label {
                            text: win.now ? fmtTemp(win.now.temp) : "–"
                            font.pixelSize: 56
                            font.bold: true
                        }
                        Label {
                            text: win.now && win.now.label ? win.conditionText(win.now.code, win.now.label) : ""
                            font.pixelSize: 16
                            color: "#c8c8d0"
                        }
                        Label {
                            text: win.todayRange
                                ? qsTr("Low %1 · High %2").arg(fmtTemp(win.todayRange.min)).arg(fmtTemp(win.todayRange.max))
                                : ""
                            color: "#9a9aa2"
                        }

                        GridLayout {
                            Layout.topMargin: 10
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 8

                            Label { text: qsTr("Feels like"); color: "#9a9aa2" }
                            Label { text: win.now ? fmtTemp(win.now.feels) : "–" }
                            Label { text: qsTr("Humidity"); color: "#9a9aa2" }
                            Label { text: win.now ? Math.round(win.now.humidity) + "%" : "–" }
                            Label { text: qsTr("Wind"); color: "#9a9aa2" }
                            Label { text: win.now ? fmtWind(win.now.wind) : "–" }
                            Label { text: qsTr("Gusts"); color: "#9a9aa2"; visible: win.place !== null }
                            Label { text: win.now && win.place ? fmtWind(win.now.gusts) : ""; visible: win.place !== null }
                            Label { text: qsTr("Pressure"); color: "#9a9aa2"; visible: win.place !== null }
                            Label { text: win.now && win.place ? Math.round(win.now.pressure) + " hPa" : ""; visible: win.place !== null }
                            Label { text: qsTr("Sunrise"); color: "#9a9aa2"; visible: win.place !== null }
                            Label {
                                text: win.place && win.place.daily && win.place.daily.length ? win.fmtSun(win.place.daily[0].sunrise) : ""
                                visible: win.place !== null
                            }
                            Label { text: qsTr("Sunset"); color: "#9a9aa2"; visible: win.place !== null }
                            Label {
                                text: win.place && win.place.daily && win.place.daily.length ? win.fmtSun(win.place.daily[0].sunset) : ""
                                visible: win.place !== null
                            }
                        }

                        Item { Layout.fillHeight: true }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 12

                    Label { text: qsTr("Next 24 hours"); font.bold: true }

                    ListView {
                        id: hourList
                        Layout.fillWidth: true
                        Layout.preferredHeight: 116
                        orientation: ListView.Horizontal
                        spacing: 6
                        clip: true
                        model: win.hours()
                        delegate: Rectangle {
                            required property var modelData
                            width: 66
                            height: hourList.height
                            radius: theme.radius + 4
                            color: "#17171a"
                            ColumnLayout {
                                anchors.centerIn: parent
                                spacing: 4
                                Label { Layout.alignment: Qt.AlignHCenter; text: fmtTime(modelData.time); color: "#9a9aa2" }
                                Label { Layout.alignment: Qt.AlignHCenter; text: modelData.icon; font.pixelSize: 22; color: theme.accent }
                                Label { Layout.alignment: Qt.AlignHCenter; text: fmtTemp(modelData.temp); font.bold: true }
                                Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    visible: modelData.precip >= 0
                                    text: modelData.precip >= 0 ? Math.round(modelData.precip) + "%" : ""
                                    color: "#7fb8ff"
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label { text: qsTr("7 days"); font.bold: true }
                        Label {
                            text: qsTr("Daily low → high")
                            color: "#70707a"
                            font.pixelSize: 11
                        }
                    }

                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 6
                        clip: true
                        model: win.days()
                        delegate: Rectangle {
                            required property var modelData
                            width: ListView.view.width
                            height: 46
                            radius: theme.radius + 4
                            color: "#17171a"
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 14
                                spacing: 12
                                Label { Layout.preferredWidth: 96; text: fmtDay(modelData.date) }
                                Label { text: modelData.icon; font.pixelSize: 20; color: theme.accent }
                                Label { Layout.preferredWidth: 130; text: win.conditionText(modelData.code, modelData.label); elide: Text.ElideRight; color: "#c8c8d0" }
                                Label { Layout.preferredWidth: 36; text: fmtTemp(modelData.min); color: "#7fb8ff"; horizontalAlignment: Text.AlignRight }
                                // Range bar on one scale for the whole week.
                                Item {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 6
                                    Rectangle {
                                        color: "#2a2a30"
                                        anchors.fill: parent
                                        radius: 3
                                    }
                                    Rectangle {
                                        readonly property real span: Math.max(1, win.weekMax - win.weekMin)
                                        x: parent.width * (modelData.min - win.weekMin) / span
                                        width: Math.max(4, parent.width * (modelData.max - modelData.min) / span)
                                        height: parent.height
                                        radius: 3
                                        color: theme.accent
                                    }
                                }
                                Label { Layout.preferredWidth: 36; text: fmtTemp(modelData.max) }
                            }
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: !win.hasForecast
                text: backend.busy ? qsTr("Fetching the forecast…") : qsTr("No forecast yet. Press Space to fetch it.")
                color: "#9a9aa2"
                horizontalAlignment: Text.AlignHCenter
                Layout.fillHeight: true
                verticalAlignment: Text.AlignVCenter
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("Space refresh · ← → switch place · A add place · Del remove place · ? shortcuts")
                color: "#70707a"
                font.pixelSize: 12
            }
        }
    }

    Popup {
        id: addPopup
        modal: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(460, win.width - 48)
        height: Math.min(420, win.height - 48)
        padding: 16
        onOpened: searchField.forceActiveFocus()
        onClosed: {
            searchField.text = ""
            backend.search("")
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 10

            Label { text: qsTr("Add a place"); font.bold: true; font.pixelSize: 16 }

            TextField {
                id: searchField
                Layout.fillWidth: true
                placeholderText: qsTr("City name")
                onTextChanged: backend.search(text)
                onAccepted: if (resultList.count > 0) win.addPlace(0)
            }

            ListView {
                id: resultList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: backend.places
                delegate: ItemDelegate {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    text: modelData.name + (modelData.region ? " — " + modelData.region : "") + " (" + modelData.latitude.toFixed(2) + ", " + modelData.longitude.toFixed(2) + ")"
                    onClicked: win.addPlace(index)
                }
                Label {
                    anchors.centerIn: parent
                    visible: resultList.count === 0 && searchField.text.trim().length >= 2
                    text: qsTr("No places found")
                    color: "#9a9aa2"
                }
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: win.helpVisible
        color: "#cc0e0e10"

        MouseArea { anchors.fill: parent; onClicked: win.helpVisible = false }

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(420, win.width - 48)
            height: helpColumn.implicitHeight + 40
            radius: theme.radius + 8
            color: "#17171a"

            ColumnLayout {
                id: helpColumn
                anchors.fill: parent
                anchors.margins: 20
                spacing: 8

                Label { text: qsTr("Shortcuts"); font.bold: true; font.pixelSize: 18 }
                Label { text: qsTr("Space — refresh the forecast") }
                Label { text: qsTr("← / → — switch between saved places") }
                Label { text: qsTr("A — add a place") }
                Label { text: qsTr("H — make the selected place the topbar's local weather") }
                Label { text: qsTr("Del — remove the selected place") }
                Label { text: qsTr("? — show or hide this list") }
                Label { text: qsTr("Q — quit") }
            }
        }
    }

    CyclingDialog {
        id: cyclingDialog
        placeIndex: win.selected
        placeName: win.place ? win.place.name : ""
    }
}
