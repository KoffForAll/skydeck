#pragma once

#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

#include "weather.h"

class QNetworkReply;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList locations READ locations NOTIFY locationsChanged)
    Q_PROPERTY(QVariantList places READ places NOTIFY placesChanged)
    Q_PROPERTY(QVariantMap data READ data NOTIFY dataChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit Backend(const QString &configPath = {}, const QString &statePath = {}, QObject *parent = nullptr);

    QVariantList locations() const;
    QVariantList places() const;
    QVariantMap data() const { return m_data; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }

    Q_INVOKABLE void primaryAction();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void search(const QString &text);
    Q_INVOKABLE void addPlace(int index);
    Q_INVOKABLE void removeLocation(int index);
    Q_INVOKABLE void setHome(int index);

signals:
    void locationsChanged();
    void placesChanged();
    void dataChanged();
    void busyChanged();
    void errorChanged();
    void refreshFinished(bool ok);

private:
    void finishRefresh(QNetworkReply *reply, const QList<Location> &requested);
    void setBusy(bool busy);
    void setError(const QString &error);

    QString m_configPath;
    QString m_statePath;
    QList<Location> m_locations;
    QList<Location> m_places;
    QVariantMap m_data;
    QNetworkAccessManager m_net;
    QNetworkReply *m_searchReply = nullptr;
    bool m_busy = false;
    QString m_error;
};
