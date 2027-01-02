#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUrlQuery>
#include <QtTest>

#include "backend.h"
#include "refreshpolicy.h"
#include "cycling.h"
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

// One Yr.no place: hourly rain, then a clear hour.
const char kYrPlace[] = R"json({
  "properties": {"timeseries": [
    {"time": "2026-12-03T05:00:00Z", "data": {
      "instant": {"details": {"air_temperature": 6.0, "relative_humidity": 98.0,
                              "wind_speed": 2.0, "air_pressure_at_sea_level": 1012.0}},
      "next_1_hours": {"summary": {"symbol_code": "rain"},
                       "details": {"precipitation_amount": 1.0}}}},
    {"time": "2026-12-03T06:00:00Z", "data": {
      "instant": {"details": {"air_temperature": 5.0, "relative_humidity": 97.0,
                              "wind_speed": 3.0, "air_pressure_at_sea_level": 1011.0}},
      "next_1_hours": {"summary": {"symbol_code": "clearsky_day"},
                       "details": {"precipitation_amount": 0.0}}}}
  ]}
})json";

// One FMI (WeatherSymbol3) place: heavy rain, then clear. Strip the
// namespaces here: the parser matches local element names, and this keeps
// the fixture readable and moc-friendly.
const char kFmiPlace[] =
    "<FeatureCollection>"
    "<member><BsWfsElement>"
    "<Time>2026-12-03T05:00:00Z</Time>"
    "<ParameterName>temperature</ParameterName>"
    "<ParameterValue>6.0</ParameterValue>"
    "<ParameterName>windspeedms</ParameterName>"
    "<ParameterValue>2.0</ParameterValue>"
    "<ParameterName>humidity</ParameterName>"
    "<ParameterValue>98.0</ParameterValue>"
    "<ParameterName>precipitation1h</ParameterName>"
    "<ParameterValue>1.0</ParameterValue>"
    "<ParameterName>pressure</ParameterName>"
    "<ParameterValue>1012.0</ParameterValue>"
    "<ParameterName>weathersymbol3</ParameterName>"
    "<ParameterValue>33.0</ParameterValue>"
    "</BsWfsElement></member>"
    "<member><BsWfsElement>"
    "<Time>2026-12-03T06:00:00Z</Time>"
    "<ParameterName>temperature</ParameterName>"
    "<ParameterValue>5.0</ParameterValue>"
    "<ParameterName>windspeedms</ParameterName>"
    "<ParameterValue>3.0</ParameterValue>"
    "<ParameterName>humidity</ParameterName>"
    "<ParameterValue>97.0</ParameterValue>"
    "<ParameterName>precipitation1h</ParameterName>"
    "<ParameterValue>0.0</ParameterValue>"
    "<ParameterName>pressure</ParameterName>"
    "<ParameterValue>1011.0</ParameterValue>"
    "<ParameterName>weathersymbol3</ParameterName>"
    "<ParameterValue>1.0</ParameterValue>"
    "</BsWfsElement></member>"
    "</FeatureCollection>";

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

    static QJsonObject sampleForecast(const QList<Location> &places, qint64 stamp) {
        QList<LocationWeather> forecasts;
        for (const auto &place : places) {
            LocationWeather w;
            w.location = place; w.ok = true; w.source = "Yr"; w.current.temp = 8.0;
            forecasts.append(w);
        }
        const auto now = QDateTime::fromSecsSinceEpoch(stamp, QTimeZone::utc());
        return stateJson(forecasts, aggregate(forecasts, now), now);
    }

