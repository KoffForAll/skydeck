#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>

struct Location {
    QString name;
    double latitude = 0;
    double longitude = 0;
    bool home = false;
    QString region;
};

struct Current {
    double temp = 0;
    double feelsLike = 0;
    double humidity = 0;
    double wind = 0;
    double gusts = 0;
    double pressure = 0;
    int code = 0;
    bool isDay = true;
    // Not every provider reports every field; a merge must not average in zeros
    // for data a source simply does not have.
    bool hasFeels = false;
    bool hasGusts = false;
    bool hasPressure = false;
};

struct CyclingHour {
    int sources = 0;
    double minTemp = 0, maxTemp = 0, maxWind = 0, maxMm = 0, probability = -1;
    bool hazard = false;
};

struct Hour {
    QDateTime time;
    double temp = 0;
    int code = 0;
    // Percentage, as Open-Meteo reports it, or synthesised from a millimetre
    // amount when the provider only gives rain in millimetres.
    double precipChance = 0;
    // Millimetres per hour, averaged over the provider's interval.
    double precipMm = 0;
    double wind = 0;
    CyclingHour cycling;
};

struct Day {
    QString date;
    double max = 0;
    double min = 0;
    int code = 0;
    double precipSum = 0;
    double windMax = 0;
    QDateTime sunrise;
    QDateTime sunset;
    // True when the range was derived from a partial day (Yr/FMI), so a merge
    // can prefer a provider that reports a real daily minimum and maximum.
    bool synthesized = false;
};

struct LocationWeather {
    Location location;
    bool ok = false;
    QString error;
    // Provider that produced this result, and every provider folded into it.
    QString source;
    QStringList sources;
    Current current;
    QVector<Hour> hourly;
    QVector<Day> daily;
};

struct Summary {
    int count = 0;
    double meanTemp = 0, minTemp = 0, maxTemp = 0;
    double meanFeels = 0, meanHumidity = 0, meanWind = 0;
    double precip = 0;
    int code = 0;
    bool isDay = true;
};

struct AggregateHour {
    QDateTime time;
    double mean = 0, min = 0, max = 0;
    int code = 0;
};

struct AggregateDay {
    QString date;
    double meanMax = 0, meanMin = 0, minOfMin = 0, maxOfMax = 0;
    int code = 0;
};

struct Aggregate {
    Summary now;
    QVector<AggregateHour> hourly;
    QVector<AggregateDay> daily;
};

enum class WeatherSource {
    OpenMeteo,
    Yr,
    Fmi,
    // Foreca is reserved for when an API key exists; it has no keyless API.
};

struct SourceRequest {
    WeatherSource source;
    QUrl url;
    // Indexes into the requested location list that this response covers.
    QList<int> indexes;
};

struct SourceStatus {
    WeatherSource source;
    bool ok = false;
    QString error;
};

QList<Location> defaultLocations();
QList<Location> loadLocations(const QString &path);
bool saveLocations(const QString &path, const QList<Location> &locations, QString *error = nullptr);

QString sourceName(WeatherSource source);
QList<SourceRequest> sourceRequests(const QList<Location> &locations);
QList<LocationWeather> parseSourceResponse(WeatherSource source, const QByteArray &body,
                                           const QList<Location> &locations, QString *error = nullptr);
LocationWeather mergePlace(const Location &location, const QList<LocationWeather> &sources);

QString forecastUrl();
QUrl forecastRequestUrl(const QList<Location> &locations);
double precipAt(const LocationWeather &item, const QDateTime &at);

QList<LocationWeather> parseForecast(const QByteArray &json, const QList<Location> &requested, QString *error = nullptr);
Aggregate aggregate(const QList<LocationWeather> &items,
                    const QDateTime &at = QDateTime::currentDateTimeUtc());
QJsonObject stateJson(const QList<LocationWeather> &items, const Aggregate &combined,
                      const QDateTime &updated, const QList<SourceStatus> &sources = {},
                      const QString &windUnit = QStringLiteral("km/h"));
bool writeState(const QString &path, const QJsonObject &state, QString *error = nullptr);

QString weatherLabel(int code);
QString weatherGlyph(int code, bool isDay);
