// skydeck — weather for several places at once, with hourly and 7-day detail.

#include <QCoreApplication>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QDir>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <cstring>

#ifdef Q_OS_ANDROID
#include <QJniObject>
#endif

#include "backend.h"
#include "theme.h"
#include "translator.h"

namespace {

#ifdef Q_OS_ANDROID
// Android gives the app one private directory and nothing else. QStandardPaths
// maps to it too, but the home widget is plain Java and has to open the exact
// same file, so the path is resolved here and handed to Backend explicitly.
QString androidFilesDir() {
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid())
        return {};
    QJniObject files = context.callObjectMethod("getFilesDir", "()Ljava/io/File;");
    if (!files.isValid())
        return {};
    QJniObject path = files.callObjectMethod("getAbsolutePath", "()Ljava/lang/String;");
    return path.isValid() ? path.toString() : QString();
}

// The 4x4 widget is a RemoteViews layout, so it cannot share the QML view.
// It re-reads state.json on every update; this just tells it that the file
// changed.
void scheduleWidgetRefresh(const QString &configPath, const QString &preferencesPath) {
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid()) return;
    const QJniObject config = QJniObject::fromString(configPath);
    const QJniObject preferences = QJniObject::fromString(preferencesPath);
    QJniObject::callStaticMethod<void>("org/omarchy/skydeck/SkydeckRefreshJob", "configure",
        "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)V",
        context.object<jobject>(), config.object<jstring>(), preferences.object<jstring>());
}

void refreshWidgets() {
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid())
        return;
    QJniObject::callStaticMethod<void>("org/omarchy/skydeck/SkydeckWidget",
                                       "refresh",
                                       "(Landroid/content/Context;)V",
                                       context.object<jobject>());
}
#endif

// A phone gets the stacked layout; a desktop window keeps the wide one.
// SKYDECK_MOBILE=1 shows the phone UI on the desktop for a quick look.
bool wantsMobileLayout() {
#ifdef Q_OS_ANDROID
    return true;
#else
    return qEnvironmentVariableIntValue("SKYDECK_MOBILE") == 1;
#endif
}

}  // namespace

int main(int argc, char *argv[]) {
    // `skydeck --refresh` fetches and saves the shared state without a window;
    // the topbar plugin reads that file, and a systemd timer runs this mode.
    for (int i = 1; i < argc; ++i) {
        const bool staleOnly = std::strcmp(argv[i], "--refresh-if-stale") == 0;
        if (staleOnly || std::strcmp(argv[i], "--refresh") == 0) {
            QCoreApplication app(argc, argv);
            app.setApplicationName("skydeck");
            Backend backend;
            QObject::connect(&backend, &Backend::refreshFinished, &app, [&backend](bool ok) {
                if (!ok)
                    QTextStream(stderr) << backend.error() << Qt::endl;
                QCoreApplication::exit(ok ? 0 : 1);
            });
            // Skip and early-failure paths also complete synchronously. Start
            // after exec() enters the event loop so exit() is never lost.
            QTimer::singleShot(0, &backend, [&backend, staleOnly] {
                if (staleOnly) backend.refreshIfStale();
                else backend.refresh();
            });
            return app.exec();
        }
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("skydeck");
    app.setApplicationVersion("0.4.1");

    // Matches the window to skydeck.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon.
    app.setDesktopFileName("skydeck");
    app.setWindowIcon(QIcon::fromTheme("skydeck"));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    const QString overridePath =
#ifdef Q_OS_ANDROID
        (androidFilesDir().isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) : androidFilesDir()) + "/skydeck/language";
#else
        QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/skydeck/language";
#endif
    Translator translator({}, QStringLiteral(":/i18n"), overridePath);
    app.installTranslator(&translator);

    Theme theme;

#ifdef Q_OS_ANDROID
    const QString filesDir = androidFilesDir();
    Backend backend({}, filesDir.isEmpty() ? QString() : filesDir + "/skydeck/state.json");
#else
    Backend backend;
#endif

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl(wantsMobileLayout() ? "qrc:/MobileMain.qml" : "qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

#ifdef Q_OS_ANDROID
    // The widget shows whatever the last refresh wrote, so it has to hear
    // about a finished one — including the refresh started here.
    QObject::connect(&backend, &Backend::dataChanged, &app, [] { refreshWidgets(); });
    QObject::connect(&translator, &Translator::changed, &app, [] { refreshWidgets(); });
    scheduleWidgetRefresh(backend.configPath(), backend.preferencesPath());
    refreshWidgets();
#endif

    // Both layouts receive the same automatic refresh logic. Checking age and
    // adopting the shared cache costs little; networking only starts if stale.
    // On Android stop polling when inactive; JobScheduler owns widget refreshes.
    QTimer autoRefresh;
    autoRefresh.setInterval(30000);
    autoRefresh.setTimerType(Qt::VeryCoarseTimer);
    auto tick = [&backend] { backend.refreshIfStale(); };
    QObject::connect(&autoRefresh, &QTimer::timeout, &app, tick);
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &app,
        [&autoRefresh, tick](Qt::ApplicationState state) {
#ifdef Q_OS_ANDROID
            if (state != Qt::ApplicationActive) { autoRefresh.stop(); return; }
            autoRefresh.start();
#endif
            if (state == Qt::ApplicationActive) tick();
        });
#ifdef Q_OS_ANDROID
    if (app.applicationState() == Qt::ApplicationActive) autoRefresh.start();
#else
    autoRefresh.start();
#endif
    QTimer::singleShot(0, &app, tick);
    return app.exec();
}
