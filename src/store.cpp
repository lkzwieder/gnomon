#include "store.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QObject>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>
#include <unistd.h>

namespace gnomon {

namespace {

constexpr qint64 kLiveFreshMs = 15000;

QString stateFile(const QString &stateDir, const QString &name) {
    return QDir(stateDir).filePath(name);
}

QString normalizeDir(const QString &stateDir) {
    return stateDir.isEmpty() ? defaultStateDir() : stateDir;
}

QString prettyId(const QString &raw) {
    QString text = raw;
    if (text.endsWith(".desktop", Qt::CaseInsensitive))
        text.chop(8);
    // Reverse-DNS ids such as org.gnome.Nautilus read best by their last part.
    if (text.contains('.') && !text.contains(' ')) {
        const QStringList parts = text.split('.', Qt::SkipEmptyParts);
        if (parts.size() > 1)
            text = parts.last();
    }
    text.replace('-', ' ').replace('_', ' ');
    text = text.simplified();
    if (text.isEmpty())
        return {};
    text[0] = text[0].toUpper();
    return text.left(28);
}

QString desktopNameFor(const QString &appId) {
    static QHash<QString, QString> cache;
    const QString key = appId.toLower();
    if (cache.contains(key))
        return cache.value(key);
    QString found;
    const QStringList dirs{QDir::homePath() + "/.local/share/applications", "/usr/share/applications",
                           "/var/lib/flatpak/exports/share/applications"};
    for (const QString &dir : dirs) {
        const QFileInfoList entries = QDir(dir).entryInfoList({"*.desktop"}, QDir::Files);
        for (const QFileInfo &entry : entries) {
            QFile file(entry.filePath());
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;
            bool inEntry = false;
            QString startupClass, name;
            while (!file.atEnd()) {
                const QString line = QString::fromUtf8(file.readLine()).trimmed();
                if (line.startsWith('[')) {
                    inEntry = line == "[Desktop Entry]";
                    continue;
                }
                if (!inEntry)
                    continue;
                if (line.startsWith("StartupWMClass=") && startupClass.isEmpty())
                    startupClass = line.mid(15).trimmed().toLower();
                else if (line.startsWith("Name=") && name.isEmpty() && !line.startsWith("Name["))
                    name = line.mid(5).trimmed();
            }
            if (name.isEmpty())
                continue;
            if (startupClass == key || entry.completeBaseName().toLower() == key) {
                found = name;
                break;
            }
        }
        if (!found.isEmpty())
            break;
    }
    cache.insert(key, found);
    return found;
}

qint64 dayStartMs(const QDate &date) {
    return QDateTime(date, QTime(0, 0)).toMSecsSinceEpoch();
}

QString siteRulesPath() {
    const QString fromEnv = qEnvironmentVariable("GNOMON_SITE_RULES");
    if (!fromEnv.isEmpty())
        return fromEnv;
    const QString configHome = qEnvironmentVariable("XDG_CONFIG_HOME");
    const QString base = configHome.isEmpty() ? QDir::homePath() + "/.config" : configHome;
    return QDir(base).filePath("gnomon/sites.json");
}

bool knownCategory(const QString &key) {
    return key == "Work" || key == "Code" || key == "Web" || key == "Comms" || key == "Media"
           || key == "Creative" || key == "Other";
}

QHash<QString, QString> siteRules() {
    static QString cachedPath;
    static qint64 cachedMtime = -1;
    static QHash<QString, QString> cache;
    const QString path = siteRulesPath();
    const QFileInfo info(path);
    const qint64 mtime = info.exists() ? info.lastModified().toMSecsSinceEpoch() : 0;
    if (path == cachedPath && mtime == cachedMtime)
        return cache;

    QHash<QString, QString> rules;
    auto add = [&rules](const char *host, const char *category) {
        rules.insert(QString::fromLatin1(host), QString::fromLatin1(category));
    };
    // Every default can be overridden or extended in ~/.config/gnomon/sites.json.
    for (const char *host : {"web.whatsapp.com", "web.telegram.org", "mail.google.com", "teams.microsoft.com",
                             "teams.cloud.microsoft", "outlook.live.com", "outlook.office.com",
                             "outlook.office365.com", "mail.proton.me", "app.slack.com", "slack.com",
                             "discord.com", "meet.google.com"})
        add(host, "Comms");
    for (const char *host : {"youtube.com", "youtu.be", "open.spotify.com", "spotify.com", "x.com",
                             "twitter.com", "instagram.com", "facebook.com", "reddit.com", "kick.com",
                             "twitch.tv", "netflix.com"})
        add(host, "Media");
    for (const char *host : {"hackerone.com", "bugcrowd.com", "linear.app", "sharepoint.com", "docs.google.com", "drive.google.com", "calendar.google.com",
                             "claude.ai", "chatgpt.com", "nvd.nist.gov",
                             "stripe.com", "invoice.stripe.com", "notion.so", "linkedin.com"})
        add(host, "Work");
    for (const char *host : {"github.com", "gitlab.com", "huggingface.co", "hub.docker.com", "stackoverflow.com",
                             "localhost", "127.0.0.1"})
        add(host, "Code");
    for (const char *host : {"figma.com", "canva.com", "comfy.org", "kdenlive.org"})
        add(host, "Creative");

    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
        if (document.isObject()) {
            const QJsonObject object = document.object();
            for (auto it = object.begin(); it != object.end(); ++it) {
                const QString host = sanitizeSite(it.key());
                const QString category = it.value().toString();
                if (!host.isEmpty() && knownCategory(category))
                    rules.insert(host, category);
            }
        }
    }
    cachedPath = path;
    cachedMtime = mtime;
    cache = rules;
    return cache;
}

} // namespace

