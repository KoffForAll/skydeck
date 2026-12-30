// Translator follows Omarchy's language file; catalog and plural handling are
// patterned on Omarchy's own apps (Omacut, Monologue; MIT, DHH).
#include "translator.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QVariantMap>
#include <QStandardPaths>

namespace {

// Two-letter codes plus regional variants (pt-BR); anything else is ignored.
bool validCode(const QString &code) {
    static const QRegularExpression valid("^[a-z]{2,3}(-[A-Za-z]{2})?$");
    return valid.match(code).hasMatch();
}

} // namespace

Translator::Translator(const QString &languageFile, const QString &catalogDirectory, const QString &overrideFile,
                       QObject *parent)
    : QTranslator(parent),
      m_languageFile(languageFile.isEmpty() ? QDir::homePath() + "/.config/omarchy/language" : languageFile),
      m_catalogDirectory(catalogDirectory),
      m_overrideFile(overrideFile),
      m_systemLanguage(QLocale::system().bcp47Name()),
      m_explicitLanguageFile(!languageFile.isEmpty()) {
#ifdef Q_OS_ANDROID
    if (!m_explicitLanguageFile) m_languageFile.clear();
#endif
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Translator::reload);
    reload();
}

// One registry code on the first line; anything else, or no file, is English.
QString Translator::readLanguage(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return "en";
    const QString code = QString::fromUtf8(file.readLine(64)).trimmed();
    return validCode(code) ? code : "en";
}

// The app's own pick, or an empty string when it has never been set.
QString Translator::readOverride(const QString &path) {
    if (path.isEmpty())
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QString code = QString::fromUtf8(file.readLine(64)).trimmed();
    return code == QLatin1String("auto") || validCode(code) ? code : QString();
}

bool Translator::saveOverride(const QString &code) const {
    if (m_overrideFile.isEmpty()) return false;
    if (!QDir().mkpath(QFileInfo(m_overrideFile).absolutePath())) return false;
    QSaveFile file(m_overrideFile);
    if (!file.open(QIODevice::WriteOnly)) return false;
    const QByteArray value = code.toUtf8() + '\n';
    return file.write(value) == value.size() && file.commit();
}

QStringList Translator::catalogCodes() const {
    QStringList result{"en"};
    const QDir catalog(m_catalogDirectory);
    for (const QString &file : catalog.entryList({"*.json"}, QDir::Files, QDir::Name)) {
        const QString code = file.chopped(5);
        if (!validCode(code) || result.contains(code)) continue;
        QFile in(catalog.filePath(file));
        if (in.open(QIODevice::ReadOnly) && in.size() <= 1024*1024 &&
            !QJsonDocument::fromJson(in.readAll()).object().isEmpty())
            result << code;
    }
    return result;
}

QString Translator::resolvedLanguage(const QString &requested) const {
    const QStringList codes = catalogCodes();
    if (codes.contains(requested)) return requested;
    const QString base = requested.section('-', 0, 0).section('_', 0, 0);
    if (codes.contains(base)) return base;
    return "en";
}

QVariantList Translator::languages() const {
    QVariantList entries;
    entries.append(QVariantMap{{"code","auto"},{"name", QStringLiteral("System / Auto")}});
    for (const QString &code : catalogCodes()) {
        const QString name = code == "en" ? QStringLiteral("English") :
            QLocale(code).nativeLanguageName();
        entries.append(QVariantMap{{"code",code},{"name",name.isEmpty() ? code : name}});
    }
    return entries;
}

bool Translator::setLanguage(const QString &code) {
    if (code != "auto" && !catalogCodes().contains(code)) return false;
    if (!saveOverride(code)) return false;
    reload();
    return true;
}

QString Translator::text(const QString &source) const {
    const QByteArray utf8 = source.toUtf8();
    const QString translated = translate(nullptr, utf8.constData());
    return translated.isEmpty() ? source : translated;
}

// auto → fi → en → auto; reading Finnish news in Finnish is the useful default
// to try first, and auto returns to whatever the desktop says.
void Translator::cycleLanguage() {
    QString next = QStringLiteral("auto");
    if (m_overrideCode == QLatin1String("auto"))
        next = QStringLiteral("fi");
    else if (m_overrideCode == QLatin1String("fi"))
        next = QStringLiteral("en");
    setLanguage(next);
}

