#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUrlQuery>
#include <QtTest>

#include "backend.h"
#include "theme.h"
#include "translator.h"
#include "weather.h"

namespace {

// Two places, the same hours and days, as Open-Meteo returns for a list of coordinates.
const char kTwoPlaces[] = R"json([
  {
    "current": {"time": "2026-11-26T15:15", "temperature_2m": -2.0, "apparent_temperature": -6.0,
                "relative_humidity_2m": 80, "wind_speed_10m": 10.0, "wind_gusts_10m": 20.0,
                "pressure_msl": 1000.0, "weather_code": 3, "is_day": 1},
    "hourly": {"time": ["2026-11-26T15:00", "2026-11-26T16:00"], "temperature_2m": [-2.0, -3.0],
               "weather_code": [3, 3], "precipitation_probability": [10, 20], "wind_speed_10m": [10.0, 11.0]},
    "daily": {"time": ["2026-11-26"], "temperature_2m_max": [0.0], "temperature_2m_min": [-4.0],
              "weather_code": [3], "precipitation_sum": [0.5], "wind_speed_10m_max": [15.0],
              "sunrise": ["2026-11-26T06:44"], "sunset": ["2026-11-26T13:16"]}
  },
  {
    "current": {"time": "2026-11-26T15:15", "temperature_2m": 4.0, "apparent_temperature": 1.0,
                "relative_humidity_2m": 60, "wind_speed_10m": 20.0, "wind_gusts_10m": 30.0,
                "pressure_msl": 1010.0, "weather_code": 61, "is_day": 1},
    "hourly": {"time": ["2026-11-26T15:00", "2026-11-26T16:00"], "temperature_2m": [4.0, 5.0],
               "weather_code": [61, 61], "precipitation_probability": [70, 80], "wind_speed_10m": [20.0, 21.0]},
    "daily": {"time": ["2026-11-26"], "temperature_2m_max": [6.0], "temperature_2m_min": [1.0],
              "weather_code": [61], "precipitation_sum": [4.0], "wind_speed_10m_max": [25.0],
              "sunrise": ["2026-11-26T06:50"], "sunset": ["2026-11-26T13:10"]}
  }
])json";

}  // namespace

class SkydeckTests : public QObject {
    Q_OBJECT

private:
    static void writeFile(const QString &path, const QByteArray &data)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(data);
    }

