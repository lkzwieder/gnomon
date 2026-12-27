#include "tracker.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalServer>
#include <QJsonObject>
#include <memory>
#include <QStandardPaths>
#include <QDebug>

Tracker::Tracker(const TrackerOptions &options, QObject *parent)
    : QObject(parent), m_options(options), m_stateDir(options.stateDir.isEmpty() ? gnomon::defaultStateDir()
                                                                                   : options.stateDir) {
    if (m_options.eventsSocket.isEmpty()) {
        const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
        const QString signature = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
        if (!runtime.isEmpty() && !signature.isEmpty())
            m_options.eventsSocket = runtime + "/hypr/" + signature + "/.socket2.sock";
    }
    if (m_options.browserSocket.isEmpty())
        m_options.browserSocket = gnomon::browserSocketPath();
    m_options.liveFlushMs = qMax(10, m_options.liveFlushMs);
    m_options.idlePollMs = qMax(10, m_options.idlePollMs);

    m_reconnect.setSingleShot(true);
    m_reconnect.setInterval(500);
    connect(&m_reconnect, &QTimer::timeout, this, [this] {
        if (m_stopping || m_options.eventsSocket.isEmpty())
            return;
        // Back off up to five seconds while Hyprland is not there yet.
        m_reconnect.setInterval(qMin(m_reconnect.interval() * 2, 5000));
        m_events.abort();
        m_events.connectToServer(m_options.eventsSocket, QIODevice::ReadOnly);
        if (m_events.state() == QLocalSocket::UnconnectedState)
            scheduleReconnect();
    });

    m_heartbeat.setInterval(m_options.liveFlushMs);
    connect(&m_heartbeat, &QTimer::timeout, this, &Tracker::writeLive);

    m_idlePoll.setInterval(m_options.idlePollMs);
    connect(&m_idlePoll, &QTimer::timeout, this, &Tracker::pollIdle);

    connect(&m_events, &QLocalSocket::connected, this, &Tracker::onConnected);
    connect(&m_events, &QLocalSocket::readyRead, this, &Tracker::onReadyRead);
    connect(&m_events, &QLocalSocket::disconnected, this, &Tracker::onDisconnected);
    connect(&m_events, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        if (!m_stopping)
            scheduleReconnect();
    });

    m_windowProcess.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_windowProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (code != 0 || status != QProcess::NormalExit)
            return;
        const QJsonDocument document = QJsonDocument::fromJson(m_windowProcess.readAllStandardOutput());
        if (!document.isObject())
            return;
        const QString app = gnomon::cleanAppId(document.object().value("class").toString());
        if (!m_idle || !app.isEmpty())
            setActiveApp(app);
    });

    m_idleProcess.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_idleProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (code != 0 || status != QProcess::NormalExit)
            return;
        const QJsonDocument document = QJsonDocument::fromJson(m_idleProcess.readAllStandardOutput());
        if (document.isObject() && document.object().value("idle").isBool())
            setIdle(document.object().value("idle").toBool());
    });
}

Tracker::~Tracker() {
    shutdown();
}

void Tracker::start() {
    if (m_started)
        return;
    m_started = true;
    m_stopping = false;
    QDir().mkpath(QDir(m_stateDir).filePath("days"));

    // A crash leaves live.json pointing at a span that was never closed. Keep
    // what it had measured up to its last heartbeat, then start clean.
    if (m_options.reconcile) {
        bool ok = false;
        const gnomon::LiveState previous = gnomon::readLiveState(m_stateDir, &ok);
        if (ok && previous.active && previous.startMs > 0 && previous.updatedMs > previous.startMs
            && !previous.app.isEmpty())
            gnomon::appendSpan(m_stateDir, previous.app, previous.site, previous.startMs, previous.updatedMs);
        m_browserSite = previous.site;
    }
    startBrowserServer();
    writeLive();
    m_heartbeat.start();
    m_idlePoll.start();
    connectEvents();
    queryActiveWindow();
}

void Tracker::shutdown() {
    if (m_stopping)
        return;
    m_stopping = true;
    m_started = false;
    m_reconnect.stop();
    m_heartbeat.stop();
    m_idlePoll.stop();
    closeSpan();
    m_app.clear();
    m_idle = false;
    m_extensionSeen = false;
    writeStopped();
    m_events.abort();
    if (m_browserServer.isListening()) {
        const QString path = m_browserServer.fullServerName();
        m_browserServer.close();
        if (!path.isEmpty())
            QFile::remove(path);
    }
    if (m_windowProcess.state() != QProcess::NotRunning) {
        m_windowProcess.kill();
        m_windowProcess.waitForFinished(300);
    }
    if (m_idleProcess.state() != QProcess::NotRunning) {
        m_idleProcess.kill();
        m_idleProcess.waitForFinished(300);
    }
    m_buffer.clear();
}

void Tracker::connectEvents() {
    if (m_stopping || m_options.eventsSocket.isEmpty())
        return;
    m_events.abort();
    m_events.connectToServer(m_options.eventsSocket, QIODevice::ReadOnly);
    if (m_events.state() == QLocalSocket::UnconnectedState)
        scheduleReconnect();
}

void Tracker::onConnected() {
    m_reconnect.setInterval(500);
    queryActiveWindow();
    pollIdle();
}

void Tracker::onReadyRead() {
    m_buffer.append(m_events.readAll());
    // Hyprland delimits events with newlines and may deliver several at once.
    while (true) {
        const qsizetype newline = m_buffer.indexOf('\n');
        if (newline < 0)
            break;
        const QString line = QString::fromUtf8(m_buffer.left(newline));
        m_buffer.remove(0, newline + 1);
        handleLine(line);
    }
    if (m_buffer.size() > 1 << 20)
        m_buffer.clear();
}

