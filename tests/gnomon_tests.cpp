#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QProcess>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "store.h"
#include "tracker.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

// Local wall-clock milliseconds on a fixed day, so tests never depend on now.
qint64 atMs(const QDate &date, int hour, int minute, int second = 0) {
    return QDateTime(date, QTime(hour, minute, second)).toMSecsSinceEpoch();
}

QString fakeScript(const QString &path, const QByteArray &body) {
    write(path, "#!/bin/bash\n" + body + "\n");
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return path;
}

int tableLines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

} // namespace

class GnomonTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void spansSplitAtMidnightAndSummarize() {
        QTemporaryDir dir;
        const QDate day1(2026, 12, 22), day2(2026, 12, 23);
        QVERIFY(gnomon::appendSpan(dir.path(), "foot", atMs(day1, 23, 50), atMs(day2, 0, 10)));
        QVERIFY(QFileInfo::exists(gnomon::dayFile(dir.path(), day1)));
        QVERIFY(QFileInfo::exists(gnomon::dayFile(dir.path(), day2)));
        QCOMPARE(tableLines(gnomon::dayFile(dir.path(), day1)), 1);
        QCOMPARE(tableLines(gnomon::dayFile(dir.path(), day2)), 1);

        const gnomon::Summary summary = gnomon::buildSummary(dir.path(), day2, atMs(day2, 12, 0));
        QCOMPARE(summary.todaySeconds, 600);
        QCOMPARE(summary.week.at(5).seconds, 600);
        QCOMPARE(summary.week.at(6).seconds, 600);
        QCOMPARE(summary.apps.size(), 1);
        QCOMPARE(summary.apps.first().id, QString("foot"));
        QCOMPARE(summary.apps.first().seconds, 600);
    }

    void summaryAggregatesAppsAndInsights() {
        QTemporaryDir dir;
        const QDate today(2026, 12, 23);
        QVERIFY(gnomon::appendSpan(dir.path(), "foot", atMs(today, 9, 0), atMs(today, 9, 10)));
        QVERIFY(gnomon::appendSpan(dir.path(), "brave-browser", atMs(today, 9, 10), atMs(today, 9, 20)));
        QVERIFY(gnomon::appendSpan(dir.path(), "foot", atMs(today, 9, 20), atMs(today, 9, 35)));
        QVERIFY(gnomon::appendSpan(dir.path(), "slack", atMs(today, 11, 0), atMs(today, 11, 5)));
        const gnomon::Summary summary = gnomon::buildSummary(dir.path(), today, atMs(today, 12, 0));
        QCOMPARE(summary.todaySeconds, 2400);
        QCOMPARE(summary.apps.size(), 3);
        QCOMPARE(summary.apps.at(0).id, QString("foot"));
        QCOMPARE(summary.apps.at(0).seconds, 1500);
        QCOMPARE(summary.apps.at(0).category, QString("Code"));
        QCOMPARE(summary.apps.at(1).id, QString("brave-browser"));
        QCOMPARE(summary.apps.at(1).category, QString("Web"));
        QCOMPARE(summary.categories.size(), 3);
        QCOMPARE(summary.categories.at(0).key, QString("Code"));
        QCOMPARE(summary.categories.at(0).seconds, 1500);
        QCOMPARE(summary.peakHour, 9);
        QCOMPARE(summary.longestSessionSec, 900);
        QCOMPARE(summary.switches, 3);
        QCOMPARE(summary.week.at(6).seconds, 2400);
        QCOMPARE(summary.week.at(5).seconds, 0);
        QCOMPARE(summary.hourlySeconds.size(), 24);
        QCOMPARE(summary.hourlySeconds.at(9), 2100);
        QCOMPARE(summary.trackerOnline, false);
        QVERIFY(!summary.liveActive);
    }

    void appClassificationAndNames() {
        QCOMPARE(gnomon::categoryForApp("brave-web.whatsapp.com__-Default"), QString("Comms"));
        QCOMPARE(gnomon::appDisplayName("brave-web.whatsapp.com__-Default"), QString("WhatsApp"));
        QCOMPARE(gnomon::categoryForApp("org.mozilla.Thunderbird"), QString("Comms"));
        QCOMPARE(gnomon::appDisplayName("org.mozilla.Thunderbird"), QString("Thunderbird"));
        QCOMPARE(gnomon::categoryForApp("foot"), QString("Code"));
        QCOMPARE(gnomon::appDisplayName("foot"), QString("Foot"));
        QCOMPARE(gnomon::categoryForApp("brave-browser"), QString("Web"));
        QCOMPARE(gnomon::categoryForApp("granola"), QString("Work"));
        QCOMPARE(gnomon::categoryForApp("obsidian"), QString("Work"));
        QCOMPARE(gnomon::categoryForApp("mystery-app"), QString("Other"));
        QCOMPARE(gnomon::appDisplayName("mystery-app"), QString("Mystery app"));
        QCOMPARE(gnomon::cleanAppId("  ~  "), QString());
        QVERIFY(gnomon::appColorIndex("foot") >= 0 && gnomon::appColorIndex("foot") < 8);
    }

    void liveHeartbeatFeedsAndExpires() {
        QTemporaryDir dir;
        const qint64 now = atMs(QDate(2026, 12, 23), 15, 0);
        gnomon::LiveState live;
        live.active = true;
        live.idle = false;
        live.app = "foot";
        live.startMs = now - 120000;
        live.updatedMs = now;
        QVERIFY(gnomon::writeLiveState(dir.path(), live));

        const QDate today = QDateTime::fromMSecsSinceEpoch(now).date();
        const gnomon::Summary fresh = gnomon::buildSummary(dir.path(), today, now);
        QVERIFY(fresh.trackerOnline);
        QVERIFY(fresh.liveActive);
        QCOMPARE(fresh.liveApp, QString("foot"));
        QCOMPARE(fresh.todaySeconds, 120);
        QCOMPARE(fresh.apps.size(), 1);
        QVERIFY(fresh.liveElapsedSec >= 119 && fresh.liveElapsedSec <= 121);

        const gnomon::Summary stale = gnomon::buildSummary(dir.path(), today, now + 20000);
        QVERIFY(!stale.trackerOnline);
        QVERIFY(!stale.liveActive);
        QCOMPARE(stale.todaySeconds, 0);
        QCOMPARE(stale.totalAppCount, 0);
    }

    void trackerFollowsFocusIdleAndShutdown() {
        QTemporaryDir dir;
        const QString stateDir = dir.path() + "/state";
        const QString response = dir.path() + "/window.json";
        const QString idleFile = dir.path() + "/idle.json";
        QVERIFY(write(response, "{\"class\":\"foot\"}"));
        QVERIFY(write(idleFile, "{\"idle\":false}"));
        const QString hyprctl = fakeScript(dir.path() + "/hyprctl", "cat '" + response.toUtf8() + "'");
        const QString idleCommand = fakeScript(dir.path() + "/idle-status", "cat '" + idleFile.toUtf8() + "'");

        QLocalServer events;
        QVERIFY(events.listen(dir.path() + "/events.sock"));
        TrackerOptions options;
        options.stateDir = stateDir;
        options.eventsSocket = events.fullServerName();
        options.browserSocket = dir.path() + "/browser.sock";
        options.hyprctl = hyprctl;
        options.idleCommand = idleCommand;
        options.liveFlushMs = 60;
        options.idlePollMs = 50;
        options.reconcile = false;
        Tracker tracker(options);
        tracker.start();
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QLocalSocket *socket = events.nextPendingConnection();
        QVERIFY(socket);

        QTRY_COMPARE_WITH_TIMEOUT(tracker.currentApp(), QString("foot"), 3000);
        bool ok = false;
        gnomon::LiveState live = gnomon::readLiveState(stateDir, &ok);
        QVERIFY(ok);
        QVERIFY(live.active);
        QCOMPARE(live.app, QString("foot"));
        QTest::qWait(1100);

        socket->write("activewindow>>brave-browser,YouTube - Brave\n");
        socket->flush();
        QTRY_COMPARE_WITH_TIMEOUT(tracker.currentApp(), QString("brave-browser"), 3000);
        QTest::qWait(1100);
        QCOMPARE(tableLines(gnomon::dayFile(stateDir, QDate::currentDate())), 1);

        QVERIFY(write(idleFile, "{\"idle\":true}"));
        QTRY_VERIFY_WITH_TIMEOUT(tracker.idle(), 3000);
        live = gnomon::readLiveState(stateDir, &ok);
        QVERIFY(ok);
        QVERIFY(live.idle);
        QVERIFY(!live.active);
        QCOMPARE(tracker.currentApp(), QString());
        QTest::qWait(200);
        QCOMPARE(tableLines(gnomon::dayFile(stateDir, QDate::currentDate())), 2);

        // Coming back asks Hyprland which window holds focus now.
        QVERIFY(write(response, "{\"class\":\"slack\"}"));
        QVERIFY(write(idleFile, "{\"idle\":false}"));
        QTRY_VERIFY_WITH_TIMEOUT(!tracker.idle(), 3000);
        QTRY_COMPARE_WITH_TIMEOUT(tracker.currentApp(), QString("slack"), 3000);
        QTest::qWait(1100);
        tracker.shutdown();
        live = gnomon::readLiveState(stateDir, &ok);
        QVERIFY(ok);
        QVERIFY(!live.active);
        QVERIFY(!live.idle);
        QCOMPARE(live.updatedMs, 0);

        QFile file(gnomon::dayFile(stateDir, QDate::currentDate()));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QString day = QString::fromUtf8(file.readAll());
        QVERIFY(day.contains("foot"));
        QVERIFY(day.contains("brave-browser"));
        QVERIFY(day.contains("slack"));
        QCOMPARE(tableLines(gnomon::dayFile(stateDir, QDate::currentDate())), 3);
    }

    void siteClassificationAndSpans() {
        QCOMPARE(gnomon::sanitizeSite("HTTPS://www.GitHub.com/a?x=1"), QString("github.com"));
        QCOMPARE(gnomon::sanitizeSite("localhost:8085"), QString("localhost:8085"));
        QVERIFY(gnomon::sanitizeSite("bad host").isEmpty());
        QVERIFY(gnomon::isBrowserApp("brave-browser"));
        QVERIFY(gnomon::isBrowserApp("chromium"));
        QVERIFY(!gnomon::isBrowserApp("brave-web.whatsapp.com__-Default"));
        QVERIFY(!gnomon::isBrowserApp("foot"));
        QCOMPARE(gnomon::categoryForSite("github.com"), QString("Code"));
        QCOMPARE(gnomon::categoryForSite("api.github.com"), QString("Code"));
        QCOMPARE(gnomon::categoryForSite("unknown.example"), QString("Web"));
        QCOMPARE(gnomon::categoryForSpan("brave-browser", "youtube.com"), QString("Media"));
        QCOMPARE(gnomon::categoryForSpan("brave-browser", ""), QString("Web"));

        QTemporaryDir rules;
        const QString rulesFile = rules.path() + "/sites.json";
        QVERIFY(write(rulesFile, R"({"example.test": "Creative"})"));
        qputenv("GNOMON_SITE_RULES", rulesFile.toUtf8());
        QCOMPARE(gnomon::categoryForSite("www.example.test"), QString("Creative"));
        qunsetenv("GNOMON_SITE_RULES");

        QTemporaryDir state;
        const QDate today(2026, 12, 23);
        QVERIFY(gnomon::appendSpan(state.path(), "brave-browser", "youtube.com", atMs(today, 9, 0), atMs(today, 9, 10)));
        QVERIFY(gnomon::appendSpan(state.path(), "brave-browser", atMs(today, 9, 10), atMs(today, 9, 15)));
        const gnomon::Summary summary = gnomon::buildSummary(state.path(), today, atMs(today, 12, 0));
        QCOMPARE(summary.apps.size(), 1);
        QCOMPARE(summary.apps.first().seconds, qint64(900));
        QCOMPARE(summary.sites.size(), 1);
        QCOMPARE(summary.sites.first().host, QString("youtube.com"));
        QCOMPARE(summary.sites.first().category, QString("Media"));
        QCOMPARE(summary.sites.first().seconds, qint64(600));
        QCOMPARE(summary.categories.size(), 2);
        QCOMPARE(summary.categories.at(0).key, QString("Media"));
        QCOMPARE(summary.categories.at(0).seconds, qint64(600));
    }

    void trackerMeasuresBrowserSitesFromExtension() {
        QTemporaryDir dir;
        const QString stateDir = dir.path() + "/state";
        const QString response = dir.path() + "/window.json";
        const QString idleFile = dir.path() + "/idle.json";
        QVERIFY(write(response, "{\"class\":\"brave-browser\"}"));
        QVERIFY(write(idleFile, "{\"idle\":false}"));
        const QString hyprctl = fakeScript(dir.path() + "/hyprctl", "cat '" + response.toUtf8() + "'");
        const QString idleCommand = fakeScript(dir.path() + "/idle-status", "cat '" + idleFile.toUtf8() + "'");

        QLocalServer events;
        QVERIFY(events.listen(dir.path() + "/events.sock"));
        TrackerOptions options;
        options.stateDir = stateDir;
        options.eventsSocket = events.fullServerName();
        options.browserSocket = dir.path() + "/browser.sock";
        options.hyprctl = hyprctl;
        options.idleCommand = idleCommand;
        options.liveFlushMs = 50;
        options.idlePollMs = 50;
        options.reconcile = false;
        Tracker tracker(options);
        tracker.start();
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QLocalSocket *eventSocket = events.nextPendingConnection();
        QVERIFY(eventSocket);
        QTRY_COMPARE_WITH_TIMEOUT(tracker.currentApp(), QString("brave-browser"), 3000);

        QLocalSocket browserSocket;
        browserSocket.connectToServer(options.browserSocket);
        QTRY_COMPARE(browserSocket.state(), QLocalSocket::ConnectedState);
        browserSocket.write("{\"site\":\"GitHub.com/foo\"}\n");
        browserSocket.flush();
        QTRY_COMPARE_WITH_TIMEOUT(gnomon::readLiveState(stateDir).site, QString("github.com"), 3000);
        QVERIFY(gnomon::readLiveState(stateDir).extension);
        QTest::qWait(1100);

        browserSocket.write("{\"site\":\"youtube.com\"}\n");
        browserSocket.flush();
        QTRY_COMPARE_WITH_TIMEOUT(gnomon::readLiveState(stateDir).site, QString("youtube.com"), 3000);
        QTest::qWait(50);

        eventSocket->write("activewindow>>foot,~\n");
        eventSocket->flush();
        QTRY_COMPARE_WITH_TIMEOUT(tracker.currentApp(), QString("foot"), 3000);
        tracker.shutdown();

        QFile file(gnomon::dayFile(stateDir, QDate::currentDate()));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QString day = QString::fromUtf8(file.readAll());
        QVERIFY(day.contains("\"site\":\"github.com\""));
        QVERIFY(day.contains("\"site\":\"youtube.com\""));
        const gnomon::Summary summary = gnomon::buildSummary(stateDir, QDate::currentDate());
        QCOMPARE(summary.sites.size(), 2);
    }

    void trackerRecoversCrashSpan() {
        QTemporaryDir dir;
        const QString stateDir = dir.path() + "/state";
        const QDate day(2026, 12, 23);
        gnomon::LiveState previous;
        previous.active = true;
        previous.app = "foot";
        previous.startMs = atMs(day, 12, 0);
        previous.updatedMs = atMs(day, 12, 0, 5);
        QVERIFY(gnomon::writeLiveState(stateDir, previous));

        const QString hyprctl = fakeScript(dir.path() + "/hyprctl", "printf '{}'");
        const QString idleCommand = fakeScript(dir.path() + "/idle-status", "printf '{\"idle\":false}'");
        TrackerOptions options;
        options.stateDir = stateDir;
        options.eventsSocket = dir.path() + "/missing.sock";
        options.browserSocket = dir.path() + "/browser.sock";
        options.hyprctl = hyprctl;
        options.idleCommand = idleCommand;
        options.liveFlushMs = 500;
        options.idlePollMs = 500;
        options.reconcile = true;
        Tracker tracker(options);
        tracker.start();
        QTRY_VERIFY(QFileInfo::exists(gnomon::dayFile(stateDir, day)));
        QFile file(gnomon::dayFile(stateDir, day));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QString kept = QString::fromUtf8(file.readAll());
        QVERIFY(kept.contains("foot"));
        const gnomon::Summary summary = gnomon::buildSummary(stateDir, day, atMs(day, 12, 1));
        QCOMPARE(summary.todaySeconds, 5);
        tracker.shutdown();
    }

    void windowShowsDayAndAnswersKeyboard() {
        QTemporaryDir dir, state;
        const QDate today(2026, 12, 23);
        const qint64 now = atMs(today, 15, 0);
        // Three closed spans, then a live foot span that lasts two minutes.
        QVERIFY(gnomon::appendSpan(state.path(), "foot", atMs(today, 9, 0), atMs(today, 9, 10)));
        QVERIFY(gnomon::appendSpan(state.path(), "brave-browser", atMs(today, 9, 10), atMs(today, 9, 20)));
        QVERIFY(gnomon::appendSpan(state.path(), "slack", atMs(today, 10, 0), atMs(today, 10, 5)));
        gnomon::LiveState live;
        live.active = true;
        live.app = "foot";
        live.startMs = now - 120000;
        live.updatedMs = now;
        QVERIFY(gnomon::writeLiveState(state.path(), live));

        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(state.path(), now);

        QCOMPARE(backend.todaySeconds(), 1620);
        QCOMPARE(backend.currentApp(), QString("Foot"));
        QCOMPARE(backend.currentSeconds(), 120);
        QCOMPARE(backend.apps().size(), 3);
        QCOMPARE(backend.peakHour(), 9);
        QCOMPARE(backend.longestSessionSec(), 600);
        QCOMPARE(backend.switches(), 3);
        QCOMPARE(backend.week().size(), 7);
        QCOMPARE(backend.week().at(6).toMap().value("seconds").toLongLong(), 1620);
        QCOMPARE(backend.timeline().size(), 4);
        QVERIFY(backend.exportJson().contains("\"todaySeconds\":1620"));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *total = item(window->contentItem(), "todayTotal");
        QVERIFY(total);
        QCOMPARE(total->property("text").toString(), QString("27m"));
        auto *current = item(window->contentItem(), "currentApp");
        QVERIFY(current);
        QCOMPARE(current->property("text").toString(), QString("Foot"));
        auto *clock = item(window->contentItem(), "currentClock");
        QVERIFY(clock);
        QCOMPARE(clock->property("text").toString(), QString("00:02:00"));
        auto *dial = item(window->contentItem(), "dial");
        QVERIFY(dial);
        QCOMPARE(dial->property("selectedApp").toString(), QString());

        // Arrows choose an app, Escape lets it go.
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(window->property("selectedApp").toString(), QString("foot"));
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(window->property("selectedApp").toString(), QString("brave-browser"));
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(window->property("selectedApp").toString(), QString("foot"));
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(window->property("selectedApp").toString(), QString());

        // Space enters immersion; Escape leaves it.
        auto *zen = item(window->contentItem(), "zenLayer");
        QVERIFY(zen);
        QVERIFY(!zen->isVisible());
        QTest::keyClick(window, Qt::Key_Space);
        QVERIFY(window->property("zen").toBool());
        QVERIFY(zen->isVisible());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!window->property("zen").toBool());
        QVERIFY(!zen->isVisible());

        // ? opens the shortcut sheet, Escape closes it.
        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(GnomonTests)
#include "gnomon_tests.moc"
