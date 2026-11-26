#include "weather.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QMap>
#include <QTimeZone>
#include <QSaveFile>
#include <QUrlQuery>
#include <algorithm>
#include <cmath>

namespace {

QDateTime utcTime(const QString &text) {
    // Open-Meteo sends UTC wall times without a zone (timezone=UTC).
    QString iso = text;
    if (iso.length() == 16)
        iso += ":00";
    return QDateTime::fromString(iso + "Z", Qt::ISODate);
}

// Open-Meteo answers a bare array for several coordinates and a single object
// for one; both shapes come back in the order requested.
QJsonArray responseArray(const QJsonDocument &doc) {
    if (doc.isArray())
        return doc.array();
    return QJsonArray{doc.object()};
}

double number(const QJsonArray &array, int index) {
    return index < array.size() ? array.at(index).toDouble() : 0;
}

int integer(const QJsonArray &array, int index) {
    return index < array.size() ? array.at(index).toInt() : 0;
}

LocationWeather parseLocation(const QJsonObject &object, const Location &location) {
    LocationWeather out;
    out.location = location;

    const QJsonObject current = object.value("current").toObject();
    if (current.isEmpty()) {
        out.error = QCoreApplication::translate("Weather", "No current conditions were returned.");
        return out;
    }
    out.current.temp = current.value("temperature_2m").toDouble();
    out.current.feelsLike = current.value("apparent_temperature").toDouble();
    out.current.humidity = current.value("relative_humidity_2m").toDouble();
    out.current.wind = current.value("wind_speed_10m").toDouble();
    out.current.gusts = current.value("wind_gusts_10m").toDouble();
    out.current.pressure = current.value("pressure_msl").toDouble();
    out.current.code = current.value("weather_code").toInt();
    out.current.isDay = current.value("is_day").toInt(1) == 1;

    const QJsonObject hourly = object.value("hourly").toObject();
    const QJsonArray hTimes = hourly.value("time").toArray();
    const QJsonArray hTemps = hourly.value("temperature_2m").toArray();
    const QJsonArray hCodes = hourly.value("weather_code").toArray();
    const QJsonArray hPrecip = hourly.value("precipitation_probability").toArray();
    const QJsonArray hWind = hourly.value("wind_speed_10m").toArray();
    for (int i = 0; i < hTimes.size(); ++i) {
        Hour hour;
        hour.time = utcTime(hTimes.at(i).toString());
        hour.temp = number(hTemps, i);
        hour.code = integer(hCodes, i);
        hour.precipChance = number(hPrecip, i);
        hour.wind = number(hWind, i);
        out.hourly.append(hour);
    }

    const QJsonObject daily = object.value("daily").toObject();
    const QJsonArray dDates = daily.value("time").toArray();
    const QJsonArray dMax = daily.value("temperature_2m_max").toArray();
    const QJsonArray dMin = daily.value("temperature_2m_min").toArray();
    const QJsonArray dCodes = daily.value("weather_code").toArray();
    const QJsonArray dPrecip = daily.value("precipitation_sum").toArray();
    const QJsonArray dWind = daily.value("wind_speed_10m_max").toArray();
    const QJsonArray dRise = daily.value("sunrise").toArray();
    const QJsonArray dSet = daily.value("sunset").toArray();
    for (int i = 0; i < dDates.size(); ++i) {
        Day day;
        day.date = dDates.at(i).toString();
        day.max = number(dMax, i);
        day.min = number(dMin, i);
        day.code = integer(dCodes, i);
        day.precipSum = number(dPrecip, i);
        day.windMax = number(dWind, i);
        if (i < dRise.size())
            day.sunrise = utcTime(dRise.at(i).toString());
        if (i < dSet.size())
            day.sunset = utcTime(dSet.at(i).toString());
        out.daily.append(day);
    }

    out.ok = true;
    return out;
}

int consensusCode(const QList<int> &codes) {
    QMap<int, int> votes;
    for (int code : codes)
        ++votes[code];
    int best = codes.isEmpty() ? 0 : codes.first();
    int bestVotes = 0;
    // Ties go to the more severe (higher) code, so a split forecast reads worse, not better.
    for (auto it = votes.cbegin(); it != votes.cend(); ++it) {
        if (it.value() > bestVotes || (it.value() == bestVotes && it.key() > best)) {
            best = it.key();
            bestVotes = it.value();
        }
    }
    return best;
}

// Open-Meteo WMO code → the wttr.in code the Omarchy glyph table is keyed by.
int wttrCode(int wmo) {
    if (wmo == 0) return 113;
    if (wmo == 1 || wmo == 2) return 116;
    if (wmo == 3) return 119;
    if (wmo == 45 || wmo == 48) return 143;
    if (wmo == 51 || wmo == 53 || wmo == 55 || wmo == 56 || wmo == 57 || wmo == 61) return 266;
    if (wmo == 63 || wmo == 65 || wmo == 66 || wmo == 67 || wmo == 80 || wmo == 81 || wmo == 82) return 308;
    if (wmo == 71 || wmo == 73 || wmo == 75 || wmo == 77 || wmo == 85 || wmo == 86) return 338;
    if (wmo == 95 || wmo == 96 || wmo == 99) return 389;
    return 119;
}

}  // namespace