QString defaultStateDir() {
    const QString fromEnv = qEnvironmentVariable("GNOMON_STATE_DIR");
    return fromEnv.isEmpty() ? QDir::homePath() + "/.local/state/gnomon" : fromEnv;
}

QString dayFile(const QString &stateDir, const QDate &date) {
    return QDir(normalizeDir(stateDir)).filePath("days/" + date.toString("yyyy-MM-dd") + ".jsonl");
}

QString browserSocketPath() {
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!runtime.isEmpty())
        return QDir(runtime).filePath("gnomon-browser.sock");
    return QDir::temp().filePath("gnomon-browser-" + QString::number(static_cast<qulonglong>(::getuid())) + ".sock");
}

QString sanitizeSite(const QString &raw) {
    QString text = raw.trimmed().toLower();
    if (text.isEmpty())
        return {};
    const qsizetype scheme = text.indexOf("://");
    if (scheme >= 0)
        text = text.mid(scheme + 3);
    const qsizetype slash = text.indexOf('/');
    if (slash >= 0)
        text = text.left(slash);
    const qsizetype question = text.indexOf('?');
    if (question >= 0)
        text = text.left(question);
    const qsizetype hash = text.indexOf('#');
    if (hash >= 0)
        text = text.left(hash);
    const qsizetype at = text.indexOf('@');
    if (at >= 0)
        text = text.mid(at + 1);
    if (text.startsWith("www."))
        text = text.mid(4);
    while (text.endsWith('.'))
        text.chop(1);
    if (text.isEmpty() || text.size() > 253)
        return {};
    for (const QChar c : text) {
        if (!(c.isLetterOrNumber() || c == '.' || c == '-' || c == '_' || c == ':'))
            return {};
    }
    return text;
}

QString cleanAppId(const QString &raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty() || trimmed == "~")
        return {};
    return trimmed.left(200);
}

bool appendSpan(const QString &stateDir, const QString &app, qint64 startMs, qint64 endMs) {
    return appendSpan(stateDir, app, QString(), startMs, endMs);
}

bool appendSpan(const QString &stateDir, const QString &app, const QString &site, qint64 startMs, qint64 endMs) {
    const QString clean = cleanAppId(app);
    if (clean.isEmpty() || endMs <= startMs)
        return true;
    const QString cleanSite = sanitizeSite(site);
    const QString dir = normalizeDir(stateDir);
    if (!QDir().mkpath(QDir(dir).filePath("days")))
        return false;

    qint64 cursor = startMs;
    while (cursor < endMs) {
        const QDateTime start = QDateTime::fromMSecsSinceEpoch(cursor);
        const QDateTime nextMidnight(start.date().addDays(1), QTime(0, 0));
        qint64 boundary = nextMidnight.toMSecsSinceEpoch();
        if (boundary <= cursor)
            boundary = endMs;
        const qint64 chunkEnd = qMin(endMs, boundary);
        QJsonObject object{{"app", clean}, {"s", cursor}, {"e", chunkEnd}};
        if (!cleanSite.isEmpty())
            object.insert("site", cleanSite);
        QFile file(dayFile(dir, start.date()));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            return false;
        const QByteArray line = QJsonDocument(object).toJson(QJsonDocument::Compact) + "\n";
        if (file.write(line) != line.size() || !file.flush())
            return false;
        file.close();
        cursor = chunkEnd;
    }
    return true;
}

