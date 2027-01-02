#include "backend.h"
#include "cycling.h"
#include "refreshpolicy.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrlQuery>
#include <algorithm>
#include <cmath>

namespace {

// Yr's terms ask clients to identify themselves.
const char kUserAgent[] = "Skydeck/0.4.1";

QVariantList toVariantList(const QList<Location> &list) {
    QVariantList out;
    for (const auto &location : list)
        out.append(QVariantMap{{"name", location.name},
                               {"latitude", location.latitude},
                               {"longitude", location.longitude},
                               {"home", location.home},
                               {"region", location.region}});
    return out;
}

// Files live where Qt says user files go, so XDG_CONFIG_HOME and
// XDG_STATE_HOME are honoured instead of a hardcoded ~/.config.
QString userFile(QStandardPaths::StandardLocation location, const QString &fallback, const QString &name) {
    QString base = QStandardPaths::writableLocation(location);
    if (base.isEmpty())
        base = QDir::homePath() + fallback;
    return base + "/skydeck/" + name;
}

// Two entries for the same town. The geocoder returns the same coordinates for
// the same query, so name plus a tight box is enough to recognise a repeat —
// and it still lets two different places share a name.
bool samePlace(const Location &a, const Location &b) {
    return a.name.compare(b.name, Qt::CaseInsensitive) == 0
           && qAbs(a.latitude - b.latitude) < 0.05
           && qAbs(a.longitude - b.longitude) < 0.05;
}

QNetworkRequest sourceRequest(const QUrl &url) {
    QNetworkRequest request(url);
    // Open-Meteo refuses the default curl-style agent, and Yr asks for one.
    request.setRawHeader("User-Agent", kUserAgent);
    request.setRawHeader("Accept", "application/json, application/xml, text/xml, */*");
    return request;
}

}  // namespace

Backend::Backend(const QString &configPath, const QString &statePath, QObject *parent)
    : QObject(parent),
      m_configPath(configPath.isEmpty() ? userFile(QStandardPaths::GenericConfigLocation, "/.config", "locations.json")
                                       : configPath),
      m_statePath(statePath.isEmpty() ? userFile(QStandardPaths::GenericStateLocation, "/.local/state", "state.json")
                                      : statePath),
      m_locations(loadLocations(m_configPath)) {
    m_preferencesPath = QFileInfo(m_configPath).dir().filePath("preferences.json");
    if (configPath.isEmpty() && !statePath.isEmpty())
        m_preferencesPath = QFileInfo(m_statePath).dir().filePath("preferences.json");
    m_windUnit = readWindPreference(m_preferencesPath);
    // Show the last good forecast straight away; the refresh replaces it.
    m_data = readForecastCache(m_statePath).toVariantMap();
    m_refreshLock = std::make_unique<ForecastLock>(m_statePath + ".refresh.lock");
    updateStale();
}

QVariantList Backend::locations() const {
    return toVariantList(m_locations);
}

QVariantList Backend::places() const {
    return toVariantList(m_places);
}

void Backend::primaryAction() {
    refresh();
}

void Backend::reloadCache() {
    // QSaveFile replaces the file atomically. Read at low cadence and on resume,
    // rather than holding a watcher on the inode that was replaced.
    const auto fresh = readForecastCache(m_statePath);
    const auto existing = QJsonObject::fromVariantMap(m_data);
    const auto stamp = forecastTimestamp(fresh);
    const auto oldStamp = forecastTimestamp(existing);
    const auto now = QDateTime::currentSecsSinceEpoch();
    // Recover from a previous bad system clock; otherwise never regress to an older forecast.
    if (stamp > 0 && stamp <= now + 60 && (stamp >= oldStamp || oldStamp > now + 60)
        && cacheMatchesLocations(fresh, m_locations) && fresh != existing) {
        m_data = fresh.toVariantMap();
        emit dataChanged();
        setError(QString());
        QStringList unavailable;
        for (const auto &value : fresh.value("sources").toArray()) {
            const auto source = value.toObject();
            if (!source.value("ok").toBool()) unavailable << source.value("name").toString();
        }
        setNotice(unavailable.isEmpty() ? QString()
                  : tr("Partial forecast: %1 unavailable.").arg(unavailable.join(", ")));
    }
    updateStale();
}

void Backend::updateStale() {
    const bool stale = !isForecastFresh(QJsonObject::fromVariantMap(m_data), m_locations,
                                        QDateTime::currentSecsSinceEpoch());
    if (m_stale != stale) {
        m_stale = stale;
        emit staleChanged();
    }
}

