#include "weather.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QMap>
#include <QSaveFile>
#include <QSet>
#include <QTimeZone>
#include <QUrlQuery>
#include <QXmlStreamReader>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace {

// Skydeck shows a week; Yr reaches further but a longer union would make the
// daily list disagree with the "7 days" heading.
constexpr int kForecastDays = 7;

QDateTime utcTime(const QString &text) {
    QDateTime time = QDateTime::fromString(text, Qt::ISODate);
    if (!time.isValid())
        return {};
    // Open-Meteo sends UTC wall times without a zone (timezone=UTC); the
    // others send a trailing Z.
    if (time.timeSpec() == Qt::LocalTime)
        time.setTimeZone(QTimeZone::utc());
    return time.toUTC();
}

QString utcDate(const QDateTime &time) {
    return time.toUTC().date().toString(Qt::ISODate);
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

bool knownWmoCode(int code) {
    switch (code) {
    case 0: case 1: case 2: case 3:
    case 45: case 48:
    case 51: case 53: case 55: case 56: case 57:
    case 61: case 63: case 65: case 66: case 67:
    case 71: case 73: case 75: case 77:
    case 80: case 81: case 82:
    case 85: case 86:
    case 95: case 96: case 99:
        return true;
    default:
        return false;
    }
}

bool cyclingHazardCode(int code) {
    switch (code) {
    case 45: case 48:
    case 56: case 57: case 66: case 67:
    case 71: case 73: case 75: case 77: case 85: case 86:
    case 95: case 96: case 99:
        return true;
    default:
        return false;
    }
}

void applyCycling(Hour &hour, bool timeValid, bool hasTemp, double temp, bool hasWind,
                  double windKmh, bool hasMm, double mm, bool hasCode, int code,
                  bool hasProbability, double probability) {
    CyclingHour cycling;
    const bool codeKnown = hasCode && knownWmoCode(code);
    cycling.hazard = codeKnown && cyclingHazardCode(code);
    const bool valid = timeValid && hasTemp && std::isfinite(temp) && temp >= -100 && temp <= 70
                       && hasWind && std::isfinite(windKmh) && windKmh >= 0 && windKmh <= 250
                       && hasMm && std::isfinite(mm) && mm >= 0 && mm <= 150 && codeKnown;
    if (valid) {
        cycling.sources = 1;
        cycling.minTemp = temp;
        cycling.maxTemp = temp;
        cycling.maxWind = windKmh;
        cycling.maxMm = mm;
        if (hasProbability && std::isfinite(probability) && probability >= 0 && probability <= 100)
            cycling.probability = probability;
    }
    hour.cycling = cycling;
}

LocationWeather parseOpenMeteoLocation(const QJsonObject &object, const Location &location) {
    LocationWeather out;
    out.location = location;
    out.source = QStringLiteral("Open-Meteo");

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
    out.current.hasFeels = true;
    out.current.hasGusts = true;
    out.current.hasPressure = true;

    const QJsonObject hourly = object.value("hourly").toObject();
    const QJsonArray hTimes = hourly.value("time").toArray();
    const QJsonArray hTemps = hourly.value("temperature_2m").toArray();
    const QJsonArray hCodes = hourly.value("weather_code").toArray();
    const QJsonArray hPrecip = hourly.value("precipitation_probability").toArray();
    const QJsonArray hMm = hourly.value("precipitation").toArray();
    const QJsonArray hWind = hourly.value("wind_speed_10m").toArray();
    for (int i = 0; i < hTimes.size(); ++i) {
        Hour hour;
        hour.time = utcTime(hTimes.at(i).toString());
        hour.temp = number(hTemps, i);
        hour.code = integer(hCodes, i);
        hour.precipChance = number(hPrecip, i);
        hour.precipMm = number(hMm, i);
        hour.wind = number(hWind, i);

        const auto actualNumber = [i](const QJsonArray &array, double *value) {
            if (i >= array.size())
                return false;
            const QJsonValue item = array.at(i);
            if (!item.isDouble() || !std::isfinite(item.toDouble()))
                return false;
            *value = item.toDouble();
            return true;
        };
        double temp = 0, wind = 0, mm = 0, probability = 0;
        const bool hasTemp = actualNumber(hTemps, &temp);
        const bool hasWind = actualNumber(hWind, &wind);
        const bool hasMm = actualNumber(hMm, &mm);
        const bool hasProbability = actualNumber(hPrecip, &probability);
        double codeValue = 0;
        const bool hasCodeNumber = actualNumber(hCodes, &codeValue)
                                   && codeValue == std::floor(codeValue)
                                   && codeValue >= -1 && codeValue <= 1000;
        const int code = hasCodeNumber ? int(codeValue) : -1;
        applyCycling(hour, hour.time.isValid(), hasTemp, temp, hasWind, wind, hasMm, mm,
                     hasCodeNumber && knownWmoCode(code), code, hasProbability, probability);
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

// How bad a WMO code is, used when reducing a day's hours to one symbol.
int severityRank(int wmo) {
    if (wmo == 0) return 0;
    if (wmo == 1) return 1;
    if (wmo == 2) return 2;
    if (wmo == 3) return 3;
    if (wmo == 45 || wmo == 48) return 4;
    if (wmo >= 51 && wmo <= 57) return 5;
    if (wmo >= 61 && wmo <= 67) return 6;
    if (wmo >= 71 && wmo <= 77) return 7;
    if (wmo >= 80 && wmo <= 82) return 8;
    if (wmo == 85 || wmo == 86) return 9;
    if (wmo >= 95) return 10;
    return 3;
}

int mostSevere(const QList<int> &codes) {
    int best = codes.isEmpty() ? 0 : codes.first();
    for (int code : codes) {
        if (severityRank(code) > severityRank(best))
            best = code;
    }
    return best;
}

// WMO code → the wttr.in code the Omarchy glyph table is keyed by.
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

// Yr and FMI report rain in millimetres, while Hour.precipChance is the
// percentage Open-Meteo reports. A monotonic mapping keeps the pill useful
// instead of always reading 0 %.
double chanceFromMm(double mm) {
    if (mm <= 0.0) return 0.0;
    if (mm < 0.2) return 25.0;
    if (mm < 0.5) return 45.0;
    if (mm < 1.0) return 60.0;
    if (mm < 2.0) return 80.0;
    return 95.0;
}

// Environment Canada wind chill, used for sources that do not compute an
// apparent temperature themselves.
double windChill(double tempC, double windKmh) {
    if (tempC > 10.0 || windKmh < 4.8)
        return tempC;
    const double v = std::pow(windKmh, 0.16);
    return 13.12 + 0.6215 * tempC - 11.37 * v + 0.3965 * tempC * v;
}

// Yr's symbol_code names, reduced to the WMO codes the rest of the app uses.
// Returns -1 for an unknown or empty code.
int wmoFromYrSymbol(const QString &raw) {
    QString symbol = raw;
    for (const char *suffix : {"_polartwilight", "_day", "_night"}) {
        const QString tail = QLatin1String(suffix);
        if (symbol.endsWith(tail))
            symbol.chop(tail.length());
    }
    if (symbol.isEmpty())
        return -1;
    if (symbol.contains(QLatin1String("thunder")))
        return 95;
    if (symbol.contains(QLatin1String("snow"))) {
        if (symbol.contains(QLatin1String("showers")))
            return symbol.contains(QLatin1String("heavy")) ? 86 : 85;
        if (symbol.contains(QLatin1String("heavy")))
            return 75;
        return symbol.contains(QLatin1String("light")) ? 71 : 73;
    }
    if (symbol.contains(QLatin1String("sleet")))
        return symbol.contains(QLatin1String("heavy")) ? 67 : 66;
    if (symbol.contains(QLatin1String("rain"))) {
        if (symbol.contains(QLatin1String("showers"))) {
            if (symbol.contains(QLatin1String("heavy")))
                return 82;
            return symbol.contains(QLatin1String("light")) ? 80 : 81;
        }
        if (symbol.contains(QLatin1String("heavy")))
            return 65;
        return symbol.contains(QLatin1String("light")) ? 61 : 63;
    }
    if (symbol == QLatin1String("clearsky")) return 0;
    if (symbol == QLatin1String("fair")) return 1;
    if (symbol == QLatin1String("partlycloudy")) return 2;
    if (symbol == QLatin1String("cloudy")) return 3;
    if (symbol == QLatin1String("fog")) return 45;
    return -1;
}

// FMI's WeatherSymbol3 values, translated from the official table at
// ilmatieteenlaitos.fi/latauspalvelun-pikaohje.
int wmoFromFmiSymbol(int symbol) {
    switch (symbol) {
    case 1: return 0;                                  // clear
    case 2: return 2;                                  // partly cloudy
    case 3: return 3;                                  // overcast
    case 21: return 80;                                // light rain showers
    case 22: return 81;                                // rain showers
    case 23: return 82;                                // heavy rain showers
    case 31: return 61;                                // light rain
    case 32: return 63;                                // rain
    case 33: return 65;                                // heavy rain
    case 41: return 85;                                // light snow showers
    case 42: case 43: return 86;                       // snow showers
    case 51: return 71;                                // light snowfall
    case 52: return 73;                                // snowfall
    case 53: return 75;                                // heavy snowfall
    case 61: case 62: case 63: case 64: return 95;     // thunder
    case 71: case 72: case 81: case 82: return 66;     // sleet
    case 73: case 83: return 67;                       // heavy sleet
    case 91: case 92: return 45;                       // mist, fog
    default: return -1;
    }
}

QList<int> allIndexes(int count) {
    QList<int> out;
    for (int i = 0; i < count; ++i)
        out.append(i);
    return out;
}

QUrl yrRequestUrl(const Location &location) {
    QUrl url(QStringLiteral("https://api.met.no/weatherapi/locationforecast/2.0/compact"));
    QUrlQuery query;
    query.addQueryItem("lat", QString::number(location.latitude, 'f', 4));
    query.addQueryItem("lon", QString::number(location.longitude, 'f', 4));
    url.setQuery(query);
    return url;
}

QUrl fmiRequestUrl(const Location &location, const QDateTime &now) {
    QUrl url(QStringLiteral("https://opendata.fmi.fi/wfs"));
    QUrlQuery query;
    query.addQueryItem("service", "WFS");
    query.addQueryItem("version", "2.0.0");
    query.addQueryItem("request", "getFeature");
    query.addQueryItem("storedquery_id", "fmi::forecast::harmonie::surface::point::simple");
    query.addQueryItem("latlon", QString("%1,%2")
                                    .arg(location.latitude, 0, 'f', 4)
                                    .arg(location.longitude, 0, 'f', 4));
    query.addQueryItem("parameters",
                       "temperature,windspeedms,humidity,precipitation1h,pressure,weathersymbol3");
    query.addQueryItem("timestep", "60");
    query.addQueryItem("starttime", now.toString(Qt::ISODate));
    query.addQueryItem("endtime", now.addDays(kForecastDays).toString(Qt::ISODate));
    url.setQuery(query);
    return url;
}

LocationWeather parseYr(const QByteArray &body, const Location &location) {
    LocationWeather out;
    out.location = location;
    out.source = QStringLiteral("Yr");

    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &parse);
    if (parse.error != QJsonParseError::NoError) {
        out.error = QCoreApplication::translate("Weather", "The forecast could not be read.");
        return out;
    }
    const QJsonArray series = doc.object().value("properties").toObject()
                                  .value("timeseries").toArray();
    if (series.isEmpty()) {
        out.error = QCoreApplication::translate("Weather", "No forecast was returned.");
        return out;
    }

    struct Accum {
        double max = -1e9, min = 1e9, precip = 0, windMax = 0;
        QList<int> codes;
    };
    QMap<QString, Accum> days;
    QVector<Current> moments;

    const QDateTime now = QDateTime::currentDateTimeUtc();
    int closest = -1;
    qint64 closestDelta = -1;

    for (const auto &value : series) {
        const QJsonObject entry = value.toObject();
        const QDateTime time = utcTime(entry.value("time").toString());
        if (!time.isValid())
            continue;
        const QJsonObject data = entry.value("data").toObject();
        const QJsonObject details = data.value("instant").toObject().value("details").toObject();
        const QJsonValue tempValue = details.value("air_temperature");
        const bool hasTemp = tempValue.isDouble() && std::isfinite(tempValue.toDouble());
        const double temp = hasTemp ? tempValue.toDouble() : 0;
        const QJsonValue windValue = details.value("wind_speed");
        const bool hasWind = windValue.isDouble() && std::isfinite(windValue.toDouble());
        const double wind = (hasWind ? windValue.toDouble() : 0) * 3.6;
        const double humidity = details.value("relative_humidity").toDouble();
        const double pressure = details.value("air_pressure_at_sea_level").toDouble();

        int code = 3;
        bool codeKnown = false;
        double precipMm = 0;
        int intervalHours = 1;
        bool isDay = true;
        // Prefer the finest interval available at this point: hourly for the
        // first two days, six-hourly after that.
        for (const QString &key : {QStringLiteral("next_1_hours"),
                                   QStringLiteral("next_6_hours"),
                                   QStringLiteral("next_12_hours")}) {
            const QJsonObject next = data.value(key).toObject();
            if (next.isEmpty())
                continue;
            const QString symbol = next.value("summary").toObject().value("symbol_code").toString();
            const int wmo = wmoFromYrSymbol(symbol);
            if (wmo < 0)
                continue;
            code = wmo;
            codeKnown = true;
            intervalHours = key == QLatin1String("next_1_hours") ? 1
                            : key == QLatin1String("next_6_hours") ? 6 : 12;
            const double amount = next.value("details").toObject()
                                      .value("precipitation_amount").toDouble();
            precipMm = amount / intervalHours;
            if (symbol.endsWith(QLatin1String("_night")))
                isDay = false;
            break;
        }

        const QJsonObject nextHour = data.value("next_1_hours").toObject();
        const int nextHourWmo = wmoFromYrSymbol(nextHour.value("summary").toObject()
                                                    .value("symbol_code").toString());
        const QJsonValue amountValue = nextHour.value("details").toObject()
                                           .value("precipitation_amount");
        const bool hasHourlyMm = nextHourWmo >= 0 && amountValue.isDouble()
                                 && std::isfinite(amountValue.toDouble());
        const double hourlyMm = hasHourlyMm ? amountValue.toDouble() : 0;

        Hour hour;
        hour.time = time;
        hour.temp = temp;
        hour.code = code;
        hour.precipMm = precipMm;
        hour.precipChance = chanceFromMm(precipMm);
        hour.wind = wind;
        applyCycling(hour, time.isValid(), hasTemp, temp, hasWind, wind, hasHourlyMm, hourlyMm,
                     codeKnown, code, false, -1);
        out.hourly.append(hour);

        Current moment;
        moment.temp = temp;
        moment.feelsLike = windChill(temp, wind);
        moment.humidity = humidity;
        moment.wind = wind;
        moment.pressure = pressure;
        moment.code = code;
        moment.isDay = isDay;
        moment.hasFeels = true;
        moment.hasGusts = false;
        moment.hasPressure = true;
        moments.append(moment);

        Accum &acc = days[utcDate(time)];
        acc.max = std::max(acc.max, temp);
        acc.min = std::min(acc.min, temp);
        // precipMm is per hour, so a six-hourly row contributes six hours.
        acc.precip += precipMm * intervalHours;
        acc.windMax = std::max(acc.windMax, wind);
        acc.codes.append(code);

        const qint64 delta = qAbs(time.secsTo(now));
        if (closest < 0 || delta < closestDelta) {
            closest = moments.size() - 1;
            closestDelta = delta;
        }
    }

    if (out.hourly.isEmpty()) {
        out.error = QCoreApplication::translate("Weather", "No forecast was returned.");
        return out;
    }

    if (closest >= 0 && closest < moments.size())
        out.current = moments.at(closest);

    for (auto it = days.cbegin(); it != days.cend(); ++it) {
        Day day;
        day.date = it.key();
        day.max = it.value().max;
        day.min = it.value().min;
        day.precipSum = it.value().precip;
        day.windMax = it.value().windMax;
        day.code = mostSevere(it.value().codes);
        day.synthesized = true;
        out.daily.append(day);
    }

    out.ok = true;
    return out;
}

LocationWeather parseFmi(const QByteArray &body, const Location &location) {
    LocationWeather out;
    out.location = location;
    out.source = QStringLiteral("FMI");

    QXmlStreamReader xml(body);
    QMap<QDateTime, QHash<QString, double>> rows;
    QString exception;
    QDateTime time;
    QString parameter;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement())
            continue;
        const QString name = xml.name().toString();
        if (name == QLatin1String("Time")) {
            time = utcTime(xml.readElementText());
        } else if (name == QLatin1String("ParameterName")) {
            parameter = xml.readElementText();
        } else if (name == QLatin1String("ParameterValue")) {
            const QString text = xml.readElementText();
            bool ok = false;
            const double value = text.toDouble(&ok);
            if (time.isValid() && !parameter.isEmpty() && ok && std::isfinite(value))
                rows[time].insert(parameter, value);
        } else if (name == QLatin1String("ExceptionText")) {
            exception = xml.readElementText();
        }
    }

    if (rows.isEmpty()) {
        out.error = exception.isEmpty()
                        ? QCoreApplication::translate("Weather", "The forecast could not be read.")
                        : exception;
        return out;
    }

    const QDateTime now = QDateTime::currentDateTimeUtc();
    int closest = -1;
    qint64 closestDelta = -1;
    QMap<QString, QList<int>> dayCodes;
    QMap<QString, double> dayMax, dayMin, dayPrecip, dayWind;

    for (auto it = rows.cbegin(); it != rows.cend(); ++it) {
        const QHash<QString, double> &values = it.value();
        if (!values.contains(QStringLiteral("temperature")))
            continue;

        Hour hour;
        hour.time = it.key();
        hour.temp = values.value(QStringLiteral("temperature"));
        const double rawWind = values.value(QStringLiteral("windspeedms"));
        hour.wind = rawWind * 3.6;
        hour.precipMm = values.value(QStringLiteral("precipitation1h"));
        hour.precipChance = chanceFromMm(hour.precipMm);
        const bool hasSymbol = values.contains(QStringLiteral("weathersymbol3"));
        const double rawSymbol = hasSymbol ? values.value(QStringLiteral("weathersymbol3")) : 0;
        const bool symbolValid = hasSymbol && std::isfinite(rawSymbol)
                                 && rawSymbol >= -1000 && rawSymbol <= 1000
                                 && std::floor(rawSymbol) == rawSymbol;
        const int symbol = symbolValid ? qRound(rawSymbol) : -9999;
        const int wmo = symbolValid ? wmoFromFmiSymbol(symbol) : -1;
        hour.code = wmo >= 0 ? wmo : 3;
        const bool hasTemp = values.contains(QStringLiteral("temperature"));
        const bool hasWind = values.contains(QStringLiteral("windspeedms"))
                             && std::isfinite(rawWind) && rawWind >= 0;
        const bool hasMm = values.contains(QStringLiteral("precipitation1h"));
        applyCycling(hour, it.key().isValid(), hasTemp, hour.temp, hasWind, hour.wind, hasMm,
                     hour.precipMm, wmo >= 0, wmo, false, -1);
        out.hourly.append(hour);

        const QString date = utcDate(it.key());
        if (!dayMax.contains(date)) {
            dayMax.insert(date, hour.temp);
            dayMin.insert(date, hour.temp);
            dayPrecip.insert(date, 0.0);
            dayWind.insert(date, 0.0);
        }
        dayMax[date] = std::max(dayMax.value(date), hour.temp);
        dayMin[date] = std::min(dayMin.value(date), hour.temp);
        dayPrecip[date] = dayPrecip.value(date) + hour.precipMm;
        dayWind[date] = std::max(dayWind.value(date), hour.wind);
        dayCodes[date].append(hour.code);

        const qint64 delta = qAbs(it.key().secsTo(now));
        if (closest < 0 || delta < closestDelta) {
            closest = out.hourly.size() - 1;
            closestDelta = delta;
        }
    }

    if (out.hourly.isEmpty()) {
        out.error = QCoreApplication::translate("Weather", "No forecast was returned.");
        return out;
    }

    if (closest >= 0) {
        const Hour &hour = out.hourly.at(closest);
        const QHash<QString, double> &values = rows.value(hour.time);
        out.current.temp = hour.temp;
        out.current.feelsLike = windChill(hour.temp, hour.wind);
        out.current.humidity = values.value(QStringLiteral("humidity"));
        out.current.wind = hour.wind;
        out.current.pressure = values.value(QStringLiteral("pressure"));
        out.current.code = hour.code;
        out.current.isDay = true;
        out.current.hasFeels = true;
        out.current.hasGusts = false;
        out.current.hasPressure = true;
    }

    for (auto it = dayMax.cbegin(); it != dayMax.cend(); ++it) {
        Day day;
        day.date = it.key();
        day.max = it.value();
        day.min = dayMin.value(it.key());
        day.precipSum = dayPrecip.value(it.key());
        day.windMax = dayWind.value(it.key());
        day.code = mostSevere(dayCodes.value(it.key()));
        day.synthesized = true;
        out.daily.append(day);
    }

    out.ok = true;
    return out;
}

}  // namespace

