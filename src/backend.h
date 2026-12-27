#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>
#include <QVariantList>

#include "store.h"

// Everything the window shows. It reads the tracker's day files and live
// heartbeat and turns them into properties and models, rebuilding on file
// changes rather than polling. The one timer counts the live second so the
// clock face advances while the current span is open.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(qlonglong todaySeconds READ todaySeconds NOTIFY changed)
    Q_PROPERTY(QVariantList apps READ apps NOTIFY changed)
    Q_PROPERTY(QVariantList categories READ categories NOTIFY changed)
    Q_PROPERTY(QVariantList week READ week NOTIFY changed)
    Q_PROPERTY(QVariantList timeline READ timeline NOTIFY changed)
    Q_PROPERTY(QVariantList hourly READ hourly NOTIFY changed)
    Q_PROPERTY(bool trackerOnline READ trackerOnline NOTIFY changed)
    Q_PROPERTY(bool idle READ idle NOTIFY changed)
    Q_PROPERTY(bool liveActive READ liveActive NOTIFY changed)
    Q_PROPERTY(QString currentAppId READ currentAppId NOTIFY changed)
    Q_PROPERTY(QString currentApp READ currentApp NOTIFY changed)
    Q_PROPERTY(QString currentAppCategory READ currentAppCategory NOTIFY changed)
    Q_PROPERTY(qlonglong currentStartMs READ currentStartMs NOTIFY changed)
    Q_PROPERTY(int currentSeconds READ currentSeconds NOTIFY changed)
    Q_PROPERTY(int peakHour READ peakHour NOTIFY changed)
    Q_PROPERTY(qlonglong longestSessionSec READ longestSessionSec NOTIFY changed)
    Q_PROPERTY(int switches READ switches NOTIFY changed)
    Q_PROPERTY(int appCount READ appCount NOTIFY changed)
    Q_PROPERTY(bool hasData READ hasData NOTIFY changed)

public:
    // fixedNowMs pins "today" and the live span; tests use it for deterministic
    // days, the window passes 0 and follows the wall clock.
    explicit Backend(const QString &stateDir = {}, qint64 fixedNowMs = 0, QObject *parent = nullptr);
    ~Backend() override;

    qlonglong todaySeconds() const { return m_summary.todaySeconds + m_liveBonusSec; }
    QVariantList apps() const { return m_apps; }
    QVariantList categories() const { return m_categories; }
    QVariantList week() const { return m_week; }
    QVariantList timeline() const { return m_timeline; }
    QVariantList hourly() const { return m_hourly; }
    bool trackerOnline() const { return m_summary.trackerOnline; }
    bool idle() const { return m_summary.idle; }
    bool liveActive() const { return m_summary.liveActive; }
    QString currentAppId() const { return m_summary.liveActive ? m_summary.liveApp : QString(); }
    QString currentApp() const { return m_currentAppName; }
    QString currentAppCategory() const { return m_currentAppCategory; }
    qlonglong currentStartMs() const { return m_summary.liveStartMs; }
    int currentSeconds() const {
        return m_summary.liveActive ? static_cast<int>(m_summary.liveElapsedSec + m_liveBonusSec) : 0;
    }
    int peakHour() const { return m_summary.peakHour; }
    qlonglong longestSessionSec() const { return m_summary.longestSessionSec; }
    int switches() const { return m_summary.switches; }
    int appCount() const { return m_summary.totalAppCount; }
    bool hasData() const { return !m_apps.isEmpty(); }

    Q_INVOKABLE QString exportJson() const;
    Q_INVOKABLE qint64 clockMs() const;
    Q_INVOKABLE void refresh() { reload(); }

signals:
    void changed();

private:
    void reload();
    void armWatcher();
    void scheduleMidnight();

    QString m_stateDir;
    qint64 m_fixedNowMs = 0;
    gnomon::Summary m_summary;
    qlonglong m_liveBonusSec = 0;
    QVariantList m_apps;
    QVariantList m_categories;
    QVariantList m_week;
    QVariantList m_timeline;
    QVariantList m_hourly;
    QString m_currentAppName;
    QString m_currentAppCategory;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QTimer m_tick;
    QTimer m_midnight;
};
