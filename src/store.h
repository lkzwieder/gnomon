#pragma once

#include <QDate>
#include <QJsonObject>
#include <QString>
#include <QVector>

// The on-disk model shared by the tracker, the window and the command line.
// Spans are closed intervals of focus for one application, split at local
// midnight and appended to one JSON Lines file per day. Nothing here talks to
// QML directly: Backend turns this into properties and models.
namespace gnomon {

struct Span {
    QString app;
    qint64 startMs = 0;
    qint64 endMs = 0;
    QString site;
};

struct LiveState {
    bool active = false;
    bool idle = false;
    QString app;
    QString site;
    bool extension = false;
    qint64 startMs = 0;
    qint64 updatedMs = 0;
};

struct SiteSlice {
    QString app;
    QString host;
    QString category;
    qint64 seconds = 0;
};

struct AppSlice {
    QString id;
    QString name;
    QString category;
    qint64 seconds = 0;
    int colorIndex = 0;
};

struct CategorySlice {
    QString key;
    qint64 seconds = 0;
    int colorIndex = 0;
};

struct DaySlice {
    QDate date;
    qint64 seconds = 0;
};

struct Summary {
    QDate today;
    qint64 todaySeconds = 0;
    QVector<Span> todaySpans;
    QVector<AppSlice> apps;
    QVector<CategorySlice> categories;
    QVector<DaySlice> week;
    QVector<qint64> hourlySeconds;
    int peakHour = -1;
    qint64 longestSessionSec = 0;
    int switches = 0;
    bool liveActive = false;
    bool idle = false;
    bool trackerOnline = false;
    QString liveApp;
    QString liveSite;
    bool extensionSeen = false;
    QVector<SiteSlice> sites;
    qint64 liveStartMs = 0;
    qint64 liveElapsedSec = 0;
    int totalAppCount = 0;
};

QString defaultStateDir();
QString dayFile(const QString &stateDir, const QDate &date);
QString browserSocketPath();
bool appendSpan(const QString &stateDir, const QString &app, qint64 startMs, qint64 endMs);
bool appendSpan(const QString &stateDir, const QString &app, const QString &site, qint64 startMs, qint64 endMs);

LiveState readLiveState(const QString &stateDir, bool *ok = nullptr);
bool writeLiveState(const QString &stateDir, const LiveState &live);
QJsonObject liveStateJson(const LiveState &live);

// Reads at most the current week; files are small and the dashboard rebuilds
// only when something on disk changes.
Summary buildSummary(const QString &stateDir, const QDate &today = QDate::currentDate(),
                     qint64 nowMs = 0);
QJsonObject summaryJson(const Summary &summary);

QString categoryForApp(const QString &appId);
QString categoryForSite(const QString &site);
QString categoryForSpan(const QString &appId, const QString &site);
QString categoryLabel(const QString &key);
bool isBrowserApp(const QString &appId);
QString sanitizeSite(const QString &raw);
int categoryColorIndex(const QString &key);
int appColorIndex(const QString &appId);
QString appDisplayName(const QString &appId);
QString cleanAppId(const QString &rawClass);

} // namespace gnomon
