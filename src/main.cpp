// gnomon: screen time measured on Omarchy, shown as a day in light and shadow.

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QCryptographicHash>
#include <QTimer>
#include <QUrl>

#include <csignal>
#include <vector>
#include <fcntl.h>
#include <unistd.h>

#include "backend.h"
#include "store.h"
#include "theme.h"
#include "tracker.h"
#include "translator.h"

namespace {

constexpr const char *kVersion = "0.1.0";

void printUsage() {
    std::fputs(
        "gnomon: screen time measured on Omarchy, shown as a day in light and shadow.\n"
        "\n"
        "Usage:\n"
        "  gnomon                     open the dashboard\n"
        "  gnomon open                open the dashboard\n"
        "  gnomon track               run the focus tracker in the foreground\n"
        "  gnomon status [--json]     show the live tracker state\n"
        "  gnomon today [--json]      show today and the last seven days\n"
        "  gnomon export [--json]     export the same summary for agents\n"
        "  gnomon skill show|install  print or install the bundled agent skill\n"
        "  gnomon browser install     install the browser extension and native host\n"
        "  gnomon browser status      show whether the browser extension is connected\n"
        "  gnomon --help | --version\n"
        "\n"
        "The tracker is the user service gnomon-tracker.service. It stores one\n"
        "JSON Lines file per day under ~/.local/state/gnomon/days, with no window\n"
        "titles: only the focused application and the time it held focus.\n",
        stdout);
}

QString formatDuration(qint64 seconds) {
    if (seconds < 60)
        return QString::number(seconds) + "s";
    const qint64 hours = seconds / 3600;
    const qint64 minutes = (seconds % 3600) / 60;
    if (hours > 0)
        return QString::number(hours) + "h " + QString::number(minutes) + "m";
    return QString::number(minutes) + "m";
}

int runStatus(bool json) {
    bool ok = false;
    const gnomon::LiveState live = gnomon::readLiveState(gnomon::defaultStateDir(), &ok);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const bool online = ok && live.updatedMs > 0 && now >= live.updatedMs - 5000 && now - live.updatedMs <= 15000;
    if (json) {
        QJsonObject object = gnomon::liveStateJson(live);
        object.insert("online", online);
        object.insert("ageMs", ok && live.updatedMs > 0 ? now - live.updatedMs : -1);
        object.insert("elapsedSec", live.active ? qMax<qint64>(0, (now - live.startMs) / 1000) : 0);
        std::fputs(QJsonDocument(object).toJson(QJsonDocument::Compact).constData(), stdout);
        std::fputc('\n', stdout);
        return 0;
    }
    if (!online) {
        std::fputs("tracker: offline\nRun: systemctl --user enable --now gnomon-tracker\n", stdout);
        return 0;
    }
    if (live.idle) {
        std::fputs("tracker: online, away from the screen\n", stdout);
    } else if (live.active) {
        const qint64 elapsed = qMax<qint64>(0, (now - live.startMs) / 1000);
        std::printf("tracker: online\napp: %s\nelapsed: %s\n", live.app.toUtf8().constData(),
                    formatDuration(elapsed).toUtf8().constData());
        if (!live.site.isEmpty())
            std::printf("site: %s\n", live.site.toUtf8().constData());
    } else {
        std::fputs("tracker: online, no focused window\n", stdout);
    }
    return 0;
}

int runSummary(bool json) {
    const gnomon::Summary summary = gnomon::buildSummary(gnomon::defaultStateDir());
    if (json) {
        std::fputs(QJsonDocument(gnomon::summaryJson(summary)).toJson(QJsonDocument::Compact).constData(), stdout);
        std::fputc('\n', stdout);
        return 0;
    }
    std::printf("%s: %s on screen, %d apps\n", summary.today.toString(Qt::ISODate).toUtf8().constData(),
                formatDuration(summary.todaySeconds).toUtf8().constData(), summary.totalAppCount);
    for (const auto &app : summary.apps)
        std::printf("  %-24s %8s  (%s)\n", app.name.toUtf8().constData(),
                    formatDuration(app.seconds).toUtf8().constData(), app.category.toUtf8().constData());
    std::fputs("week:", stdout);
    for (const auto &day : summary.week)
        std::printf(" %s=%s", day.date.toString("ddd").toUtf8().constData(),
                    formatDuration(day.seconds).toUtf8().constData());
    std::fputc('\n', stdout);
    return 0;
}

const char *skillText() {
    return "# gnomon\n\n"
           "gnomon tracks focused window time on Omarchy and draws it as a day dial.\n\n"
           "Use it to read screen-time data without opening the window:\n\n"
           "- `gnomon status --json` returns the live tracker state (online, active, idle, app, elapsedSec).\n"
           "- `gnomon today --json` returns today's total, top apps, categories, hourly buckets and the last seven days.\n"
           "- `gnomon export --json` is the same summary for scripts.\n"
           "- `gnomon track` runs the tracker in the foreground; the user service is `gnomon-tracker.service`.\n\n"
           "Data lives in `~/.local/state/gnomon/days/YYYY-MM-DD.jsonl` (app, optional site, start ms, end ms) and\n"
           "`~/.local/state/gnomon/live.json`. No window titles or paths are stored.\n\n"
           "Websites inside a browser are measured only when the browser extension is installed:\n"
           "`gnomon browser install` installs it for Chromium browsers and connects it to the tracker.\n";
}

int installSkill(const QStringList &args) {
    QString targetDir = QDir::homePath() + "/.config/opencode/skills/gnomon";
    for (int i = 0; i < args.size(); ++i) {
        if (args.at(i) == "--dir" && i + 1 < args.size())
            targetDir = args.at(++i);
    }
    if (!QDir().mkpath(targetDir)) {
        std::fprintf(stderr, "gnomon: could not create %s\n", targetDir.toUtf8().constData());
        return 1;
    }
    QSaveFile file(QDir(targetDir).filePath("SKILL.md"));
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(skillText()) < 0 || !file.commit()) {
        std::fprintf(stderr, "gnomon: could not write %s/SKILL.md\n", targetDir.toUtf8().constData());
        return 1;
    }
    std::printf("installed %s/SKILL.md\n", targetDir.toUtf8().constData());
    return 0;
}

