#include "shell/Updater.h"
#include "core/Version.h"
#include "core/project/ZipArchive.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace OFS;

namespace {

void write(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QByteArray read(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QUrl releaseUrl(const QString& name)
{
    return QUrl(
        QStringLiteral("https://github.com/%1/releases/download/v9.9.9/%2").arg(QStringLiteral(OFS_REPOSITORY), name));
}

QList<Updater::Asset> release(const QStringList& names)
{
    QList<Updater::Asset> assets;
    for (const QString& name : names)
        assets << Updater::Asset{name, releaseUrl(name), 100};
    return assets;
}

QByteArray sumLine(const QByteArray& data, const QString& name)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex() + "  " + name.toUtf8() + "\n";
}

} // namespace

class UpdaterTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void cleanup() { Updater::setDownloadOverride({}); }

    void installKinds()
    {
        QTemporaryDir dir;
        QCOMPARE(int(Updater::installKind(dir.path(), {})), int(Updater::Kind::None)); // a build
        write(dir.filePath("LICENSE"), "GPL");
        QCOMPARE(int(Updater::installKind(dir.path(), {})), int(Updater::Kind::Portable));
        write(dir.filePath("unins000.exe"), "x");
        QCOMPARE(int(Updater::installKind(dir.path(), {})), int(Updater::Kind::Installer));
        write(dir.filePath("ofs.AppImage"), "x");
        QCOMPARE(int(Updater::installKind({}, dir.filePath("ofs.AppImage"))), int(Updater::Kind::AppImage));
        QCOMPARE(int(Updater::installKind({}, dir.filePath("gone.AppImage"))), int(Updater::Kind::None));
    }

    void assets()
    {
        const QList<Updater::Asset> assets =
            release({"SHA256SUMS.txt", "OpenFactoryStudio-9.9.9-windows-setup.exe",
                     "OpenFactoryStudio-9.9.9-windows-portable.zip", "OpenFactoryStudio-9.9.9-linux-x86_64.AppImage"});
        QCOMPARE(Updater::pickAsset(assets, Updater::Kind::Installer), 1);
        QCOMPARE(Updater::pickAsset(assets, Updater::Kind::Portable), 2);
        QCOMPARE(Updater::pickAsset(assets, Updater::Kind::AppImage), 3);
        QCOMPARE(Updater::pickAsset(assets, Updater::Kind::None), -1);
        QCOMPARE(Updater::pickAsset(release({"Other-1.0-windows-setup.exe"}), Updater::Kind::Installer), -1);
    }

    void addresses()
    {
        QVERIFY(Updater::allowedUrl(releaseUrl("x.zip"), false));
        QVERIFY(!Updater::allowedUrl(QUrl("http://github.com/" OFS_REPOSITORY "/releases/download/v1/x.zip"), false));
        QVERIFY(!Updater::allowedUrl(QUrl("https://github.com/someone/else/releases/download/v1/x.zip"), false));
        QVERIFY(!Updater::allowedUrl(QUrl("https://github.com/" OFS_REPOSITORY "/releases/download/../../x"), false));
        QVERIFY(!Updater::allowedUrl(QUrl("https://example.com/" OFS_REPOSITORY "/releases/download/v1/x"), false));
        // GitHub's download hosts only as the target of a redirect.
        const QUrl objects(QStringLiteral("https://objects.githubusercontent.com/github-production-release-asset/1"));
        QVERIFY(Updater::allowedUrl(objects, true));
        QVERIFY(!Updater::allowedUrl(objects, false));
        QVERIFY(!Updater::allowedUrl(QUrl(QStringLiteral("https://user@objects.githubusercontent.com/a")), true));
    }

    void checksums()
    {
        const QHash<QString, QString> sums =
            Updater::parseChecksums("ABCDEF0000000000000000000000000000000000000000000000000000000000  one.zip\n"
                                    "abcdef1111111111111111111111111111111111111111111111111111111111 *two file.exe\r\n"
                                    "not a line\n");
        QCOMPARE(sums.size(), 2);
        QCOMPARE(sums.value("one.zip"),
                 QStringLiteral("abcdef0000000000000000000000000000000000000000000000000000000000"));
        QVERIFY(sums.contains("two file.exe"));
    }

    void swapFiles()
    {
        QTemporaryDir program;
        QTemporaryDir staged;
        write(program.filePath("ofs.exe"), "old program");
        write(program.filePath("data/keep.txt"), "user's");
        write(staged.filePath("ofs.exe"), "new program");
        write(staged.filePath("data/new.txt"), "added");
        QString error;
        QVERIFY2(Updater::swapFiles(staged.path(), program.path(), &error), qPrintable(error));
        QCOMPARE(read(program.filePath("ofs.exe")), QByteArray("new program"));
        QCOMPARE(read(program.filePath("ofs.exe.ofs-old")), QByteArray("old program"));
        QCOMPARE(read(program.filePath("data/new.txt")), QByteArray("added"));
        QCOMPARE(read(program.filePath("data/keep.txt")), QByteArray("user's"));
        Updater::removeLeftovers(program.path());
        QVERIFY(!QFile::exists(program.filePath("ofs.exe.ofs-old")));
        QVERIFY(QFile::exists(program.filePath("data/keep.txt")));
    }

