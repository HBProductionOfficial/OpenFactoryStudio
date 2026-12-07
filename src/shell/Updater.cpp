#include "shell/Updater.h"

#include "core/Version.h"
#include "core/project/ZipArchive.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

#include <filesystem>

namespace OFS {

namespace {

constexpr qint64 kMaxDownload = 512LL * 1024 * 1024;
constexpr qint64 kMaxChecksums = 64 * 1024;
const QString kOldSuffix = QStringLiteral(".ofs-old");
const QString kChecksums = QStringLiteral("SHA256SUMS.txt");

Updater::Download& downloadOverride()
{
    static Updater::Download download;
    return download;
}

QString updateFolder()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
        .filePath(QStringLiteral("OpenFactoryStudio-update"));
}

bool writeFile(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

} // namespace

void Updater::setDownloadOverride(Download download)
{
    downloadOverride() = std::move(download);
}

Updater::Updater(QObject* parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{}

Updater::Kind Updater::installKind()
{
#ifdef Q_OS_WIN
    return installKind(QCoreApplication::applicationDirPath(), {});
#else
    return installKind({}, qEnvironmentVariable("APPIMAGE"));
#endif
}

Updater::Kind Updater::installKind(const QString& programFolder, const QString& appImage)
{
    if (!appImage.isEmpty() && QFileInfo(appImage).isFile())
        return Kind::AppImage;
    if (programFolder.isEmpty())
        return Kind::None;
    // The setup leaves its uninstaller next to the program. Both packages have the license there, a build doesn't.
    if (QFileInfo::exists(QDir(programFolder).filePath(QStringLiteral("unins000.exe"))))
        return Kind::Installer;
    if (QFileInfo::exists(QDir(programFolder).filePath(QStringLiteral("LICENSE"))))
        return Kind::Portable;
    return Kind::None;
}

int Updater::pickAsset(const QList<Asset>& assets, Kind kind)
{
    QString suffix;
    switch (kind) {
    case Kind::Installer:
        suffix = QStringLiteral("-windows-setup.exe");
        break;
    case Kind::Portable:
        suffix = QStringLiteral("-windows-portable.zip");
        break;
    case Kind::AppImage:
        suffix = QStringLiteral("-linux-x86_64.AppImage");
        break;
    case Kind::None:
        return -1;
    }
    for (int i = 0; i < assets.size(); ++i) {
        const QString& name = assets.at(i).name;
        if (name.startsWith(QLatin1String("OpenFactoryStudio-")) && name.endsWith(suffix))
            return i;
    }
    return -1;
}

bool Updater::allowedUrl(const QUrl& url, bool redirect)
{
    if (!url.isValid() || url.scheme() != QLatin1String("https") || !url.userInfo().isEmpty() || url.port() != -1)
        return false;
    const QString path = url.path(QUrl::FullyDecoded);
    if (path.contains(QLatin1String("..")) || path.contains(QLatin1Char('\\')))
        return false;
    if (url.host() == QLatin1String("github.com"))
        return path.startsWith(QStringLiteral("/%1/releases/download/").arg(QStringLiteral(OFS_REPOSITORY)));
    // GitHub sends the file itself from one of its download hosts.
    return redirect && (url.host() == QLatin1String("objects.githubusercontent.com") ||
                        url.host() == QLatin1String("release-assets.githubusercontent.com"));
}

QHash<QString, QString> Updater::parseChecksums(const QByteArray& text)
{
    static const QRegularExpression line(QStringLiteral("^([0-9A-Fa-f]{64}) [ *]?(\\S.*)$"));
    QHash<QString, QString> sums;
    for (const QByteArray& raw : text.split('\n')) {
        const QRegularExpressionMatch m = line.match(QString::fromUtf8(raw).trimmed());
        if (m.hasMatch())
            sums.insert(m.captured(2).trimmed(), m.captured(1).toLower());
    }
    return sums;
}

QString Updater::sha256(const QString& path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file))
        return {};
    return QString::fromLatin1(hash.result().toHex());
}

bool Updater::swapFiles(const QString& staged, const QString& folder, QString* error, const CopyFile& copy)
{
    QStringList files;
    for (QDirIterator it(staged, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories); it.hasNext();)
        files << QDir(staged).relativeFilePath(it.next());
    files.sort();
    struct Done
    {
        QString target;
        bool kept;
    };
    QList<Done> done;
    auto undo = [&done] {
        for (auto it = done.crbegin(); it != done.crend(); ++it) {
            QFile::remove(it->target);
            if (it->kept)
                QFile::rename(it->target + kOldSuffix, it->target);
        }
    };
    for (const QString& relative : std::as_const(files)) {
        const QString target = QDir(folder).filePath(relative);
        QDir().mkpath(QFileInfo(target).absolutePath());
        const bool kept = QFileInfo::exists(target);
        if (kept) {
            QFile::remove(target + kOldSuffix);
            if (!QFile::rename(target, target + kOldSuffix)) {
                if (error)
                    *error = tr("%1 couldn't be moved aside.").arg(QDir::toNativeSeparators(target));
                undo();
                return false;
            }
        }
        done << Done{target, kept};
        const QString source = QDir(staged).filePath(relative);
        if (!(copy ? copy(source, target) : QFile::copy(source, target))) {
            if (error)
                *error = tr("%1 couldn't be written.").arg(QDir::toNativeSeparators(target));
            undo();
            return false;
        }
    }
    return true;
}

