#include "backend.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

Backend::Backend(const QString &stateDir, qint64 fixedNowMs, QObject *parent)
    : QObject(parent),
      m_stateDir(stateDir.isEmpty() ? gnomon::defaultStateDir() : stateDir),
      m_fixedNowMs(fixedNowMs) {
    if (m_fixedNowMs <= 0) {
        bool ok = false;
        const qint64 fromEnv = qEnvironmentVariable("GNOMON_NOW_MS").toLongLong(&ok);
        if (ok && fromEnv > 0)
            m_fixedNowMs = fromEnv;
    }
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(120);
    connect(&m_debounce, &QTimer::timeout, this, &Backend::reload);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });

    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        if (!m_summary.liveActive) {
            m_tick.stop();
            return;
        }
        ++m_liveBonusSec;
        emit changed();
    });

    m_midnight.setSingleShot(true);
    connect(&m_midnight, &QTimer::timeout, this, &Backend::reload);

    reload();
}

Backend::~Backend() = default;

qint64 Backend::clockMs() const {
    return m_fixedNowMs > 0 ? m_fixedNowMs : QDateTime::currentMSecsSinceEpoch();
}

QString Backend::exportJson() const {
    const qint64 nowMs = clockMs();
    const QDate today = QDateTime::fromMSecsSinceEpoch(nowMs).date();
    const gnomon::Summary fresh = gnomon::buildSummary(m_stateDir, today, nowMs);
    return QString::fromUtf8(QJsonDocument(gnomon::summaryJson(fresh)).toJson(QJsonDocument::Compact));
}

void Backend::reload() {
    const qint64 nowMs = m_fixedNowMs > 0 ? m_fixedNowMs : QDateTime::currentMSecsSinceEpoch();
    const QDate today = QDateTime::fromMSecsSinceEpoch(nowMs).date();
    m_summary = gnomon::buildSummary(m_stateDir, today, nowMs);
    m_liveBonusSec = 0;

    m_apps.clear();
    const int topCount = qMin(6, m_summary.apps.size());
    for (int i = 0; i < topCount; ++i) {
        const gnomon::AppSlice &app = m_summary.apps.at(i);
        m_apps.append(QVariantMap{{"id", app.id},
                                  {"name", app.name},
                                  {"category", gnomon::categoryLabel(app.category)},
                                  {"categoryKey", app.category},
                                  {"seconds", app.seconds},
                                  {"colorIndex", app.colorIndex}});
    }
    if (m_summary.apps.size() > topCount) {
        qint64 otherSeconds = 0;
        for (int i = topCount; i < m_summary.apps.size(); ++i)
            otherSeconds += m_summary.apps.at(i).seconds;
        m_apps.append(QVariantMap{{"id", "__other"},
                                  {"name", tr("Other apps")},
                                  {"category", gnomon::categoryLabel("Other")},
                                  {"categoryKey", "Other"},
                                  {"seconds", otherSeconds},
                                  {"colorIndex", 7}});
    }

    m_categories.clear();
    for (const gnomon::CategorySlice &category : m_summary.categories) {
        m_categories.append(QVariantMap{{"key", category.key},
                                        {"name", gnomon::categoryLabel(category.key)},
                                        {"seconds", category.seconds},
                                        {"colorIndex", category.colorIndex}});
    }

    m_week.clear();
    for (const gnomon::DaySlice &day : m_summary.week) {
        const qint64 atMs = QDateTime(day.date, QTime(0, 0)).toMSecsSinceEpoch();
        m_week.append(QVariantMap{{"atMs", atMs},
                                  {"seconds", day.seconds},
                                  {"isToday", day.date == m_summary.today}});
    }

    m_timeline.clear();
    const qint64 dayStart = QDateTime(m_summary.today, QTime(0, 0)).toMSecsSinceEpoch();
    const double dayMs = 86400000.0;
    for (const gnomon::Span &span : m_summary.todaySpans) {
        const double startFrac = qBound(0.0, (span.startMs - dayStart) / dayMs, 1.0);
        const double endFrac = qBound(startFrac, (span.endMs - dayStart) / dayMs, 1.0);
        if (endFrac <= startFrac)
            continue;
        m_timeline.append(QVariantMap{{"app", span.app},
                                      {"name", gnomon::appDisplayName(span.app)},
                                      {"category", gnomon::categoryLabel(gnomon::categoryForApp(span.app))},
                                      {"seconds", (span.endMs - span.startMs) / 1000},
                                      {"colorIndex", gnomon::appColorIndex(span.app)},
                                      {"startFrac", startFrac},
                                      {"endFrac", endFrac},
                                      {"startMs", span.startMs},
                                      {"endMs", span.endMs}});
    }

    m_hourly.clear();
    for (const qint64 seconds : m_summary.hourlySeconds)
        m_hourly.append(seconds);

    m_currentAppName = m_summary.liveActive ? gnomon::appDisplayName(m_summary.liveApp) : QString();
    m_currentAppCategory = m_summary.liveActive
                               ? gnomon::categoryLabel(gnomon::categoryForApp(m_summary.liveApp))
                               : QString();

    if (m_summary.liveActive && !m_tick.isActive())
        m_tick.start();
    else if (!m_summary.liveActive && m_tick.isActive())
        m_tick.stop();

    armWatcher();
    scheduleMidnight();
    emit changed();
}

void Backend::armWatcher() {
    const QStringList watched = m_watcher.files() + m_watcher.directories();
    if (!watched.isEmpty())
        m_watcher.removePaths(watched);

    QString ancestor = m_stateDir;
    while (!QFileInfo::exists(ancestor) && ancestor != "/")
        ancestor = QFileInfo(ancestor).absolutePath();

    const QStringList candidates{ancestor,
                                 m_stateDir,
                                 QDir(m_stateDir).filePath("days"),
                                 QDir(m_stateDir).filePath("live.json"),
                                 gnomon::dayFile(m_stateDir, QDate::currentDate())};
    QStringList unique;
    for (const QString &path : candidates) {
        if (!path.isEmpty() && QFileInfo::exists(path) && !unique.contains(path))
            unique.append(path);
    }
    if (!unique.isEmpty())
        m_watcher.addPaths(unique);
}

void Backend::scheduleMidnight() {
    if (m_midnight.isActive())
        m_midnight.stop();
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime midnight(now.date().addDays(1), QTime(0, 0));
    const qint64 ms = qMax<qint64>(1000, midnight.toMSecsSinceEpoch() - now.toMSecsSinceEpoch() + 1000);
    m_midnight.start(static_cast<int>(qMin<qint64>(ms, 86400000)));
}
