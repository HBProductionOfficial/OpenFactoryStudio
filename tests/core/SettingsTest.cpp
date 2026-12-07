#include "core/app/AppContext.h"
#include "core/app/ImageCache.h"
#include "core/settings/Config.h"
#include "core/settings/History.h"
#include "core/settings/KeptItems.h"
#include "core/settings/ShortcutSettings.h"
#include "core/settings/XmlRecordFile.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace OFS;

namespace {

void writeFile(const QString& path, const QByteArray& data)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

QByteArray readFile(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

} // namespace

class SettingsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void recordFileFormat()
    {
        const QByteArray data = XmlRecordFile::serialize(
            QStringLiteral("configuration"), QStringLiteral("config"),
            {XmlRecord{{"name", "a_key"}, {"value", "1"}}, XmlRecord{{"name", "b_key"}, {"value", "x & y"}}});
        QCOMPARE(data, QByteArray("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                  "<configuration>\n"
                                  "    <config name=\"a_key\" value=\"1\"/>\n"
                                  "    <config name=\"b_key\" value=\"x &amp; y\"/>\n"
                                  "</configuration>\n"));

        const QByteArray empty =
            XmlRecordFile::serialize(QStringLiteral("configuration"), QStringLiteral("config"), {});
        QCOMPARE(empty, QByteArray("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<configuration/>\n"));
    }

    void recordFileRoundTrip()
    {
        const QList<XmlRecord> records = {XmlRecord{{"action", "file_open"}, {"keys", "Ctrl+O"}},
                                          XmlRecord{{"action", "file_new"}, {"keys", ""}}};
        const QByteArray data =
            XmlRecordFile::serialize(QStringLiteral("shortcuts"), QStringLiteral("shortcut"), records);
        const auto parsed = XmlRecordFile::parse(data, QStringLiteral("shortcuts"), QStringLiteral("shortcut"));
        QVERIFY(parsed.ok());
        QCOMPARE(parsed.records.size(), 2);
        QCOMPARE(parsed.records[0].value("action"), QStringLiteral("file_open"));
        QCOMPARE(parsed.records[1].value("keys"), QString());
        QVERIFY(parsed.records[1].has("keys"));
    }

    void recordFileRejectsWrongRoot()
    {
        const auto parsed = XmlRecordFile::parse("<other/>", QStringLiteral("configuration"), QStringLiteral("config"));
        QVERIFY(!parsed.ok());
    }

    void configDefaultsAndOverrides()
    {
        QTemporaryDir dir;
        const QString defaults = dir.filePath("defaults.xml");
        const QString user = dir.filePath("user/config.xml");
        writeFile(defaults, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<configuration>\n"
                            "    <config name=\"zoom_level\" value=\"1\"/>\n"
                            "    <config name=\"show_rulers\" value=\"false\"/>\n"
                            "    <config name=\"window_geometry\" value=\"10,20,800,600\"/>\n"
                            "</configuration>\n");

        Config config;
        config.load(defaults, user);
        QCOMPARE(config.intValue("zoom_level"), 1);
        QCOMPARE(config.boolValue("show_rulers", true), false);
        QCOMPARE(config.rectValue("window_geometry"), QRect(10, 20, 800, 600));
        QVERIFY(config.isDefault("zoom_level"));

        QSignalSpy spy(&config, &Config::changed);
        config.setValue("show_rulers", true);
        config.setValue("show_rulers", true);
        config.setValue("unknown_key", QStringLiteral("kept"));
        QCOMPARE(spy.count(), 2);
        QVERIFY(!config.isDefault("show_rulers"));
        QVERIFY(config.save());

        const QByteArray saved = readFile(user);
        QCOMPARE(saved, QByteArray("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<configuration>\n"
                                   "    <config name=\"show_rulers\" value=\"true\"/>\n"
                                   "    <config name=\"unknown_key\" value=\"kept\"/>\n"
                                   "    <config name=\"window_geometry\" value=\"10,20,800,600\"/>\n"
                                   "    <config name=\"zoom_level\" value=\"1\"/>\n"
                                   "</configuration>\n"));

        Config reloaded;
        reloaded.load(defaults, user);
        QCOMPARE(reloaded.value("unknown_key"), QStringLiteral("kept"));
        QCOMPARE(reloaded.boolValue("show_rulers"), true);

        reloaded.reset("show_rulers");
        QCOMPARE(reloaded.boolValue("show_rulers", true), false);
    }