// CLDR cardinal plural categories for whole counts, for Omarchy's languages
// (the same rules as Omarchy's shell/Commons/Plural.js).
QString Translator::pluralCategory(const QString &language, long long count) {
    const long long n = count < 0 ? -count : count, n10 = n % 10, n100 = n % 100;
    const bool millions = n != 0 && n % 1000000 == 0;
    const bool teens = n100 >= 12 && n100 <= 14;
    const QString code = language;
    auto in = [&](std::initializer_list<const char *> codes) {
        for (const char *c : codes) if (code == QLatin1String(c)) return true;
        return false;
    };
    if (in({"ja", "ko", "zh-CN", "zh-TW", "th", "vi", "id", "ms"})) return "other";
    if (in({"hi", "bn", "fa", "si"})) return n <= 1 ? "one" : "other";
    if (in({"fr", "pt-BR"})) return n <= 1 ? "one" : millions ? "many" : "other";
    if (in({"ca", "es-MX", "it", "pt"})) return n == 1 ? "one" : millions ? "many" : "other";
    if (code == "fil") return (n10 == 4 || n10 == 6 || n10 == 9) ? "other" : "one";
    if (code == "is") return n10 == 1 && n100 != 11 ? "one" : "other";
    if (in({"cs", "sk"})) return n == 1 ? "one" : n >= 2 && n <= 4 ? "few" : "other";
    if (code == "pl") return n == 1 ? "one" : n10 >= 2 && n10 <= 4 && !teens ? "few" : "many";
    if (in({"ru", "uk"})) return n10 == 1 && n100 != 11 ? "one" : n10 >= 2 && n10 <= 4 && !teens ? "few" : "many";
    if (in({"hr", "sr"})) return n10 == 1 && n100 != 11 ? "one" : n10 >= 2 && n10 <= 4 && !teens ? "few" : "other";
    if (code == "sl") return n100 == 1 ? "one" : n100 == 2 ? "two" : n100 >= 3 && n100 <= 4 ? "few" : "other";
    if (code == "lt") return n100 >= 11 && n100 <= 19 ? "other" : n10 == 1 ? "one" : n10 >= 2 ? "few" : "other";
    if (code == "lv") return n10 == 0 || (n100 >= 11 && n100 <= 19) ? "zero" : n10 == 1 ? "one" : "other";
    if (code == "ro") return n == 1 ? "one" : n == 0 || (n100 >= 1 && n100 <= 19) ? "few" : "other";
    if (code == "ar") {
        if (n <= 2) return n == 0 ? "zero" : n == 1 ? "one" : "two";
        return n100 >= 3 && n100 <= 10 ? "few" : n100 >= 11 ? "many" : "other";
    }
    if (code == "he") return n == 1 ? "one" : n == 2 ? "two" : "other";
    if (code == "ga") return n == 1 ? "one" : n == 2 ? "two" : n >= 3 && n <= 6 ? "few" : n >= 7 && n <= 10 ? "many" : "other";
    return n == 1 ? "one" : "other";
}

// The locale Omarchy formats this language with, from its registry, so the
// app's numbers and dates match the desktop's (Arabic there uses Western
// digits); without Omarchy, Qt's own locale for the code.
QLocale Translator::formatLocale(const QString &language) {
    QFile registry(qEnvironmentVariable("OMARCHY_PATH") + "/default/i18n/locales.json");
    if (registry.open(QIODevice::ReadOnly)) {
        const QString name = QJsonDocument::fromJson(registry.readAll()).object()
                                 .value(language).toObject().value("formatLocale").toString();
        if (!name.isEmpty())
            return QLocale(name);
    }
    return QLocale(language);
}

QString Translator::translate(const char *, const char *sourceText, const char *, int n) const {
    // A null string tells Qt there is no translation, so it shows the English.
    const QJsonValue value = m_strings.value(QString::fromUtf8(sourceText));
    if (value.isString())
        return value.toString() == QString::fromUtf8(sourceText) ? QString() : value.toString();
    if (value.isObject()) {
        const QJsonObject forms = value.toObject();
        const QString form = forms.value(n < 0 ? "other" : pluralCategory(m_language, n)).toString();
        return form.isEmpty() ? forms.value("other").toString() : form;
    }
    return {};
}

void Translator::reload() {
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);

    // omarchy-language replaces the file, which drops it from the watch, and a
    // first pick creates it; watch its directory too and re-arm every time.
    const QString languageDirectory = QFileInfo(m_languageFile).absolutePath();
    if (!m_languageFile.isEmpty() && QFileInfo::exists(languageDirectory))
        m_watcher.addPath(languageDirectory);
    if (QFileInfo::exists(m_languageFile))
        m_watcher.addPath(m_languageFile);
    if (!m_overrideFile.isEmpty()) {
        const QString overrideDirectory = QFileInfo(m_overrideFile).absolutePath();
        if (QFileInfo::exists(overrideDirectory))
            m_watcher.addPath(overrideDirectory);
        if (QFileInfo::exists(m_overrideFile))
            m_watcher.addPath(m_overrideFile);
    }

    // The app's own pick wins over the desktop language, and "auto" (or no
    // file at all) hands control back to Omarchy.
    QString overrideCode = readOverride(m_overrideFile);
    if (overrideCode != "auto" && !catalogCodes().contains(overrideCode))
        overrideCode = "auto";
    const QString automatic = m_explicitLanguageFile || QFileInfo::exists(m_languageFile)
        ? readLanguage(m_languageFile) : m_systemLanguage;
    const QString language = resolvedLanguage(overrideCode.isEmpty() || overrideCode == "auto" ? automatic : overrideCode);
    const QString shownOverride = overrideCode.isEmpty() ? QStringLiteral("auto") : overrideCode;

    // Catalogs are compiled in, so only a different language needs a reload.
    if (language == m_language && shownOverride == m_overrideCode)
        return;

    // English first (it carries the plural forms of counted strings), then
    // the base language and the regional file over it (pt, then pt-BR), so a
    // missing string falls back toward English one step at a time.
    QHash<QString, QJsonValue> strings;
    QStringList codes{"en", language.section('-', 0, 0), language};
    codes.removeDuplicates();
    for (const auto &code : codes) {
        QFile catalog(m_catalogDirectory + "/" + code + ".json");
        if (!catalog.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject object = QJsonDocument::fromJson(catalog.readAll()).object();
        for (auto it = object.begin(); it != object.end(); ++it)
            if ((it.value().isString() && !it.value().toString().isEmpty()) || it.value().isObject())
                strings.insert(it.key(), it.value());
    }

    m_language = language;
    m_overrideCode = shownOverride;
    m_strings = strings;
    // Dates, numbers, and Qt's own day and month names follow the language
    // too, and right-to-left languages mirror the window.
    const QLocale locale = formatLocale(language);
    QLocale::setDefault(locale);
    QGuiApplication::setLayoutDirection(locale.textDirection());
    emit changed();
}
