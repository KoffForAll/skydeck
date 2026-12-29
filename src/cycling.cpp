#include "cycling.h"

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonValue>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace {

constexpr qint64 kMinEpoch = 946684800;  // 2000-01-01T00:00:00Z
constexpr qint64 kMaxEpoch = 4102444800; // 2100-01-01T00:00:00Z
constexpr qint64 kHourSeconds = 3600;
constexpr qint64 kDaySeconds = 86400;

struct Sample
{
    qint64 time = 0;
    int sources = 0;
    double minTemp = 0.0;
    double maxTemp = 0.0;
    double maxWind = 0.0;
    double maxMm = 0.0;
    double probability = -1.0;
    bool hazard = false;
};

struct SunInfo
{
    qint64 sunrise = 0;
    qint64 sunset = 0;
    bool valid = false;
};

struct Candidate
{
    qint64 start = 0;
    qint64 end = 0;
    QString grade;
    int gradeRank = 0;
    double score = 0.0;
    double minTemp = 0.0;
    double maxTemp = 0.0;
    double maxWind = 0.0;
    double maxMm = 0.0;
    double probability = -1.0;
    int minSources = 0;
    QString daylight;
    QStringList reasons;
};

bool readFiniteNumber(const QJsonValue &value, double *out)
{
    if (!value.isDouble()) {
        return false;
    }
    const double number = value.toDouble();
    if (!std::isfinite(number)) {
        return false;
    }
    *out = number;
    return true;
}

bool readIntegerInRange(const QJsonValue &value, qint64 minimum, qint64 maximum, qint64 *out)
{
    if (!value.isDouble()) {
        return false;
    }
    const double number = value.toDouble();
    if (!std::isfinite(number) || std::floor(number) != number) {
        return false;
    }
    if (number < static_cast<double>(minimum) || number > static_cast<double>(maximum)) {
        return false;
    }
    *out = static_cast<qint64>(number);
    return true;
}

bool readEpochInteger(const QJsonValue &value, qint64 *out)
{
    return readIntegerInRange(value, kMinEpoch, kMaxEpoch, out);
}

bool parseCycling(const QJsonValue &value, Sample *sample)
{
    if (!value.isObject()) {
        return false;
    }
    const QJsonObject cycling = value.toObject();

    qint64 sources = 0;
    if (!readIntegerInRange(cycling.value(QStringLiteral("sources")), 1, 3, &sources)) {
        return false;
    }

    double minTemp = 0.0;
    double maxTemp = 0.0;
    double maxWind = 0.0;
    double maxMm = 0.0;
    double probability = 0.0;

    if (!readFiniteNumber(cycling.value(QStringLiteral("minTemp")), &minTemp)
        || !readFiniteNumber(cycling.value(QStringLiteral("maxTemp")), &maxTemp)
        || !readFiniteNumber(cycling.value(QStringLiteral("maxWind")), &maxWind)
        || !readFiniteNumber(cycling.value(QStringLiteral("maxMm")), &maxMm)
        || !readFiniteNumber(cycling.value(QStringLiteral("probability")), &probability)) {
        return false;
    }

    if (minTemp < -100.0 || minTemp > 70.0
        || maxTemp < -100.0 || maxTemp > 70.0
        || minTemp > maxTemp
        || maxWind < 0.0 || maxWind > 250.0
        || maxMm < 0.0 || maxMm > 150.0) {
        return false;
    }

    if (probability != -1.0 && (probability < 0.0 || probability > 100.0)) {
        return false;
    }

    const QJsonValue hazardValue = cycling.value(QStringLiteral("hazard"));
    if (!hazardValue.isBool()) {
        return false;
    }

    sample->sources = static_cast<int>(sources);
    sample->minTemp = minTemp;
    sample->maxTemp = maxTemp;
    sample->maxWind = maxWind;
    sample->maxMm = maxMm;
    sample->probability = probability;
    sample->hazard = hazardValue.toBool();
    return true;
}

bool parseSunInfo(const QJsonObject &daily, SunInfo *info)
{
    const QJsonValue dateValue = daily.value(QStringLiteral("date"));
    if (!dateValue.isString() || dateValue.toString().isEmpty()) {
        return false;
    }
    const QString dateString = dateValue.toString();
    const QDate date = QDate::fromString(dateString, Qt::ISODate);
    if (!date.isValid() || date.toString(Qt::ISODate) != dateString) {
        return false;
    }

    qint64 sunrise = 0;
    qint64 sunset = 0;
    if (!readEpochInteger(daily.value(QStringLiteral("sunrise")), &sunrise)
        || !readEpochInteger(daily.value(QStringLiteral("sunset")), &sunset)
        || sunrise >= sunset) {
        return false;
    }
    const QDate sunriseDate = QDateTime::fromSecsSinceEpoch(sunrise, Qt::UTC).date();
    const QDate sunsetDate = QDateTime::fromSecsSinceEpoch(sunset, Qt::UTC).date();
    if (sunriseDate != date || (sunsetDate != date && sunsetDate != date.addDays(1))) {
        return false;
    }

    info->sunrise = sunrise;
    info->sunset = sunset;
    info->valid = true;
    return true;
}

enum class DaylightState
{
    Daylight,
    Dark,
    Unknown
};

DaylightState daylightForHour(qint64 time, const QHash<QString, SunInfo> &daily)
{
    const QString date = QDateTime::fromSecsSinceEpoch(time, Qt::UTC)
                             .date()
                             .toString(Qt::ISODate);
    const auto it = daily.constFind(date);
    if (it == daily.constEnd() || !it->valid) {
        return DaylightState::Unknown;
    }
    if (time >= it->sunrise && time + kHourSeconds <= it->sunset) {
        return DaylightState::Daylight;
    }
    return DaylightState::Dark;
}

QJsonObject statusResult(const QString &status)
{
    QJsonObject result;
    result.insert(QStringLiteral("status"), status);
    result.insert(QStringLiteral("windows"), QJsonArray());
    return result;
}

QJsonObject candidateToJson(const Candidate &candidate)
{
    QJsonObject object;
    object.insert(QStringLiteral("start"), static_cast<double>(candidate.start));
    object.insert(QStringLiteral("end"), static_cast<double>(candidate.end));
    object.insert(QStringLiteral("grade"), candidate.grade);
    object.insert(QStringLiteral("minTemp"), candidate.minTemp);
    object.insert(QStringLiteral("maxTemp"), candidate.maxTemp);
    object.insert(QStringLiteral("maxWind"), candidate.maxWind);
    object.insert(QStringLiteral("maxMm"), candidate.maxMm);
    object.insert(QStringLiteral("probability"), candidate.probability);
    object.insert(QStringLiteral("minSources"), candidate.minSources);
    object.insert(QStringLiteral("daylight"), candidate.daylight);

    QJsonArray reasons;
    for (const QString &reason : candidate.reasons) {
        reasons.append(reason);
    }
    object.insert(QStringLiteral("reasons"), reasons);
    return object;
}

} // namespace

