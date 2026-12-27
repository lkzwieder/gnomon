// gnomon-browser-host: receives active-site messages from the browser extension
// over Chrome native messaging (length-prefixed JSON on stdin) and forwards them
// as JSON lines to the tracker's Unix socket. It reconnects and resends the last
// state if the tracker restarts.

#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QSocketNotifier>
#include <QTimer>

#include <cstring>
#include <unistd.h>

namespace {

QString socketPath() {
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!runtime.isEmpty())
        return QDir(runtime).filePath("gnomon-browser.sock");
    return QDir::temp().filePath("gnomon-browser-" + QString::number(static_cast<qulonglong>(::getuid())) + ".sock");
}

} // namespace

int main(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("gnomon-browser-host");

    QLocalSocket socket;
    QByteArray pending;
    QByteArray lastLine;
    QTimer retry;
    retry.setSingleShot(true);
    retry.setInterval(1000);

    auto tryConnect = [&] {
        if (socket.state() == QLocalSocket::UnconnectedState)
            socket.connectToServer(socketPath());
    };
    QObject::connect(&socket, &QLocalSocket::connected, &app, [&] {
        retry.stop();
        if (!lastLine.isEmpty()) {
            socket.write(lastLine);
            socket.flush();
        }
    });
    QObject::connect(&socket, &QLocalSocket::disconnected, &app, [&] { retry.start(); });
    QObject::connect(&socket, &QLocalSocket::errorOccurred, &app, [&](QLocalSocket::LocalSocketError) {
        if (socket.state() == QLocalSocket::UnconnectedState)
            retry.start();
    });
    QObject::connect(&retry, &QTimer::timeout, &app, tryConnect);

    QSocketNotifier notifier(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, &app, [&] {
        char buffer[65536];
        const ssize_t got = ::read(STDIN_FILENO, buffer, sizeof(buffer));
        if (got <= 0) {
            app.quit();
            return;
        }
        pending.append(buffer, static_cast<int>(got));
        while (pending.size() >= 4) {
            quint32 length = 0;
            std::memcpy(&length, pending.constData(), 4);
            if (length > (1u << 20)) {
                app.quit();
                return;
            }
            if (pending.size() < static_cast<qsizetype>(4 + length))
                break;
            const QByteArray payload = pending.mid(4, static_cast<int>(length));
            pending.remove(0, 4 + static_cast<int>(length));

            const QJsonDocument document = QJsonDocument::fromJson(payload);
            if (!document.isObject())
                continue;
            const QJsonObject input = document.object();
            const QString site = input.value("site").toString().trimmed().toLower();
            const QByteArray line =
                QJsonDocument(QJsonObject{{"site", site}}).toJson(QJsonDocument::Compact) + "\n";
            lastLine = line;
            if (socket.state() == QLocalSocket::ConnectedState) {
                socket.write(lastLine);
                socket.flush();
            } else {
                tryConnect();
            }
        }
    });

    tryConnect();
    return app.exec();
}