QList<Location> defaultLocations() {
    return {
        {"Helsinki", 60.1699, 24.9384, true, "Uusimaa, Finland"},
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

    // The home place leads the list. Doing it on load rather than only on
    // setHome() also repairs a file written by a version that kept the mark
    // wherever it happened to sit.
    for (int i = 0; i < out.size(); ++i) {
        if (out.at(i).home && i > 0) {
            out.prepend(out.takeAt(i));
            break;
        }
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

QString sourceName(WeatherSource source) {
    switch (source) {
    case WeatherSource::OpenMeteo: return QStringLiteral("Open-Meteo");
    case WeatherSource::Yr: return QStringLiteral("Yr");
    case WeatherSource::Fmi: return QStringLiteral("FMI");
    }
    return {};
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
    query.addQueryItem("hourly", "temperature_2m,weather_code,precipitation_probability,precipitation,"
                                 "wind_speed_10m");
    query.addQueryItem("daily", "weather_code,temperature_2m_max,temperature_2m_min,precipitation_sum,"
                                "wind_speed_10m_max,sunrise,sunset");
    query.addQueryItem("timezone", "UTC");
    query.addQueryItem("forecast_days", QString::number(kForecastDays));
    url.setQuery(query);
    return url;
}

QList<SourceRequest> sourceRequests(const QList<Location> &locations) {
    QList<SourceRequest> out;
    if (locations.isEmpty())
        return out;

    // Open-Meteo batches every place into one request; Yr and FMI are
    // one-location-per-call, so N places means N requests per source.
    out.append({WeatherSource::OpenMeteo, forecastRequestUrl(locations), allIndexes(locations.size())});
    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (int i = 0; i < locations.size(); ++i) {
        out.append({WeatherSource::Yr, yrRequestUrl(locations.at(i)), {i}});
        out.append({WeatherSource::Fmi, fmiRequestUrl(locations.at(i), now), {i}});
    }
    return out;
}

QList<LocationWeather> parseSourceResponse(WeatherSource source, const QByteArray &body,
                                           const QList<Location> &locations, QString *error) {
    if (source == WeatherSource::OpenMeteo)
        return parseForecast(body, locations, error);

    if (locations.size() != 1) {
        if (error)
            *error = QCoreApplication::translate("Weather", "The forecast does not match the locations.");
        return {};
    }

    const LocationWeather item = source == WeatherSource::Yr
                                     ? parseYr(body, locations.first())
                                     : parseFmi(body, locations.first());
    if (!item.ok && error)
        *error = item.error;
    return {item};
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
        out.append(parseOpenMeteoLocation(array.at(i).toObject(), requested.at(i)));
    return out;
}

LocationWeather mergePlace(const Location &location, const QList<LocationWeather> &sources) {
    LocationWeather out;
    out.location = location;

    QList<const LocationWeather *> ok;
    QStringList errors;
    for (const auto &source : sources) {
        if (!source.ok) {
            if (!source.error.isEmpty())
                errors << source.error;
            continue;
        }
        ok.append(&source);
        if (!source.source.isEmpty() && !out.sources.contains(source.source))
            out.sources << source.source;
    }

    if (ok.isEmpty()) {
        out.error = errors.isEmpty()
                        ? QCoreApplication::translate("Weather", "No forecast was returned.")
                        : errors.first();
        return out;
    }

    double tempSum = 0, feelsSum = 0, humiditySum = 0, windSum = 0, gustSum = 0, pressureSum = 0;
    int feelsCount = 0, humidityCount = 0, windCount = 0, gustCount = 0, pressureCount = 0, dayVotes = 0;
    QList<int> currentCodes;
    for (const auto *source : ok) {
        const Current &c = source->current;
        tempSum += c.temp;
        humiditySum += c.humidity;
        ++humidityCount;
        windSum += c.wind;
        ++windCount;
        if (c.hasFeels) {
            feelsSum += c.feelsLike;
            ++feelsCount;
        }
        if (c.hasGusts) {
            gustSum += c.gusts;
            ++gustCount;
        }
        if (c.hasPressure) {
            pressureSum += c.pressure;
            ++pressureCount;
        }
        currentCodes << c.code;
        dayVotes += c.isDay ? 1 : 0;
    }
    const double n = ok.size();
    out.current.temp = tempSum / n;
    out.current.feelsLike = feelsCount ? feelsSum / feelsCount : out.current.temp;
    out.current.humidity = humidityCount ? humiditySum / humidityCount : 0;
    out.current.wind = windCount ? windSum / windCount : 0;
    out.current.gusts = gustCount ? gustSum / gustCount : out.current.wind;
    out.current.pressure = pressureCount ? pressureSum / pressureCount : 0;
    out.current.code = consensusCode(currentCodes);
    out.current.isDay = dayVotes * 2 >= ok.size();
    out.current.hasFeels = true;
    out.current.hasGusts = gustCount > 0;
    out.current.hasPressure = pressureCount > 0;

    // The week shown is the earliest seven dates any source reaches. Hours and
    // days are averaged over the sources that have them, so a short-horizon
    // model like FMI trims its own contribution instead of the whole view.
    QMap<qint64, QList<const Hour *>> hours;
    QSet<QString> dates;
    QList<QString> orderedDates;
    for (const auto *source : ok) {
        for (const auto &hour : source->hourly) {
            hours[hour.time.toSecsSinceEpoch()].append(&hour);
            const QString date = utcDate(hour.time);
            if (!dates.contains(date)) {
                dates.insert(date);
                orderedDates << date;
            }
        }
        for (const auto &day : source->daily) {
            if (!dates.contains(day.date)) {
                dates.insert(day.date);
                orderedDates << day.date;
            }
        }
    }
    std::sort(orderedDates.begin(), orderedDates.end());
    const int keep = int(std::min<qsizetype>(kForecastDays, orderedDates.size()));
    QSet<QString> visible;
    for (int i = 0; i < keep; ++i)
        visible.insert(orderedDates.at(i));

    for (auto it = hours.cbegin(); it != hours.cend(); ++it) {
        const QDateTime time = QDateTime::fromSecsSinceEpoch(it.key(), QTimeZone::utc());
        if (!visible.contains(utcDate(time)))
            continue;
        Hour row;
        row.time = time;
        double tempTotal = 0, chanceTotal = 0, mmTotal = 0, windTotal = 0;
        QList<int> codes;
        CyclingHour cycling;
        bool haveCycling = false;
        double cyclingMin = 0, cyclingMax = 0, cyclingWind = 0, cyclingMm = 0, cyclingProbability = -1;
        for (const Hour *hour : it.value()) {
            tempTotal += hour->temp;
            chanceTotal += hour->precipChance;
            mmTotal += hour->precipMm;
            windTotal += hour->wind;
            codes << hour->code;
            if (hour->cycling.hazard)
                cycling.hazard = true;
            if (hour->cycling.sources > 0) {
                if (!haveCycling) {
                    cyclingMin = hour->cycling.minTemp;
                    cyclingMax = hour->cycling.maxTemp;
                    cyclingWind = hour->cycling.maxWind;
                    cyclingMm = hour->cycling.maxMm;
                    haveCycling = true;
                } else {
                    cyclingMin = std::min(cyclingMin, hour->cycling.minTemp);
                    cyclingMax = std::max(cyclingMax, hour->cycling.maxTemp);
                    cyclingWind = std::max(cyclingWind, hour->cycling.maxWind);
                    cyclingMm = std::max(cyclingMm, hour->cycling.maxMm);
                }
                cycling.sources += hour->cycling.sources;
                if (hour->cycling.probability >= 0)
                    cyclingProbability = std::max(cyclingProbability, hour->cycling.probability);
            }
        }
        const int count = it.value().size();
        row.temp = tempTotal / count;
        row.precipChance = chanceTotal / count;
        row.precipMm = mmTotal / count;
        row.wind = windTotal / count;
        row.code = consensusCode(codes);
        if (haveCycling) {
            cycling.minTemp = cyclingMin;
            cycling.maxTemp = cyclingMax;
            cycling.maxWind = cyclingWind;
            cycling.maxMm = cyclingMm;
            cycling.probability = cyclingProbability;
        }
        row.cycling = cycling;
        out.hourly.append(row);
    }

    QMap<QString, QList<const Day *>> days;
    for (const auto *source : ok)
        for (const auto &day : source->daily)
            days[day.date].append(&day);

    for (auto it = days.cbegin(); it != days.cend(); ++it) {
        if (!visible.contains(it.key()))
            continue;
        const QList<const Day *> &list = it.value();
        QList<const Day *> native;
        for (const Day *day : list)
            if (!day->synthesized)
                native << day;
        // A provider with a real daily range (Open-Meteo) beats a partial-day
        // derivation from Yr or FMI.
        const QList<const Day *> &ranges = native.isEmpty() ? list : native;

        Day row;
        row.date = it.key();
        double sumMax = 0, sumMin = 0;
        for (const Day *day : ranges) {
            sumMax += day->max;
            sumMin += day->min;
        }
        row.max = sumMax / ranges.size();
        row.min = sumMin / ranges.size();

        double sumPrecip = 0, sumWind = 0;
        QList<int> codes;
        for (const Day *day : list) {
            sumPrecip += day->precipSum;
            sumWind += day->windMax;
            codes << day->code;
        }
        row.precipSum = sumPrecip / list.size();
        row.windMax = sumWind / list.size();
        row.code = consensusCode(codes);
        row.synthesized = native.isEmpty();
        for (const Day *day : ranges) {
            if (day->sunrise.isValid()) {
                row.sunrise = day->sunrise;
                break;
            }
        }
        for (const Day *day : ranges) {
            if (day->sunset.isValid()) {
                row.sunset = day->sunset;
                break;
            }
        }
        out.daily.append(row);
    }

    out.ok = true;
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

QJsonObject stateJson(const QList<LocationWeather> &items, const Aggregate &combined,
                      const QDateTime &updated, const QList<SourceStatus> &sources,
                      const QString &windUnit) {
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
            {"code", c.code},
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

    QJsonArray sourceArray;
    for (const auto &source : sources)
        sourceArray.append(QJsonObject{{"name", sourceName(source.source)},
                                       {"ok", source.ok},
                                       {"error", source.error}});

    QJsonArray locations;
    for (const auto &item : items) {
        QStringList contributors = item.sources;
        if (contributors.isEmpty() && !item.source.isEmpty())
            contributors << item.source;
        QJsonObject entry{
            {"name", item.location.name},
            {"latitude", item.location.latitude},
            {"longitude", item.location.longitude},
            {"home", item.location.home},
            {"ok", item.ok},
            {"error", item.error},
            {"sources", QJsonArray::fromStringList(contributors)},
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
            for (const auto &h : item.hourly) {
                QJsonObject hourJson{
                    {"time", h.time.toSecsSinceEpoch()},
                    {"temp", h.temp},
                    {"code", h.code},
                    {"precip", h.precipChance},
                    {"mm", h.precipMm},
                    {"wind", h.wind},
                    {"icon", weatherGlyph(wttrCode(h.code), false)},
                };
                if (h.cycling.sources > 0) {
                    hourJson.insert("cycling", QJsonObject{
                        {"sources", h.cycling.sources},
                        {"minTemp", h.cycling.minTemp},
                        {"maxTemp", h.cycling.maxTemp},
                        {"maxWind", h.cycling.maxWind},
                        {"maxMm", h.cycling.maxMm},
                        {"probability", h.cycling.probability},
                        {"hazard", h.cycling.hazard},
                    });
                }
                hourly.append(hourJson);
            }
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

    const QString selectedUnit = windUnit == QLatin1String("m/s") ? QStringLiteral("m/s") : QStringLiteral("km/h");
    return QJsonObject{
        {"updated", updated.toSecsSinceEpoch()},
        {"windUnit", selectedUnit},
        {"summary", summary},
        {"local", localJson},
        {"locations", locations},
        {"hourly", hourly},
        {"daily", daily},
        {"sources", sourceArray},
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
    file.write(QJsonDocument(state).toJson(QJsonDocument::Compact));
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