QJsonObject liveStateJson(const LiveState &live) {
    QJsonObject object;
    object.insert("active", live.active && !live.idle && !live.app.isEmpty());
    object.insert("idle", live.idle);
    object.insert("app", live.app);
    if (!live.site.isEmpty())
        object.insert("site", live.site);
    if (live.extension)
        object.insert("extension", true);
    object.insert("start", live.startMs);
    object.insert("updated", live.updatedMs);
    return object;
}

LiveState readLiveState(const QString &stateDir, bool *ok) {
    LiveState live;
    if (ok)
        *ok = false;
    QFile file(stateFile(normalizeDir(stateDir), "live.json"));
    if (!file.open(QIODevice::ReadOnly))
        return live;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject())
        return live;
    const QJsonObject object = document.object();
    live.active = object.value("active").toBool(false);
    live.idle = object.value("idle").toBool(false);
    live.app = cleanAppId(object.value("app").toString());
    live.site = sanitizeSite(object.value("site").toString());
    live.extension = object.value("extension").toBool(false);
    live.startMs = static_cast<qint64>(object.value("start").toDouble(0));
    live.updatedMs = static_cast<qint64>(object.value("updated").toDouble(0));
    if (live.idle)
        live.active = false;
    if (live.app.isEmpty())
        live.active = false;
    if (ok)
        *ok = true;
    return live;
}

bool writeLiveState(const QString &stateDir, const LiveState &live) {
    const QString dir = normalizeDir(stateDir);
    if (!QDir().mkpath(dir))
        return false;
    QSaveFile file(stateFile(dir, "live.json"));
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const QByteArray bytes = QJsonDocument(liveStateJson(live)).toJson(QJsonDocument::Compact) + "\n";
    if (file.write(bytes) != bytes.size())
        return false;
    return file.commit();
}

int appColorIndex(const QString &appId) {
    // FNV-1a keeps an app on the same palette slot across restarts.
    quint32 hash = 2166136261u;
    for (const char ch : appId.toUtf8()) {
        hash ^= static_cast<quint8>(ch);
        hash *= 16777619u;
    }
    return static_cast<int>(hash % 8u);
}

int categoryColorIndex(const QString &key) {
    if (key == "Work") return 0;
    if (key == "Code") return 1;
    if (key == "Web") return 2;
    if (key == "Comms") return 3;
    if (key == "Media") return 4;
    if (key == "Creative") return 5;
    return 7;
}

QString categoryForApp(const QString &appId) {
    const QString id = appId.toLower();
    auto has = [&id](std::initializer_list<const char *> needles) {
        for (const char *needle : needles)
            if (id.contains(QLatin1String(needle)))
                return true;
        return false;
    };
    if (has({"whatsapp", "telegram", "slack", "discord", "thunderbird", "proton-mail", "protonmail",
             "teams", "zoom", "signal", "element", "mailspring", "mail"}))
        return "Comms";
    if (has({"youtube", "spotify", "mpv", "vlc", "multiviewer", "audacious", "rhythmbox", "music",
             "podcast", "media"}))
        return "Media";
    if (has({"granola", "obsidian", "notion", "libreoffice", "soffice", "sparkdash", "fileblade",
             "folio", "nautilus", "thunar", "dolphin", "keepass", "bitwarden", "claude", "chatgpt"}))
        return "Work";
    if (has({"obs", "blender", "kdenlive", "gimp", "inkscape", "krita", "figma", "davinci", "shotcut",
             "audacity", "comfy"}))
        return "Creative";
    if (has({"brave", "chromium", "chrome", "firefox", "librewolf", "vivaldi", "opera", "edge", "zen"}))
        return "Web";
    if (has({"foot", "kitty", "alacritty", "ghostty", "wezterm", "code", "cursor", "zed", "nvim",
             "vim", "emacs", "clion", "idea", "pycharm", "android-studio", "docker", "lazydocker",
             "github", "opencode"}))
        return "Code";
    return "Other";
}

