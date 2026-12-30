// OmaNews — follows the language picked under Omarchy's Setup > Language,
// with a per-app override the reader can cycle from the keyboard.

#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonValue>
#include <QLocale>
#include <QTimer>
#include <QTranslator>
#include <QStringList>
#include <QVariantList>

// Follows the language picked under Omarchy's Setup > Language. Catalogs are
// flat JSON objects from English source text to translation, one per Omarchy
// language code (i18n/fi.json, i18n/sv.json), so QML keeps plain
// qsTr("Save") and C++ keeps tr("Save"). A counted string,
// qsTr("%n clips", "", count), maps to an object of plural forms keyed by
// CLDR category ({"one": "%n min", "other": "%n min"}).
//
// Reading news in another language is a per-app choice, so this translator
// also honours a small override file (state dir /language) holding "auto",
// "fi" or "en"; cycleLanguage() walks that list and persists the pick.
class Translator : public QTranslator {
    Q_OBJECT
    Q_PROPERTY(QString language READ language NOTIFY changed)
    Q_PROPERTY(QString overrideCode READ overrideCode NOTIFY changed)
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)

public:
    explicit Translator(const QString &languageFile = {}, const QString &catalogDirectory = ":/i18n",
                        const QString &overrideFile = {}, QObject *parent = nullptr);

    QString language() const { return m_language; }
    QString overrideCode() const { return m_overrideCode; }
    QVariantList languages() const;
    Q_INVOKABLE bool setLanguage(const QString &code);
    Q_INVOKABLE QString text(const QString &source) const;
    QString resolvedLanguage(const QString &requested) const;
    bool isEmpty() const override { return m_strings.isEmpty(); }
    QString translate(const char *context, const char *sourceText, const char *disambiguation = nullptr,
                      int n = -1) const override;

    static QString readLanguage(const QString &path);
    static QString readOverride(const QString &path);
    static QString pluralCategory(const QString &language, long long count);
    static QLocale formatLocale(const QString &language);

    Q_INVOKABLE void cycleLanguage();

signals:
    void changed();

private:
    void reload();
    bool saveOverride(const QString &code) const;
    QStringList catalogCodes() const;

    QString m_languageFile;
    QString m_catalogDirectory;
    QString m_overrideFile;
    QString m_systemLanguage;
    bool m_explicitLanguageFile = false;
    QString m_language;
    QString m_overrideCode = QStringLiteral("auto");
    QHash<QString, QJsonValue> m_strings;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
};