void Backend::refresh() { startRefresh(false); }
void Backend::refreshIfStale() { startRefresh(true); }

void Backend::startRefresh(bool staleOnly) {
    if (m_busy) {
        if (!staleOnly && !sameLocationList(m_requested, m_locations)) m_refreshAgain = true;
        updateStale();
        return;
    }
    // The headless timer can run independently. Re-read settings so both
    // processes use the same locations and current display preference.
    const auto locations = loadLocations(m_configPath);
    if (!sameLocationList(locations, m_locations)) {
        m_locations = locations;
        emit locationsChanged();
    }
    const QString unit = readWindPreference(m_preferencesPath);
    if (unit != m_windUnit) {
        m_windUnit = unit;
        emit windUnitChanged();
    }
    reloadCache();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (staleOnly && (!m_stale || (m_lastAttempt > 0 && now >= m_lastAttempt
                                   && sameLocationList(m_requested, m_locations)
                                   && now - m_lastAttempt < kRefreshRetrySeconds))) {
        emit refreshFinished(true);
        return;
    }
    if (m_locations.isEmpty()) {
        setError(tr("Add a location first."));
        emit refreshFinished(false);
        return;
    }
    QDir().mkpath(QFileInfo(m_statePath).absolutePath());
    const auto acquired = m_refreshLock->tryLock();
    if (acquired != ForecastLock::Acquired) {
        // Another process is fetching. A later poll will adopt its saved result.
        // A lock permission error is a real failure, not a successful skip.
        const bool competing = acquired == ForecastLock::Busy;
        if (!competing) setError(tr("Could not acquire the forecast refresh lock."));
        emit refreshFinished(competing);
        return;
    }
    // A competing process may have completed between the initial read and lock.
    reloadCache();
    if (staleOnly && !m_stale) {
        m_refreshLock->unlock();
        emit refreshFinished(true);
        return;
    }
    m_lastAttempt = now;
    setBusy(true);
    setError(QString());
    setNotice(QString());

    m_requested = m_locations;
    ++m_generation;
    const int generation = m_generation;
    m_fetches.clear();
    m_pending = 0;

    const QList<SourceRequest> requests = sourceRequests(m_requested);
    for (const auto &request : requests) {
        Fetch fetch;
        fetch.source = request.source;
        fetch.url = request.url;
        fetch.indexes = request.indexes;
        for (int index : request.indexes) {
            if (index >= 0 && index < m_requested.size())
                fetch.locations.append(m_requested.at(index));
        }
        m_fetches.append(fetch);
    }

    // Every source runs at once: one batched Open-Meteo call and one call per
    // place for Yr and FMI.
    for (int i = 0; i < m_fetches.size(); ++i) {
        QNetworkReply *reply = m_net.get(sourceRequest(m_fetches[i].url));
        m_fetches[i].reply = reply;
        ++m_pending;
        // A hung source must not leave the app busy forever.
        QTimer::singleShot(20000, reply, [reply] {
            if (reply->isRunning())
                reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, i, reply, generation] {
            if (generation != m_generation) {
                reply->deleteLater();
                return;
            }
            fetchFinished(i, reply);
        });
    }
}

void Backend::fetchFinished(int index, QNetworkReply *reply) {
    if (index < 0 || index >= m_fetches.size()) {
        reply->deleteLater();
        return;
    }
    Fetch &fetch = m_fetches[index];
    if (fetch.reply != reply) {
        reply->deleteLater();
        return;
    }

    const QByteArray body = reply->readAll();
    const QNetworkReply::NetworkError error = reply->error();
    const QString errorString = reply->errorString();
    reply->deleteLater();

    if (error != QNetworkReply::NoError) {
        fetch.ok = false;
        fetch.error = error == QNetworkReply::OperationCanceledError
                          ? tr("The request timed out.")
                          : errorString;
    } else {
        QString parseError;
        fetch.results = parseSourceResponse(fetch.source, body, fetch.locations, &parseError);
        fetch.ok = !fetch.results.isEmpty();
        fetch.error = parseError;
    }

    if (--m_pending > 0)
        return;
    finishFetches();
}

QList<SourceStatus> Backend::sourceStatuses() const {
    QList<SourceStatus> out;
    for (WeatherSource source : {WeatherSource::OpenMeteo, WeatherSource::Yr, WeatherSource::Fmi}) {
        SourceStatus status;
        status.source = source;
        bool seen = false;
        for (const auto &fetch : m_fetches) {
            if (fetch.source != source)
                continue;
            seen = true;
            if (!fetch.ok) {
                if (status.error.isEmpty())
                    status.error = fetch.error;
                continue;
            }
            for (const auto &result : fetch.results) {
                if (result.ok) {
                    status.ok = true;
                } else if (status.error.isEmpty()) {
                    status.error = result.error;
                }
            }
        }
        if (!seen)
            status.error = tr("Not requested.");
        out.append(status);
    }
    return out;
}