void Updater::removeLeftovers(const QString& folder)
{
    for (QDirIterator it(folder, {QStringLiteral("*") + kOldSuffix}, QDir::Files | QDir::Hidden,
                         QDirIterator::Subdirectories);
         it.hasNext();)
        QFile::remove(it.next());
}

void Updater::start(const QList<Asset>& assets, int index, Kind kind)
{
    m_assets = assets;
    m_index = index;
    m_kind = kind;
    const Asset* sums = nullptr;
    for (const Asset& asset : assets) {
        if (asset.name == kChecksums)
            sums = &asset;
    }
    static const QRegularExpression plainName(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,200}$"));
    if (index < 0 || index >= assets.size() || kind == Kind::None ||
        !plainName.match(assets.at(index).name).hasMatch() || assets.at(index).name.contains(QLatin1String(".."))) {
        QTimer::singleShot(0, this,
                           [this] { Q_EMIT failed(tr("This release has no file for this copy of the program.")); });
        return;
    }
    if (!sums) {
        QTimer::singleShot(0, this, [this] {
            Q_EMIT failed(
                tr("This release has no checksum list, so it can't be checked. Get it from the download page."));
        });
        return;
    }
    if (assets.at(index).size > kMaxDownload) {
        QTimer::singleShot(0, this, [this] { Q_EMIT failed(tr("The update is too large.")); });
        return;
    }
    download(sums->url, kMaxChecksums, [this](const QByteArray& checksums) {
        m_checksums = checksums;
        download(m_assets.at(m_index).url, kMaxDownload, [this](const QByteArray& file) { finish(file, m_checksums); });
    });
}

void Updater::cancel()
{
    if (m_reply)
        m_reply->abort();
}

void Updater::download(const QUrl& url, qint64 limit, std::function<void(const QByteArray&)> done)
{
    if (!allowedUrl(url, false)) {
        QTimer::singleShot(0, this,
                           [this] { Q_EMIT failed(tr("The download address isn't one of this project's releases.")); });
        return;
    }
    if (const Download& answer = downloadOverride()) {
        const QByteArray data = answer(url);
        QTimer::singleShot(0, this, [this, data, limit, done] {
            if (data.isEmpty() || data.size() > limit)
                Q_EMIT failed(tr("The download failed."));
            else
                done(data);
        });
        return;
    }
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("OpenFactoryStudio/%1").arg(QStringLiteral(OFS_VERSION_STRING)));
    request.setTransferTimeout(60000);
    QNetworkReply* reply = m_network->get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl& next) {
        if (allowedUrl(next, true))
            Q_EMIT reply->redirectAllowed();
        else
            reply->abort();
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this, reply, limit](qint64 received, qint64 total) {
        if (received > limit || total > limit)
            reply->abort();
        else if (limit == kMaxDownload)
            Q_EMIT progress(received, total);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, done] {
        reply->deleteLater();
        if (m_reply == reply)
            m_reply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() == QNetworkReply::OperationCanceledError) {
            Q_EMIT failed(tr("The download was stopped."));
            return;
        }
        if (reply->error() != QNetworkReply::NoError || status != 200) {
            Q_EMIT failed(reply->error() != QNetworkReply::NoError ? reply->errorString()
                                                                   : tr("The server answered %1.").arg(status));
            return;
        }
        done(reply->readAll());
    });
}

void Updater::finish(const QByteArray& file, const QByteArray& checksums)
{
    const Asset& asset = m_assets.at(m_index);
    const QString expected = parseChecksums(checksums).value(asset.name);
    if (expected.isEmpty()) {
        Q_EMIT failed(tr("The checksum list doesn't name %1.").arg(asset.name));
        return;
    }
    if (QString::fromLatin1(QCryptographicHash::hash(file, QCryptographicHash::Sha256).toHex()) != expected) {
        Q_EMIT failed(tr("%1 doesn't match its checksum, so it wasn't used.").arg(asset.name));
        return;
    }
    const QString folder = updateFolder();
    QDir(folder).removeRecursively();
    const QString downloaded = QDir(folder).filePath(asset.name);
    if (!writeFile(downloaded, file)) {
        Q_EMIT failed(tr("%1 couldn't be saved.").arg(QDir::toNativeSeparators(downloaded)));
        return;
    }
    if (m_kind == Kind::Installer) {
        Q_EMIT ready(downloaded);
        return;
    }
    QString error;
    if (m_kind == Kind::Portable) {
        const QString staged = QDir(folder).filePath(QStringLiteral("files"));
        if (!Zip::extract(downloaded, staged, &error) ||
            !swapFiles(staged, m_folder.isEmpty() ? QCoreApplication::applicationDirPath() : m_folder, &error)) {
            Q_EMIT failed(error);
            return;
        }
        QDir(folder).removeRecursively();
        Q_EMIT ready({});
        return;
    }
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    const QString next = appImage + QStringLiteral(".new");
    std::error_code failure;
    if (!QFile::copy(downloaded, next) ||
        !QFile::setPermissions(next, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                         QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther |
                                         QFileDevice::ExeOther)) {
        QFile::remove(next);
        Q_EMIT failed(tr("%1 couldn't be written.").arg(QDir::toNativeSeparators(next)));
        return;
    }
    std::filesystem::rename(std::filesystem::path(next.toStdU16String()),
                            std::filesystem::path(appImage.toStdU16String()), failure);
    if (failure) {
        QFile::remove(next);
        Q_EMIT failed(QString::fromStdString(failure.message()));
        return;
    }
    QDir(folder).removeRecursively();
    Q_EMIT ready({});
}

} // namespace OFS
