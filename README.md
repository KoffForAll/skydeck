# Skydeck

Weather for several places. Skydeck gives every saved place its own tab with the
current conditions, a 24-hour forecast, and a 7-day forecast with a range bar per
day. A topbar widget shows the home place's temperature and hovers a line per
place.

A fresh install comes with Helsinki as the home place and its first tab, and the
app opens on it. Further places are one `A` press away, and the home place is
marked with `⌂`.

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

Yr and FMI data are CC BY 4.0 (MET Norway and the Finnish Meteorological
Institute). Open-Meteo needs no attribution.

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
topbar widget reads.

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
package. The timer refreshes the forecast every 15 minutes, so the topbar stays
current with the app closed.

Language follows Omarchy's setup (English and Finnish are included).

## License

MIT, see LICENSE.
