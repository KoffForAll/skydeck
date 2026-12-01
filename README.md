# Skydeck

Weather for several places. Skydeck gives every saved place its own tab with the
current conditions, a 24-hour forecast, and a 7-day forecast with a range bar per
day. A topbar widget shows the home place's temperature and hovers a line per
place.

A fresh install comes with the home town (Kuusankoski) as the first tab, and the
app opens on it. Further places are one `A` press away, and the home place is
marked with `⌂`.

Data comes from [Open-Meteo](https://open-meteo.com/) (free, no key).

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
or unreadable, Skydeck falls back to the built-in default (Kuusankoski as the home
place). The latest forecast is in `~/.local/state/skydeck/state.json`, which the
topbar widget reads.

## Build and install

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