QJsonObject rankCyclingWindows(const QJsonObject &place, qint64 updatedSeconds,
                               qint64 nowSeconds, int durationHours)
{
    if (!place.value(QStringLiteral("ok")).toBool()) {
        return statusResult(QStringLiteral("noForecast"));
    }

    if (updatedSeconds <= 0 || nowSeconds <= 0
        || durationHours < 1 || durationHours > 3
        || nowSeconds < kMinEpoch || nowSeconds > kMaxEpoch) {
        return statusResult(QStringLiteral("incomplete"));
    }

    if (updatedSeconds > nowSeconds + 300
        || updatedSeconds < nowSeconds - 6 * kHourSeconds) {
        return statusResult(QStringLiteral("stale"));
    }

    const QJsonValue hourlyValue = place.value(QStringLiteral("hourly"));
    if (!hourlyValue.isArray() || hourlyValue.toArray().isEmpty()) {
        return statusResult(QStringLiteral("noForecast"));
    }
    const QJsonArray hourly = hourlyValue.toArray();
    if (hourly.size() > 256) {
        return statusResult(QStringLiteral("incomplete"));
    }

    QHash<QString, SunInfo> daily;
    const QJsonValue dailyValue = place.value(QStringLiteral("daily"));
    if (dailyValue.isArray()) {
        const QJsonArray dailyArray = dailyValue.toArray();
        const qsizetype dailyCount = std::min<qsizetype>(dailyArray.size(), 14);
        for (qsizetype index = 0; index < dailyCount; ++index) {
            const QJsonValue entryValue = dailyArray.at(index);
            if (!entryValue.isObject()) {
                continue;
            }
            const QJsonObject entry = entryValue.toObject();
            const QString date = entry.value(QStringLiteral("date")).toString();
            const auto existing = daily.find(date);
            if (existing != daily.end()) {
                existing->valid = false;
                continue;
            }
            SunInfo info;
            if (!parseSunInfo(entry, &info)) {
                continue;
            }
            daily.insert(date, info);
        }
    }

    QHash<qint64, int> timeCounts;
    for (const QJsonValue &rowValue : hourly) {
        if (!rowValue.isObject()) {
            continue;
        }
        qint64 time = 0;
        if (readEpochInteger(rowValue.toObject().value(QStringLiteral("time")), &time)) {
            timeCounts[time] += 1;
        }
    }

    const qint64 upcomingEnd = nowSeconds + kDaySeconds;
    QHash<qint64, Sample> samples;
    for (const QJsonValue &rowValue : hourly) {
        if (!rowValue.isObject()) {
            continue;
        }
        const QJsonObject row = rowValue.toObject();

        qint64 time = 0;
        if (!readEpochInteger(row.value(QStringLiteral("time")), &time)
            || time % kHourSeconds != 0
            || time < nowSeconds || time > upcomingEnd
            || timeCounts.value(time) != 1) {
            continue;
        }

        Sample sample;
        sample.time = time;
        if (!parseCycling(row.value(QStringLiteral("cycling")), &sample)) {
            continue;
        }
        samples.insert(time, sample);
    }

    const qint64 durationSeconds = static_cast<qint64>(durationHours) * kHourSeconds;
    const qint64 firstStart = ((nowSeconds + kHourSeconds - 1) / kHourSeconds) * kHourSeconds;
    const qint64 candidateEndLimit = nowSeconds + kDaySeconds;

    std::vector<Candidate> candidates;
    for (qint64 start = firstStart; start + durationSeconds <= candidateEndLimit;
         start += kHourSeconds) {
        bool complete = true;
        double minTemp = std::numeric_limits<double>::infinity();
        double maxTemp = -std::numeric_limits<double>::infinity();
        double maxWind = 0.0;
        double maxMm = 0.0;
        double knownMaxChance = -1.0;
        bool hasKnownChance = false;
        bool hasUnknownChance = false;
        int minSources = std::numeric_limits<int>::max();
        bool hazard = false;
        bool anyDark = false;
        bool anyUnknownDaylight = false;

        for (int i = 0; i < durationHours; ++i) {
            const qint64 time = start + static_cast<qint64>(i) * kHourSeconds;
            const auto it = samples.constFind(time);
            if (it == samples.constEnd()) {
                complete = false;
                break;
            }
            const Sample &sample = it.value();

            minTemp = std::min(minTemp, sample.minTemp);
            maxTemp = std::max(maxTemp, sample.maxTemp);
            maxWind = std::max(maxWind, sample.maxWind);
            maxMm = std::max(maxMm, sample.maxMm);
            minSources = std::min(minSources, sample.sources);
            hazard = hazard || sample.hazard;

            if (sample.probability < 0.0) {
                hasUnknownChance = true;
            } else {
                hasKnownChance = true;
                knownMaxChance = std::max(knownMaxChance, sample.probability);
            }

            const DaylightState dayState = daylightForHour(time, daily);
            if (dayState == DaylightState::Dark) {
                anyDark = true;
            } else if (dayState == DaylightState::Unknown) {
                anyUnknownDaylight = true;
            }
        }

        if (!complete) {
            continue;
        }

        QString daylight;
        if (anyDark) {
            daylight = QStringLiteral("dark");
        } else if (anyUnknownDaylight) {
            daylight = QStringLiteral("unknown");
        } else {
            daylight = QStringLiteral("daylight");
        }

        const double probability = hasUnknownChance ? -1.0 : knownMaxChance;

        QStringList reasons;
        if (hazard) {
            reasons.append(QStringLiteral("hazard"));
        }
        if (minTemp <= 2.0) {
            reasons.append(QStringLiteral("cold"));
        }
        if (maxTemp >= 30.0) {
            reasons.append(QStringLiteral("hot"));
        }
        if (maxWind >= 22.0) {
            reasons.append(QStringLiteral("wind"));
        }
        if (maxMm > 0.1 || (hasKnownChance && knownMaxChance >= 40.0)) {
            reasons.append(QStringLiteral("rain"));
        }
        if (hasUnknownChance) {
            reasons.append(QStringLiteral("chanceUnknown"));
        }
        if (minSources == 1) {
            reasons.append(QStringLiteral("limitedSources"));
        }
        if (daylight == QStringLiteral("dark")) {
            reasons.append(QStringLiteral("dark"));
        } else if (daylight == QStringLiteral("unknown")) {
            reasons.append(QStringLiteral("daylightUnknown"));
        }

        Candidate candidate;
        candidate.start = start;
        candidate.end = start + durationSeconds;
        candidate.minTemp = minTemp;
        candidate.maxTemp = maxTemp;
        candidate.maxWind = maxWind;
        candidate.maxMm = maxMm;
        candidate.probability = probability;
        candidate.minSources = minSources;
        candidate.daylight = daylight;
        candidate.reasons = reasons;

        if (hazard
            || maxWind >= 35.0
            || maxMm >= 1.0
            || (hasKnownChance && knownMaxChance >= 70.0)
            || minTemp <= -15.0
            || maxTemp >= 35.0) {
            candidate.grade = QStringLiteral("unfavourable");
            candidate.gradeRank = 2;
        } else if (minTemp <= 2.0
                   || maxTemp > 30.0
                   || maxWind >= 22.0
                   || maxMm > 0.1
                   || (hasKnownChance && knownMaxChance >= 40.0)
                   || hasUnknownChance
                   || minSources == 1
                   || daylight != QStringLiteral("daylight")) {
            candidate.grade = QStringLiteral("caution");
            candidate.gradeRank = 1;
        } else {
            candidate.grade = QStringLiteral("favourable");
            candidate.gradeRank = 0;
        }

        candidate.score =
            maxMm * 30.0
            + maxWind * 1.5
            + (hasKnownChance ? knownMaxChance * 0.4 : 20.0)
            + (hasUnknownChance ? 10.0 : 0.0)
            + std::max(0.0, 5.0 - minTemp) * 2.0
            + std::max(0.0, maxTemp - 25.0) * 2.0
            + (hazard ? 100.0 : 0.0)
            + (daylight == QStringLiteral("dark") ? 8.0 : 0.0)
            + (minSources == 1 ? 8.0 : 0.0);

        candidates.push_back(candidate);
    }

    if (candidates.empty()) {
        return statusResult(QStringLiteral("incomplete"));
    }

    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate &a, const Candidate &b) {
                         if (a.gradeRank != b.gradeRank) {
                             return a.gradeRank < b.gradeRank;
                         }
                         if (a.score < b.score) {
                             return true;
                         }
                         if (b.score < a.score) {
                             return false;
                         }
                         if (a.start != b.start) {
                             return a.start < b.start;
                         }
                         return a.end < b.end;
                     });

    std::vector<Candidate> selected;
    for (const Candidate &candidate : candidates) {
        bool overlaps = false;
        for (const Candidate &chosen : selected) {
            if (candidate.start < chosen.end && chosen.start < candidate.end) {
                overlaps = true;
                break;
            }
        }
        if (overlaps) {
            continue;
        }
        selected.push_back(candidate);
        if (selected.size() >= 3) {
            break;
        }
    }

    if (selected.empty()) {
        return statusResult(QStringLiteral("incomplete"));
    }

    QJsonArray windows;
    for (const Candidate &candidate : selected) {
        windows.append(candidateToJson(candidate));
    }

    QJsonObject result;
    result.insert(QStringLiteral("status"), QStringLiteral("ready"));
    result.insert(QStringLiteral("windows"), windows);
    return result;
}
