// skydeck on a phone: one place at a time, black on black with white type.
// The desktop window spreads three days of detail across a wide screen; a
// phone gets the same numbers stacked, with the current conditions first.

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win

    // On a phone the window is the screen. The desktop preview keeps a
    // phone-sized window so the layout can be checked without an emulator.
    width: Qt.platform.os === "android" ? Screen.width : 400
    height: Qt.platform.os === "android" ? Screen.height : 860
    visible: true
    title: qsTr("Skydeck")
    color: ink.paper

    Material.theme: Material.Dark
    Material.accent: "#ffffff"
    Material.primary: "#000000"
    Material.background: "#000000"
    Material.foreground: "#ffffff"

    // The monochrome palette. Everything drawn on this screen uses one of
    // these five tones, so the phone build never picks up the desktop accent.
    QtObject {
        id: ink
        readonly property color paper: "#000000"
        readonly property color card: "#0d0d0d"
        readonly property color rule: "#242424"
        readonly property color text: "#ffffff"
        readonly property color dim: "#8b8b8b"
        readonly property color faint: "#5a5a5a"
    }

    // 0…n-1 picks one of the saved places.
    property int selected: 0
    property bool searchOpen: false
    // The place whose actions are showing; -1 keeps the sheet closed.
    property int actionIndex: -1

    readonly property var forecast: backend.data
    readonly property var places: forecast.locations ? forecast.locations : []
    readonly property bool hasForecast: places.length > 0
    readonly property var place: selected >= 0 && selected < places.length ? places[selected] : null
    readonly property var now: place && place.ok ? place.current : null
    readonly property var today: place && place.daily && place.daily.length > 0 ? place.daily[0] : null
    readonly property bool typing: searchOpen
    readonly property bool actionsOpen: actionIndex >= 0 && actionIndex < places.length
    readonly property var actionPlace: actionsOpen ? places[actionIndex] : null
    // A place that was just added or promoted only exists in the forecast once
    // the next fetch lands, so the jump is held until then.
    property int pendingSelect: -1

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

    // Hourly rows carry a code but no day/night flag, so the sun times of the
    // matching day decide whether to draw a moon.
    function isNight(seconds) {
        if (!place || !place.daily) return false
        var stamp = Qt.formatDate(new Date(seconds * 1000), "yyyy-MM-dd")
        for (var i = 0; i < place.daily.length; i++) {
            var day = place.daily[i]
            if (day.date !== stamp) continue
            return seconds < day.sunrise || seconds > day.sunset
        }
        return false
    }

    // hourly[] starts at local midnight, so "next 24 hours" has to skip the
    // slots that are already in the past; the half-hour grace keeps the
    // current hour visible until it is actually over.
    function hours() {
        const source = place ? (place.hourly || []) : []
        const cutoff = Date.now() / 1000 - 1800
        return source.filter(function (h) {
            return h.time >= cutoff
        }).slice(0, 24).map(function (h) {
            return {
                time: h.time,
                temp: h.temp,
                code: h.code,
                night: isNight(h.time),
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
                code: d.code,
                label: d.label
            }
        })
    }

    // Shared scale for the 7-day range bars, so every row reads against the
    // same axis.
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

    // The facts grid under the current temperature, in reading order.
    readonly property var stats: [
        { name: qsTr("Feels like"), value: now ? fmtTemp(now.feels) : "–" },
        { name: qsTr("Humidity"), value: now ? Math.round(now.humidity) + "%" : "–" },
        { name: qsTr("Wind"), value: now ? fmtWind(now.wind) : "–" },
        { name: qsTr("Gusts"), value: now ? fmtWind(now.gusts) : "–" },
        { name: qsTr("Pressure"), value: now ? Math.round(now.pressure) + " hPa" : "–" },
        { name: qsTr("Sunrise"), value: today ? fmtSun(today.sunrise) : "–" },
        { name: qsTr("Sunset"), value: today ? fmtSun(today.sunset) : "–" }
    ]

    // The strip is wider than the screen once there are more than five places,
    // so a jump to a place off the right edge has to bring it into view —
    // otherwise adding a place looks like nothing happened.
    function revealSelected() {
        if (selected < 0 || selected >= placeRepeater.count)
            return
        const item = placeRepeater.itemAt(selected)
        if (!item)
            return
        const left = item.x
        const right = item.x + item.width
        const maxScroll = Math.max(0, placeStrip.contentWidth - placeStrip.width)
        if (left - 20 < placeStrip.contentX)
            placeStrip.contentX = Math.max(0, left - 20)
        else if (right + 12 > placeStrip.contentX + placeStrip.width)
            placeStrip.contentX = Math.min(maxScroll, right + 12 - placeStrip.width)
    }

    onSelectedChanged: Qt.callLater(revealSelected)

    function cycle(step) {
        if (places.length === 0) return
        selected = ((selected + step) % places.length + places.length) % places.length
    }

    // The place list lives on disk, so the home place is known before the first
    // forecast arrives. Reading it from `places` instead would open on a stale
    // index whenever the saved forecast still describes the previous list.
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
            // Removing a place must not leave the view pointing past the end.
            selected = places.length - 1
        } else if (selected < 0) {
            selected = 0
        }
        Qt.callLater(revealSelected)
    }

    // ---- top bar -----------------------------------------------------------

    Item {
        id: topBar
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        implicitHeight: 56

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 20
            anchors.rightMargin: 8
            spacing: 10

            Text {
                text: qsTr("SKYDECK")
                color: ink.text
                font.pixelSize: 15
                font.bold: true
                font.letterSpacing: 3
            }

            Text {
                Layout.fillWidth: true
                text: backend.busy
                      ? qsTr("Updating…")
                      : (forecast.updated
                         ? (backend.stale ? qsTr("Old forecast · %1") : qsTr("Updated %1"))
                            .arg(Qt.formatDateTime(new Date(forecast.updated * 1000), "d.M. HH:mm"))
                         : qsTr("Not updated yet"))
                color: backend.busy ? ink.text : (backend.stale ? "#e3b341" : ink.dim)
                font.pixelSize: 11
                elide: Text.ElideRight
            }

            Item {
                implicitWidth: 42
                implicitHeight: 44
                Text {
                    anchors.centerIn: parent
                    text: backend.windUnit
                    color: ink.text
                    font.pixelSize: 11
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: backend.toggleWindUnit()
                }
            }

            LanguageChoice { compact: true; implicitWidth: 54; implicitHeight: 40; font.pixelSize: 11 }

            // Refresh is a glyph, not a Material button: no ripple, no accent.
            // It is drawn rather than typed, because the phone's system fonts
            // have no ⟳ and render it as a tofu box.
            Item {
                implicitWidth: 44
                implicitHeight: 44
                opacity: backend.busy ? 0.5 : 1

                Canvas {
                    id: refreshGlyph
                    anchors.centerIn: parent
                    width: 22
                    height: 22

                    function drawGlyph() {
                        var ctx = getContext("2d")
                        ctx.reset()
                        ctx.strokeStyle = ink.text
                        ctx.fillStyle = ink.text
                        ctx.lineWidth = 2
                        ctx.lineCap = "round"

                        var c = width / 2
                        var r = c - 2
                        var a0 = Math.PI * 1.8333   // 330 degrees, clockwise
                        var a1 = a0 + Math.PI * 1.72

                        ctx.beginPath()
                        ctx.arc(c, c, r, a0, a1)
                        ctx.stroke()

                        // Arrow head at the open end, along the tangent.
                        var ex = c + r * Math.cos(a1)
                        var ey = c + r * Math.sin(a1)
                        var tx = -Math.sin(a1)
                        var ty = Math.cos(a1)
                        var nx = -ty
                        var ny = tx
                        var s = 4.2
                        ctx.beginPath()
                        ctx.moveTo(ex + tx * s, ey + ty * s)
                        ctx.lineTo(ex - nx * s * 0.8, ey - ny * s * 0.8)
                        ctx.lineTo(ex + nx * s * 0.8, ey + ny * s * 0.8)
                        ctx.closePath()
                        ctx.fill()
                    }

                    onPaint: drawGlyph()

                    NumberAnimation on rotation {
                        running: backend.busy
                        from: 0
                        to: 360
                        duration: 1000
                        loops: Animation.Infinite
                        onRunningChanged: if (!running) refreshGlyph.rotation = 0
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    enabled: !backend.busy
                    onClicked: backend.primaryAction()
                }
            }
        }

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: ink.rule
        }
    }

    // ---- scrolling body ----------------------------------------------------

    Flickable {
        id: scroller
        anchors.top: topBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        clip: true
        contentWidth: width
        contentHeight: body.implicitHeight + 36
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick

        ColumnLayout {
            id: body
            width: scroller.width
            spacing: 0

            // Place chooser: a scrolling line of names, the selected one
            // underlined. No tabs or chips, so the black stays flat. The add
            // control is pinned outside the strip: inside it, a sixth place
            // pushed "+" past the right edge where it could not be tapped.
            Item {
                Layout.fillWidth: true
                implicitHeight: 46

                Flickable {
                    id: placeStrip
                    anchors.left: parent.left
                    anchors.right: addButton.left
                    height: parent.height
                    contentWidth: strip.implicitWidth + 28
                    contentHeight: height
                    clip: true
                    flickableDirection: Flickable.HorizontalFlick
                    boundsBehavior: Flickable.StopAtBounds

                    RowLayout {
                        id: strip
                        x: 20
                        height: placeStrip.height
                        spacing: 20

                        Repeater {
                            id: placeRepeater
                            model: win.places
                            delegate: Item {
                                required property var modelData
                                required property int index
                                readonly property bool isHome: modelData.home === true
                                implicitWidth: label.implicitWidth + (isHome ? 9 : 0)
                                implicitHeight: placeStrip.height

                                Text {
                                    id: label
                                    anchors.centerIn: parent
                                    anchors.horizontalCenterOffset: isHome ? -4.5 : 0
                                    text: modelData.name
                                    color: win.selected === index ? ink.text : ink.faint
                                    font.pixelSize: 15
                                    font.bold: win.selected === index
                                }

                                // The home place is marked with a dot, not a house
                                // glyph: ⌂ is missing from the phone's fonts.
                                Rectangle {
                                    visible: isHome
                                    width: 4
                                    height: 4
                                    radius: 2
                                    color: ink.text
                                    opacity: win.selected === index ? 0.85 : 0.45
                                    anchors.left: label.right
                                    anchors.leftMargin: 4
                                    anchors.top: label.top
                                    anchors.topMargin: 5
                                }

                                Rectangle {
                                    anchors.bottom: parent.bottom
                                    anchors.bottomMargin: 5
                                    anchors.horizontalCenter: label.horizontalCenter
                                    width: label.implicitWidth
                                    height: 2
                                    color: ink.text
                                    visible: win.selected === index
                                }

                                // Tap switches place; tapping the one already showing
                                // opens its actions. A phone has no Delete or H key,
                                // and long-press covers dropping a place that is not
                                // the visible one.
                                MouseArea {
                                    anchors.fill: parent
                                    onPressAndHold: win.openActions(index)
                                    onClicked: {
                                        if (win.selected === index)
                                            win.openActions(index)
                                        else
                                            win.selected = index
                                    }
                                }
                            }
                        }

                    }
                }

                Item {
                    id: addButton
                    width: 34
                    height: parent.height
                    anchors.right: parent.right

                    Text {
                        anchors.centerIn: parent
                        text: "+"
                        color: ink.text
                        font.pixelSize: 22
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: win.openSearch()
                    }
                }
            }

            // Errors and notices stay on screen; on a phone there is no
            // status area to hide them in.
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.topMargin: backend.error !== "" ? 12 : 0
                visible: backend.error !== ""
                text: backend.error
                color: ink.text
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }

            Text {
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.topMargin: backend.notice !== "" ? 12 : 0
                visible: backend.notice !== ""
                text: backend.notice
                color: ink.dim
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }

            // Current conditions.
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.topMargin: 18
                spacing: 0
                visible: win.hasForecast

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            Layout.fillWidth: true
                            text: win.place ? win.place.name : ""
                            color: ink.text
                            font.pixelSize: 22
                            font.bold: true
                            elide: Text.ElideRight
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: win.place !== null && win.place.sources !== undefined
                                     && win.place.sources.length > 0
                            text: win.place && win.place.sources
                                  ? win.place.sources.join(" · ") : ""
                            color: ink.faint
                            font.pixelSize: 10
                            elide: Text.ElideRight
                        }
                    }

                    WeatherIcon {
                        implicitWidth: 62
                        implicitHeight: 62
                        width: 62
                        height: 62
                        code: win.now ? win.now.code : 0
                        night: win.now ? !win.now.isDay : false
                        color: ink.text
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        text: win.now ? fmtTemp(win.now.temp) : "–"
                        color: ink.text
                        font.pixelSize: 76
                        font.bold: true
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignBottom
                        Layout.bottomMargin: 12
                        spacing: 2

                        Text {
                            Layout.fillWidth: true
                            text: win.now && win.now.label ? win.conditionText(win.now.code, win.now.label) : qsTr("No reading")
                            color: ink.text
                            font.pixelSize: 15
                            elide: Text.ElideRight
                        }

                        Text {
                            text: win.today
                                  ? qsTr("%1 / %2").arg(fmtTemp(win.today.min)).arg(fmtTemp(win.today.max))
                                  : ""
                            color: ink.dim
                            font.pixelSize: 13
                        }
                    }
                }
            }

            // Facts, one per line with a hairline under each row.
            ColumnLayout {
                Layout.fillWidth: true
                Layout.topMargin: 14
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                spacing: 0
                visible: win.hasForecast

                Repeater {
                    model: win.stats
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 0

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 10
                            Layout.bottomMargin: 10

                            Text {
                                text: modelData.name
                                color: ink.dim
                                font.pixelSize: 13
                            }

                            Item { Layout.fillWidth: true }

                            Text {
                                text: modelData.value
                                color: ink.text
                                font.pixelSize: 13
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: ink.rule
                        }
                    }
                }
            }

            Button {
                objectName: "cyclingButton"
                text: qsTr("Cycling")
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.topMargin: 8
                onClicked: cyclingDialog.open()
            }

            // Next 24 hours.
            Text {
                Layout.leftMargin: 20
                Layout.topMargin: 26
                visible: win.hasForecast
                text: qsTr("NEXT 24 HOURS")
                color: ink.faint
                font.pixelSize: 10
                font.letterSpacing: 2
            }

            ListView {
                id: hourList
                Layout.fillWidth: true
                Layout.topMargin: 10
                implicitHeight: 92
                orientation: ListView.Horizontal
                spacing: 0
                clip: true
                model: win.hours()
                leftMargin: 12
                rightMargin: 12
                boundsBehavior: Flickable.StopAtBounds

                delegate: Item {
                    required property var modelData
                    width: 62
                    height: hourList.height

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 4

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: fmtTime(modelData.time)
                            color: ink.faint
                            font.pixelSize: 11
                        }

                        WeatherIcon {
                            Layout.alignment: Qt.AlignHCenter
                            implicitWidth: 30
                            implicitHeight: 30
                            width: 30
                            height: 30
                            code: modelData.code
                            night: modelData.night
                            color: ink.text
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: fmtTemp(modelData.temp)
                            color: ink.text
                            font.pixelSize: 13
                            font.bold: true
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            visible: modelData.precip !== undefined && modelData.precip >= 0
                            text: modelData.precip !== undefined && modelData.precip >= 0
                                  ? Math.round(modelData.precip) + "%" : ""
                            color: ink.dim
                            font.pixelSize: 10
                        }
                    }
                }
            }

            // Seven days.
            Text {
                Layout.leftMargin: 20
                Layout.topMargin: 22
                visible: win.hasForecast
                text: qsTr("7 DAYS")
                color: ink.faint
                font.pixelSize: 10
                font.letterSpacing: 2
            }

            Text {
                Layout.leftMargin: 20
                visible: win.hasForecast
                text: qsTr("Daily low → high")
                color: ink.faint
                font.pixelSize: 11
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.topMargin: 8
                spacing: 0
                visible: win.hasForecast

                Repeater {
                    model: win.days()
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 0

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.leftMargin: 20
                            Layout.rightMargin: 20
                            Layout.topMargin: 9
                            Layout.bottomMargin: 9
                            spacing: 10

                            Text {
                                Layout.preferredWidth: 74
                                text: fmtDay(modelData.date)
                                color: ink.text
                                font.pixelSize: 13
                            }

                            WeatherIcon {
                                implicitWidth: 22
                                implicitHeight: 22
                                width: 22
                                height: 22
                                code: modelData.code
                                color: ink.text
                            }

                            Text {
                                Layout.fillWidth: true
                                text: win.conditionText(modelData.code, modelData.label)
                                color: ink.dim
                                font.pixelSize: 12
                                elide: Text.ElideRight
                            }

                            Item {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 72
                                Layout.minimumWidth: 44
                                Layout.maximumWidth: 90
                                Layout.preferredHeight: 3

                                Rectangle {
                                    anchors.fill: parent
                                    color: ink.rule
                                }

                                Rectangle {
                                    readonly property real span: Math.max(1, win.weekMax - win.weekMin)
                                    x: parent.width * (modelData.min - win.weekMin) / span
                                    width: Math.max(4, parent.width * (modelData.max - modelData.min) / span)
                                    height: parent.height
                                    color: ink.text
                                }
                            }

                            Text {
                                Layout.preferredWidth: 30
                                text: fmtTemp(modelData.min)
                                color: ink.dim
                                horizontalAlignment: Text.AlignRight
                                font.pixelSize: 13
                            }

                            Text {
                                Layout.preferredWidth: 30
                                text: fmtTemp(modelData.max)
                                color: ink.text
                                horizontalAlignment: Text.AlignRight
                                font.pixelSize: 13
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.leftMargin: 20
                            Layout.rightMargin: 20
                            height: 1
                            color: ink.rule
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.topMargin: 40
                visible: !win.hasForecast
                text: backend.busy
                      ? qsTr("Fetching the forecast…")
                      : qsTr("No forecast yet. Pull the refresh glyph above.")
                color: ink.dim
                font.pixelSize: 14
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }

            // Footer: the one piece of the interface that has to be explained,
            // because the dot next to a place name is the only mark on screen
            // that does not name itself.
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.topMargin: 28
                Layout.bottomMargin: 12
                visible: win.hasForecast
                text: qsTr("Tap a place to switch. Tap it again to set it as home or remove it.")
                color: ink.faint
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
        }

        // A hairline handle, not a gutter: the stock ScrollBar is 13 wide with a
        // light track, which reads as a bright band down the dark page and eats
        // the taps meant for the "+" at the end of the place strip.
        ScrollBar.vertical: ScrollBar {
            width: 4
            padding: 0
            policy: scroller.contentHeight > scroller.height ? ScrollBar.AsNeeded
                                                             : ScrollBar.AlwaysOff
            contentItem: Rectangle {
                implicitWidth: 4
                radius: 2
                color: ink.rule
            }
            background: Item {}
        }
    }

    // ---- add a place -------------------------------------------------------

    // Adding a place has to *show* the place. The sheet closes either way, so
    // without the jump the screen looks unchanged and the same result gets
    // tapped again — which is how one town ends up in the list three times.
    function addPlace(index) {
        const at = backend.addPlace(index)
        closeSearch()
        if (at < 0) return
        if (at < places.length) selected = at
        else pendingSelect = at
    }

    function openSearch() {
        searchOpen = true
        searchField.text = ""
        backend.search("")
        searchField.forceActiveFocus()
    }

    function closeSearch() {
        searchOpen = false
        searchField.text = ""
        backend.search("")
        // Hiding the sheet does not take the keyboard down: the field keeps
        // focus inside the now-invisible Rectangle, so it has to be released.
        searchField.focus = false
        Qt.inputMethod.hide()
        win.contentItem.forceActiveFocus()
    }

    Rectangle {
        id: sheet
        anchors.fill: parent
        color: ink.paper
        visible: searchOpen
        focus: searchOpen
        Keys.onReleased: function (event) {
            if (event.key === Qt.Key_Back) {
                win.closeSearch()
                event.accepted = true
            }
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: 20
            anchors.rightMargin: 20
            anchors.topMargin: 16
            anchors.bottomMargin: 16
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Text {
                    text: qsTr("ADD A PLACE")
                    color: ink.faint
                    font.pixelSize: 10
                    font.letterSpacing: 2
                }

                Item { Layout.fillWidth: true }

                Item {
                    implicitWidth: 44
                    implicitHeight: 44

                    Text {
                        anchors.centerIn: parent
                        text: "×"
                        color: ink.text
                        font.pixelSize: 22
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: win.closeSearch()
                    }
                }
            }

            TextField {
                id: searchField
                Layout.fillWidth: true
                placeholderText: qsTr("City name")
                placeholderTextColor: ink.faint
                color: ink.text
                selectionColor: ink.text
                selectedTextColor: ink.paper
                font.pixelSize: 16
                padding: 0
                topPadding: 13
                bottomPadding: 13
                background: Rectangle {
                    color: "transparent"
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: searchField.activeFocus ? ink.text : ink.rule
                    }
                }
                onTextChanged: backend.search(text)
                onAccepted: if (resultList.count > 0)
                    win.addPlace(0)
            }

            ListView {
                id: resultList
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.topMargin: 4
                clip: true
                model: backend.places

                delegate: Item {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    height: 54

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.rightMargin: 8
                        spacing: 1

                        Item { Layout.fillHeight: true }

                        Text {
                            Layout.fillWidth: true
                            text: modelData.name
                            color: ink.text
                            font.pixelSize: 15
                            elide: Text.ElideRight
                        }

                        Text {
                            Layout.fillWidth: true
                            text: modelData.region
                                  ? modelData.region : modelData.latitude.toFixed(2) + ", " + modelData.longitude.toFixed(2)
                            color: ink.faint
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }

                        Item { Layout.fillHeight: true }
                    }

                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.left: parent.left
                        anchors.right: parent.right
                        height: 1
                        color: ink.rule
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: win.addPlace(index)
                    }
                }

                Text {
                    anchors.top: parent.top
                    anchors.topMargin: 18
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: resultList.count === 0 && searchField.text.trim().length >= 2
                    text: qsTr("No places found")
                    color: ink.dim
                    font.pixelSize: 13
                }
            }
        }
    }

    // ---- place actions -----------------------------------------------------
    //
    // Two things a place needs and a phone has no key for: making it the home
    // place (the one the app opens on, and the one the topbar and the widget
    // show) and dropping it. Both live behind the name itself.

    function openActions(index) {
        if (index < 0 || index >= places.length) return
        selected = index
        actionIndex = index
    }

    function closeActions() {
        actionIndex = -1
    }

    Rectangle {
        id: actionSheet
        anchors.fill: parent
        color: ink.paper
        visible: win.actionsOpen
        focus: win.actionsOpen
        Keys.onReleased: function (event) {
            if (event.key === Qt.Key_Back) {
                win.closeActions()
                event.accepted = true
            }
        }

        // A plain Column, not a ColumnLayout: this sheet is a short fixed stack
        // of rows, and a layout spreads the leftover height between them instead
        // of leaving it at the bottom.
        Column {
            id: actionBody
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 20
            anchors.rightMargin: 20
            anchors.topMargin: 16
            spacing: 0

            Item {
                width: actionBody.width
                height: 44

                Text {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("PLACE")
                    color: ink.faint
                    font.pixelSize: 10
                    font.letterSpacing: 2
                }

                Item {
                    width: 44
                    height: 44
                    anchors.right: parent.right

                    Text {
                        anchors.centerIn: parent
                        text: "×"
                        color: ink.text
                        font.pixelSize: 22
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: win.closeActions()
                    }
                }
            }

            Text {
                width: actionBody.width
                topPadding: 6
                text: win.actionPlace ? win.actionPlace.name : ""
                color: ink.text
                font.pixelSize: 22
                font.bold: true
                elide: Text.ElideRight
            }

            Text {
                width: actionBody.width
                visible: text.length > 0
                text: win.actionPlace && win.actionPlace.region ? win.actionPlace.region : ""
                color: ink.faint
                font.pixelSize: 11
                elide: Text.ElideRight
            }

            Item {
                width: actionBody.width
                height: 18
            }

            // Make home. When the place already is the home one the row stays
            // visible but inert, so the sheet always says where home is instead
            // of leaving a gap that looks like a missing action.
            Item {
                id: homeRow
                width: actionBody.width
                height: 54
                visible: win.actionPlace !== null

                readonly property bool isHome: win.actionPlace !== null
                                                  && win.actionPlace.home === true

                Text {
                    id: homeLabel
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: homeRow.isHome ? qsTr("Home place") : qsTr("Make this the home place")
                    color: homeRow.isHome ? ink.faint : ink.text
                    font.pixelSize: 15
                }

                // The dot is the strip's mark for home; repeating it here is what
                // ties the two together.
                Rectangle {
                    visible: homeRow.isHome
                    width: 4
                    height: 4
                    radius: 2
                    color: ink.text
                    opacity: 0.6
                    anchors.left: homeLabel.right
                    anchors.leftMargin: 7
                    anchors.verticalCenter: homeLabel.verticalCenter
                    anchors.verticalCenterOffset: -5
                }

                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 1
                    color: ink.rule
                }

                MouseArea {
                    anchors.fill: parent
                    enabled: !homeRow.isHome
                    onClicked: {
                        // Home is moved to the front, so the view follows it
                        // once the reordered list arrives.
                        backend.setHome(win.actionIndex)
                        win.pendingSelect = 0
                        win.closeActions()
                    }
                }
            }

            // Remove. Hidden for the last place rather than shown and refused: an
            // app that can hold no place has nothing to show at all.
            Item {
                id: removeRow
                width: actionBody.width
                height: 54
                visible: win.actionPlace !== null && win.places.length > 1

                Text {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Remove place")
                    color: ink.text
                    font.pixelSize: 15
                }

                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 1
                    color: ink.rule
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        backend.removeLocation(win.actionIndex)
                        win.closeActions()
                    }
                }
            }

            Text {
                width: actionBody.width
                topPadding: 16
                visible: win.actionPlace !== null && win.places.length === 1
                text: qsTr("The last place stays. Add another one before removing this.")
                color: ink.faint
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
        }
    }

    CyclingDialog {
        id: cyclingDialog
        placeIndex: win.selected
        placeName: win.place ? win.place.name : ""
    }
}
