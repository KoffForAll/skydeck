// skydeck — weather for several places at once, with hourly and 7-day detail.

#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTextStream>
#include <QUrl>
#include <cstring>

#include "backend.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    // `skydeck --refresh` fetches and saves the shared state without a window;
    // the topbar plugin reads that file, and a systemd timer runs this mode.
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--refresh") == 0) {
            QCoreApplication app(argc, argv);
            app.setApplicationName("skydeck");
            Backend backend;
            QObject::connect(&backend, &Backend::refreshFinished, &app, [&backend](bool ok) {
                if (!ok)
                    QTextStream(stderr) << backend.error() << Qt::endl;
                QCoreApplication::exit(ok ? 0 : 1);
            });
            backend.refresh();
            return app.exec();
        }
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("skydeck");
    app.setApplicationVersion("0.1.0");

    // Matches the window to skydeck.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon.
    app.setDesktopFileName("skydeck");
    app.setWindowIcon(QIcon::fromTheme("skydeck"));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    backend.refresh();
    return app.exec();
}
