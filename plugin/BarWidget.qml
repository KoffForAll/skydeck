pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Io
import qs.Commons
import qs.Ui as Ui

// Bar pill for Skydeck, styled like the battery pill (icon, then value): the
// home place's temperature from the forecast the app (or its refresh timer) writes
// to $XDG_STATE_HOME/skydeck/state.json (or ~/.local/state). Changes trigger a
// bounded, asynchronous read, so the pill follows refreshes without the app open.
// Left click opens the app; right click refreshes the forecast now.
Ui.BarWidget {
  id: root
  moduleName: "antti.skydeck"

  // The cache also contains seven days of hourly forecasts per place. Allow
  // ample room for ordinary caches, but bound both input bytes and tooltip work.
  readonly property int maxCacheBytes: 2 * 1024 * 1024
  readonly property int maxLocations: 32
  readonly property int staleAfterSeconds: 30 * 60
  readonly property string statePath: (Quickshell.env("XDG_STATE_HOME") || (Quickshell.env("HOME") + "/.local/state")) + "/skydeck/state.json"

  LanguagePreference { id: lang; path: (Quickshell.env("XDG_STATE_HOME") || (Quickshell.env("HOME") + "/.local/state")) + "/skydeck/language" }
  LanguageStrings { id: strings; preference: lang.value; directory: Qt.resolvedUrl("i18n") }

  function condition(c) {
    const code = c.code
    if (code === undefined || code === null) return strings.t(c.label, c.label)
    if (code === 0) return strings.t("Clear sky")
    if (code === 1) return strings.t("Mainly clear")
    if (code === 2) return strings.t("Partly cloudy")
    if (code === 3) return strings.t("Overcast")
    if ([45,48].includes(code)) return strings.t("Fog")
    if ([51,53,55,56,57].includes(code)) return strings.t("Drizzle")
    if ([61,63,65,66,67].includes(code)) return strings.t("Rain")
    if ([71,73,75,77].includes(code)) return strings.t("Snow")
    if ([80,81,82].includes(code)) return strings.t("Rain showers")
    if ([85,86].includes(code)) return strings.t("Snow showers")
    if (code === 95) return strings.t("Thunderstorm")
    if ([96,99].includes(code)) return strings.t("Thunderstorm with hail")
    return strings.t("Unknown")
  }

  property var forecast: ({})
  property bool readAgain: false
  property bool cacheReadFailed: false
  property double nowSeconds: Math.floor(Date.now() / 1000)
  // The topbar shows one place, the home place (see Backend::setHome), not the average.
  readonly property var local: forecast.local || null
  readonly property bool hasData: local !== null

  readonly property string freshness: cacheFreshness(forecast, nowSeconds, cacheReadFailed, staleAfterSeconds)
  readonly property bool stale: hasData && freshness !== "fresh"
  readonly property string icon: hasData ? local.icon : "?"

  // Temperature, wind, and chance of rain, the same way the battery pill
  // shows its value next to the icon.
  readonly property string temperature: hasData
    ? [I18n.formatNumber(Math.round(local.temp)) + "°",
       I18n.formatNumber(forecast.windUnit === "m/s"
         ? Math.round(local.wind / 3.6 * 10) / 10
         : Math.round(local.wind)) + " " + (forecast.windUnit || "km/h"),
       I18n.formatNumber(Math.round(local.precip)) + "%"].join("  ")
       + (stale ? "  ·  " + strings.t("Old data") : "")
    : strings.t("No forecast")

  // One line per place that has a forecast, shown on hover; the home place first.
  readonly property string tooltip: {
    if (!hasData) return strings.t("No forecast yet. Right-click to refresh.")
    const lines = []
    if (validTimestamp(forecast.updated) && forecast.updated <= nowSeconds) {
      const date = new Date(forecast.updated * 1000)
      lines.push(strings.t("Updated %1").arg(date.toLocaleString(Qt.locale(strings.language), Locale.ShortFormat)))
    } else {
      lines.push(strings.t("Update time unknown"))
    }
    if (cacheReadFailed) lines.push(strings.t("Forecast file unavailable; showing last good data."))
    else if (stale) lines.push(strings.t("Forecast may be outdated. Right-click to refresh."))
    return lines.concat((forecast.locations || []).filter(function(l) { return l.ok }).map(function(l) {
      return (l.home ? "⌂ " : "  ") + l.name + "  " + Math.round(l.current.temp) + "°  " + root.condition(l.current)
    })).join("\n")
  }

  // Epoch seconds on the same supported range as Skydeck's cycling forecast.
  // Older caches with no valid timestamp remain usable, but never look fresh.
  function validTimestamp(value) {
    return Number.isInteger(value) && value >= 946684800 && value <= 4102444800
  }

  function cacheFreshness(data, now, readFailed, staleAfter) {
    if (!data || !data.local) return "missing"
    if (readFailed) return "unavailable"
    if (!validTimestamp(data.updated) || data.updated > now) return "unknown"
    return now - data.updated >= staleAfter ? "stale" : "fresh"
  }

  function applyCacheResult(parsed) {
    // A transient read/parse failure must not discard the last good forecast.
    // Mark it as unavailable instead, rather than silently presenting it as fresh.
    cacheReadFailed = !parsed.local
    if (!cacheReadFailed) forecast = parsed
    nowSeconds = Math.floor(Date.now() / 1000)
  }

  function isRecord(value) {
    return value !== null && typeof value === "object" && !Array.isArray(value)
  }

  function validNumber(value, min, max) {
    return typeof value === "number" && Number.isFinite(value) && value >= min && value <= max
  }

  function validText(value, maxLength) {
    return typeof value === "string" && value.length > 0 && value.length <= maxLength
      && !/[\u0000-\u001f\u007f<>]/.test(value)
  }

  // Retain only the fields used by the bar. Never pass unchecked JSON through
  // to bindings, and never iterate an unbounded location list.
  function parse(raw, byteCount) {
    if (typeof raw !== "string" || !Number.isInteger(byteCount) ||
        byteCount <= 0 || byteCount > maxCacheBytes || raw.length > maxCacheBytes)
      return ({})
    try {
      const data = JSON.parse(raw)
      if (!isRecord(data) || !isRecord(data.local) ||
          !Array.isArray(data.locations) || data.locations.length > maxLocations)
        return ({})

      const l = data.local
      if (!validNumber(l.temp, -150, 100) || !validNumber(l.wind, 0, 1000) ||
          !validNumber(l.precip, 0, 100) || !validText(l.icon, 8))
        return ({})

      // Old Skydeck builds may omit the unit; the historical default is km/h.
      const unit = data.windUnit === undefined ? "km/h" : data.windUnit
      if (unit !== "km/h" && unit !== "m/s")
        return ({})

      const locations = []
      for (let i = 0; i < data.locations.length; ++i) {
        const place = data.locations[i]
        if (!isRecord(place) || typeof place.ok !== "boolean")
          return ({})
        // Unavailable places have no current forecast in the writer's schema.
        if (!place.ok) continue
        if (typeof place.home !== "boolean" || !validText(place.name, 128) ||
            !isRecord(place.current) || !validNumber(place.current.temp, -150, 100) ||
            !validText(place.current.label, 128))
          return ({})
        locations.push({
          ok: true, home: place.home, name: place.name,
          current: { temp: place.current.temp, label: place.current.label,
                     code: Number.isInteger(place.current.code) && place.current.code >= 0 && place.current.code <= 99 ? place.current.code : undefined }
        })
      }
      return ({
        local: { temp: l.temp, wind: l.wind, precip: l.precip, icon: l.icon },
        updated: validTimestamp(data.updated) ? data.updated : null,
        windUnit: unit, locations: locations
      })
    } catch (e) {
      return ({})
    }
  }

  function readCache() {
    // Coalesce bursts of filesystem changes while a read is in flight.
    if (stateReader.running) {
      readAgain = true
      return
    }
    stateReader.running = true
  }

  Component.onCompleted: readCache()

  // Use FileView only for notifications, never for reading the entire file.
  // A bounded subprocess reads at most maxCacheBytes + 1, including if the
  // file is replaced during a read. The timeout also bounds a stalled read.
  property FileView stateFile: FileView {
    preload: false
    path: root.statePath
    watchChanges: true
    printErrors: false
    onFileChanged: if (!cacheDebounce.running) cacheDebounce.start()
  }

  Timer {
    id: cacheDebounce
    interval: 500
    onTriggered: root.readCache()
  }

  // Recover if the cache directory did not exist when the watcher was set up,
  // or if a filesystem notification was missed.
  Timer {
    interval: 15000
    running: true
    repeat: true
    onTriggered: root.readCache()
  }

  Process {
    id: stateReader
    command: ["timeout", "--kill-after=1s", "2s", "head", "-c",
      String(root.maxCacheBytes + 1), "--", root.statePath]
    stdout: StdioCollector { id: cacheOutput }
    onExited: function(exitCode, exitStatus) {
      // Check the actual byte count (not UTF-16 string length) before decoding
      // or parsing. A full-size read is rejected, not parsed as truncated JSON.
      const bytes = cacheOutput.data.byteLength
      root.applyCacheResult(exitCode === 0 && exitStatus === 0 &&
          bytes > 0 && bytes <= root.maxCacheBytes
        ? root.parse(cacheOutput.text, bytes) : ({}))
      if (root.readAgain) {
        root.readAgain = false
        cacheDebounce.restart()
      }
    }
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

  // Keep the control usable even when the file is absent or not yet valid.
  visible: true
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