QList<Location> defaultLocations() {
    return {
        {"Kuusankoski", 60.907, 26.62437, true, "Kymenlaakso, Finland"},
        {"Helsinki", 60.1699, 24.9384, false, "Uusimaa, Finland"},
        {"Tampere", 61.4978, 23.7610, false, "Pirkanmaa, Finland"},
        {"Oulu", 65.0121, 25.4651, false, "Northern Ostrobothnia, Finland"},
        {"Turku", 60.4518, 22.2666, false, "Southwest Finland, Finland"},
        {"Rovaniemi", 66.5039, 25.7294, false, "Lapland, Finland"},
    };
}

QList<Location> loadLocations(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return defaultLocations();

    QList<Location> out;
    const QJsonArray array = QJsonDocument::fromJson(file.readAll()).object().value("locations").toArray();
    for (const auto &value : array) {
        const QJsonObject object = value.toObject();
        const QString name = object.value("name").toString().trimmed();
        if (name.isEmpty())
            continue;
        out.append({name, object.value("latitude").toDouble(), object.value("longitude").toDouble(),
                    object.value("home").toBool(), object.value("region").toString()});
    }
    return out;
}

bool saveLocations(const QString &path, const QList<Location> &locations, QString *error) {
    QJsonArray array;
    for (const auto &location : locations)
        array.append(QJsonObject{{"name", location.name},
                                 {"latitude", location.latitude},
                                 {"longitude", location.longitude},
                                 {"home", location.home},
                                 {"region", location.region}});
    return writeState(path, QJsonObject{{"locations", array}}, error);
}

QString forecastUrl() {
    return "https://api.open-meteo.com/v1/forecast";
}

QUrl forecastRequestUrl(const QList<Location> &locations) {
    QStringList latitudes, longitudes;
    for (const auto &location : locations) {
        latitudes << QString::number(location.latitude, 'f', 5);
        longitudes << QString::number(location.longitude, 'f', 5);
    }
    QUrl url(forecastUrl());
    QUrlQuery query;
    query.addQueryItem("latitude", latitudes.join(','));
    query.addQueryItem("longitude", longitudes.join(','));
    query.addQueryItem("current", "temperature_2m,relative_humidity_2m,apparent_temperature,is_day,"
                                  "weather_code,wind_speed_10m,wind_gusts_10m,pressure_msl");
    query.addQueryItem("hourly", "temperature_2m,weather_code,precipitation_probability,wind_speed_10m");
    query.addQueryItem("daily", "weather_code,temperature_2m_max,temperature_2m_min,precipitation_sum,"
                                "wind_speed_10m_max,sunrise,sunset");
    query.addQueryItem("timezone", "UTC");
    query.addQueryItem("forecast_days", "7");
    url.setQuery(query);
    return url;
}

