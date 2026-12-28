pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Io
import qs.Commons
import qs.Ui as Ui

// Bar pill for Skydeck, styled like the battery pill (icon, then value): the
// home place's temperature from the forecast the app (or its refresh timer) writes
// to $XDG_STATE_HOME/skydeck/state.json (or ~/.local/state). The file is watched, so the pill follows
// every refresh without the app being open.
// Left click opens the app; right click refreshes the forecast now.
Ui.BarWidget {
  id: root
  moduleName: "antti.skydeck"

  property var forecast: ({})
  // The topbar shows one place, the home place (see Backend::setHome), not the average.
  readonly property var local: forecast.local || null
  readonly property bool hasData: local !== null

  readonly property string icon: hasData ? local.icon : ""

  // Temperature, wind, and chance of rain, the same way the battery pill
  // shows its value next to the icon.
  readonly property string temperature: hasData
    ? [I18n.formatNumber(Math.round(local.temp)) + "°",
       I18n.formatNumber(forecast.windUnit === "m/s"
         ? Math.round(local.wind / 3.6 * 10) / 10
         : Math.round(local.wind)) + " " + (forecast.windUnit || "km/h"),
       I18n.formatNumber(Math.round(local.precip)) + "%"].join("  ")
    : ""

  // One line per place that has a forecast, shown on hover; the home place first.
  readonly property string tooltip: {
    if (!hasData) return ""
    return (forecast.locations || []).filter(function(l) { return l.ok }).map(function(l) {
      return (l.home ? "⌂ " : "  ") + l.name + "  " + Math.round(l.current.temp) + "°  " + l.current.label
    }).join("\n")
  }

  function parse(raw) {
    try { return JSON.parse(String(raw || "")) } catch (e) { return ({}) }
  }

  property FileView stateFile: FileView {
    path: (Quickshell.env("XDG_STATE_HOME") || (Quickshell.env("HOME") + "/.local/state")) + "/skydeck/state.json"
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: root.forecast = root.parse(text())
    onLoadFailed: root.forecast = ({})
  }

  Process {
    id: refresher
    command: ["skydeck", "--refresh"]
  }

  TextMetrics {
    id: labelMetrics
    font.family: button.fontFamily
    font.pixelSize: button.fontSize
    text: root.temperature
  }

  visible: hasData
  implicitWidth: button.implicitWidth
  implicitHeight: button.implicitHeight

  Ui.BarIconButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    text: root.icon
    labelText: root.temperature
    // The slot grows with the text, so the pill never draws over its neighbours.
    slotSize: Style.bar.iconSlot + (root.temperature !== "" ? labelMetrics.advanceWidth + Style.space(4) : 0)
    tooltipText: root.tooltip

    onPressed: function(b) {
      if (b === Qt.RightButton) refresher.running = true
      else Quickshell.execDetached(["skydeck"])
    }
  }
}
