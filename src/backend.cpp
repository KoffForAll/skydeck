#include "backend.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>

namespace {

const char kUserAgent[] = "Skydeck/0.1.0";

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

QNetworkRequest jsonRequest(const QUrl &url) {
    QNetworkRequest request(url);
    // Open-Meteo refuses the default curl-style agent, so identify the app.
    request.setRawHeader("User-Agent", kUserAgent);
    return request;
}

}  // namespace

Backend::Backend(const QString &configPath, const QString &statePath, QObject *parent)
    : QObject(parent),
      m_configPath(configPath.isEmpty() ? QDir::homePath() + "/.config/skydeck/locations.json" : configPath),
      m_statePath(statePath.isEmpty() ? QDir::homePath() + "/.local/state/skydeck/state.json" : statePath),
      m_locations(loadLocations(m_configPath)) {
    // Show the last good forecast straight away; the refresh replaces it.
    QFile file(m_statePath);
    if (file.open(QIODevice::ReadOnly))
        m_data = QJsonDocument::fromJson(file.readAll()).object().toVariantMap();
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

void Backend::refresh() {
    if (m_busy)
        return;
    if (m_locations.isEmpty()) {
        setError(tr("Add a location first."));
        emit refreshFinished(false);
        return;
    }

    setBusy(true);
    const QList<Location> requested = m_locations;
    QNetworkReply *reply = m_net.get(jsonRequest(forecastRequestUrl(requested)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, requested] {
        finishRefresh(reply, requested);
    });
}

void Backend::finishRefresh(QNetworkReply *reply, const QList<Location> &requested) {
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        setBusy(false);
        setError(tr("Could not reach Open-Meteo: %1").arg(reply->errorString()));
        emit refreshFinished(false);
        return;
    }

    QString parseError;
    const auto items = parseForecast(reply->readAll(), requested, &parseError);
    if (items.isEmpty()) {
        setBusy(false);
        setError(parseError);
        emit refreshFinished(false);
        return;
    }

    const QJsonObject state = stateJson(items, aggregate(items), QDateTime::currentDateTimeUtc());
    QString writeError;
    const bool written = writeState(m_statePath, state, &writeError);

    m_data = state.toVariantMap();
    emit dataChanged();
    setBusy(false);
    setError(written ? QString() : tr("Could not save the forecast: %1").arg(writeError));
    emit refreshFinished(true);
}

void Backend::search(const QString &text) {
    const QString query = text.trimmed();
    if (m_searchReply) {
        m_searchReply->abort();
        m_searchReply = nullptr;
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

    QNetworkReply *reply = m_net.get(jsonRequest(url));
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
        } else {
            setError(tr("Search failed: %1").arg(reply->errorString()));
        }
        emit placesChanged();
    });
}

void Backend::addPlace(int index) {
    if (index < 0 || index >= m_places.size())
        return;
    const Location place = m_places.at(index);
    m_locations.append(place);
    m_places.clear();
    saveLocations(m_configPath, m_locations);
    emit locationsChanged();
    emit placesChanged();
    refresh();
}

void Backend::setHome(int index) {
    if (index < 0 || index >= m_locations.size())
        return;
    for (auto &location : m_locations)
        location.home = false;
    m_locations[index].home = true;
    saveLocations(m_configPath, m_locations);
    emit locationsChanged();
    refresh();
}

void Backend::removeLocation(int index) {
    if (index < 0 || index >= m_locations.size())
        return;
    m_locations.removeAt(index);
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
