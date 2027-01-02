#include "refreshpolicy.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>
#include <cerrno>
#include <sys/file.h>

namespace {
bool sameLocation(const Location &a, const Location &b) {
    return a.name == b.name && a.home == b.home
        && qAbs(a.latitude - b.latitude) < 1e-8 && qAbs(a.longitude - b.longitude) < 1e-8;
}
}

bool sameLocationList(const QList<Location> &a, const QList<Location> &b) {
    if (a.size() != b.size()) return false;
    for (int i = 0; i < a.size(); ++i)
        if (!sameLocation(a[i], b[i])) return false;
    return true;
}

bool cacheMatchesLocations(const QJsonObject &cache, const QList<Location> &locations) {
    const auto entries = cache.value("locations").toArray();
    if (entries.isEmpty() || entries.size() != locations.size()) return false;
    QList<Location> cachedLocations;
    bool anyValid = false;
    for (const auto &value : entries) {
        const auto place = value.toObject();
        if (!place.value("name").isString() || !place.value("latitude").isDouble()
            || !place.value("longitude").isDouble() || !place.value("home").isBool()
            || !place.value("ok").isBool()) return false;
        cachedLocations.append(Location{place.value("name").toString(), place.value("latitude").toDouble(),
                                        place.value("longitude").toDouble(), place.value("home").toBool(), {}});
        if (place.value("ok").toBool()) {
            // Never adopt a structurally incomplete 'successful' refresh.
            if (!place.value("current").toObject().value("temp").isDouble()
                || !place.value("hourly").isArray() || !place.value("daily").isArray()) return false;
            anyValid = true;
        }
    }
    return anyValid && sameLocationList(locations, cachedLocations);
}

qint64 forecastTimestamp(const QJsonObject &cache) {
    const QJsonValue stamp = cache.value("updated");
    const double n = stamp.toDouble(-1);
    if (!stamp.isDouble() || !std::isfinite(n) || std::floor(n) != n
        || n < 946684800.0 || n > 4102444800.0) return 0;
    return static_cast<qint64>(n);
}

bool isForecastFresh(const QJsonObject &cache, const QList<Location> &locations, qint64 now) {
    const qint64 stamp = forecastTimestamp(cache);
    const qint64 age = now - stamp;
    return stamp > 0 && age >= -60 && age < kRefreshIntervalSeconds
        && cacheMatchesLocations(cache, locations);
}

QJsonObject readForecastCache(const QString &path) {
    QFile file(path);
    // Avoid unbounded reads even if a damaged or unexpectedly large cache exists.
    constexpr qint64 limit = 16 * 1024 * 1024;
    if (!file.open(QIODevice::ReadOnly) || file.size() > limit) return {};
    const QByteArray raw = file.read(limit + 1);
    if (raw.size() > limit) return {};
    return QJsonDocument::fromJson(raw).object();
}

QString readWindPreference(const QString &path) {
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        const QString unit = QJsonDocument::fromJson(file.read(4096)).object().value("windUnit").toString();
        if (unit == "m/s") return unit;
    }
    return QStringLiteral("km/h");
}

ForecastLock::Result ForecastLock::tryLock() {
    if (m_locked) return Acquired;
    if (!m_file.open(QIODevice::ReadWrite)) return Error;
    if (::flock(m_file.handle(), LOCK_EX | LOCK_NB) != 0) {
        const int error = errno;
        m_file.close();
        return error == EWOULDBLOCK || error == EAGAIN ? Busy : Error;
    }
    m_locked = true;
    return Acquired;
}

void ForecastLock::unlock() {
    // Closing the descriptor releases the lock. Never unlink the sentinel;
    // another process might already have opened its inode.
    if (!m_locked) return;
    m_file.close();
    m_locked = false;
}
