#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

namespace OFS {

// Every download is checked against the release's SHA256SUMS.txt before anything is changed.
class Updater : public QObject
{
    Q_OBJECT

public:
    enum class Kind
    {
        None, // a build from source or a system package: the user downloads the update
        Installer,
        Portable,
        AppImage,
    };

    struct Asset
    {
        QString name;
        QUrl url;
        qint64 size = 0;
    };

    explicit Updater(QObject* parent = nullptr);

    static Kind installKind();
    static Kind installKind(const QString& programFolder, const QString& appImage);
    // The release file for this kind of copy, or -1.
    static int pickAsset(const QList<Asset>& assets, Kind kind);
    // Only files of this project's releases are downloaded, from GitHub's download hosts.
    static bool allowedUrl(const QUrl& url, bool redirect);
    // "hash  name" lines, as sha256sum writes them. Names map to lower-case hex.
    static QHash<QString, QString> parseChecksums(const QByteArray& text);
    static QString sha256(const QString& path);

    // All or nothing. Replaced files stay until removeLeftovers: a running program can't be overwritten.
    using CopyFile = std::function<bool(const QString& from, const QString& to)>;
    static bool swapFiles(const QString& staged, const QString& folder, QString* error, const CopyFile& copy = {});
    static void removeLeftovers(const QString& folder);

    // Ends with ready() or failed().
    void start(const QList<Asset>& assets, int index, Kind kind);
    void cancel();
    // The default is the running program's folder.
    void setProgramFolder(const QString& folder) { m_folder = folder; }

    // For GUI tests: the bytes for a URL, or an empty array for an error.
    using Download = std::function<QByteArray(const QUrl& url)>;
    static void setDownloadOverride(Download download);

Q_SIGNALS:
    void progress(qint64 done, qint64 total);
    // The update is in place (portable copy and AppImage), or `program` is the setup to run (installed copy).
    void ready(const QString& program);
    void failed(const QString& message);

private:
    void download(const QUrl& url, qint64 limit, std::function<void(const QByteArray&)> done);
    void finish(const QByteArray& file, const QByteArray& checksums);

    QNetworkAccessManager* m_network;
    QNetworkReply* m_reply = nullptr;
    QList<Asset> m_assets;
    int m_index = -1;
    Kind m_kind = Kind::None;
    QByteArray m_checksums;
    QString m_folder;
};

} // namespace OFS