private slots:
    void startsEmptyWithoutState()
    {
        // Backend starts from the saved state without touching the network.
        QTemporaryDir dir;
        Backend backend(dir.filePath("locations.json"), dir.filePath("state.json"));
        QVERIFY(!backend.busy());
        QVERIFY(backend.data().isEmpty());
        QCOMPARE(backend.locations().size(), defaultLocations().size());
    }

    void defaultStartsWithHomeTown()
    {
        const auto defaults = defaultLocations();
        QCOMPARE(defaults.size(), 6);
        QCOMPARE(defaults.first().name, QString("Kuusankoski"));
        QVERIFY(defaults.first().home);

        // Exactly one default place is flagged as the home town.
        int homes = 0;
        for (const auto &location : defaults) {
            if (location.home)
                ++homes;
        }
        QCOMPARE(homes, 1);
    }

    void locationsRoundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("locations.json");
        QList<Location> saved{{"Oulu", 65.0121, 25.4651, true}, {"Turku", 60.4518, 22.2666}};
        QVERIFY(saveLocations(path, saved));

        const auto loaded = loadLocations(path);
        QCOMPARE(loaded.size(), 2);
        QCOMPARE(loaded.at(1).name, QString("Turku"));
        QCOMPARE(loaded.at(0).latitude, 65.0121);
        QVERIFY(loaded.at(0).home);
        QVERIFY(!loaded.at(1).home);
    }

    void requestListsEveryLocation()
    {
        const QList<Location> places{{"A", 60.9, 26.6}, {"B", 65.0, 25.4}, {"C", 61.5, 23.7}};
        const QUrl url = forecastRequestUrl(places);
        QUrlQuery query(url);
        QCOMPARE(query.queryItemValue("latitude"), QString("60.90000,65.00000,61.50000"));
        QCOMPARE(query.queryItemValue("longitude"), QString("26.60000,25.40000,23.70000"));
        QCOMPARE(query.queryItemValue("timezone"), QString("UTC"));
        QCOMPARE(query.queryItemValue("forecast_days"), QString("7"));
    }

    void parsesAnArrayOfPlaces()
    {
        const QList<Location> places{{"Kuusankoski", 60.9, 26.6}, {"Oulu", 65.0, 25.4}};
        QString error;
        const auto items = parseForecast(kTwoPlaces, places, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(items.size(), 2);
        QVERIFY(items.at(0).ok);
        QCOMPARE(items.at(1).location.name, QString("Oulu"));
        QCOMPARE(items.at(1).current.code, 61);
        QCOMPARE(items.at(0).hourly.size(), 2);
        QCOMPARE(items.at(0).hourly.at(0).time.toString(Qt::ISODate), QString("2026-11-26T15:00:00Z"));
        QCOMPARE(items.at(0).daily.at(0).sunrise.toString(Qt::ISODate), QString("2026-11-26T06:44:00Z"));
    }

    void parsesASinglePlaceObject()
    {
        const QJsonObject first = QJsonDocument::fromJson(kTwoPlaces).array().first().toObject();
        const QByteArray single = QJsonDocument(first).toJson();
        const auto items = parseForecast(single, {{"Kuusankoski", 60.9, 26.6}});
        QCOMPARE(items.size(), 1);
        QVERIFY(items.first().ok);
    }

    void rejectsAMismatchedCount()
    {
        QString error;
        const auto items = parseForecast(kTwoPlaces, {{"Only one", 60.9, 26.6}}, &error);
        QVERIFY(items.isEmpty());
        QVERIFY(!error.isEmpty());
    }

    void rejectsGarbage()
    {
        QString error;
        QVERIFY(parseForecast("not json", {{"X", 1, 1}}, &error).isEmpty());
        QVERIFY(!error.isEmpty());
    }

    void aggregatesCurrentConditions()
    {
        const auto items = parseForecast(kTwoPlaces, {{"A", 60.9, 26.6}, {"B", 65.0, 25.4}});
        const Aggregate combined = aggregate(items);
        QCOMPARE(combined.now.count, 2);
        QCOMPARE(combined.now.meanTemp, 1.0);
        QCOMPARE(combined.now.minTemp, -2.0);
        QCOMPARE(combined.now.maxTemp, 4.0);
        QCOMPARE(combined.now.meanHumidity, 70.0);
        // Two different codes tie; the more severe one wins.
        QCOMPARE(combined.now.code, 61);
    }

    void summarizesRainChanceAtTheCurrentHour()
    {
        const auto items = parseForecast(kTwoPlaces, {{"A", 60.9, 26.6}, {"B", 65.0, 25.4}});
        const auto at = QDateTime::fromString("2026-11-26T15:30:00Z", Qt::ISODate);
        // 15:00 is the nearest hour for both places: 10% and 70%.
        QCOMPARE(aggregate(items, at).now.precip, 40.0);
    }

    void topbarShowsTheHomePlace()
    {
        const auto items = parseForecast(kTwoPlaces, {{"A", 60.9, 26.6, false}, {"B", 65.0, 25.4, true}});
        const QJsonObject state = stateJson(items, aggregate(items), QDateTime::fromSecsSinceEpoch(1000, QTimeZone::utc()));
        const QJsonObject local = state.value("local").toObject();
        QCOMPARE(local.value("name").toString(), QString("B"));
        QCOMPARE(local.value("temp").toDouble(), 4.0);
    }

    void topbarFallsBackToTheFirstPlace()
    {
        const auto items = parseForecast(kTwoPlaces, {{"A", 60.9, 26.6}, {"B", 65.0, 25.4}});
        const QJsonObject state = stateJson(items, aggregate(items), QDateTime::fromSecsSinceEpoch(1000, QTimeZone::utc()));
        QCOMPARE(state.value("local").toObject().value("name").toString(), QString("A"));
    }

    void aggregatesOnlyHoursEveryPlaceHas()
    {
        auto items = parseForecast(kTwoPlaces, {{"A", 60.9, 26.6}, {"B", 65.0, 25.4}});
        items[1].hourly.removeLast();
        const Aggregate combined = aggregate(items);
        QCOMPARE(combined.hourly.size(), 1);
        QCOMPARE(combined.hourly.first().mean, 1.0);
        QCOMPARE(combined.hourly.first().min, -2.0);
        QCOMPARE(combined.hourly.first().max, 4.0);
        QCOMPARE(combined.daily.size(), 1);
        QCOMPARE(combined.daily.first().meanMax, 3.0);
        QCOMPARE(combined.daily.first().minOfMin, -4.0);
        QCOMPARE(combined.daily.first().maxOfMax, 6.0);
    }

    void emptyAggregateWithoutOkPlaces()
    {
        LocationWeather broken;
        broken.error = "gone";
        const Aggregate combined = aggregate({broken});
        QCOMPARE(combined.now.count, 0);
        QVERIFY(combined.hourly.isEmpty());
    }

    void stateIsWrittenAndReadBack()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("nested/state.json");
        const auto items = parseForecast(kTwoPlaces, {{"A", 60.9, 26.6}, {"B", 65.0, 25.4}});
        const QJsonObject state = stateJson(items, aggregate(items), QDateTime::fromSecsSinceEpoch(1000, QTimeZone::utc()));

        QString error;
        QVERIFY2(writeState(path, state, &error), qPrintable(error));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject back = QJsonDocument::fromJson(file.readAll()).object();
        QCOMPARE(back.value("updated").toInteger(), 1000);
        QCOMPARE(back.value("summary").toObject().value("count").toInt(), 2);
        QCOMPARE(back.value("locations").toArray().size(), 2);
        QVERIFY(back.value("hourly").toArray().size() > 0);
    }

    void glyphsDifferByDayAndNight()
    {
        QVERIFY(weatherGlyph(113, true) != weatherGlyph(113, false));
        QVERIFY(!weatherGlyph(999, true).isEmpty());
    }

    void themeFallsBack()
    {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QString("black"));
    }

    void themeReadsAccent()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        writeFile(dir.path() + "/theme/colors.toml", "accent = \"#112233\"\n");
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#112233"));
        QCOMPARE(theme.accentForeground(), QString("white"));
    }

    void translatorFallsBackToEnglish()
    {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile()
    {
        QTemporaryDir dir;
        writeFile(dir.path() + "/language", "fi\n");
        writeFile(dir.path() + "/fi.json", R"({"Refresh": "Päivitä"})");
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("fi"));
        QCOMPARE(translator.translate("Main", "Refresh"), QString("Päivitä"));
    }

    void translatorPicksPluralForms()
    {
        QCOMPARE(Translator::pluralCategory("ar", 11), QString("many"));
        QCOMPARE(Translator::pluralCategory("ja", 1), QString("other"));
        QCOMPARE(Translator::pluralCategory("fi", 1), QString("one"));
    }
};

QTEST_MAIN(SkydeckTests)
#include "skydeck_tests.moc"
