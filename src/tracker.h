#pragma once

#include <QElapsedTimer>
#include <QLocalServer>
#include <QLocalSocket>
#include <QObject>
#include <QProcess>
#include <QTimer>

#include "store.h"

// Follows Hyprland's focused window from its event socket and omarchy-shell's
// idle status. A focused span is closed on app change, idle or shutdown, and
// written to the day file. live.json is a heartbeat the window can watch.
struct TrackerOptions {
    QString stateDir;
    QString eventsSocket;
    QString browserSocket;
    QString hyprctl;
    QString idleCommand;
    int liveFlushMs = 5000;
    int idlePollMs = 2000;
    bool reconcile = true;
};

class Tracker : public QObject {
    Q_OBJECT

public:
    explicit Tracker(const TrackerOptions &options = {}, QObject *parent = nullptr);
    ~Tracker() override;

    void start();
    void shutdown();

    QString stateDir() const { return m_stateDir; }
    QString currentApp() const { return m_app; }
    bool idle() const { return m_idle; }
    bool tracking() const { return m_spanStartMs > 0; }

private:
    void connectEvents();
    void onConnected();
    void onReadyRead();
    void onDisconnected();
    void handleLine(const QString &line);
    void setActiveApp(const QString &app);
    void setIdle(bool idle);
    void closeSpan();
    void startSpan();
    void startBrowserServer();
    void handleBrowserLine(const QByteArray &line);
    void setBrowserSite(const QString &site, bool forceWrite = false);
    void writeLive();
    void writeStopped();
    void queryActiveWindow();
    void pollIdle();
    void scheduleReconnect();

    TrackerOptions m_options;
    QString m_stateDir;
    QLocalSocket m_events;
    QLocalServer m_browserServer;
    QTimer m_reconnect;
    QTimer m_heartbeat;
    QTimer m_idlePoll;
    QProcess m_windowProcess;
    QProcess m_idleProcess;
    QByteArray m_buffer;
    QString m_app;
    QString m_spanSite;
    QString m_browserSite;
    qint64 m_spanStartMs = 0;
    bool m_extensionSeen = false;
    bool m_idle = false;
    bool m_started = false;
    bool m_stopping = false;
};
