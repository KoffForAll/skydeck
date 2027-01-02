# Skydeck

Weather for several places. Skydeck gives every saved place its own tab with the
current conditions, a 24-hour forecast, and a 7-day forecast with a range bar per
day. A topbar widget shows the home place's temperature and hovers a line per
place.

A fresh install comes with Helsinki as the home place and its first tab, and the
app opens on it. Further places are one `A` press away, and the home place is
marked with `⌂`.

## Screenshots

Actual Skydeck interface rendered with **synthetic example weather**, not a live forecast.
The mobile preview uses the same QML layout as the Android app, rendered on desktop.

**Linux desktop — current conditions, hourly forecast and seven-day view**

![Skydeck Linux desktop with a synthetic forecast](docs/screenshots/desktop.png)

**Android-style mobile layout**

<img src="docs/screenshots/mobile.png" alt="Skydeck mobile layout with synthetic example forecast" width="360">

## Forecast sources

Data is a **consensus** built from three free, keyless services. Every source is
fetched for every place and averaged into one forecast:

- [Open-Meteo](https://open-meteo.com/) — the only source with sunrise/sunset,
  gusts, and a rain probability.
- [Yr / MET Norway](https://api.met.no/) — hourly for two days, then six-hourly.
- [FMI / Ilmatieteen laitos](https://en.ilmatieteenlaitos.fi/open-data) —
  Harmonie, roughly two days ahead.

Temperature, wind, humidity, pressure and rain are averaged per hour and per
day. The weather symbol is a majority vote, and a tie goes to the more severe
code. A source that fails is dropped from that refresh instead of blanking the
others, and the window names the services that contributed. FMI and Yr report
rain in millimetres, so their hourly percentage is derived from the amount;
Open-Meteo's probability is used as reported. The week is trimmed to seven days.

Wind is stored internally in km/h and can be toggled between `km/h` and `m/s`
from the app header (or the phone header). The choice is saved in
`preferences.json` and is shared with the topbar widget and scheduled refresh,
so all surfaces use the same unit.

Yr and FMI data are CC BY 4.0 (MET Norway and the Finnish Meteorological
Institute). Open-Meteo needs no attribution.

## Cycling weather

Choose **Cycling** for the selected place, then choose a 1, 2 or 3 hour ride.
Skydeck ranks up to three non-overlapping forecast windows in the next 24 hours.
Unlike the regular consensus view, it uses the most conservative complete hourly
source values for temperature, steady wind and precipitation, reports the
minimum number of contributing sources, and considers daylight and weather
hazards. Missing precipitation probabilities are marked unknown rather than
estimated from millimetres. Refresh if cycling data is missing or outdated.

These are forecast-based suggestions, not road-condition or safety guarantees.
The app does not know route direction, hourly wind gusts or actual ice; check
local warnings and conditions before leaving. The cycling forecast is available on desktop and in the signed ARM64 Android
community preview linked below.

## Use

    skydeck              open the app
    skydeck --refresh    fetch the forecast and save it, without a window

| Key | Action |
| --- | --- |
| Space | refresh the forecast |
| ← / → | switch between saved places |
| A | add a place (search by name) |
| Del | remove the selected place |
| ? | shortcut list |
| Q | quit |

Places are kept in `~/.config/skydeck/locations.json`; when that file is missing
or unreadable, Skydeck falls back to the built-in default (Helsinki as the home
place, then Tampere, Oulu, Turku and Rovaniemi). The latest forecast is in `~/.local/state/skydeck/state.json`, which the
topbar widget reads. The unit preference is in `~/.config/skydeck/preferences.json`.

## Build and install

Needs Qt 6 (`qt6-base`, `qt6-declarative`, `qt6-wayland`), `gcc` and `make` —
on Arch: `pacman -S --needed qt6-base qt6-declarative qt6-wayland gcc make`.
Installing uses `makepkg`, so `bin/install` is Arch-only; `bin/build` works
anywhere Qt 6 and a compiler are present.

    bin/test              run the test suite
    bin/build             build build/skydeck
    bin/install           build and install the package (makepkg -fsi)
    bin/install-plugin    install the topbar widget, enable the refresh timer

`bin/install` must run before `bin/install-plugin`: the timer unit ships with the
package. The timer checks the forecast every 15 minutes, so the topbar also updates
with the app closed. When the application is open, it reads newer shared
forecasts and refreshes stale data approximately every 15 minutes. A shared
lock prevents overlapping network refreshes. The last successful fetch time
and an old-forecast label remain visible if the network is unavailable.

### Omarchy plugin distribution

The repository includes the `antti.skydeck` bar plugin, but the plugin expects
the `skydeck` executable and `skydeck-refresh.timer` to be installed first.
For a local checkout, run `bin/install` and then `bin/install-plugin`; the
latter copies the plugin, places it in the bar, and enables the refresh timer.
The plugin honours `XDG_STATE_HOME` and falls back to `~/.local/state`.

The project is MIT-licensed. Open-Meteo, Yr/MET Norway and FMI provide data under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); Skydeck credits all three sources and combines their forecasts to calculate its own estimates. See [Open-Meteo](https://open-meteo.com/en/license), [MET Norway](https://docs.api.met.no/doc/License.html) and [FMI](https://en.ilmatieteenlaitos.fi/open-data) for their licensing terms. The app uses only free,
keyless public endpoints and sends a descriptive `Skydeck/0.4.1` User-Agent.

Language follows Omarchy's setup or your explicit choice (English, Finnish and German). Unsupported languages or missing strings fall back to English.

## Android

[Download the ARM64 Android community-preview APK from GitHub Releases](https://github.com/KoffForAll/skydeck/releases/tag/v0.4.1). This is a direct sideload preview for personal, non-commercial testing, not a Play Store package. Android 7.0+ (API 23), ARM64. Current builds use archived Qt 6.7.3 and OpenSSL 3.0.15 and are not security-maintained production releases. License notices, corresponding source links and replacement/build instructions accompany the APK.

`android/` holds a phone build: the same forecast in a stacked one-place-at-a-time
layout, plus a native 4×4 home screen widget that shows the home place. The
widget is a `RemoteViews` layout (`android/res/layout/widget_skydeck.xml`) fed
from the same `state.json`. Android schedules network-constrained background
work approximately every 15 minutes when a widget exists, using the same
native forecast parser and consensus as the app; the app also refreshes on
resume and while it is active. Android can defer background jobs for battery
saving or connectivity, and force-stopping the app can stop background work.
Open Skydeck once after upgrading to register its saved locations with the job.
The widget keeps the last successful forecast and indicates its age.

The layout is chosen in C++: `wantsMobileLayout()` returns true on Android, and
`SKYDECK_MOBILE=1 ./build/skydeck` shows the phone UI on the desktop without an
emulator.

    android/build-debug-apk.sh     # → ~/Projects/skydeck-debug.apk

Needs Qt 6.7 for Android (arm64), NDK 26, JDK 17 and OpenSSL for Android; the
script names the paths it expects at the top. On the phone, tapping the place
that is already showing opens *Make this the home place* / *Remove place*, and a
long press does the same for any place. The home place is what the app opens on,
what the topbar pill shows, and what the widget shows.

## License

MIT, see LICENSE.

### Interface language
Choose the language button: System / Auto follows the Omarchy desktop (Android uses the device locale), or choose English, Suomi or Deutsch explicitly. Missing language catalogs/strings fall back to English; place names are not translated. Other languages can be added as src/i18n/<code>.json and registered in src/resources.qrc.

Version 0.4.0 also uses the selected app language for weekday abbreviations, and cycling suggestions scroll vertically only.