namespace browser {

const QString kHostName = QStringLiteral("com.gnomon.browser");

QString extensionSourceDir() {
    const QString beside = QDir::cleanPath(QDir(QCoreApplication::applicationDirPath())
                                               .absoluteFilePath("../share/gnomon/browser-extension"));
    if (QFileInfo::exists(beside + "/manifest.json"))
        return beside;
    if (QFileInfo::exists("/usr/share/gnomon/browser-extension/manifest.json"))
        return QStringLiteral("/usr/share/gnomon/browser-extension");
    const QString source = QString::fromLatin1(GNOMON_SOURCE_SHARE) + "/browser-extension";
    if (QFileInfo::exists(source + "/manifest.json"))
        return source;
    return beside;
}

QString extensionTargetDir() {
    return QDir::homePath() + "/.local/share/gnomon/browser-extension";
}

QString hostBinary() {
    const QString beside = QDir(QCoreApplication::applicationDirPath()).filePath("gnomon-browser-host");
    if (QFileInfo::exists(beside))
        return beside;
    return QStandardPaths::findExecutable("gnomon-browser-host");
}

QString extensionId(const QString &dir) {
    QFile file(QDir(dir).filePath("manifest.json"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonObject manifest = QJsonDocument::fromJson(file.readAll()).object();
    const QByteArray key = QByteArray::fromBase64(manifest.value("key").toString().toLatin1());
    if (key.isEmpty())
        return {};
    const QByteArray digest = QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex().left(32);
    QString id;
    for (const char c : digest) {
        const int nibble = c >= '0' && c <= '9' ? c - '0' : c - 'a' + 10;
        id += QChar(QLatin1Char('a' + nibble));
    }
    return id;
}

QStringList browserConfigDirs() {
    QStringList dirs;
    const QString config = QDir::homePath() + "/.config";
    QDir base(config);
    if (QFileInfo::exists(base.filePath("BraveSoftware"))) {
        QDir brave(base.filePath("BraveSoftware"));
        for (const QString &name : brave.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            dirs << brave.filePath(name) + "/NativeMessagingHosts";
    }
    for (const QString &name : base.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (name == "chromium" || name.startsWith("google-chrome"))
            dirs << base.filePath(name) + "/NativeMessagingHosts";
    }
    return dirs;
}

QStringList flagFiles() {
    QStringList files;
    for (const char *name : {"brave-flags.conf", "chrome-flags.conf", "chromium-flags.conf"}) {
        const QString path = QDir::homePath() + "/.config/" + QLatin1String(name);
        if (QFileInfo::exists(path))
            files << path;
    }
    return files;
}

bool flagsContain(const QString &path, const QString &extensionDir) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith("--load-extension=")) {
            const QStringList entries = line.mid(17).split(',', Qt::SkipEmptyParts);
            if (entries.contains(extensionDir))
                return true;
        }
    }
    return false;
}

bool ensureFlag(const QString &path, const QString &extensionDir) {
    if (flagsContain(path, extensionDir))
        return true;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    const QByteArray original = file.readAll();
    file.close();
    QStringList lines = QString::fromUtf8(original).split('\n');
    if (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    bool found = false;
    for (QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (!trimmed.startsWith("--load-extension="))
            continue;
        if (!line.contains(extensionDir))
            line += "," + extensionDir;
        found = true;
        break;
    }
    if (!found)
        lines << "--load-extension=" + extensionDir;
    QFile::copy(path, path + ".bak-" + QDateTime::currentDateTime().toString("yyyyMMddHHmmss"));
    QSaveFile out(path);
    out.setDirectWriteFallback(false);
    if (!out.open(QIODevice::WriteOnly))
        return false;
    const QByteArray bytes = (lines.join('\n') + "\n").toUtf8();
    if (out.write(bytes) != bytes.size() || !out.commit())
        return false;
    return true;
}

bool copyExtension(const QString &source, const QString &target) {
    const QString cleanSource = QDir::cleanPath(source);
    const QString cleanTarget = QDir::cleanPath(target);
    if (cleanSource == cleanTarget)
        return true;
    if (!QDir().mkpath(cleanTarget))
        return false;
    QDir sourceDir(cleanSource);
    if (!sourceDir.exists())
        return false;
    for (const QString &name : sourceDir.entryList(QDir::Files)) {
        const QString destination = QDir(cleanTarget).filePath(name);
        if (QFileInfo::exists(destination))
            QFile::remove(destination);
        if (!QFile::copy(sourceDir.filePath(name), destination))
            return false;
        QFile::setPermissions(destination, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
    return true;
}

bool writeNativeManifest(const QString &dir, const QString &host, const QString &origin) {
    if (!QDir().mkpath(dir))
        return false;
    const QJsonObject manifest{
        {"name", kHostName},
        {"description", "Gnomon browser site host"},
        {"path", host},
        {"type", "stdio"},
        {"allowed_origins", QJsonArray{origin}},
    };
    QSaveFile file(QDir(dir).filePath(kHostName + ".json"));
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const QByteArray bytes = QJsonDocument(manifest).toJson(QJsonDocument::Indented);
    return file.write(bytes) == bytes.size() && file.commit();
}

int browserStatus(bool json) {
    const QString source = extensionSourceDir();
    const QString target = extensionTargetDir();
    const QString host = hostBinary();
    const QString id = extensionId(source);
    const QString origin = id.isEmpty() ? QString() : "chrome-extension://" + id + "/";
    int manifests = 0;
    for (const QString &dir : browserConfigDirs())
        if (QFileInfo::exists(QDir(dir).filePath(kHostName + ".json")))
            ++manifests;
    int flags = 0;
    for (const QString &file : flagFiles())
        if (flagsContain(file, target))
            ++flags;
    const gnomon::LiveState live = gnomon::readLiveState(gnomon::defaultStateDir());
    const bool installed = QFileInfo::exists(QDir(target).filePath("manifest.json")) && manifests > 0;
    if (json) {
        QJsonObject object{{"installed", installed},
                           {"extensionDir", target},
                           {"extensionId", id},
                           {"host", host},
                           {"manifests", manifests},
                           {"flags", flags},
                           {"connected", live.extension}};
        std::fputs(QJsonDocument(object).toJson(QJsonDocument::Compact).constData(), stdout);
        std::fputc('\n', stdout);
        return 0;
    }
    std::printf("browser extension: %s\n", installed ? "installed" : "not installed");
    std::printf("extension dir: %s\n", target.toUtf8().constData());
    std::printf("native host: %s (%d manifests, %d flag files)\n", host.toUtf8().constData(), manifests, flags);
    std::printf("connected this session: %s\n", live.extension ? "yes" : "no");
    if (!installed || flags == 0)
        std::fputs("Run: gnomon browser install   (restart Brave afterwards)\n", stdout);
    return 0;
}

int browserInstall() {
    const QString source = extensionSourceDir();
    const QString target = extensionTargetDir();
    if (!QFileInfo::exists(source + "/manifest.json")) {
        std::fprintf(stderr, "gnomon: extension files not found at %s\n", source.toUtf8().constData());
        return 1;
    }
    const QString host = hostBinary();
    if (host.isEmpty()) {
        std::fputs("gnomon: gnomon-browser-host not found; reinstall gnomon first\n", stderr);
        return 1;
    }
    const QString id = extensionId(source);
    if (id.isEmpty()) {
        std::fputs("gnomon: extension manifest has no key\n", stderr);
        return 1;
    }
    if (!copyExtension(source, target)) {
        std::fprintf(stderr, "gnomon: could not copy the extension to %s\n", target.toUtf8().constData());
        return 1;
    }
    const QString origin = "chrome-extension://" + id + "/";
    int manifests = 0;
    for (const QString &dir : browserConfigDirs()) {
        if (writeNativeManifest(dir, host, origin))
            ++manifests;
    }
    int flags = 0;
    for (const QString &file : flagFiles())
        if (ensureFlag(file, target))
            ++flags;
    std::printf("extension: %s\n", target.toUtf8().constData());
    std::printf("native host: %s (%d browser configs)\n", host.toUtf8().constData(), manifests);
    std::printf("flags updated: %d\n", flags);
    if (manifests == 0 || flags == 0)
        std::fputs("No Chromium browser config found; install Brave, Chrome or Chromium first.\n", stderr);
    std::fputs("Restart Brave to load the extension.\n", stdout);
    return 0;
}

} // namespace browser

int signalPipe[2] = {-1, -1};

void onSignal(int) {
    const char byte = 1;
    if (signalPipe[0] >= 0)
        (void)::write(signalPipe[1], &byte, 1);
}

int runTracker() {
    if (::pipe(signalPipe) != 0) {
        std::fputs("gnomon: could not create the signal pipe\n", stderr);
        return 1;
    }
    for (int fd : {signalPipe[0], signalPipe[1]})
        ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGINT, onSignal);
    std::signal(SIGHUP, onSignal);

    int headlessArgc = 0;
    char *headlessArgv[] = {nullptr};
    QCoreApplication app(headlessArgc, headlessArgv);
    app.setApplicationName("gnomon");
    app.setApplicationVersion(kVersion);

    Tracker tracker;
    QSocketNotifier notifier(signalPipe[0], QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, &app, [&] {
        char byte = 0;
        (void)::read(signalPipe[0], &byte, 1);
        tracker.shutdown();
        QCoreApplication::quit();
    });
    tracker.start();
    const int result = app.exec();
    tracker.shutdown();
    for (int fd : {signalPipe[0], signalPipe[1]})
        if (fd >= 0)
            ::close(fd);
    return result;
}

int runGui(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("gnomon");
    app.setApplicationVersion(kVersion);

    // Matches the window to gnomon.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("gnomon");
    app.setWindowIcon(QIcon::fromTheme("gnomon", QIcon(":/gnomon.svg")));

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

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}

} // namespace

int main(int argc, char *argv[]) {
    QStringList args;
    for (int i = 1; i < argc; ++i)
        args.append(QString::fromLocal8Bit(argv[i]));
    const QString command = args.isEmpty() ? QStringLiteral("open") : args.first();
    const bool json = args.contains("--json");

    if (command == "--help" || command == "-h" || command == "help") {
        printUsage();
        return 0;
    }
    if (command == "--version" || command == "-v") {
        std::printf("gnomon %s\n", kVersion);
        return 0;
    }
    if (command == "open") {
        // Strip our command word so Qt sees only the program name.
        QVector<char *> guiArgs;
        QByteArray name = QByteArray(argv[0]);
        guiArgs.append(name.data());
        for (int i = 2; i < argc; ++i)
            guiArgs.append(argv[i]);
        guiArgs.append(nullptr);
        return runGui(static_cast<int>(guiArgs.size()) - 1, guiArgs.data());
    }
    if (command == "track") {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
            qputenv("QT_QPA_PLATFORM", "offscreen");
        return runTracker();
    }
    if (command == "status") {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
            qputenv("QT_QPA_PLATFORM", "offscreen");
        QCoreApplication app(argc, argv);
        return runStatus(json);
    }
    if (command == "today" || command == "export" || command == "report") {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
            qputenv("QT_QPA_PLATFORM", "offscreen");
        QCoreApplication app(argc, argv);
        return runSummary(json);
    }
    if (command == "browser") {
        const QString action = args.size() > 1 ? args.at(1) : QStringLiteral("status");
        if (action == "install")
            return browser::browserInstall();
        if (action == "status")
            return browser::browserStatus(json);
        std::fputs("gnomon: use 'gnomon browser status' or 'gnomon browser install'\n", stderr);
        return 2;
    }
    if (command == "skill") {
        const QString action = args.size() > 1 ? args.at(1) : QStringLiteral("show");
        if (action == "show") {
            std::fputs(skillText(), stdout);
            return 0;
        }
        if (action == "install") {
            QStringList rest = args.mid(2);
            return installSkill(rest);
        }
        std::fputs("gnomon: use 'gnomon skill show' or 'gnomon skill install'\n", stderr);
        return 2;
    }

    std::fprintf(stderr, "gnomon: unknown command '%s'\n\n", command.toUtf8().constData());
    printUsage();
    return 2;
}