QList<LocationWeather> parseForecast(const QByteArray &json, const QList<Location> &requested, QString *error) {
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parse);
    if (parse.error != QJsonParseError::NoError || (!doc.isArray() && !doc.isObject())) {
        if (error)
            *error = QCoreApplication::translate("Weather", "The forecast could not be read.");
        return {};
    }

    const QJsonArray array = responseArray(doc);
    if (array.size() != requested.size()) {
        if (error)
            *error = QCoreApplication::translate("Weather", "The forecast does not match the locations.");
        return {};
    }

    QList<LocationWeather> out;
    for (int i = 0; i < array.size(); ++i)
        out.append(parseLocation(array.at(i).toObject(), requested.at(i)));
    return out;
}

Aggregate aggregate(const QList<LocationWeather> &items, const QDateTime &at) {
    Aggregate out;
    QList<const LocationWeather *> ok;
    for (const auto &item : items)
        if (item.ok)
            ok.append(&item);
    if (ok.isEmpty())
        return out;

    Summary &now = out.now;
    now.count = ok.size();
    now.minTemp = now.maxTemp = ok.first()->current.temp;
    QList<int> codes;
    int day = 0;
    for (const auto *item : ok) {
        const Current &c = item->current;
        now.meanTemp += c.temp;
        now.minTemp = std::min(now.minTemp, c.temp);
        now.maxTemp = std::max(now.maxTemp, c.temp);
        now.meanFeels += c.feelsLike;
        now.meanHumidity += c.humidity;
        now.meanWind += c.wind;
        codes.append(c.code);
        day += c.isDay ? 1 : 0;
    }
    const double n = ok.size();
    now.meanTemp /= n;
    now.meanFeels /= n;
    now.meanHumidity /= n;
    now.meanWind /= n;
    now.code = consensusCode(codes);
    now.isDay = day * 2 >= ok.size();

    // Chance of rain in the hour closest to `at`, averaged over the places.
    double precipSum = 0;
    for (const auto *item : ok)
        precipSum += precipAt(*item, at);
    now.precip = precipSum / n;

    // Hours and days are kept only where every location has a forecast for them.
    QMap<qint64, QList<const Hour *>> hours;
    for (const auto *item : ok)
        for (const auto &hour : item->hourly)
            hours[hour.time.toSecsSinceEpoch()].append(&hour);
    for (auto it = hours.cbegin(); it != hours.cend(); ++it) {
        if (it.value().size() != ok.size())
            continue;
        AggregateHour row;
        row.time = QDateTime::fromSecsSinceEpoch(it.key(), QTimeZone::utc());
        row.min = row.max = it.value().first()->temp;
        QList<int> hourCodes;
        double sum = 0;
        for (const auto *hour : it.value()) {
            sum += hour->temp;
            row.min = std::min(row.min, hour->temp);
            row.max = std::max(row.max, hour->temp);
            hourCodes.append(hour->code);
        }
        row.mean = sum / it.value().size();
        row.code = consensusCode(hourCodes);
        out.hourly.append(row);
    }

    QMap<QString, QList<const Day *>> days;
    for (const auto *item : ok)
        for (const auto &d : item->daily)
            days[d.date].append(&d);
    for (auto it = days.cbegin(); it != days.cend(); ++it) {
        if (it.value().size() != ok.size())
            continue;
        AggregateDay row;
        row.date = it.key();
        row.minOfMin = row.maxOfMax = it.value().first()->min;
        double sumMax = 0, sumMin = 0;
        QList<int> dayCodes;
        for (const auto *d : it.value()) {
            sumMax += d->max;
            sumMin += d->min;
            row.minOfMin = std::min(row.minOfMin, d->min);
            row.maxOfMax = std::max(row.maxOfMax, d->max);
            dayCodes.append(d->code);
        }
        row.meanMax = sumMax / it.value().size();
        row.meanMin = sumMin / it.value().size();
        row.code = consensusCode(dayCodes);
        out.daily.append(row);
    }
    return out;
}

double precipAt(const LocationWeather &item, const QDateTime &at) {
    const Hour *nearest = nullptr;
    for (const auto &hour : item.hourly)
        if (!nearest || std::abs(hour.time.secsTo(at)) < std::abs(nearest->time.secsTo(at)))
            nearest = &hour;
    return nearest ? nearest->precipChance : 0;
}