QList<LocationWeather> Backend::mergeByLocation() const {
    // perPlace[i] collects the providers that answered for location i.
    QList<QList<LocationWeather>> perPlace(m_requested.size());
    for (const auto &fetch : m_fetches) {
        if (!fetch.ok)
            continue;
        const int count = std::min(fetch.results.size(), fetch.indexes.size());
        for (int i = 0; i < count; ++i) {
            const int place = fetch.indexes.at(i);
            if (place >= 0 && place < perPlace.size() && fetch.results.at(i).ok)
                perPlace[place].append(fetch.results.at(i));
        }
    }

    QList<LocationWeather> out;
    for (int i = 0; i < m_requested.size(); ++i)
        out.append(mergePlace(m_requested.at(i), perPlace.at(i)));
    return out;
}

void Backend::finishFetches() {
    const QList<SourceStatus> statuses = sourceStatuses();
    const QList<LocationWeather> items = mergeByLocation();

    bool anyOk = false;
    QStringList errors;
    for (const auto &item : items) {
        if (item.ok)
            anyOk = true;
        else if (!item.error.isEmpty())
            errors << item.error;
    }

    if (!anyOk) {
        setNotice(QString());
        QString detail;
        for (const auto &status : statuses) {
            if (!status.ok && !status.error.isEmpty()) {
                detail = status.error;
                break;
            }
        }
        if (detail.isEmpty() && !errors.isEmpty())
            detail = errors.first();
        setError(tr("Could not reach any weather source: %1")
                     .arg(detail.isEmpty() ? tr("no answer") : detail));
        endRefresh(false);
        return;
    }

    // Do not publish a result for a location list the user changed mid-fetch.
    if (!sameLocationList(m_requested, loadLocations(m_configPath))) {
        endRefresh(true);
        return;
    }
    const QString latestUnit = readWindPreference(m_preferencesPath);
    if (latestUnit != m_windUnit) {
        m_windUnit = latestUnit;
        emit windUnitChanged();
    }
    const QJsonObject state = stateJson(items, aggregate(items), QDateTime::currentDateTimeUtc(), statuses, m_windUnit);
    QString writeError;
    const bool written = writeState(m_statePath, state, &writeError);

    m_data = state.toVariantMap();
    emit dataChanged();
    setError(written ? QString() : tr("Could not save the forecast: %1").arg(writeError));

    QStringList unavailable;
    for (const auto &status : statuses)
        if (!status.ok)
            unavailable << sourceName(status.source);
    setNotice(unavailable.isEmpty()
                  ? QString()
                  : tr("Partial forecast: %1 unavailable.").arg(unavailable.join(", ")));
    endRefresh(written);
}

void Backend::endRefresh(bool ok) {
    if (m_refreshLock->isLocked()) m_refreshLock->unlock();
    setBusy(false);
    updateStale();
    emit refreshFinished(ok);
    if (m_refreshAgain) {
        m_refreshAgain = false;
        QTimer::singleShot(0, this, &Backend::refresh);
    }
}

void Backend::toggleWindUnit() {
    m_windUnit = m_windUnit == QLatin1String("km/h") ? QStringLiteral("m/s") : QStringLiteral("km/h");
    QDir().mkpath(QFileInfo(m_preferencesPath).absolutePath());
    QSaveFile file(m_preferencesPath);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(QJsonObject{{"windUnit", m_windUnit}}).toJson(QJsonDocument::Indented));
        file.commit();
    }
    emit windUnitChanged();
    if (!m_data.isEmpty()) {
        // Never overwrite another process's fresh snapshot with the GUI's old cache.
        if (!m_busy && m_refreshLock->tryLock() == ForecastLock::Acquired) {
            reloadCache();
            const auto state = readForecastCache(m_statePath);
            if (!state.isEmpty()) {
                auto amended = state;
                amended.insert("windUnit", m_windUnit);
                writeState(m_statePath, amended);
            }
            m_refreshLock->unlock();
        }
        m_data.insert("windUnit", m_windUnit);
        emit dataChanged();
    }
}