    void configValueEncodings()
    {
        QCOMPARE(Config::encodeBool(true), QStringLiteral("true"));
        QCOMPARE(Config::decodeBool(QStringLiteral(" TRUE "), false), true);
        QCOMPARE(Config::decodeBool(QStringLiteral("garbage"), true), true);
        QCOMPARE(Config::encodeRect(QRect(-5, 3, 100, 50)), QStringLiteral("-5,3,100,50"));
        QCOMPARE(Config::decodeRect(QStringLiteral("1,2,3"), QRect(9, 9, 9, 9)), QRect(9, 9, 9, 9));
        QCOMPARE(Config::encodeColor(QColor(255, 128, 0)), QStringLiteral("255,128,0"));
        QCOMPARE(Config::decodeColor(QStringLiteral(" 0, 255 ,255"), QColor()), QColor(0, 255, 255));
        QCOMPARE(Config::decodeColor(QStringLiteral("1,2"), QColor(Qt::red)), QColor(Qt::red));
        QCOMPARE(Config::decodeColor(QStringLiteral("1,2,300"), QColor(Qt::red)), QColor(Qt::red));
        Config config;
        config.setValue("d", 1.25);
        QCOMPARE(config.value("d"), QStringLiteral("1.25"));
        QCOMPARE(config.intValue("missing", 7), 7);
    }

    // Cache type 2 is Hard disk (few decoded images kept), 1 is Memory (all kept).
    void cacheType()
    {
        AppContext context;
        context.config().setValue(QStringLiteral("cache_type"), QStringLiteral("2"));
        context.applySettings();
        QVERIFY(ImageCache::lowMemory());
        QVERIFY(!ImageCache::full(ImageCache::LowMemoryLimit - 1));
        QVERIFY(ImageCache::full(ImageCache::LowMemoryLimit));
        context.config().setValue(QStringLiteral("cache_type"), QStringLiteral("1"));
        context.applySettings();
        QVERIFY(!ImageCache::lowMemory());
        QVERIFY(!ImageCache::full(100000));
    }

    void shortcuts()
    {
        QTemporaryDir dir;
        const QString defaults = dir.filePath("shortcuts_default.xml");
        const QString user = dir.filePath("shortcuts.xml");
        writeFile(defaults, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<shortcuts>\n"
                            "    <shortcut action=\"file_open\" keys=\"Ctrl+O\"/>\n"
                            "    <shortcut action=\"view_zoomin\" keys=\"Ctrl++\"/>\n"
                            "    <shortcut action=\"code_comment\" keys=\"Ctrl+;\"/>\n"
                            "</shortcuts>\n");
        ShortcutSettings shortcuts;
        shortcuts.load(defaults, user);
        QCOMPARE(shortcuts.keys("file_open"), QKeySequence(Qt::CTRL | Qt::Key_O));
        QCOMPARE(shortcuts.keys("view_zoomin"), QKeySequence(Qt::CTRL | Qt::Key_Plus));
        QCOMPARE(shortcuts.keys("code_comment"), QKeySequence(Qt::CTRL | Qt::Key_Semicolon));
        QVERIFY(shortcuts.keys("not_there").isEmpty());

        shortcuts.setKeys("file_open", QKeySequence());
        shortcuts.setKeys("file_new", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N));
        QVERIFY(shortcuts.save());