QJsonObject stateJson(const QList<LocationWeather> &items, const Aggregate &combined, const QDateTime &updated) {
    // The topbar shows one place: the home place, or the first one without a home.
    const LocationWeather *local = nullptr;
    for (const auto &item : items)
        if (item.ok && item.location.home && !local)
            local = &item;
    for (const auto &item : items)
        if (item.ok && !local)
            local = &item;
    QJsonObject localJson;
    if (local) {
        const Current &c = local->current;
        localJson = QJsonObject{
            {"name", local->location.name},
            {"temp", c.temp},
            {"wind", c.wind},
            {"precip", precipAt(*local, updated)},
            {"icon", weatherGlyph(wttrCode(c.code), !c.isDay)},
            {"label", weatherLabel(c.code)},
        };
    }

    const Summary &now = combined.now;
    QJsonObject summary{
        {"count", now.count},
        {"temp", now.meanTemp},
        {"min", now.minTemp},
        {"max", now.maxTemp},
        {"feels", now.meanFeels},
        {"humidity", now.meanHumidity},
        {"wind", now.meanWind},
        {"precip", now.precip},
        {"code", now.code},
        {"icon", weatherGlyph(wttrCode(now.code), now.isDay)},
        {"label", weatherLabel(now.code)},
    };

    QJsonArray locations;
    for (const auto &item : items) {
        QJsonObject entry{
            {"name", item.location.name},
            {"latitude", item.location.latitude},
            {"longitude", item.location.longitude},
            {"home", item.location.home},
            {"ok", item.ok},
            {"error", item.error},
        };
        if (item.ok) {
            const Current &c = item.current;
            entry.insert("current", QJsonObject{
                {"temp", c.temp},
                {"feels", c.feelsLike},
                {"humidity", c.humidity},
                {"wind", c.wind},
                {"gusts", c.gusts},
                {"pressure", c.pressure},
                {"code", c.code},
                {"isDay", c.isDay},
                {"icon", weatherGlyph(wttrCode(c.code), !c.isDay)},
                {"label", weatherLabel(c.code)},
            });
            QJsonArray hourly;
            for (const auto &h : item.hourly)
                hourly.append(QJsonObject{
                    {"time", h.time.toSecsSinceEpoch()},
                    {"temp", h.temp},
                    {"code", h.code},
                    {"precip", h.precipChance},
                    {"wind", h.wind},
                    {"icon", weatherGlyph(wttrCode(h.code), false)},
                });
            entry.insert("hourly", hourly);
            QJsonArray daily;
            for (const auto &d : item.daily)
                daily.append(QJsonObject{
                    {"date", d.date},
                    {"max", d.max},
                    {"min", d.min},
                    {"code", d.code},
                    {"precip", d.precipSum},
                    {"windMax", d.windMax},
                    {"sunrise", d.sunrise.toSecsSinceEpoch()},
                    {"sunset", d.sunset.toSecsSinceEpoch()},
                    {"icon", weatherGlyph(wttrCode(d.code), false)},
                    {"label", weatherLabel(d.code)},
                });
            entry.insert("daily", daily);
        }
        locations.append(entry);
    }

    QJsonArray hourly;
    for (const auto &h : combined.hourly)
        hourly.append(QJsonObject{
            {"time", h.time.toSecsSinceEpoch()},
            {"mean", h.mean},
            {"min", h.min},
            {"max", h.max},
            {"code", h.code},
            {"icon", weatherGlyph(wttrCode(h.code), false)},
        });
    QJsonArray daily;
    for (const auto &d : combined.daily)
        daily.append(QJsonObject{
            {"date", d.date},
            {"meanMax", d.meanMax},
            {"meanMin", d.meanMin},
            {"minOfMin", d.minOfMin},
            {"maxOfMax", d.maxOfMax},
            {"code", d.code},
            {"icon", weatherGlyph(wttrCode(d.code), false)},
            {"label", weatherLabel(d.code)},
        });

    return QJsonObject{
        {"updated", updated.toSecsSinceEpoch()},
        {"summary", summary},
        {"local", localJson},
        {"locations", locations},
        {"hourly", hourly},
        {"daily", daily},
    };
}

bool writeState(const QString &path, const QJsonObject &state, QString *error) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    // QSaveFile writes beside the target and renames on commit, so a reader
    // (the topbar plugin) never sees a half-written file.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    file.write(QJsonDocument(state).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