QString categoryForSite(const QString &site) {
    const QString host = sanitizeSite(site);
    if (host.isEmpty())
        return "Web";
    const QHash<QString, QString> rules = siteRules();
    QString matchHost = host;
    const qsizetype colon = matchHost.lastIndexOf(':');
    if (colon > 0 && matchHost.indexOf(':') == colon)
        matchHost = matchHost.left(colon);
    QString bestCategory;
    qsizetype bestLength = -1;
    for (auto it = rules.constBegin(); it != rules.constEnd(); ++it) {
        const QString &rule = it.key();
        if (matchHost == rule || matchHost.endsWith("." + rule)) {
            if (rule.size() > bestLength) {
                bestLength = rule.size();
                bestCategory = it.value();
            }
        }
    }
    return bestCategory.isEmpty() ? QStringLiteral("Web") : bestCategory;
}

QString categoryForSpan(const QString &appId, const QString &site) {
    if (!site.trimmed().isEmpty())
        return categoryForSite(site);
    return categoryForApp(appId);
}

bool isBrowserApp(const QString &appId) {
    QString id = appId.trimmed().toLower();
    if (id.endsWith(".desktop"))
        id.chop(8);
    if (id.isEmpty() || id.contains("web."))
        return false;
    static const QStringList prefixes{"brave-browser", "brave", "chromium", "google-chrome", "chrome",
                                      "microsoft-edge", "vivaldi", "opera", "firefox", "librewolf", "zen"};
    for (const QString &prefix : prefixes) {
        if (id == prefix || id.startsWith(prefix + "-") || id.startsWith(prefix + "_"))
            return true;
    }
    return false;
}

QString categoryLabel(const QString &key) {
    if (key == "Work") return QObject::tr("Work");
    if (key == "Code") return QObject::tr("Code");
    if (key == "Web") return QObject::tr("Web");
    if (key == "Comms") return QObject::tr("Comms");
    if (key == "Media") return QObject::tr("Media");
    if (key == "Creative") return QObject::tr("Creative");
    return QObject::tr("Other");
}

QString appDisplayName(const QString &appId) {
    const QString id = appId.toLower();
    auto has = [&id](const char *needle) { return id.contains(QLatin1String(needle)); };
    if (has("whatsapp")) return "WhatsApp";
    if (has("youtube")) return "YouTube";
    if (has("sparkdash")) return "sparkDash";
    if (has("thunderbird")) return "Thunderbird";
    if (has("brave")) return "Brave";
    if (has("chromium")) return "Chromium";
    if (has("google-chrome") || id == "chrome") return "Chrome";
    if (has("firefox")) return "Firefox";
    if (has("proton-mail") || has("protonmail")) return "Proton Mail";
    if (id == "foot") return "Foot";
    if (has("kitty")) return "Kitty";
    if (has("alacritty")) return "Alacritty";
    if (has("ghostty")) return "Ghostty";
    if (has("wezterm")) return "WezTerm";
    if (id == "code" || has("vscode") || has("code-oss") || has("code-insiders")) return "VS Code";
    if (has("vscodium")) return "VSCodium";
    if (has("cursor")) return "Cursor";
    if (has("slack")) return "Slack";
    if (has("discord")) return "Discord";
    if (has("telegram")) return "Telegram";
    if (has("spotify")) return "Spotify";
    if (has("obsidian")) return "Obsidian";
    if (has("granola")) return "Granola";
    if (has("claude")) return "Claude";
    if (has("opencode")) return "OpenCode";
    if (has("obsproject") || id == "obs") return "OBS Studio";
    if (has("multiviewer")) return "F1 Multiviewer";
    if (has("nautilus")) return "Files";
    if (has("keepass")) return "KeePassXC";
    if (has("bitwarden")) return "Bitwarden";

    const QString desktop = desktopNameFor(appId);
    if (!desktop.isEmpty())
        return desktop;
    return prettyId(appId);
}