void Tracker::onDisconnected() {
    if (!m_stopping)
        scheduleReconnect();
}

void Tracker::handleLine(const QString &line) {
    if (line.startsWith("activewindow>>")) {
        const QString data = line.mid(14);
        const QString app = gnomon::cleanAppId(data.section(',', 0, 0));
        setActiveApp(app);
    } else if (line.startsWith("idle>>")) {
        // Hyprland's idle notification gives an immediate nudge; the shell's
        // status remains the source of truth for whether the screen is idle.
        pollIdle();
    } else if (line.startsWith("workspace>>") || line.startsWith("workspacev2>>")) {
        queryActiveWindow();
    }
}

void Tracker::setActiveApp(const QString &rawApp) {
    if (m_stopping)
        return;
    const QString app = gnomon::cleanAppId(rawApp);
    if (m_idle && !app.isEmpty())
        m_idle = false;
    if (app == m_app && ((app.isEmpty() && m_spanStartMs == 0) || m_spanStartMs > 0))
        return;
    if (app.isEmpty()) {
        closeSpan();
        m_app.clear();
        writeLive();
        return;
    }
    closeSpan();
    m_app = app;
    startSpan();
    writeLive();
}

void Tracker::setIdle(bool idle) {
    if (m_stopping || m_idle == idle)
        return;
    if (idle) {
        closeSpan();
        m_app.clear();
        m_idle = true;
        writeLive();
    } else {
        m_idle = false;
        writeLive();
        queryActiveWindow();
    }
}

void Tracker::startSpan() {
    m_spanStartMs = QDateTime::currentMSecsSinceEpoch();
    m_spanSite = gnomon::isBrowserApp(m_app) ? m_browserSite : QString();
}

void Tracker::closeSpan() {
    if (m_app.isEmpty() || m_spanStartMs <= 0)
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now > m_spanStartMs && !gnomon::appendSpan(m_stateDir, m_app, m_spanSite, m_spanStartMs, now))
        qWarning().noquote() << "gnomon: could not write the current span";
    m_spanStartMs = 0;
    m_spanSite.clear();
}

void Tracker::startBrowserServer() {
    const QString path = m_options.browserSocket;
    if (path.isEmpty())
        return;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QLocalServer::removeServer(path);
    if (!m_browserServer.listen(path)) {
        qWarning().noquote() << "gnomon: could not listen for browser events at" << path;
        return;
    }
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    connect(&m_browserServer, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *socket = m_browserServer.nextPendingConnection()) {
            socket->setParent(this);
            auto buffer = std::make_shared<QByteArray>();
            connect(socket, &QLocalSocket::readyRead, this, [this, socket, buffer] {
                buffer->append(socket->readAll());
                while (true) {
                    const qsizetype newline = buffer->indexOf('\n');
                    if (newline < 0)
                        break;
                    const QByteArray line = buffer->left(newline);
                    buffer->remove(0, newline + 1);
                    handleBrowserLine(line);
                }
                if (buffer->size() > 1 << 16)
                    buffer->clear();
            });
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        }
    });
}

void Tracker::handleBrowserLine(const QByteArray &line) {
    const QJsonDocument document = QJsonDocument::fromJson(line);
    if (!document.isObject())
        return;
    const bool first = !m_extensionSeen;
    m_extensionSeen = true;
    setBrowserSite(gnomon::sanitizeSite(document.object().value("site").toString()), first);
}

void Tracker::setBrowserSite(const QString &site, bool forceWrite) {
    if (m_stopping)
        return;
    if (m_browserSite == site) {
        if (forceWrite)
            writeLive();
        return;
    }
    m_browserSite = site;
    if (m_app.isEmpty() || m_idle || !gnomon::isBrowserApp(m_app)) {
        writeLive();
        return;
    }
    if (m_spanStartMs > 0)
        closeSpan();
    startSpan();
    writeLive();
}

void Tracker::writeLive() {
    if (m_stopping)
        return;
    const bool active = !m_idle && !m_app.isEmpty() && m_spanStartMs > 0;
    gnomon::LiveState live;
    live.active = active;
    live.idle = m_idle;
    live.app = active ? m_app : QString();
    live.site = active && gnomon::isBrowserApp(m_app) ? m_spanSite : QString();
    live.extension = m_extensionSeen;
    live.startMs = active ? m_spanStartMs : 0;
    live.updatedMs = QDateTime::currentMSecsSinceEpoch();
    if (!gnomon::writeLiveState(m_stateDir, live))
        qWarning().noquote() << "gnomon: could not update live.json";
}

void Tracker::writeStopped() {
    gnomon::LiveState live;
    live.active = false;
    live.idle = false;
    live.app.clear();
    live.startMs = 0;
    live.updatedMs = 0;
    gnomon::writeLiveState(m_stateDir, live);
}

void Tracker::queryActiveWindow() {
    if (m_stopping || m_idle || m_windowProcess.state() != QProcess::NotRunning)
        return;
    const QString program = m_options.hyprctl.isEmpty() ? QStandardPaths::findExecutable("hyprctl")
                                                        : m_options.hyprctl;
    if (program.isEmpty())
        return;
    m_windowProcess.start(program, {"-j", "activewindow"});
}

void Tracker::pollIdle() {
    if (m_stopping || m_idleProcess.state() != QProcess::NotRunning)
        return;
    const QString program = m_options.idleCommand.isEmpty() ? QStandardPaths::findExecutable("omarchy-shell")
                                                            : m_options.idleCommand;
    if (program.isEmpty())
        return;
    m_idleProcess.start(program, {"idle", "status"});
}

void Tracker::scheduleReconnect() {
    if (m_stopping || m_reconnect.isActive())
        return;
    m_reconnect.start();
}