QString weatherLabel(int code) {
    const char *text = nullptr;
    switch (code) {
    case 0: text = QT_TRANSLATE_NOOP("Weather", "Clear sky"); break;
    case 1: text = QT_TRANSLATE_NOOP("Weather", "Mainly clear"); break;
    case 2: text = QT_TRANSLATE_NOOP("Weather", "Partly cloudy"); break;
    case 3: text = QT_TRANSLATE_NOOP("Weather", "Overcast"); break;
    case 45: case 48: text = QT_TRANSLATE_NOOP("Weather", "Fog"); break;
    case 51: case 53: case 55: case 56: case 57: text = QT_TRANSLATE_NOOP("Weather", "Drizzle"); break;
    case 61: case 63: case 65: case 66: case 67: text = QT_TRANSLATE_NOOP("Weather", "Rain"); break;
    case 71: case 73: case 75: case 77: text = QT_TRANSLATE_NOOP("Weather", "Snow"); break;
    case 80: case 81: case 82: text = QT_TRANSLATE_NOOP("Weather", "Rain showers"); break;
    case 85: case 86: text = QT_TRANSLATE_NOOP("Weather", "Snow showers"); break;
    case 95: text = QT_TRANSLATE_NOOP("Weather", "Thunderstorm"); break;
    case 96: case 99: text = QT_TRANSLATE_NOOP("Weather", "Thunderstorm with hail"); break;
    default: text = QT_TRANSLATE_NOOP("Weather", "Unknown"); break;
    }
    return QCoreApplication::translate("Weather", text);
}

// Nerd Font glyphs, the same set Omarchy's weather plugin uses, so both
// read alike in the topbar. Keyed by wttr.in code.
QString weatherGlyph(int code, bool isDay) {
    struct Glyph { int code; char16_t day; char16_t night; };
    static const Glyph glyphs[] = {
        {113, 0xe30d, 0xe32b}, {116, 0xe302, 0xe32e}, {119, 0xe33d, 0xe33d}, {122, 0xe33d, 0xe33d},
        {143, 0xe313, 0xe346}, {176, 0xe308, 0xe333}, {179, 0xe30a, 0xe327}, {182, 0xe3ad, 0xe3ad},
        {185, 0xe3ad, 0xe3ad}, {200, 0xe31d, 0xe31d}, {227, 0xe30a, 0xe327}, {230, 0xe30a, 0xe327},
        {248, 0xe313, 0xe346}, {260, 0xe313, 0xe346}, {263, 0xe308, 0xe333}, {266, 0xe318, 0xe318},
        {281, 0xe3ad, 0xe3ad}, {284, 0xe3ad, 0xe3ad}, {293, 0xe318, 0xe318}, {296, 0xe318, 0xe318},
        {299, 0xe318, 0xe318}, {302, 0xe318, 0xe318}, {305, 0xe318, 0xe318}, {308, 0xe318, 0xe318},
        {311, 0xe3ad, 0xe3ad}, {314, 0xe3ad, 0xe3ad}, {317, 0xe3ad, 0xe3ad}, {320, 0xe3ad, 0xe3ad},
        {323, 0xe30a, 0xe327}, {326, 0xe30a, 0xe327}, {329, 0xe31a, 0xe31a}, {332, 0xe31a, 0xe31a},
        {335, 0xe31a, 0xe31a}, {338, 0xe31a, 0xe31a}, {350, 0xe3ad, 0xe3ad}, {353, 0xe308, 0xe333},
        {356, 0xe318, 0xe318}, {359, 0xe318, 0xe318}, {362, 0xe3ad, 0xe3ad}, {365, 0xe3ad, 0xe3ad},
        {368, 0xe30a, 0xe327}, {371, 0xe31a, 0xe31a}, {374, 0xe3ad, 0xe3ad}, {377, 0xe3ad, 0xe3ad},
        {386, 0xe31d, 0xe31d}, {389, 0xe31d, 0xe31d}, {392, 0xe31d, 0xe31d}, {395, 0xe31d, 0xe31d},
    };
    for (const auto &glyph : glyphs)
        if (glyph.code == code)
            return QString(QChar(isDay ? glyph.day : glyph.night));
    return QString(QChar(0xe33d));
}
