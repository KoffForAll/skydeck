#ifndef CYCLING_H
#define CYCLING_H

#include <QJsonObject>
#include <QtGlobal>

QJsonObject rankCyclingWindows(const QJsonObject &place, qint64 updatedSeconds,
                               qint64 nowSeconds, int durationHours);

#endif
