#pragma once

#include "weather.h"
#include <QFile>

class QJsonObject;

// Seconds since Unix epoch; one shared policy for desktop, phone and widget.
constexpr qint64 kRefreshIntervalSeconds = 15 * 60;
constexpr qint64 kRefreshRetrySeconds = 5 * 60;

// A kernel-backed non-blocking lock shared by the GUI, Linux timer and Android
// worker. The sentinel file remains on disk; the kernel releases the lock
// when a process crashes or exits, without PID/name heuristics.
class ForecastLock {
public:
    enum Result { Acquired, Busy, Error };
    explicit ForecastLock(const QString &path) : m_file(path) {}
    Result tryLock();
    void unlock();
    bool isLocked() const { return m_locked; }
private:
    QFile m_file;
    bool m_locked = false;
};

bool sameLocationList(const QList<Location> &a, const QList<Location> &b);
bool cacheMatchesLocations(const QJsonObject &cache, const QList<Location> &locations);
qint64 forecastTimestamp(const QJsonObject &cache);
bool isForecastFresh(const QJsonObject &cache, const QList<Location> &locations, qint64 now);
QJsonObject readForecastCache(const QString &path);
QString readWindPreference(const QString &path);