        ShortcutSettings reloaded;
        reloaded.load(defaults, user);
        QVERIFY(reloaded.keys("file_open").isEmpty());
        QCOMPARE(ShortcutSettings::toText(reloaded.keys("file_new")), QStringLiteral("Ctrl+Shift+N"));
        QCOMPARE(reloaded.actions().size(), 4);
    }

    void history()
    {
        QTemporaryDir dir;
        History history;
        history.load(dir.filePath("history.xml"));
        history.setMaxEntries(3);
        history.add("A", "C:/chars/a/a.def");
        history.add("B", "C:/chars/b/b.def");
        history.add("C", "C:/chars/c/c.def");
        history.add("A again", "C:/chars/a/a.def");
        history.add("D", "C:/chars/d/d.def");

        QCOMPARE(history.entries().size(), 3);
        QCOMPARE(history.entries()[0], (History::Entry{"D", "C:/chars/d/d.def"}));
        QCOMPARE(history.entries()[1], (History::Entry{"A again", "C:/chars/a/a.def"}));
        QCOMPARE(history.entries()[2], (History::Entry{"C", "C:/chars/c/c.def"}));
        QVERIFY(history.save());

        History reloaded;
        reloaded.load(dir.filePath("history.xml"));
        QCOMPARE(reloaded.entries(), history.entries());
        reloaded.remove("C:/chars/a/a.def");
        QCOMPARE(reloaded.entries().size(), 2);
    }

    void keptItems()
    {
        using Kind = OptimizeItem::Kind;
        QTemporaryDir dir;
        const QString path = dir.filePath("optimize.xml");
        KeptItems kept;
        kept.load(path);
        QSignalSpy changed(&kept, &KeptItems::changed);
        const OptimizeKept animation{Kind::Animation, 9020, 0};
        const OptimizeKept sprite{Kind::Sprite, 9020, 3};
        const OptimizeKept sound{Kind::Sound, 5, 1};
        kept.add("C:/chars/a/a.def", {animation, sprite, animation});
        kept.add("C:/chars/b/b.def", {sound});
        kept.add("C:/chars/b/b.def", {sound});
        QCOMPARE(changed.count(), 2);
        QCOMPARE(kept.of("C:/chars/a/a.def"), (QList<OptimizeKept>{animation, sprite}));
        QCOMPARE(kept.of("C:/chars/x/../a/a.def"), (QList<OptimizeKept>{animation, sprite}));
#if defined(Q_OS_WIN)
        QCOMPARE(kept.of("c:\\Chars\\A\\a.def"), (QList<OptimizeKept>{animation, sprite}));
#endif
        QVERIFY(kept.of("C:/chars/c/c.def").isEmpty());
        QVERIFY(kept.save());
        QVERIFY(readFile(path).contains("kind=\"animation\" number=\"9020\""));

        KeptItems reloaded;
        reloaded.load(path);
        QCOMPARE(reloaded.of("C:/chars/a/a.def"), (QList<OptimizeKept>{animation, sprite}));
        QCOMPARE(reloaded.of("C:/chars/b/b.def"), (QList<OptimizeKept>{sound}));
        reloaded.remove("C:/chars/a/a.def", {animation});
        QCOMPARE(reloaded.of("C:/chars/a/a.def"), (QList<OptimizeKept>{sprite}));
        reloaded.clear();
        QVERIFY(reloaded.of("C:/chars/b/b.def").isEmpty());

        // What it can't keep, or can't read, is left out, and a line again is kept once.
        writeFile(path, "<optimize><keep project=\"C:/x.def\" kind=\"palette\" number=\"1\" index=\"1\"/>"
                        "<keep project=\"C:/x.def\" kind=\"state\" number=\"abc\"/>"
                        "<keep project=\"\" kind=\"state\" number=\"3\"/>"
                        "<keep project=\"C:/x.def\" kind=\"state\" number=\"600\" index=\"4\"/>"
                        "<keep project=\"C:/x.def\" kind=\"state\" number=\"600\"/></optimize>");
        reloaded.load(path);
        QCOMPARE(reloaded.of("C:/x.def"), (QList<OptimizeKept>{OptimizeKept{Kind::State, 600, 0}}));

        // Two copies of the program: each change reads the file first, so neither loses what the other kept.
        KeptItems first;
        KeptItems second;
        first.load(path);
        second.load(path);
        first.add("C:/x.def", {animation});
        QVERIFY(first.save());
        second.add("C:/x.def", {sound});
        QVERIFY(second.save());
        KeptItems both;
        both.load(path);
        QCOMPARE(both.of("C:/x.def"), (QList<OptimizeKept>{OptimizeKept{Kind::State, 600, 0}, animation, sound}));

        writeFile(path, "<optimize><keep project=");
        KeptItems broken;
        broken.load(path);
        QVERIFY(!broken.isReadable());
        broken.add("C:/x.def", {animation});
        QCOMPARE(broken.of("C:/x.def"), (QList<OptimizeKept>{animation}));
        QVERIFY(!broken.save());
        QCOMPARE(readFile(path), QByteArray("<optimize><keep project="));
    }
};

QTEST_GUILESS_MAIN(SettingsTest)
#include "SettingsTest.moc"