    void swapFailsCleanly()
    {
        QTemporaryDir program;
        QTemporaryDir staged;
        write(program.filePath("a.dll"), "old a");
        write(program.filePath("b.dll"), "old b");
        write(staged.filePath("a.dll"), "new a");
        write(staged.filePath("b.dll"), "new b");
        write(staged.filePath("c.dll"), "new c");
        QString error;
        const bool done =
            Updater::swapFiles(staged.path(), program.path(), &error, [](const QString& from, const QString& to) {
                return !from.endsWith(QLatin1String("b.dll")) && QFile::copy(from, to);
            });
        QVERIFY(!done);
        QVERIFY(error.contains(QStringLiteral("b.dll")));
        QCOMPARE(read(program.filePath("a.dll")), QByteArray("old a"));
        QCOMPARE(read(program.filePath("b.dll")), QByteArray("old b"));
        QVERIFY(!QFile::exists(program.filePath("c.dll")));
        QCOMPARE(QDir(program.path()).entryList(QDir::Files).size(), 2);
    }

    void portableUpdate()
    {
        QTemporaryDir program;
        QTemporaryDir source;
        write(program.filePath("ofs.exe"), "old program");
        write(source.filePath("ofs.exe"), "new program");
        write(source.filePath("engines/mugen/ofs_mugen.dll"), "plugin");
        const QString zipPath = source.filePath("update.zip");
        QString error;
        QVERIFY2(Zip::create(zipPath, source.path(), {"ofs.exe", "engines/mugen/ofs_mugen.dll"}, &error),
                 qPrintable(error));
        const QByteArray zip = read(zipPath);
        const QString name = QStringLiteral("OpenFactoryStudio-9.9.9-windows-portable.zip");
        QByteArray sums = sumLine(zip, name);
        Updater::setDownloadOverride(
            [&](const QUrl& url) { return url.path().endsWith(QLatin1String("SHA256SUMS.txt")) ? sums : zip; });
        const QList<Updater::Asset> assets = release({"SHA256SUMS.txt", name});

        Updater updater;
        updater.setProgramFolder(program.path());
        QSignalSpy ready(&updater, &Updater::ready);
        QSignalSpy failed(&updater, &Updater::failed);
        updater.start(assets, 1, Updater::Kind::Portable);
        QTRY_COMPARE(ready.size() + failed.size(), 1);
        QVERIFY2(failed.isEmpty(), qPrintable(failed.value(0).value(0).toString()));
        QCOMPARE(read(program.filePath("ofs.exe")), QByteArray("new program"));
        QCOMPARE(read(program.filePath("engines/mugen/ofs_mugen.dll")), QByteArray("plugin"));

        write(program.filePath("ofs.exe"), "current");
        sums = sumLine("something else", name);
        Updater second;
        second.setProgramFolder(program.path());
        QSignalSpy refused(&second, &Updater::failed);
        second.start(assets, 1, Updater::Kind::Portable);
        QTRY_COMPARE(refused.size(), 1);
        QVERIFY(refused.at(0).at(0).toString().contains(QStringLiteral("doesn't match its checksum")));
        QCOMPARE(read(program.filePath("ofs.exe")), QByteArray("current"));
    }

    // A release file name becomes a file name in the temporary folder, so only plain names are used.
    void unsafeNames()
    {
        int downloads = 0;
        Updater::setDownloadOverride([&](const QUrl&) {
            ++downloads;
            return QByteArray("x");
        });
        for (const char* name : {"..\\..\\OpenFactoryStudio-9-windows-setup.exe", "a/b.exe", "..exe"}) {
            Updater updater;
            QSignalSpy failed(&updater, &Updater::failed);
            updater.start(release({"SHA256SUMS.txt", QString::fromLatin1(name)}), 1, Updater::Kind::Installer);
            QTRY_COMPARE(failed.size(), 1);
        }
        QCOMPARE(downloads, 0);
    }

    void installerAndMissingChecksums()
    {
        int downloads = 0;
        const QByteArray setup("setup bytes");
        const QString name = QStringLiteral("OpenFactoryStudio-9.9.9-windows-setup.exe");
        Updater::setDownloadOverride([&](const QUrl& url) {
            ++downloads;
            return url.path().endsWith(QLatin1String("SHA256SUMS.txt")) ? sumLine(setup, name) : setup;
        });
        Updater unchecked;
        QSignalSpy refused(&unchecked, &Updater::failed);
        unchecked.start(release({name}), 0, Updater::Kind::Installer);
        QTRY_COMPARE(refused.size(), 1);
        QVERIFY(refused.at(0).at(0).toString().contains(QStringLiteral("checksum list")));
        QCOMPARE(downloads, 0);

        Updater updater;
        QSignalSpy ready(&updater, &Updater::ready);
        updater.start(release({"SHA256SUMS.txt", name}), 1, Updater::Kind::Installer);
        QTRY_COMPARE(ready.size(), 1);
        const QString path = ready.at(0).at(0).toString();
        QVERIFY(path.endsWith(name));
        QCOMPARE(read(path), setup);
        QFile::remove(path);
    }
};

QTEST_GUILESS_MAIN(UpdaterTest)
#include "UpdaterTest.moc"