void Backend::search(const QString &text) {
    const QString query = text.trimmed();
    if (m_searchReply) {
        // Drop the pointer *before* aborting: abort() can deliver finished()
        // synchronously, and the handler would otherwise read the cancellation
        // as a real failure and report "Search failed: Operation canceled".
        QNetworkReply *stale = m_searchReply;
        m_searchReply = nullptr;
        stale->abort();
    }
    if (query.length() < 2) {
        m_places.clear();
        emit placesChanged();
        return;
    }

    QUrl url("https://geocoding-api.open-meteo.com/v1/search");
    QUrlQuery params;
    params.addQueryItem("name", query);
    params.addQueryItem("count", "6");
    params.addQueryItem("language", "en");
    params.addQueryItem("format", "json");
    url.setQuery(params);

    QNetworkReply *reply = m_net.get(sourceRequest(url));
    m_searchReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        // A newer keystroke aborted this one; its result no longer applies.
        if (reply != m_searchReply)
            return;
        m_searchReply = nullptr;

        m_places.clear();
        if (reply->error() == QNetworkReply::NoError) {
            const QJsonArray results = QJsonDocument::fromJson(reply->readAll())
                                           .object().value("results").toArray();
            for (const auto &value : results) {
                const QJsonObject item = value.toObject();
                const QString name = item.value("name").toString();
                if (name.isEmpty())
                    continue;
                QStringList parts;
                for (const char *key : {"admin1", "country"}) {
                    const QString part = item.value(key).toString();
                    if (!part.isEmpty() && part != name)
                        parts.append(part);
                }
                m_places.append({name, item.value("latitude").toDouble(), item.value("longitude").toDouble(),
                                 false, parts.join(", ")});
            }
        } else if (reply->error() != QNetworkReply::OperationCanceledError) {
            setError(tr("Search failed: %1").arg(reply->errorString()));
        }
        emit placesChanged();
    });
}

int Backend::addPlace(int index) {
    if (index < 0 || index >= m_places.size())
        return -1;
    const Location place = m_places.at(index);
    m_places.clear();
    emit placesChanged();

    // Adding a place that is already in the list must not duplicate it: the
    // search sheet closes after a tap, and a user who sees no change taps the
    // same result again — three copies of one town is what that looks like.
    // The existing entry's index comes back so the caller can jump to it, which
    // is also the feedback that the tap did something.
    for (int i = 0; i < m_locations.size(); ++i) {
        if (samePlace(m_locations.at(i), place))
            return i;
    }

    m_locations.append(place);
    saveLocations(m_configPath, m_locations);
    emit locationsChanged();
    refresh();
    return m_locations.size() - 1;
}

void Backend::setHome(int index) {
    if (index < 0 || index >= m_locations.size())
        return;
    if (index == 0 && m_locations.at(0).home)
        return;
    // Home leads the list: it is the place the app opens on, and a list where
    // the marked entry sits somewhere in the middle reads as unsorted.
    Location chosen = m_locations.takeAt(index);
    for (auto &location : m_locations)
        location.home = false;
    chosen.home = true;
    m_locations.prepend(chosen);
    saveLocations(m_configPath, m_locations);
    emit locationsChanged();
    refresh();
}

void Backend::removeLocation(int index) {
    if (index < 0 || index >= m_locations.size())
        return;
    const bool wasHome = m_locations.at(index).home;
    m_locations.removeAt(index);
    // The home mark must never vanish: with no home place the topbar and the
    // widget silently fall back to whatever comes first, which reads as the app
    // having forgotten the choice. Promote the first survivor instead.
    if (wasHome && !m_locations.isEmpty())
        m_locations.first().home = true;
    saveLocations(m_configPath, m_locations);
    emit locationsChanged();
    refresh();
}

void Backend::setBusy(bool busy) {
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void Backend::setError(const QString &error) {
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}

void Backend::setNotice(const QString &notice) {
    if (m_notice == notice)
        return;
    m_notice = notice;
    emit noticeChanged();
}

QVariantMap Backend::cyclingForecast(int placeIndex, int durationHours, qint64 nowSeconds) const
{
    const QJsonObject state = QJsonObject::fromVariantMap(m_data);
    const QJsonArray places = state.value("locations").toArray();
    const QJsonValue stamp = state.value("updated");
    const double value = stamp.toDouble(-1);
    if (placeIndex < 0 || placeIndex >= places.size() || !places.at(placeIndex).isObject()
        || !stamp.isDouble() || !std::isfinite(value) || std::floor(value) != value
        || value < 946684800.0 || value > 4102444800.0) {
        return QVariantMap{{"status", QStringLiteral("noForecast")}, {"windows", QVariantList{}}};
    }
    return rankCyclingWindows(places.at(placeIndex).toObject(), static_cast<qint64>(value),
                              nowSeconds, durationHours).toVariantMap();
}
