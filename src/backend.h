#pragma once

#include <QJsonObject>
#include <QList>
#include <memory>
#include <QNetworkAccessManager>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

#include "weather.h"
#include "refreshpolicy.h"

class QNetworkReply;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList locations READ locations NOTIFY locationsChanged)
    Q_PROPERTY(QVariantList places READ places NOTIFY placesChanged)
    Q_PROPERTY(QVariantMap data READ data NOTIFY dataChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool stale READ stale NOTIFY staleChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
    Q_PROPERTY(QString windUnit READ windUnit NOTIFY windUnitChanged)

public:
    explicit Backend(const QString &configPath = {}, const QString &statePath = {}, QObject *parent = nullptr);

    QVariantList locations() const;
    QVariantList places() const;
    QVariantMap data() const { return m_data; }
    bool busy() const { return m_busy; }
    bool stale() const { return m_stale; }
    QString configPath() const { return m_configPath; }
    QString preferencesPath() const { return m_preferencesPath; }
    QString error() const { return m_error; }
    QString notice() const { return m_notice; }
    QString windUnit() const { return m_windUnit; }

    Q_INVOKABLE void primaryAction();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void refreshIfStale();
    void reloadCache();
    Q_INVOKABLE void search(const QString &text);
    Q_INVOKABLE int addPlace(int index);
    Q_INVOKABLE void removeLocation(int index);
    Q_INVOKABLE void setHome(int index);
    Q_INVOKABLE void toggleWindUnit();
    Q_INVOKABLE QVariantMap cyclingForecast(int placeIndex, int durationHours, qint64 nowSeconds) const;

signals:
    void locationsChanged();
    void placesChanged();
    void dataChanged();
    void busyChanged();
    void staleChanged();
    void errorChanged();
    void noticeChanged();
    void windUnitChanged();
    void refreshFinished(bool ok);

private:
    struct Fetch {
        WeatherSource source = WeatherSource::OpenMeteo;
        QUrl url;
        QList<Location> locations;
        QList<int> indexes;
        QNetworkReply *reply = nullptr;
        bool ok = false;
        QString error;
        QList<LocationWeather> results;
    };

    void startRefresh(bool staleOnly);
    void updateStale();
    void endRefresh(bool ok);
    void fetchFinished(int index, QNetworkReply *reply);
    void finishFetches();
    QList<SourceStatus> sourceStatuses() const;
    QList<LocationWeather> mergeByLocation() const;
    void setBusy(bool busy);
    void setError(const QString &error);
    void setNotice(const QString &notice);

    QString m_configPath;
    QString m_statePath;
    QString m_preferencesPath;
    QList<Location> m_locations;
    QList<Location> m_requested;
    QList<Location> m_places;
    QVariantMap m_data;
    QNetworkAccessManager m_net;
    QNetworkReply *m_searchReply = nullptr;
    QVector<Fetch> m_fetches;
    int m_pending = 0;
    int m_generation = 0;
    bool m_busy = false;
    bool m_stale = true;
    bool m_refreshAgain = false;
    qint64 m_lastAttempt = 0;
    std::unique_ptr<ForecastLock> m_refreshLock;
    QString m_error;
    QString m_notice;
    QString m_windUnit = QStringLiteral("km/h");
};