Summary buildSummary(const QString &stateDir, const QDate &today, qint64 nowMs) {
    const QString dir = normalizeDir(stateDir);
    if (nowMs <= 0)
        nowMs = QDateTime::currentMSecsSinceEpoch();

    Summary summary;
    summary.today = today;
    summary.hourlySeconds.fill(0, 24);

    const qint64 todayStart = dayStartMs(today);
    const qint64 tomorrowStart = dayStartMs(today.addDays(1));

    // Six closed days plus today for the weekly rhythm.
    for (int offset = -6; offset <= 0; ++offset) {
        const QDate date = today.addDays(offset);
        summary.week.append({date, 0});
    }
    for (int offset = -6; offset < 0; ++offset) {
        const QDate date = today.addDays(offset);
        const qint64 from = dayStartMs(date);
        const qint64 to = dayStartMs(date.addDays(1));
        qint64 ms = 0;
        QFile file(dayFile(dir, date));
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            while (!file.atEnd()) {
                const QJsonDocument document = QJsonDocument::fromJson(file.readLine());
                if (!document.isObject())
                    continue;
                const QJsonObject object = document.object();
                const QString app = cleanAppId(object.value("app").toString());
                const qint64 start = static_cast<qint64>(object.value("s").toDouble(0));
                const qint64 end = static_cast<qint64>(object.value("e").toDouble(0));
                if (app.isEmpty() || end <= start)
                    continue;
                const qint64 clippedStart = qMax(start, from);
                const qint64 clippedEnd = qMin(end, to);
                if (clippedEnd > clippedStart)
                    ms += clippedEnd - clippedStart;
            }
        }
        summary.week[offset + 6].seconds = ms / 1000;
    }

    // Today's closed spans.
    {
        const qint64 todayLast = qMin(nowMs, tomorrowStart - 1);
        QFile file(dayFile(dir, today));
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            while (!file.atEnd()) {
                const QJsonDocument document = QJsonDocument::fromJson(file.readLine());
                if (!document.isObject())
                    continue;
                const QJsonObject object = document.object();
                const QString app = cleanAppId(object.value("app").toString());
                const qint64 start = static_cast<qint64>(object.value("s").toDouble(0));
                const qint64 end = static_cast<qint64>(object.value("e").toDouble(0));
                if (app.isEmpty() || end <= start)
                    continue;
                const qint64 clippedStart = qMax(start, todayStart);
                const qint64 clippedEnd = qMin(end, todayLast);
                if (clippedEnd > clippedStart) {
                    const QString site = sanitizeSite(object.value("site").toString());
                    summary.todaySpans.append({app, clippedStart, clippedEnd, site});
                }
            }
        }
    }

    // A live span that is fresh and active is counted in memory even before it
    // is written to disk, so the dashboard ticks along with the tracker.
    bool liveOk = false;
    const LiveState live = readLiveState(dir, &liveOk);
    if (liveOk && live.updatedMs > 0 && nowMs >= live.updatedMs - 5000 && nowMs - live.updatedMs <= kLiveFreshMs)
        summary.trackerOnline = true;
    summary.idle = liveOk && live.idle;
    summary.extensionSeen = liveOk && live.extension;
    if (summary.trackerOnline && live.active && !live.idle && !live.app.isEmpty() && live.startMs > 0) {
        const qint64 clippedStart = qMax(live.startMs, todayStart);
        const qint64 clippedEnd = qMin(nowMs, tomorrowStart - 1);
        if (clippedEnd > clippedStart) {
            summary.todaySpans.append({live.app, clippedStart, clippedEnd, live.site});
            summary.liveActive = true;
            summary.liveApp = live.app;
            summary.liveSite = live.site;
            summary.liveStartMs = live.startMs;
            summary.liveElapsedSec = qMax<qint64>(0, (nowMs - live.startMs) / 1000);
        }
    }

    std::sort(summary.todaySpans.begin(), summary.todaySpans.end(),
              [](const Span &a, const Span &b) { return a.startMs < b.startMs; });

    QHash<QString, qint64> appMs;
    QHash<QString, qint64> categoryMs;
    QHash<QString, qint64> siteMs;
    QVector<qint64> hourlyMs(24, 0);
    qint64 longest = 0;
    int switches = 0;
    QString previousApp;
    for (int i = 0; i < summary.todaySpans.size(); ++i) {
        const Span &span = summary.todaySpans.at(i);
        const qint64 ms = span.endMs - span.startMs;
        if (ms <= 0)
            continue;
        appMs[span.app] += ms;
        categoryMs[categoryForSpan(span.app, span.site)] += ms;
        if (!span.site.isEmpty())
            siteMs[span.site] += ms;
        longest = qMax(longest, ms / 1000);
        if (i > 0 && span.app != previousApp)
            ++switches;
        previousApp = span.app;

        for (int hour = 0; hour < 24; ++hour) {
            const qint64 slotStart = dayStartMs(today) + hour * 3600000LL;
            const qint64 slotEnd = slotStart + 3600000LL;
            const qint64 overlapStart = qMax(span.startMs, slotStart);
            const qint64 overlapEnd = qMin(span.endMs, slotEnd);
            if (overlapEnd > overlapStart)
                hourlyMs[hour] += overlapEnd - overlapStart;
        }
    }

    qint64 todayMs = 0;
    for (const Span &span : summary.todaySpans)
        todayMs += qMax<qint64>(0, span.endMs - span.startMs);
    summary.todaySeconds = todayMs / 1000;
    summary.week[6].seconds = summary.todaySeconds;

    qint64 peakMs = 0;
    for (int hour = 0; hour < 24; ++hour) {
        summary.hourlySeconds[hour] = hourlyMs.at(hour) / 1000;
        if (hourlyMs.at(hour) > peakMs) {
            peakMs = hourlyMs.at(hour);
            summary.peakHour = hour;
        }
    }
    summary.longestSessionSec = longest;
    summary.switches = switches;

    QVector<QPair<QString, qint64>> appPairs;
    appPairs.reserve(appMs.size());
    for (auto it = appMs.begin(); it != appMs.end(); ++it)
        if (it.value() > 0)
            appPairs.append({it.key(), it.value()});
    std::sort(appPairs.begin(), appPairs.end(), [](const auto &a, const auto &b) {
        if (a.second != b.second)
            return a.second > b.second;
        return a.first < b.first;
    });
    summary.totalAppCount = appPairs.size();
    for (const auto &pair : appPairs) {
        summary.apps.append({pair.first, appDisplayName(pair.first), categoryForApp(pair.first),
                             pair.second / 1000, appColorIndex(pair.first)});
    }

    QVector<QPair<QString, qint64>> categoryPairs;
    for (auto it = categoryMs.begin(); it != categoryMs.end(); ++it)
        if (it.value() > 0)
            categoryPairs.append({it.key(), it.value()});
    std::sort(categoryPairs.begin(), categoryPairs.end(), [](const auto &a, const auto &b) {
        if (a.second != b.second)
            return a.second > b.second;
        return a.first < b.first;
    });
    for (const auto &pair : categoryPairs)
        summary.categories.append({pair.first, pair.second / 1000, categoryColorIndex(pair.first)});

    QVector<QPair<QString, qint64>> sitePairs;
    for (auto it = siteMs.begin(); it != siteMs.end(); ++it)
        if (it.value() > 0)
            sitePairs.append({it.key(), it.value()});
    std::sort(sitePairs.begin(), sitePairs.end(), [](const auto &a, const auto &b) {
        if (a.second != b.second)
            return a.second > b.second;
        return a.first < b.first;
    });
    for (const auto &pair : sitePairs)
        summary.sites.append({QString(), pair.first, categoryForSite(pair.first), pair.second / 1000});

    return summary;
}