private slots:
    void forecastFreshnessUsesAgeAndExactLocationIdentity() {
        const QList<Location> places{{"A",60.9,26.6,true},{"B",65.0,25.4,false}};
        const qint64 now = 1800000000;
        QVERIFY(isForecastFresh(sampleForecast(places, now - 899), places, now));
        QVERIFY(!isForecastFresh(sampleForecast(places, now - 900), places, now));
        QVERIFY(!isForecastFresh(sampleForecast(places, now + 61), places, now));
        auto changed = places;
        changed[0].latitude += 0.1;
        QVERIFY(!isForecastFresh(sampleForecast(changed, now), places, now));
        changed = places;
        changed[0].home = false; changed[1].home = true;
        QVERIFY(!isForecastFresh(sampleForecast(changed, now), places, now));
        QVERIFY(!isForecastFresh(QJsonObject{{"updated", now}}, places, now));
    }

    void refreshAdoptsNewerExternalCacheAndFreshSkipDoesNotFetch() {
        QTemporaryDir dir;
        const QString config = dir.filePath("locations.json"), state = dir.filePath("state.json");
        const QList<Location> places{{"A",60.9,26.6,true}};
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        QVERIFY(saveLocations(config, places));
        QVERIFY(writeState(state, sampleForecast(places, now - 1000)));
        Backend backend(config, state);
        QVERIFY(backend.stale());
        QSignalSpy changes(&backend, &Backend::dataChanged);
        QSignalSpy completed(&backend, &Backend::refreshFinished);
        // Simulate atomic systemd replacement; no network needed.
        QVERIFY(writeState(state, sampleForecast(places, now - 1)));
        backend.refreshIfStale();
        QCOMPARE(changes.size(), 1);
        QCOMPARE(completed.size(), 1);
        QVERIFY(completed.at(0).at(0).toBool());
        QVERIFY(!backend.stale());
        QVERIFY(!backend.busy());
        QCOMPARE(backend.data().value("updated").toLongLong(), now - 1);
        // Older, corrupt and wrong-town cache files must not replace the good data.
        QVERIFY(writeState(state, sampleForecast(places, now - 1200)));
        backend.reloadCache();
        writeFile(state, "{broken");
        backend.reloadCache();
        QVERIFY(writeState(state, sampleForecast({{"B",65.0,25.4,true}}, now)));
        backend.reloadCache();
        QCOMPARE(changes.size(), 1);
        QCOMPARE(backend.data().value("updated").toLongLong(), now - 1);
    }

    void competingRefreshLockKeepsGoodStaleData() {
        QTemporaryDir dir;
        const QString config = dir.filePath("locations.json"), state = dir.filePath("state.json");
        const QList<Location> places{{"A",60.9,26.6,true}};
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        QVERIFY(saveLocations(config, places));
        QVERIFY(writeState(state, sampleForecast(places, now - 1000)));
        ForecastLock first(state + ".refresh.lock"), second(state + ".refresh.lock");
        QCOMPARE(first.tryLock(), ForecastLock::Acquired);
        QCOMPARE(second.tryLock(), ForecastLock::Busy);
        Backend backend(config, state);
        QSignalSpy completed(&backend, &Backend::refreshFinished);
        backend.refreshIfStale();
        QCOMPARE(completed.size(), 1);
        QVERIFY(completed.at(0).at(0).toBool());
        QVERIFY(!backend.busy());
        QVERIFY(backend.stale());
        QCOMPARE(backend.data().value("updated").toLongLong(), now - 1000);
        QCOMPARE(forecastTimestamp(readForecastCache(state)), now - 1000);
        first.unlock();
        QCOMPARE(second.tryLock(), ForecastLock::Acquired);
    }

    void cyclingValidatesProviderData()
    {
        const QList<Location> places{{"A",60.9,26.6},{"B",65.0,25.4}};
        const auto missing = parseForecast(kTwoPlaces,places);
        QCOMPARE(missing.first().hourly.first().cycling.sources,0);
        auto single=QJsonDocument::fromJson(kTwoPlaces).array().first().toObject();
        auto hourly=single.value("hourly").toObject();
        hourly.insert("precipitation",QJsonArray{0.2,0.0});
        hourly.insert("wind_speed_10m",QJsonArray{10.0,QJsonValue(QJsonValue::Null)});
        single.insert("hourly",hourly);
        auto open=parseForecast(QJsonDocument(single).toJson(),{places.first()}).first();
        QCOMPARE(open.hourly.first().cycling.sources,1);
        QCOMPARE(open.hourly.first().cycling.maxMm,0.2);
        QCOMPARE(open.hourly.first().cycling.probability,10.0);
        QCOMPARE(open.hourly.last().cycling.sources,0);
        auto yr=parseSourceResponse(WeatherSource::Yr,kYrPlace,{places.first()}).first();
        auto fmi=parseSourceResponse(WeatherSource::Fmi,kFmiPlace,{places.first()}).first();
        for(const auto &item:{yr,fmi}) {
            QCOMPARE(item.hourly.first().cycling.sources,1);
            QCOMPARE(item.hourly.first().cycling.maxMm,1.0);
            QVERIFY(qAbs(item.hourly.first().cycling.maxWind-7.2)<0.001);
            QCOMPARE(item.hourly.first().cycling.probability,-1.0);
        }
        auto badYr=QByteArray(kYrPlace).replace("next_1_hours","next_6_hours");
        QCOMPARE(parseSourceResponse(WeatherSource::Yr,badYr,{places.first()}).first().hourly.first().cycling.sources,0);
        for (auto badFmi:{QByteArray(kFmiPlace).replace("<ParameterValue>2.0</ParameterValue>","<ParameterValue>NaN</ParameterValue>"),
                          QByteArray(kFmiPlace).replace("<ParameterValue>33.0</ParameterValue>","<ParameterValue>33.2</ParameterValue>")}) {
            QCOMPARE(parseSourceResponse(WeatherSource::Fmi,badFmi,{places.first()}).first().hourly.first().cycling.sources,0);
        }
    }

    void cyclingConservativeMerge()
    {
        const Location loc{"A",60.9,26.6};
        auto yr=parseSourceResponse(WeatherSource::Yr,kYrPlace,{loc}).first();
        auto fmi=parseSourceResponse(WeatherSource::Fmi,kFmiPlace,{loc}).first();
        auto third=yr;
        third.source="Open-Meteo";
        third.hourly[0].cycling={0,0,0,0,0,-1,true};
        fmi.hourly[0].cycling={1,4,4,15,2,70,false};
        fmi.hourly[0].temp=4;
        const auto merged=mergePlace(loc,{yr,fmi,third});
        const auto metric=merged.hourly.first().cycling;
        QCOMPARE(metric.sources,2);
        QCOMPARE(metric.minTemp,4.0);
        QCOMPARE(metric.maxTemp,6.0);
        QCOMPARE(metric.maxWind,15.0);
        QCOMPARE(metric.maxMm,2.0);
        QCOMPARE(metric.probability,70.0);
        QVERIFY(metric.hazard);
        QVERIFY(qAbs(merged.hourly.first().temp-(6+4+6)/3.0)<0.01);
        const auto state=stateJson({merged},aggregate({merged}),QDateTime::currentDateTimeUtc());
        auto roundtrip=state.value("locations").toArray().first().toObject().value("hourly").toArray().first().toObject().value("cycling").toObject();
        QCOMPARE(roundtrip.value("sources").toInt(),2);
        QVERIFY(roundtrip.value("hazard").toBool());
    }

    void cyclingStateFitsMarketplaceReadLimit()
    {
        const auto now=QDateTime::fromString("2027-06-01T08:00:00Z",Qt::ISODate);
        QList<LocationWeather> places;
        for(int p=0;p<32;p++) {
            LocationWeather w;
            w.location={QString("Test place %1").arg(p),60.9,26.6,p==0};
            w.ok=true;w.source="Open-Meteo";w.sources={"Open-Meteo","Yr","FMI"};
            for(int i=0;i<168;i++) {
                Hour h;h.time=now.addSecs(i*3600);h.temp=7.333333333333333;h.code=2;
                h.wind=12.333333333333333;h.precipMm=0.023333333333333;h.precipChance=15;
                h.cycling={3,7.1,7.8,16.2,0.1,15,false};
                w.hourly.append(h);
            }
            places.append(w);
        }
        QTemporaryDir d;
        const auto path=d.filePath("state.json");
        QVERIFY(writeState(path,stateJson(places,aggregate(places,now),now)));
        QVERIFY(QFileInfo(path).size()<2*1024*1024);
    }

    void cyclingRanksAndRejectsBadWindows()
    {
        const qint64 now=QDateTime::fromString("2027-06-01T08:30:00Z",Qt::ISODate).toSecsSinceEpoch();
        const qint64 start=now+1800;
        QJsonObject good{{"sources",2},{"minTemp",10},{"maxTemp",13},{"maxWind",12},{"maxMm",0},{"probability",10},{"hazard",false}};
        auto rain=good; rain["probability"]=85;
        QJsonArray rows;
        for(int i=0;i<8;i++) rows.append(QJsonObject{{"time",start+i*3600},{"cycling",i<6?good:rain}});
        QJsonArray days{QJsonObject{{"date","2027-06-01"},{"sunrise",start-5*3600},{"sunset",start+11*3600}}};
        QJsonObject place{{"ok",true},{"hourly",rows},{"daily",days}};
        auto result=rankCyclingWindows(place,now,now,2);
        QCOMPARE(result.value("status").toString(),QString("ready"));
        auto windows=result.value("windows").toArray();
        QCOMPARE(windows.size(),3);
        qint64 last=now;
        for(auto window:windows){
            auto obj=window.toObject();
            QVERIFY(obj["start"].toInteger()>=last);
            QCOMPARE(obj["end"].toInteger()-obj["start"].toInteger(),7200);
            QCOMPARE(obj["grade"].toString(),QString("favourable"));
            last=obj["end"].toInteger();
        }
        QCOMPARE(rankCyclingWindows(place,now-21601,now,2).value("status").toString(),QString("stale"));
        QCOMPARE(rankCyclingWindows(place,now,now,4).value("status").toString(),QString("incomplete"));
        auto row=rows.first();
        place["hourly"]=QJsonArray{row,row};
        QCOMPARE(rankCyclingWindows(place,now,now,1).value("status").toString(),QString("incomplete"));
        place["hourly"]=QJsonArray{row,rows.at(2)};
        QCOMPARE(rankCyclingWindows(place,now,now,2).value("status").toString(),QString("incomplete"));
        auto bad=good;bad["maxMm"]=-1;
        place["hourly"]=QJsonArray{QJsonObject{{"time",start},{"cycling",bad}}};
        QCOMPARE(rankCyclingWindows(place,now,now,1).value("status").toString(),QString("incomplete"));
        good["probability"]=-1;good["sources"]=1;good["minTemp"]=1;
        place["hourly"]=QJsonArray{QJsonObject{{"time",start},{"cycling",good}}};
        place["daily"]=QJsonArray{days.first(),days.first()};
        auto first=rankCyclingWindows(place,now,now,1).value("windows").toArray().first().toObject();
        QCOMPARE(first["grade"].toString(),QString("caution"));
        QCOMPARE(first["daylight"].toString(),QString("unknown"));
        QCOMPARE(first["probability"].toDouble(),-1.0);
        good["hazard"]=true;
        place["hourly"]=QJsonArray{QJsonObject{{"time",start},{"cycling",good}}};
        first=rankCyclingWindows(place,now,now,1).value("windows").toArray().first().toObject();
        QCOMPARE(first["grade"].toString(),QString("unfavourable"));
        place["hourly"]=QJsonArray{QJsonObject{{"time",start},{"cycling",rain}}};
        first=rankCyclingWindows(place,now,now,1).value("windows").toArray().first().toObject();
        QCOMPARE(first["grade"].toString(),QString("unfavourable"));
        QVERIFY(first["reasons"].toArray().contains("rain"));
        QTemporaryDir d;
        writeFile(d.filePath("state.json"),QJsonDocument(QJsonObject{{"updated",now},{"locations",QJsonArray{place}}}).toJson());
        Backend backend(d.filePath("locations.json"),d.filePath("state.json"));
        QCOMPARE(backend.cyclingForecast(0,1,now).value("status").toString(),QString("ready"));
        QCOMPARE(backend.cyclingForecast(1,1,now).value("status").toString(),QString("noForecast"));
    }

    void startsEmptyWithoutState()
    {
        // Backend starts from the saved state without touching the network.
        QTemporaryDir dir;
        Backend backend(dir.filePath("locations.json"), dir.filePath("state.json"));
        QVERIFY(!backend.busy());
        QVERIFY(backend.data().isEmpty());
        QCOMPARE(backend.locations().size(), defaultLocations().size());
    }

    void windUnitPreferenceRoundTrips()
    {
        QTemporaryDir dir;
        QFile preferences(dir.filePath("preferences.json"));
        QVERIFY(preferences.open(QIODevice::WriteOnly));
        preferences.write("{\"windUnit\":\"m/s\"}");
        preferences.close();

        Backend backend(dir.filePath("locations.json"), dir.filePath("state.json"));
        QCOMPARE(backend.windUnit(), QString("m/s"));
        backend.toggleWindUnit();
        QCOMPARE(backend.windUnit(), QString("km/h"));

        Backend reloaded(dir.filePath("locations.json"), dir.filePath("state.json"));
        QCOMPARE(reloaded.windUnit(), QString("km/h"));
    }

    void defaultStartsWithTheCapitalAsHome()
    {
        const auto defaults = defaultLocations();
        QCOMPARE(defaults.size(), 5);
        QCOMPARE(defaults.first().name, QString("Helsinki"));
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
        const QList<Location> places{{"Helsinki", 60.9, 26.6}, {"Oulu", 65.0, 25.4}};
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
        const auto items = parseForecast(single, {{"Helsinki", 60.9, 26.6}});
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

    void parsesAYrForecast()
    {
        const auto items = parseSourceResponse(WeatherSource::Yr, kYrPlace, {{"A", 60.9, 26.6}});
        QCOMPARE(items.size(), 1);
        QVERIFY(items.first().ok);
        QCOMPARE(items.first().source, QString("Yr"));
        QCOMPARE(items.first().hourly.size(), 2);
        // "rain" is moderate continuous rain in WMO terms.
        QCOMPARE(items.first().hourly.at(0).code, 63);
        QCOMPARE(items.first().hourly.at(0).precipMm, 1.0);
        QCOMPARE(items.first().hourly.at(0).precipChance, 80.0);
        QCOMPARE(items.first().hourly.at(1).code, 0);
        QVERIFY(qAbs(items.first().hourly.at(0).wind - 7.2) < 0.001);
        QCOMPARE(items.first().daily.size(), 1);
        QCOMPARE(items.first().daily.first().max, 6.0);
        QCOMPARE(items.first().daily.first().min, 5.0);
        QCOMPARE(items.first().daily.first().precipSum, 1.0);
        QVERIFY(items.first().current.hasFeels);
        QVERIFY(items.first().current.hasPressure);
        QVERIFY(!items.first().current.hasGusts);
    }

    void parsesAnFmiForecast()
    {
        const auto items = parseSourceResponse(WeatherSource::Fmi, kFmiPlace, {{"A", 60.9, 26.6}});
        QCOMPARE(items.size(), 1);
        QVERIFY(items.first().ok);
        QCOMPARE(items.first().source, QString("FMI"));
        QCOMPARE(items.first().hourly.size(), 2);
        // WeatherSymbol3 33 is heavy rain; 1 is clear.
        QCOMPARE(items.first().hourly.at(0).code, 65);
        QCOMPARE(items.first().hourly.at(1).code, 0);
        QVERIFY(qAbs(items.first().hourly.at(0).wind - 7.2) < 0.001);
        QCOMPARE(items.first().daily.size(), 1);
        QCOMPARE(items.first().daily.first().max, 6.0);
        QCOMPARE(items.first().daily.first().min, 5.0);
        QCOMPARE(items.first().daily.first().precipSum, 1.0);
    }

    void mergesSourcesIntoOneConsensus()
    {
        const Location place{"A", 60.9, 26.6};
        const auto openMeteo = parseForecast(kTwoPlaces, {place, {"B", 65.0, 25.4}}).first();
        const auto yr = parseSourceResponse(WeatherSource::Yr, kYrPlace, {place}).first();

        const auto merged = mergePlace(place, {openMeteo, yr});
        QVERIFY(merged.ok);
        QCOMPARE(merged.sources.size(), 2);
        QVERIFY(merged.sources.contains("Open-Meteo"));
        QVERIFY(merged.sources.contains("Yr"));
        QCOMPARE(merged.current.temp, (openMeteo.current.temp + yr.current.temp) / 2.0);
        // The samples are a week apart, so both days survive the merge.
        QCOMPARE(merged.daily.size(), 2);
        // Open-Meteo supplies the sun times the other two lack.
        bool hasSun = false;
        for (const auto &day : merged.daily)
            hasSun = hasSun || day.sunrise.isValid();
        QVERIFY(hasSun);
    }

    void mergeSurvivesAFailedSource()
    {
        const Location place{"A", 60.9, 26.6};
        const auto openMeteo = parseForecast(kTwoPlaces, {place, {"B", 65.0, 25.4}}).first();
        LocationWeather failed;
        failed.location = place;
        failed.source = "Yr";
        failed.error = "offline";

        const auto merged = mergePlace(place, {failed, openMeteo});
        QVERIFY(merged.ok);
        QCOMPARE(merged.sources, QStringList{"Open-Meteo"});
        QCOMPARE(merged.current.temp, openMeteo.current.temp);
    }

    void mergeKeepsTheLongestHorizon()
    {
        // A short model (FMI reaches ~50 h) must not trim the week the other
        // sources reach, and days beyond seven are dropped.
        const Location place{"A", 60.9, 26.6};
        auto shortSource = parseForecast(kTwoPlaces, {place, {"B", 65.0, 25.4}}).first();

        auto longSource = shortSource;
        longSource.source = "Yr";
        longSource.daily.clear();
        for (int i = 0; i < 8; ++i) {
            Day day;
            day.date = QDate(2026, 11, 26).addDays(i).toString(Qt::ISODate);
            day.max = 1 + i;
            day.min = -3 + i;
            day.code = 3;
            day.synthesized = true;
            longSource.daily.append(day);
        }

        const auto merged = mergePlace(place, {shortSource, longSource});
        QCOMPARE(merged.daily.size(), 7);
        QCOMPARE(merged.daily.first().date, QString("2026-11-26"));
    }

    void stateReportsSourceHealth()
    {
        const auto items = parseForecast(kTwoPlaces, {{"A", 60.9, 26.6}, {"B", 65.0, 25.4}});
        const QList<SourceStatus> statuses{
            {WeatherSource::OpenMeteo, true, {}},
            {WeatherSource::Yr, false, "offline"},
            {WeatherSource::Fmi, true, {}},
        };
        const QJsonObject state = stateJson(items, aggregate(items),
                                            QDateTime::fromSecsSinceEpoch(1000, QTimeZone::utc()), statuses);
        const QJsonArray sources = state.value("sources").toArray();
        QCOMPARE(sources.size(), 3);
        QCOMPARE(sources.at(1).toObject().value("name").toString(), QString("Yr"));
        QCOMPARE(sources.at(1).toObject().value("ok").toBool(), false);
        QCOMPARE(state.value("locations").toArray().at(0).toObject()
                     .value("sources").toArray().at(0).toString(), QString("Open-Meteo"));
    }

    void stateCarriesWindUnit()
    {
        const auto items = parseForecast(kTwoPlaces, {{"A", 60.9, 26.6}, {"B", 65.0, 25.4}});
        const QJsonObject state = stateJson(items, aggregate(items),
                                            QDateTime::fromSecsSinceEpoch(1000, QTimeZone::utc()), {}, "m/s");
        QCOMPARE(state.value("windUnit").toString(), QString("m/s"));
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

    void homeLeadsTheListOnLoad()
    {
        // A file written before home moved to the front still opens correctly.
        QTemporaryDir dir;
        const QString path = dir.filePath("locations.json");
        QList<Location> saved{{"Oulu", 65.0121, 25.4651, false, {}},
                              {"Turku", 60.4518, 22.2666, false, {}},
                              {"Kuusankoski", 60.9070, 26.6244, true, {}}};
        QVERIFY(saveLocations(path, saved));

        const auto loaded = loadLocations(path);
        QCOMPARE(loaded.size(), 3);
        QCOMPARE(loaded.first().name, QString("Kuusankoski"));
        QVERIFY(loaded.first().home);
        QCOMPARE(loaded.at(1).name, QString("Oulu"));
    }

    void setHomeMovesThePlaceToTheFront()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("locations.json");
        QList<Location> saved{{"Oulu", 65.0121, 25.4651, true, {}},
                              {"Turku", 60.4518, 22.2666, false, {}},
                              {"Kuusankoski", 60.9070, 26.6244, false, {}}};
        QVERIFY(saveLocations(path, saved));

        Backend backend(path, dir.filePath("state.json"));
        backend.setHome(2);

        const auto list = backend.locations();
        QCOMPARE(list.size(), 3);
        QCOMPARE(list.first().toMap().value("name").toString(), QString("Kuusankoski"));
        QVERIFY(list.first().toMap().value("home").toBool());
        // Exactly one place stays marked, and the old home lost the flag.
        int homes = 0;
        for (const auto &entry : list) {
            if (entry.toMap().value("home").toBool())
                ++homes;
        }
        QCOMPARE(homes, 1);
        QCOMPARE(list.at(1).toMap().value("name").toString(), QString("Oulu"));
        QVERIFY(!list.at(1).toMap().value("home").toBool());

        // The reorder is persisted.
        const auto reloaded = loadLocations(path);
        QCOMPARE(reloaded.first().name, QString("Kuusankoski"));
        QVERIFY(reloaded.first().home);
    }

    void removingTheHomePlacePromotesTheNextOne()
    {
        // Otherwise no place carries the home mark and the topbar and the widget
        // quietly switch to whichever place happens to be first.
        QTemporaryDir dir;
        const QString path = dir.filePath("locations.json");
        QList<Location> saved{{"Oulu", 65.0121, 25.4651, true, {}},
                              {"Turku", 60.4518, 22.2666, false, {}}};
        QVERIFY(saveLocations(path, saved));

        Backend backend(path, dir.filePath("state.json"));
        QCOMPARE(backend.locations().size(), 2);
        backend.removeLocation(0);

        const auto left = backend.locations();
        QCOMPARE(left.size(), 1);
        QCOMPARE(left.first().toMap().value("name").toString(), QString("Turku"));
        QVERIFY(left.first().toMap().value("home").toBool());

        // The promotion is persisted, not just held in memory.
        const auto reloaded = loadLocations(path);
        QCOMPARE(reloaded.size(), 1);
        QVERIFY(reloaded.first().home);
    }

    void removingAPlainPlaceLeavesTheHomeAlone()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("locations.json");
        QList<Location> saved{{"Oulu", 65.0121, 25.4651, true, {}},
                              {"Turku", 60.4518, 22.2666, false, {}}};
        QVERIFY(saveLocations(path, saved));

        Backend backend(path, dir.filePath("state.json"));
        backend.removeLocation(1);

        const auto left = backend.locations();
        QCOMPARE(left.size(), 1);
        QCOMPARE(left.first().toMap().value("name").toString(), QString("Oulu"));
        QVERIFY(left.first().toMap().value("home").toBool());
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
