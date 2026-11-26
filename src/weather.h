#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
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
};

struct Hour {
    QDateTime time;
    double temp = 0;
    int code = 0;
    double precipChance = 0;
    double wind = 0;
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
};

struct LocationWeather {
    Location location;
    bool ok = false;
    QString error;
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

QList<Location> defaultLocations();
QList<Location> loadLocations(const QString &path);
bool saveLocations(const QString &path, const QList<Location> &locations, QString *error = nullptr);

QString forecastUrl();
QUrl forecastRequestUrl(const QList<Location> &locations);
double precipAt(const LocationWeather &item, const QDateTime &at);

QList<LocationWeather> parseForecast(const QByteArray &json, const QList<Location> &requested, QString *error = nullptr);
Aggregate aggregate(const QList<LocationWeather> &items,
                    const QDateTime &at = QDateTime::currentDateTimeUtc());
QJsonObject stateJson(const QList<LocationWeather> &items, const Aggregate &combined, const QDateTime &updated);
bool writeState(const QString &path, const QJsonObject &state, QString *error = nullptr);

QString weatherLabel(int code);
QString weatherGlyph(int code, bool isDay);