QJsonObject summaryJson(const Summary &summary) {
    QJsonObject object;
    object.insert("today", summary.today.toString(Qt::ISODate));
    object.insert("todaySeconds", summary.todaySeconds);
    object.insert("trackerOnline", summary.trackerOnline);
    object.insert("liveActive", summary.liveActive);
    object.insert("idle", summary.idle);
    object.insert("liveApp", summary.liveApp);
    object.insert("liveSite", summary.liveSite);
    object.insert("liveSeconds", summary.liveElapsedSec);
    object.insert("extensionSeen", summary.extensionSeen);
    object.insert("peakHour", summary.peakHour);
    object.insert("longestSessionSec", summary.longestSessionSec);
    object.insert("switches", summary.switches);
    object.insert("totalAppCount", summary.totalAppCount);

    QJsonArray apps;
    for (const auto &app : summary.apps)
        apps.append(QJsonObject{{"id", app.id}, {"name", app.name}, {"category", app.category},
                                {"seconds", app.seconds}, {"colorIndex", app.colorIndex}});
    object.insert("apps", apps);

    QJsonArray categories;
    for (const auto &category : summary.categories)
        categories.append(QJsonObject{{"key", category.key}, {"seconds", category.seconds},
                                      {"colorIndex", category.colorIndex}});
    object.insert("categories", categories);

    QJsonArray sites;
    for (const auto &site : summary.sites)
        sites.append(QJsonObject{{"host", site.host}, {"category", site.category}, {"seconds", site.seconds}});
    object.insert("sites", sites);

    QJsonArray week;
    for (const auto &day : summary.week)
        week.append(QJsonObject{{"date", day.date.toString(Qt::ISODate)}, {"seconds", day.seconds}});
    object.insert("week", week);

    QJsonArray hourly;
    for (const qint64 seconds : summary.hourlySeconds)
        hourly.append(seconds);
    object.insert("hourlySeconds", hourly);
    return object;
}

} // namespace gnomon
