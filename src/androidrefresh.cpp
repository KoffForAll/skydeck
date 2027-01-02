// Android background widget work runs in its own JobService process. JNI only
// bridges the Java HTTPS transport; requests, provider parsers, combination and
// cache format are the exact same weather.cpp implementation as the Qt GUI.
#include "weather.h"
#include "refreshpolicy.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QList>
#include <QUrl>
#include <jni.h>

namespace {
QString stringFromJava(JNIEnv *env, jstring text) {
    if (!text) return {};
    const jchar *chars = env->GetStringChars(text, nullptr);
    if (!chars) return {};
    const QString result = QString::fromUtf16(reinterpret_cast<const char16_t *>(chars), env->GetStringLength(text));
    env->ReleaseStringChars(text, chars);
    return result;
}
}

extern "C" JNIEXPORT jint JNICALL
Java_org_omarchy_skydeck_SkydeckRefreshJob_refreshNative(JNIEnv *env, jclass,
    jstring config, jstring preferences, jstring state, jobject downloader) {
    // 0: saved/fresh/another refresher busy; 1: retry on network or I/O failure.
    const QString configPath = stringFromJava(env, config);
    const QString prefPath = stringFromJava(env, preferences);
    const QString statePath = stringFromJava(env, state);
    if (configPath.isEmpty() || prefPath.isEmpty() || statePath.isEmpty() || !downloader) return 1;
    const auto locations = loadLocations(configPath);
    if (locations.isEmpty()) return 0;
    if (isForecastFresh(readForecastCache(statePath), locations, QDateTime::currentSecsSinceEpoch())) return 0;
    if (!QDir().mkpath(QFileInfo(statePath).absolutePath())) return 1;
    ForecastLock lock(statePath + ".refresh.lock");
    const auto acquired = lock.tryLock();
    if (acquired != ForecastLock::Acquired) return acquired == ForecastLock::Busy ? 0 : 1;
    if (isForecastFresh(readForecastCache(statePath), locations, QDateTime::currentSecsSinceEpoch())) return 0;

    const auto requests = sourceRequests(locations);
    const jclass stringClass = env->FindClass("java/lang/String");
    const jclass downloaderClass = env->GetObjectClass(downloader);
    if (!stringClass || !downloaderClass || env->ExceptionCheck()) return 1;
    const jmethodID downloadMethod = env->GetMethodID(downloaderClass, "download", "([Ljava/lang/String;)[[B");
    const jmethodID cancelledMethod = env->GetMethodID(downloaderClass, "isCancelled", "()Z");
    if (!downloadMethod || !cancelledMethod || env->ExceptionCheck()) return 1;
    auto urls = env->NewObjectArray(static_cast<jsize>(requests.size()), stringClass, nullptr);
    if (!urls || env->ExceptionCheck()) return 1;
    for (int i = 0; i < requests.size(); ++i) {
        const QByteArray url = requests.at(i).url.toEncoded();
        const jstring text = env->NewStringUTF(url.constData());
        if (!text || env->ExceptionCheck()) return 1;
        env->SetObjectArrayElement(urls, i, text);
        env->DeleteLocalRef(text);
        if (env->ExceptionCheck()) return 1;
    }
    auto response = static_cast<jobjectArray>(env->CallObjectMethod(downloader, downloadMethod, urls));
    if (env->ExceptionCheck() || !response || env->GetArrayLength(response) != requests.size()) return 1;
    if (env->CallBooleanMethod(downloader, cancelledMethod) || env->ExceptionCheck()) return 1;

    QList<QList<LocationWeather>> perPlace(locations.size());
    QList<SourceStatus> statuses;
    for (const auto source : {WeatherSource::OpenMeteo, WeatherSource::Yr, WeatherSource::Fmi})
        statuses.append({source, false, {}});
    for (int i = 0; i < requests.size(); ++i) {
        const auto &request = requests.at(i);
        SourceStatus *status = nullptr;
        for (auto &candidate : statuses)
            if (candidate.source == request.source) { status = &candidate; break; }
        if (!status) continue;
        auto bytes = static_cast<jbyteArray>(env->GetObjectArrayElement(response, i));
        if (env->ExceptionCheck()) return 1;
        if (!bytes) {
            if (status->error.isEmpty()) status->error = QStringLiteral("No answer");
            continue;
        }
        const jsize length = env->GetArrayLength(bytes);
        QByteArray payload(length, '\0');
        env->GetByteArrayRegion(bytes, 0, length, reinterpret_cast<jbyte *>(payload.data()));
        env->DeleteLocalRef(bytes);
        if (env->ExceptionCheck()) return 1;
        QList<Location> requested;
        for (const int index : request.indexes) requested.append(locations.at(index));
        QString parseError;
        const auto parsed = parseSourceResponse(request.source, payload, requested, &parseError);
        if (parsed.isEmpty() && status->error.isEmpty()) status->error = parseError;
        for (int j = 0; j < qMin(parsed.size(), request.indexes.size()); ++j) {
            if (parsed.at(j).ok) {
                status->ok = true;
                perPlace[request.indexes.at(j)].append(parsed.at(j));
            } else if (status->error.isEmpty()) status->error = parsed.at(j).error;
        }
    }
    QList<LocationWeather> items;
    bool anyOk = false;
    for (int i = 0; i < locations.size(); ++i) {
        auto item = mergePlace(locations.at(i), perPlace.at(i));
        anyOk = anyOk || item.ok;
        items.append(item);
    }
    if (!anyOk) return 1; // keep the last good forecast and its timestamp
    if (env->CallBooleanMethod(downloader, cancelledMethod) || env->ExceptionCheck()) return 1;
    // User changed the list while this worker fetched: never save that old list.
    if (!sameLocationList(locations, loadLocations(configPath))) return 1;
    const auto now = QDateTime::currentDateTimeUtc();
    return writeState(statePath, stateJson(items, aggregate(items, now), now, statuses,
                                          readWindPreference(prefPath))) ? 0 : 1;
}
