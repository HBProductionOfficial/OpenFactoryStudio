#pragma once

#include "shell/Updater.h"

#include <QByteArray>
#include <QObject>
#include <QString>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

namespace OFS {

// Checks the project's GitHub releases for a newer version (Help > Check updates..., and at startup when "auto_update"
// is on). The release's files are kept for the Updater.
class UpdateChecker : public QObject
{
    Q_OBJECT

public:
    explicit UpdateChecker(QObject* parent = nullptr);

    // `interactive` shows errors and "up to date" messages. Automatic checks stay silent unless a newer version exists.
    void check(bool interactive);

    // Compares dotted version strings ("1.2.10" > "1.2.9"). A leading 'v' is ignored.
    static int compareVersions(const QString& a, const QString& b);

    QString releasesUrl() const;
    // Only the files at this project's release download addresses.
    const QList<Updater::Asset>& assets() const { return m_assets; }

    struct Reply
    {
        QByteArray body;
        QString error;
        int status = 200;
    };
    // GUI tests answer the request instead of the network. `interactive` tells which check it is.
    using ReplyOverride = std::function<Reply(bool interactive)>;
    static void setReplyOverride(ReplyOverride answer);

Q_SIGNALS:
    void updateAvailable(const QString& version, const QString& url, const QString& notes);
    void upToDate();
    void failed(const QString& message);

private:
    void onFinished(QNetworkReply* reply, bool interactive);
    void handle(const Reply& reply, bool interactive);

    QNetworkAccessManager* m_network;
    QList<Updater::Asset> m_assets;
};

} // namespace OFS
