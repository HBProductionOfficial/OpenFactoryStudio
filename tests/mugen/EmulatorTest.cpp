#include "core/app/AppContext.h"
#include "core/debug/Breakpoints.h"
#include "core/project/Project.h"
#include "core/project/ProjectFile.h"
#include "core/settings/Config.h"
#include "core/sprites/SpriteEdits.h"
#include "core/widgets/RenderSurface.h"
#include "engines/mugen/MugenEngine.h"
#include "engines/mugen/emulator/EmulatorRenderer.h"
#include "engines/mugen/emulator/EmulatorSession.h"
#include "engines/mugen/emulator/EmulatorWidget.h"
#include "fixtures/FixtureFactory.h"
#include "formats/audio/AudioCodec.h"
#include "formats/codecs/Pcx.h"
#include "formats/palette/PaletteFormats.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGroupBox>
#include <QTemporaryDir>
#include <QTest>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>

#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <tuple>

using namespace OFS;
using namespace OFS::Mugen;

namespace {

void writeFile(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

// Common states that start the round, a fight.def, a mugen.cfg, a stage and a test character.
struct EngineFolder
{
    QTemporaryDir dir;
    QString def;

    EngineFolder()
    {
        writeFile(dir.filePath("data/common1.cns"),
                  "[Statedef 5900]\ntype = S\n[State 5900]\ntype = ChangeState\ntrigger1 = 1\nvalue = 0\n"
                  "[Statedef 0]\ntype = S\nphysics = S\nanim = 0\nctrl = 1\n[State 0]\ntype = Null\ntrigger1 = 1\n");
        writeFile(dir.filePath("data/fight.def"), "[Round]\nmatch.wins = 1\nstart.waittime = 3\nctrl.time = 3\n");
        writeFile(dir.filePath("data/mugen.cfg"), "[Options]\ntime = 5\n");
        writeFile(dir.filePath("stages/stage0.def"),
                  "[StageInfo]\nzoffset = 200\n[Camera]\nboundleft = -100\nboundright = 100\n"
                  "[PlayerInfo]\np1startx = -50\np2startx = 50\n[BGdef]\nspr = stage0.sff\n");
        QDir().mkpath(dir.filePath("chars/test"));
        Formats::Test::FixtureFactory fixtures;
        Formats::SffDocument sff = fixtures.sff(Formats::SffVersion::V1, 2, 24);
        Formats::SffSprite& sprite = sff.sprites[0];
        sprite.axisX = std::int16_t(sprite.width / 2);
        sprite.axisY = std::int16_t(sprite.height);
        QVERIFY(sff.save(dir.filePath("chars/test/test.sff").toStdWString()).ok());
        QVERIFY(fixtures.sff(Formats::SffVersion::V1, 1).save(dir.filePath("stages/stage0.sff").toStdWString()).ok());
        writeFile(dir.filePath("chars/test/test.air"), "[Begin Action 0]\n0,0, 0,0, -1\n");
        writeFile(dir.filePath("chars/test/test.cns"), "[Data]\nlife = 1000\n");
        writeFile(dir.filePath("chars/test/test.cmd"), "[Statedef -1]\n");
        def = dir.filePath("chars/test/test.def");
        writeFile(def, "[Info]\nname = \"Tester\"\n[Files]\nsprite = test.sff\nanim = test.air\ncns = test.cns\n"
                       "st = test.cns\ncmd = test.cmd\nstcommon = common1.cns\n");
    }
};

void writeStageSprite(const QString& path, QRgb color, int width = 320, int height = 240)
{
    SpriteDocument sprites;
    Formats::Palette colors(256);
    colors[1] = Formats::rgb(std::uint8_t(qRed(color)), std::uint8_t(qGreen(color)), std::uint8_t(qBlue(color)));
    sprites.palettes() << SpriteDocument::makePalette(1, 1, colors);
    SpriteEntry entry;
    entry.header.axisX = std::int16_t(width / 2);
    entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(
        width, height, std::vector<std::uint8_t>(std::size_t(width) * std::size_t(height), 1), colors));
    entry.palette = sprites.palettes().first();
    sprites.sprites() << entry;
    QVERIFY(sprites.toSff().save(path.toStdWString()).ok());
}

// Sounds as (group, number, level), each holding one constant level.
void writeSounds(const QString& path, const QList<std::tuple<int, int, double>>& sounds)
{
    Formats::SndDocument snd;
    for (const auto& [group, number, value] : sounds) {
        auto wav = Formats::WavFile::fromSamples(std::vector<double>(2000, value), 1, 22050, 16, false);
        QVERIFY(wav);
        Formats::SndSound sound;
        sound.group = group;
        sound.number = number;
        sound.data = wav->write();
        snd.sounds.push_back(std::move(sound));
    }
    QVERIFY(snd.save(path.toStdWString()).ok());
}

void writeMusic(const QString& path, std::size_t frames, std::uint32_t rate)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    Formats::SampleBuffer sine(Formats::SampleType::Float32, 2, rate, frames);
    for (std::size_t f = 0; f < frames; ++f) {
        const float v = 0.5f * float(std::sin(double(f) * 0.05));
        sine.setSample(f, 0, v);
        sine.setSample(f, 1, v);
    }
    Formats::EncodeOptions options;
    options.format = path.endsWith(".ogg") ? Formats::AudioFileFormat::OggVorbis : Formats::AudioFileFormat::Wav;
    QVERIFY(Formats::saveAudio(sine, path.toStdWString(), options).ok());
}

float loudest(const std::vector<float>& samples)
{
    float most = 0;
    for (float v : samples)
        most = std::max(most, std::abs(v));
    return most;
}

// Line numbers on the right.
const char* kDebugCmd = "[Statedef -1]\n"           // 1
                        "[State -1, count]\n"       // 2
                        "type = VarAdd\n"           // 3
                        "trigger1 = 1\n"            // 4
                        "v = 0\n"                   // 5
                        "value = 1\n"               // 6
                        "[State -1, other]\n"       // 7
                        "type = VarAdd\n"           // 8
                        "triggerall = var(0) > 0\n" // 9
                        "trigger1 = 1\n"            // 10
                        "v = 1\n"                   // 11
                        "value = 1\n";              // 12

// Runs `run` while answering each stop of the debugger with the next step of `script`.
void whileStopped(EmulatorWidget& emulator, QList<std::function<void()>> script, const std::function<void()>& run,
                  int* answered = nullptr)
{
    int next = 0;
    QTimer driver;
    driver.setInterval(0);
    QObject::connect(&driver, &QTimer::timeout, [&] {
        if (next < script.size() && emulator.debugState() == Debug::SessionState::Interrupted)
            script[next++]();
    });
    driver.start();
    run();
    driver.stop();
    if (answered)
        *answered = next;
}

int litPixels(const QImage& image)
{
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (qRed(image.pixel(x, y)) || qGreen(image.pixel(x, y)) || qBlue(image.pixel(x, y)))
                ++count;
        }
    }
    return count;
}

// Palette 1,1 and 1,2 colors of the test character.
constexpr QRgb kOwn = qRgb(100, 50, 200);
constexpr QRgb kOther = qRgb(10, 200, 10);

// `cmd` goes after its [Statedef -1], `cns` after its [Data].
void writeSquareCharacter(EngineFolder& engine, const QByteArray& cmd, const QByteArray& cns = QByteArray())
{
    Formats::Test::FixtureFactory fixtures;
    SpriteDocument sprites = SpriteDocument::fromSff(fixtures.sff(Formats::SffVersion::V2, 1, 8));
    Formats::Palette own(256);
    own[1] = Formats::Rgba{100, 50, 200, 255};
    Formats::Palette other(256);
    other[1] = Formats::Rgba{10, 200, 10, 255};
    sprites.palettes() = {SpriteDocument::makePalette(1, 1, own), SpriteDocument::makePalette(1, 2, other)};
    SpriteEdits::setImage(sprites, 0, Formats::Image::indexed(10, 10, std::vector<std::uint8_t>(100, 1), own));
    sprites.sprites()[0].palette = sprites.palettes()[0];
    SpriteEdits::setIdentifiers(sprites, 0, 0, 0);
    SpriteEdits::setAxis(sprites, 0, 5, 10);
    QVERIFY(sprites.toSff().save(engine.dir.filePath("chars/test/test.sff").toStdWString()).ok());
    writeFile(engine.dir.filePath("chars/test/test.air"), "[Begin Action 0]\n0,0, 0,0, -1\n");
    writeFile(engine.dir.filePath("chars/test/test.cmd"), "[Statedef -1]\n" + cmd);
    writeFile(engine.dir.filePath("chars/test/test.cns"), "[Data]\nlife = 1000\n" + cns);
}

std::unique_ptr<Project> startTraining(const EngineFolder& engine, MugenEngine& mugen, EmulatorSession& session)
{
    std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
    if (!project)
        return nullptr;
    EmulatorSession::Options options;
    options.engineDir = engine.dir.path();
    options.training = true;
    QString error;
    if (!session.start(*project, options, &error)) {
        qWarning("%s", qPrintable(error));
        return nullptr;
    }
    for (int i = 0; i < 40 && session.match().roundState() < 2; ++i)
        session.tick({}, {});
    return project;
}

int pixelsOf(const QImage& image, QRgb color, const QRect& area)
{
    int count = 0;
    const QRect inside = area & image.rect();
    for (int y = inside.top(); y <= inside.bottom(); ++y) {
        for (int x = inside.left(); x <= inside.right(); ++x) {
            if ((image.pixel(x, y) & 0xffffff) == (color & 0xffffff))
                ++count;
        }
    }
    return count;
}

int rowsOf(const QImage& image, QRgb color, int x, int top, int bottom)
{
    return pixelsOf(image, color, QRect(QPoint(x, top), QPoint(x, bottom)));
}

bool near(QRgb actual, QRgb expected)
{
    return std::abs(qRed(actual) - qRed(expected)) <= 2 && std::abs(qGreen(actual) - qGreen(expected)) <= 2 &&
           std::abs(qBlue(actual) - qBlue(expected)) <= 2;
}

} // namespace

class EmulatorTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // No sound card needed.
        qputenv("OFS_AUDIO_BACKEND", "null");
    }

    void session()
    {
        EngineFolder engine;
        MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, &error));
        QVERIFY2(project, qPrintable(error));
        QCOMPARE(EmulatorSession::engineFolderOf(engine.def), QDir::cleanPath(engine.dir.path()));
        QCOMPARE(QFileInfo(EmulatorSession::defaultStage(engine.dir.path())).fileName(), QStringLiteral("stage0.def"));

        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = engine.dir.path();
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        QCOMPARE(session.players().size(), std::size_t(2));
        QCOMPARE(session.players()[0].name, QStringLiteral("Tester"));
        QVERIFY(session.players()[0].sprites);
        QCOMPARE(session.match().roundState(), 0);
        QCOMPARE(session.stage().zoffset, 200.f);

        for (int i = 0; i < 200 && session.match().roundState() < 2; ++i)
            session.tick({}, {});
        QCOMPARE(session.match().roundState(), 2);
        QCOMPARE(session.players()[0].character->pos().x(), -50.0);
        QCOMPARE(session.players()[1].character->pos().x(), 50.0);
        QCOMPARE(session.match().roundTime(), 299); // mugen.cfg's 5 counts, from the first tick of the fight

        EmulatorRenderer renderer;
        const QImage frame = renderer.render(session);
        QCOMPARE(frame.size(), QSize(320, 240));
        QVERIFY(litPixels(frame) > 0);
        EmulatorSession idle;
        QCOMPARE(litPixels(renderer.render(idle)), 0);
    }

    // A tick and a drawn frame must leave room for 60 frames a second.
    void kungFuManFrameCost()
    {
        const QString folder = qEnvironmentVariable("OFS_CORPUS_MUGEN");
        if (folder.isEmpty() || !QFileInfo::exists(QDir(folder).filePath("chars/kfm/kfm.def")))
            QSKIP("OFS_CORPUS_MUGEN is not set to a M.U.G.E.N folder with chars/kfm");
        MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(QDir(folder).filePath("chars/kfm/kfm.def"), &error));
        QVERIFY2(project, qPrintable(error));
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = folder;
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        EmulatorRenderer renderer;
        for (int i = 0; i < 200 && session.match().roundState() < 2; ++i)
            session.tick({}, {});
        qint64 tickNs = 0;
        qint64 renderNs = 0;
        QElapsedTimer clock;
        const int frames = 300;
        for (int i = 0; i < frames; ++i) {
            Runtime::InputState p1;
            p1.right = i % 60 < 30;
            p1.x = i % 20 == 0;
            clock.start();
            session.tick(p1, {});
            tickNs += clock.nsecsElapsed();
            clock.start();
            const QImage frame = renderer.render(session);
            renderNs += clock.nsecsElapsed();
            QVERIFY(!frame.isNull());
        }
        const double tickMs = tickNs / 1e6 / frames;
        const double renderMs = renderNs / 1e6 / frames;
        qInfo("a tick %.3f ms, a frame %.3f ms (%d frames)", tickMs, renderMs, frames);
        QVERIFY2(tickMs + renderMs < 1000.0 / 60, "a frame and its tick take longer than 1/60 s");
    }

    void ikemenKungFuMan()
    {
        const QString folder = qEnvironmentVariable("OFS_IKEMEN_DIR");
        if (folder.isEmpty() || !QFileInfo::exists(QDir(folder).filePath("chars/kfm_zss/kfm_zss.def")))
            QSKIP("OFS_IKEMEN_DIR is not set to an Ikemen GO folder with chars/kfm_zss");
        const QString def = QDir(folder).filePath("chars/kfm_zss/kfm_zss.def");
        QCOMPARE(EmulatorSession::engineFolderOf(def), QDir::cleanPath(folder));
        MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(def, &error));
        QVERIFY2(project, qPrintable(error));
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = folder;
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        for (int i = 0; i < 400 && session.match().roundState() < 2; ++i)
            session.tick({}, {});
        QCOMPARE(session.match().roundState(), 2);
        Runtime::Character& p1 = *session.players()[0].character;
        for (int i = 0; i < 120 && !p1.ctrl(); ++i)
            session.tick({}, {});
        QVERIFY(p1.ctrl());
        QCOMPARE(p1.stateNo(), 0);
        // Walking forward is state 20 of common1.cns.zss.
        const double start = p1.pos().x();
        Runtime::InputState right;
        right.right = true;
        for (int i = 0; i < 20; ++i)
            session.tick(right, {});
        QCOMPARE(p1.stateNo(), 20);
        QVERIFY(p1.pos().x() > start + 20);
        for (int i = 0; i < 30; ++i)
            session.tick({}, {});
        QCOMPARE(p1.stateNo(), 0);
        // x is a light punch, state 200 of kfm.zss.
        Runtime::InputState punch;
        punch.x = true;
        session.tick(punch, {});
        session.tick({}, {});
        QCOMPARE(p1.stateNo(), 200);
        QElapsedTimer clock;
        clock.start();
        for (int i = 0; i < 300; ++i)
            session.tick({}, {});
        const double tickMs = clock.nsecsElapsed() / 1e6 / 300;
        qInfo("a tick of the ZSS Kung Fu Man %.3f ms", tickMs);
        QVERIFY(tickMs < 1000.0 / 60);
    }

    void restartIntoTraining()
    {
        const QString folder = qEnvironmentVariable("OFS_CORPUS_MUGEN");
        if (folder.isEmpty() || !QFileInfo::exists(QDir(folder).filePath("chars/kfm/kfm.def")))
            QSKIP("OFS_CORPUS_MUGEN is not set to a M.U.G.E.N folder with chars/kfm");
        MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(QDir(folder).filePath("chars/kfm/kfm.def"), &error));
        QVERIFY2(project, qPrintable(error));
        EmulatorSession session;
        EmulatorRenderer renderer;
        const int seeds =
            qEnvironmentVariableIntValue("OFS_SEED_COUNT") > 0 ? qEnvironmentVariableIntValue("OFS_SEED_COUNT") : 6;
        for (int seed = 1; seed <= seeds; ++seed) {
            for (bool training : {false, true}) {
                EmulatorSession::Options options;
                options.engineDir = folder;
                options.training = training;
                options.seed = std::uint32_t(seed * 7919 + (training ? 1 : 0)) | 1u;
                try {
                    QVERIFY2(session.start(*project, options, &error), qPrintable(error));
                    for (int i = 0; i < 300; ++i) {
                        Runtime::InputState p1;
                        p1.right = i % 60 < 30;
                        p1.x = i % 20 == 0;
                        session.tick(p1, {});
                        if (i % 3 == 0)
                            renderer.render(session);
                    }
                } catch (const std::exception& e) {
                    QFAIL(qPrintable(QStringLiteral("seed %1, training %2: %3").arg(seed).arg(training).arg(e.what())));
                }
            }
        }
    }

    void widgetRestartIntoTraining()
    {
        const QString folder = qEnvironmentVariable("OFS_CORPUS_MUGEN");
        if (folder.isEmpty() || !QFileInfo::exists(QDir(folder).filePath("chars/kfm/kfm.def")))
            QSKIP("OFS_CORPUS_MUGEN is not set to a M.U.G.E.N folder with chars/kfm");
        MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(QDir(folder).filePath("chars/kfm/kfm.def"), &error));
        QVERIFY2(project, qPrintable(error));
        AppContext context;
        QWidget panel;
        auto* mode = new QComboBox(&panel);
        mode->setObjectName("emul_match_mode");
        for (const char* name : {"emul_enemy", "emul_explod_mode", "emul_dummy_ctrl", "emul_dummy_mode",
                                 "emul_guard_mode", "emul_distance", "emul_button_jam"})
            (new QComboBox(&panel))->setObjectName(QString::fromLatin1(name));
        auto* group = new QGroupBox(&panel);
        group->setObjectName("emul_training");
        EmulatorWidget emulator(*project, context);
        emulator.resize(640, 480);
        emulator.show();
        emulator.bindPanel(&panel);
        emulator.setEngineDir(folder);
        const int rounds =
            qEnvironmentVariableIntValue("OFS_SEED_COUNT") > 0 ? qEnvironmentVariableIntValue("OFS_SEED_COUNT") : 2;
        for (int round = 0; round < rounds; ++round) {
            mode->setCurrentIndex(0);
            QVERIFY2(emulator.start(), qPrintable(emulator.lastError()));
            for (int i = 0; i < 300; ++i) {
                emulator.step();
                if (i % 50 == 0)
                    QCoreApplication::processEvents();
            }
            emulator.stop();
            mode->setCurrentIndex(1);
            QVERIFY2(emulator.start(), qPrintable(emulator.lastError()));
            for (int i = 0; i < 210; ++i) {
                emulator.step();
                if (i % 50 == 0)
                    QCoreApplication::processEvents();
            }
            emulator.stop();
        }
    }

    // The renderer once kept drawing the first match's freed sprites.
    void restartDrawsTheNewStage()
    {
        EngineFolder engine;
        writeFile(engine.dir.filePath("stages/stage0.def"),
                  "[StageInfo]\nzoffset = 200\n[Camera]\nboundleft = -100\nboundright = 100\n"
                  "[PlayerInfo]\np1startx = -50\np2startx = 50\n[BGdef]\nspr = stage0.sff\n"
                  "[BG back]\ntype = normal\nspriteno = 0, 0\nstart = 0, 0\n");
        auto writeStage = [&engine](QRgb color) {
            writeStageSprite(engine.dir.filePath("stages/stage0.sff"), color);
        };
        writeStage(qRgb(255, 0, 0));
        MugenEngine mugen;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
        QVERIFY(project);
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = engine.dir.path();
        QString error;
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        EmulatorRenderer renderer;
        QCOMPARE(QColor(renderer.render(session).pixel(160, 20)), QColor(255, 0, 0));
        writeStage(qRgb(0, 0, 255));
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        renderer.clearCache();
        QCOMPARE(QColor(renderer.render(session).pixel(160, 20)), QColor(0, 0, 255));
    }

    void screenFlags()
    {
        EngineFolder engine;
        writeFile(engine.dir.filePath("stages/stage0.def"),
                  "[Info]\nname = \"Red Room\"\n[StageInfo]\nzoffset = 200\n[Camera]\nboundleft = -100\n"
                  "boundright = 100\n[PlayerInfo]\np1startx = -50\np2startx = 50\n[BGdef]\nspr = stage0.sff\n"
                  "[BG back]\ntype = normal\nspriteno = 0, 0\nstart = 0, 0\n");
        writeStageSprite(engine.dir.filePath("stages/stage0.sff"), qRgb(255, 0, 0));
        writeFile(engine.dir.filePath("chars/test/test.cmd"),
                  "[Statedef -1]\n"
                  "[State -1]\ntype = AssertSpecial\ntrigger1 = var(10) = 1\nflag = noBG\n"
                  "[State -1]\ntype = VarSet\ntrigger1 = StageVar(info.name) = \"Red Room\"\nv = 11\nvalue = 1\n");
        MugenEngine mugen;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
        QVERIFY(project);
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = engine.dir.path();
        options.training = true;
        QString error;
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        session.tick({}, {});
        Runtime::Character& p1 = *session.players()[0].character;
        QCOMPARE(p1.var(11), 1);
        EmulatorRenderer renderer;
        QCOMPARE(QColor(renderer.render(session).pixel(160, 20)), QColor(255, 0, 0));
        p1.setVar(10, 1);
        session.tick({}, {});
        QCOMPARE(QColor(renderer.render(session).pixel(160, 20)), QColor(0, 0, 0));
    }

    void unsavedEdits()
    {
        EngineFolder engine;
        MugenEngine mugen;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
        QVERIFY(project);
        CodeFile* cns = project->codeFile(QDir::cleanPath(engine.dir.filePath("chars/test/test.cns")), "states");
        QVERIFY(cns);
        QTextCursor cursor(cns->document());
        cursor.select(QTextCursor::Document);
        cursor.insertText("[Data]\nlife = 600\n");
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = engine.dir.path();
        QString error;
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        QCOMPARE(session.players()[0].character->life(), 600);
    }

    void failures()
    {
        EngineFolder engine;
        MugenEngine mugen;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
        EmulatorSession session;
        QString error;
        QVERIFY(!session.start(*project, {}, &error));
        QVERIFY(error.contains("engine directory"));
    }

    void widget()
    {
        EngineFolder engine;
        MugenEngine mugen;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
        AppContext context;
        EmulatorWidget emulator(*project, context);
        QWidget panel;
        auto* start = new QToolButton(&panel);
        start->setObjectName("emul_start");
        emulator.bindPanel(&panel);
        QCOMPARE(emulator.engineDir(), QDir::cleanPath(engine.dir.path()));
        QVERIFY(start->isEnabled());
        QVERIFY2(emulator.start(), qPrintable(emulator.lastError()));
        QVERIFY(emulator.isRunning());
        QVERIFY(!start->isEnabled());
        for (int i = 0; i < 10; ++i)
            emulator.step();
        QCOMPARE(emulator.frame().size(), QSize(320, 240));
        QCOMPARE(emulator.statusSections().value(2), QStringLiteral("Renderer: ") + Rendering::backendName());
        context.config().setValue(QStringLiteral("show_attack_box"), false);
        context.engineConfig(QStringLiteral("mugen"))
            .setValue(QStringLiteral("clsn_default_collision"), QStringLiteral("1,2,3"));
        EmulatorRenderer::Options look = emulator.renderOptions();
        QVERIFY(!look.attackBoxes);
        QVERIFY(look.collisionBoxes);
        QCOMPARE(look.collisionColor, QColor(1, 2, 3));
        emulator.applySettings();
        emulator.resize(700, 500);
        QCOMPARE(emulator.zoom(), 0);
        QWheelEvent up(QPointF(10, 10), QPointF(10, 10), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                       Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&emulator, &up);
        QCOMPARE(emulator.zoom(), 3);
        QWheelEvent down(QPointF(10, 10), QPointF(10, 10), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier,
                         Qt::NoScrollPhase, false);
        for (int i = 0; i < 3; ++i)
            QCoreApplication::sendEvent(&emulator, &down);
        QCOMPARE(emulator.zoom(), 0);
        // View > Zoom steps the same way, and Actual size and Fit screen size work too.
        EngineWorkspace& workspace = emulator;
        workspace.zoom(EngineWorkspace::Zoom::In);
        QCOMPARE(emulator.zoom(), 3);
        workspace.zoom(EngineWorkspace::Zoom::Out);
        QCOMPARE(emulator.zoom(), 2);
        workspace.zoom(EngineWorkspace::Zoom::Actual);
        QCOMPARE(emulator.zoom(), 1);
        workspace.zoom(EngineWorkspace::Zoom::Out);
        QCOMPARE(emulator.zoom(), 0);
        workspace.zoom(EngineWorkspace::Zoom::Actual);
        workspace.zoom(EngineWorkspace::Zoom::Fit);
        QCOMPARE(emulator.zoom(), 0);
        emulator.stop();
        QVERIFY(!emulator.isRunning());
    }

    void sounds()
    {
        EngineFolder engine;
        writeSounds(engine.dir.filePath("chars/test/test.snd"), {{1, 0, 0.25}});
        writeSounds(engine.dir.filePath("data/common.snd"), {{5, 0, 0.5}});
        writeFile(engine.dir.filePath("data/fight.def"),
                  "[Files]\ncommon.snd = common.snd\n[Round]\nmatch.wins = 1\nstart.waittime = 3\nctrl.time = 3\n");
        writeFile(engine.dir.filePath("chars/test/test.cmd"),
                  "[Statedef -1]\n"
                  "[State -1]\ntype = PlaySnd\ntrigger1 = gametime = 2\nvalue = 1,0\nchannel = 2\n"
                  "[State -1]\ntype = PlaySnd\ntrigger1 = gametime = 3\nvalue = F5,0\n"
                  "[State -1]\ntype = PlaySnd\ntrigger1 = gametime = 4\nvalue = 9,9\n"
                  "[State -1]\ntype = StopSnd\ntrigger1 = gametime = 5\nchannel = 2\n");
        writeFile(engine.def, "[Info]\nname = \"Tester\"\n[Files]\nsprite = test.sff\nanim = test.air\ncns = test.cns\n"
                              "st = test.cns\ncmd = test.cmd\nstcommon = common1.cns\nsound = test.snd\n");
        MugenEngine mugen;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
        QVERIFY(project);
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = engine.dir.path();
        QString error;
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        QVERIFY(session.players()[0].sounds);
        QVERIFY(session.commonSounds());
        QVERIFY(session.sound(session.players()[0].character->id(), false, 1, 0));
        QVERIFY(session.sound(0, true, 5, 0));
        QVERIFY(!session.sound(0, true, 1, 0));

        qputenv("OFS_AUDIO_BACKEND", "null");
        AudioMixer mixer(AudioEngine::Backend::Null);
        QVERIFY(mixer.isAvailable());
        int most = 0;
        for (int i = 0; i < 5; ++i) {
            session.tick({}, {});
            session.playSounds(mixer);
            most = std::max(most, mixer.voices());
        }
        QCOMPARE(most, 4);
        const std::vector<float> out = mixer.mix(1);
        QVERIFY(out[0] > 1.0f && out[0] < 1.4f);
        QVERIFY(std::abs(out[0] - out[1]) < 0.01f);
        session.tick({}, {});
        session.playSounds(mixer);
        QCOMPARE(mixer.voices(), 2);

        const int p1 = session.players()[0].character->id();
        QVERIFY(session.stereoPan(p1, 0, false) < 0);
        QVERIFY(session.stereoPan(p1, 100, false) > session.stereoPan(p1, 0, false));
        QCOMPARE(session.stereoPan(p1, 120, true), 1.f);

        AppContext context;
        EmulatorWidget emulator(*project, context);
        QVERIFY2(emulator.start(), qPrintable(emulator.lastError()));
        QVERIFY(emulator.mixer());
        for (int i = 0; i < 4; ++i)
            emulator.step();
        QVERIFY(emulator.mixer()->voices() > 0);
        emulator.stop();
        QCOMPARE(emulator.mixer()->voices(), 0);
    }

    void stageMusic()
    {
        EngineFolder engine;
        writeMusic(engine.dir.filePath("sound/theme.wav"), 4410, 22050);
        writeFile(engine.dir.filePath("data/mugen.cfg"),
                  "[Options]\ntime = 5\n[Sound]\nMasterVolume = 50\nBGMVolume = 80\n");
        const QByteArray stage = "[StageInfo]\nzoffset = 200\n[Camera]\nboundleft = -100\nboundright = 100\n"
                                 "[PlayerInfo]\np1startx = -50\np2startx = 50\n[BGdef]\nspr = stage0.sff\n";
        writeFile(engine.dir.filePath("stages/stage0.def"),
                  stage + "[Music]\nbgmusic = sound/theme.wav\nbgmvolume = 50\nbgmloopstart = 1000\n"
                          "bgmloopend = 3000\n");
        writeFile(engine.dir.filePath("chars/test/test.cmd"),
                  "[Statedef -1]\n[State -1]\ntype = AssertSpecial\ntrigger1 = gametime >= 20\n"
                  "trigger1 = gametime < 30\nflag = nomusic\n");
        MugenEngine mugen;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
        QVERIFY(project);
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = engine.dir.path();
        QString error;
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        QCOMPARE(QFileInfo(session.stage().music.file).fileName(), QStringLiteral("theme.wav"));
        QCOMPARE(session.stage().music.volume, 0.5f);
        QCOMPARE(session.stage().music.loopStart, qint64(1000));
        QCOMPARE(session.stage().music.loopEnd, qint64(3000));

        AudioMixer mixer(AudioEngine::Backend::Null);
        QVERIFY(mixer.isAvailable());
        session.tick({}, {});
        session.music().waitUntilDecoded();
        session.playSounds(mixer);
        QVERIFY(mixer.hasMusic());
        QVERIFY(!mixer.musicPaused());
        QCOMPARE(mixer.musicVolume(), 0.5f * 0.5f * 0.8f);
        const AudioMixer::MusicOptions playing = mixer.musicOptions();
        QVERIFY(playing.loop);
        QCOMPARE(playing.loopStart, std::size_t(1000));
        QCOMPARE(playing.loopEnd, std::size_t(3000));
        // The file is a fifth of a second long, so after a second it plays in its loop.
        std::vector<float> out = mixer.mix(AudioMixer::Rate);
        QVERIFY(loudest(out) > 0.05f && loudest(out) < 0.11f);
        QVERIFY(mixer.hasMusic());
        QVERIFY(mixer.musicPosition() >= 1000 && mixer.musicPosition() < 3000);

        while (session.match().gameTime() < 25) {
            session.tick({}, {});
            session.playSounds(mixer);
        }
        QVERIFY(mixer.musicPaused());
        const std::size_t held = mixer.musicPosition();
        QCOMPARE(loudest(mixer.mix(100)), 0.f);
        QCOMPARE(mixer.musicPosition(), held);
        while (session.match().gameTime() < 35) {
            session.tick({}, {});
            session.playSounds(mixer);
        }
        QVERIFY(!mixer.musicPaused());
        QVERIFY(loudest(mixer.mix(100)) > 0);

        AppContext context;
        EmulatorWidget emulator(*project, context);
        QVERIFY2(emulator.start(), qPrintable(emulator.lastError()));
        emulator.session().music().waitUntilDecoded();
        emulator.step();
        QVERIFY(emulator.mixer()->hasMusic());
        emulator.stop();
        QVERIFY(!emulator.mixer()->hasMusic());

        // The decoders do not read MIDI.
        writeFile(engine.dir.filePath("stages/stage0.def"), stage + "[Music]\nbgmusic = sound/missing.mp3\n");
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        QVERIFY(session.stage().music.file.isEmpty());
        session.tick({}, {});
        session.playSounds(mixer);
        QVERIFY(!mixer.hasMusic());
        writeFile(engine.dir.filePath("sound/theme.mid"), QByteArray("MThd\0\0\0\6\0\1\0\1\0\x60", 14));
        writeFile(engine.dir.filePath("stages/stage0.def"), stage + "[Music]\nbgmusic = sound/theme.mid\n");
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        QVERIFY(!session.stage().music.file.isEmpty());
        session.tick({}, {});
        session.music().waitUntilDecoded();
        session.playSounds(mixer);
        QVERIFY(!mixer.hasMusic());
    }

    void storyboardMusic()
    {
        EngineFolder engine;
        writeMusic(engine.dir.filePath("story/theme.ogg"), 22050, 44100);
        const QString def = engine.dir.filePath("story/intro.def");
        writeFile(def, "[Info]\nlocalcoord = 320,240\n[SceneDef]\n"
                       "[Scene 0]\nbgm = theme.ogg\nbgm.loop = 1\nbgm.volume = 50\nbgm.loopstart = 100\n"
                       "end.time = 3\n"
                       "[Scene 1]\nend.time = 3\n"
                       "[Scene 2]\nbgm =\nend.time = 3\n");
        MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(def, &error));
        QVERIFY2(project, qPrintable(error));
        StoryboardPlayer story;
        QVERIFY2(story.start(*project, def, engine.dir.path(), &error), qPrintable(error));
        AudioMixer mixer(AudioEngine::Backend::Null);
        story.music().waitUntilDecoded();
        story.playSounds(mixer);
        QVERIFY(mixer.hasMusic());
        QCOMPARE(mixer.musicVolume(), 0.5f);
        QVERIFY(mixer.musicOptions().loop);
        QCOMPARE(mixer.musicOptions().loopStart, std::size_t(100));
        QVERIFY(loudest(mixer.mix(2000)) > 0.1f);
        for (int i = 0; i < 3; ++i) {
            story.tick();
            story.playSounds(mixer);
        }
        QCOMPARE(story.sceneIndex(), 1);
        QVERIFY(mixer.hasMusic());
        for (int i = 0; i < 3; ++i) {
            story.tick();
            story.playSounds(mixer);
        }
        QCOMPARE(story.sceneIndex(), 2);
        QVERIFY(!mixer.hasMusic());
    }

    void motifMusic()
    {
        EngineFolder engine;
        writeMusic(engine.dir.filePath("sound/title.wav"), 2205, 22050);
        const QString system = engine.dir.filePath("data/system.def");
        writeFile(system, "[Info]\nlocalcoord = 320,240\n[Files]\n"
                          "[Music]\ntitle.bgm = sound/title.wav\ntitle.bgm.volume = 70\ntitle.bgm.loop =\n"
                          "title.bgm.loopstart = 100\ntitle.bgm.loopend = 2000\n"
                          "vs.bgm = sound/title.wav\nvs.bgm.loop = 0\n"
                          "[Title Info]\nmenu.pos = 160,150\n[TitleBGdef]\n");
        MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> motif(mugen.openProject(system, &error));
        QVERIFY2(motif, qPrintable(error));
        auto shown = [&](MotifScreen::Screen screen, AudioMixer& mixer) {
            MotifScreen s;
            if (!s.start(*motif, system, engine.dir.path(), screen, &error))
                return false;
            s.music().waitUntilDecoded();
            s.tick({});
            s.playSounds(mixer);
            return true;
        };
        AudioMixer mixer(AudioEngine::Backend::Null);
        QVERIFY2(shown(MotifScreen::Screen::Menu, mixer), qPrintable(error));
        QVERIFY(mixer.hasMusic());
        QCOMPARE(mixer.musicVolume(), 0.7f);
        QVERIFY(mixer.musicOptions().loop);
        QCOMPARE(mixer.musicOptions().loopStart, std::size_t(100));
        QCOMPARE(mixer.musicOptions().loopEnd, std::size_t(2000));
        mixer.mix(10000);
        QVERIFY(mixer.hasMusic());

        AudioMixer versus(AudioEngine::Backend::Null);
        QVERIFY(shown(MotifScreen::Screen::Versus, versus));
        QVERIFY(versus.hasMusic());
        QVERIFY(!versus.musicOptions().loop);
        versus.mix(5000); // past its end (2205 frames at half the mixer's rate)
        QVERIFY(!versus.hasMusic());

        AudioMixer continued(AudioEngine::Backend::Null);
        QVERIFY(shown(MotifScreen::Screen::Continue, continued));
        QVERIFY(!continued.hasMusic());
    }

    void fightScreen()
    {
        EngineFolder engine;
        Formats::Test::FixtureFactory fixtures;
        QVERIFY(fixtures.sff(Formats::SffVersion::V1, 4, 16)
                    .save(engine.dir.filePath("data/fight.sff").toStdWString())
                    .ok());
        writeSounds(engine.dir.filePath("data/fight.snd"), {{0, 1, 0.25}, {1, 0, 0.5}});
        Formats::Palette palette(256);
        palette[1] = Formats::Rgba{255, 255, 255, 255};
        Formats::FntDocument fnt;
        fnt.pcx = *Formats::encodePcx(Formats::Image::indexed(30, 5, std::vector<std::uint8_t>(150, 1), palette));
        fnt.text = "[Def]\nSize = 3,5\nSpacing = 1,0\nColors = 1\nOffset = 0,0\nType = Variable\n[Map]\n";
        for (int digit = 0; digit < 10; ++digit)
            fnt.text += std::to_string(digit) + " " + std::to_string(digit * 3) + " 3\n";
        QVERIFY(fnt.save(engine.dir.filePath("data/digits.fnt").toStdWString()).ok());
        writeFile(engine.dir.filePath("data/fight.def"),
                  "[Files]\nsff = fight.sff\nsnd = fight.snd\nfont1 = digits.fnt\n"
                  "[Lifebar]\np1.pos = 140,12\np1.front.spr = 0,0\np1.range.x = 0,-127\n"
                  "p2.pos = 178,12\np2.front.spr = 0,1\np2.range.x = 0,127\n"
                  "[Time]\npos = 160,23\ncounter.font = 1,0,0\n"
                  "[Round]\nmatch.wins = 1\nstart.waittime = 3\nctrl.time = 3\n"
                  "round.default.offset = 160,100\nround.default.font = 1,0,0\nround.default.text = Round %i\n"
                  "round.default.displaytime = 20\nround1.snd = 0,1\n"
                  "fight.offset = 160,110\nfight.anim = 80\nfight.snd = 1,0\n"
                  "KO.offset = 160,70\nKO.font = 1,0\nKO.text = 0\nKO.displaytime = 30\n"
                  "[Begin Action 80]\n0,2, 0,0, 5\n0,3, 0,0, 5\n");
        writeFile(engine.dir.filePath("chars/test/test.cmd"),
                  "[Statedef -1]\n"
                  "[State -1]\ntype = VarSet\ntrigger1 = roundstate = 2 && pos x > 0 && life = 1000\nv = 0\n"
                  "value = gametime\n"
                  "[State -1]\ntype = LifeAdd\ntrigger1 = roundstate = 2 && pos x > 0 && life = 1000\nvalue = -500\n"
                  "[State -1]\ntype = LifeAdd\ntrigger1 = pos x > 0 && life = 500 && gametime >= var(0) + 20\n"
                  "value = -500\n"
                  "[State -1]\ntype = AssertSpecial\ntrigger1 = var(12) = 1\nflag = nokoslow\n");
        MugenEngine mugen;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
        QVERIFY(project);
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = engine.dir.path();
        QString error;
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        const FightScreen& screen = session.fightScreen();
        QVERIFY(screen.isLoaded());
        QCOMPARE(screen.callTime(), 60);
        QVERIFY(screen.font(1));
        QCOMPARE(screen.font(1)->textWidth("12"), 7);

        auto findText = [](const QList<FightScreen::Item>& items, const QString& text) {
            return std::find_if(items.cbegin(), items.cend(),
                                [&](const FightScreen::Item& i) { return i.font && i.text == text; }) != items.cend();
        };
        auto findSprite = [](const QList<FightScreen::Item>& items, int group, int number) {
            return std::find_if(items.cbegin(), items.cend(), [&](const FightScreen::Item& i) {
                return i.sprites && i.group == group && i.number == number;
            });
        };
        int roundShown = -1;
        int fightShown = -1;
        int fighting = -1;
        QList<int> announced;
        for (int tick = 0; tick < 200 && fighting < 0; ++tick) {
            session.tick({}, {});
            const QList<FightScreen::Item> items = screen.items(session.match(), session.sides());
            if (roundShown < 0 && findText(items, "Round 1"))
                roundShown = tick;
            if (fightShown < 0 && findSprite(items, 0, 2) != items.cend())
                fightShown = tick;
            if (session.match().roundState() == 2)
                fighting = tick;
            for (const FightScreen::Sound& s : screen.sounds())
                announced << s.group;
            // Whole counts left: 4 once the fight starts.
            QVERIFY(findText(items, fighting < 0 ? "5" : "4"));
        }
        QVERIFY(roundShown > 0);
        QCOMPARE(fightShown, roundShown + 60);
        QCOMPARE(fighting, fightShown + 2); // ctrl.time (3) from the call's first tick
        QCOMPARE(announced, QList<int>({0, 1}));

        for (int i = 0; i < 10; ++i)
            session.tick({}, {});
        QCOMPARE(session.players()[1].character->life(), 500);
        QList<FightScreen::Item> items = screen.items(session.match(), session.sides());
        auto front = findSprite(items, 0, 1);
        QVERIFY(front != items.cend() && front->clip);
        QCOMPARE(front->clip->left(), 178.0);
        QCOMPARE(front->clip->width(), 64.0);
        QVERIFY(findSprite(items, 0, 0)->clip->width() == 128.0);

        bool ko = false;
        for (int i = 0; i < 100 && !ko; ++i) {
            session.tick({}, {});
            ko = findText(screen.items(session.match(), session.sides()), "0");
        }
        QVERIFY(ko);
        QCOMPARE(session.match().roundEnd(), Runtime::RoundEnd::KO);
        QCOMPARE(session.match().overClock(), 10);
        QCOMPARE(screen.gameSpeed(session.match()), 0.25f);
        session.players()[0].character->setVar(12, 1);
        session.tick({}, {});
        QCOMPARE(screen.gameSpeed(session.match()), 1.f);
        session.players()[0].character->setVar(12, 0);
        session.tick({}, {});
        QVERIFY(screen.gameSpeed(session.match()) < 0.5f);
        while (session.match().overClock() < 59)
            session.tick({}, {});
        QVERIFY(screen.gameSpeed(session.match()) > 0.9f);
        session.tick({}, {});
        QCOMPARE(screen.gameSpeed(session.match()), 1.f);

        EmulatorRenderer renderer;
        const QImage frame = renderer.render(session);
        QVERIFY(litPixels(frame.copy(0, 0, 320, 40)) > 0);
    }

    void explodModes()
    {
        EngineFolder engine;
        const QString dir = engine.dir.path();
        QVERIFY(!EmulatorSession::isMugen11Engine(dir));
        QCOMPARE(EmulatorSession::explodRules(0, dir), Runtime::ExplodRules::Mugen10);
        writeFile(engine.dir.filePath("data/mugen.cfg"), "[Options]\ntime = 5\n[Video]\nStageFit = 1\n");
        QVERIFY(EmulatorSession::isMugen11Engine(dir));
        QCOMPARE(EmulatorSession::explodRules(0, dir), Runtime::ExplodRules::PlayerVersion);
        QCOMPARE(EmulatorSession::explodRules(1, dir), Runtime::ExplodRules::Mugen10);
        QCOMPARE(EmulatorSession::explodRules(2, dir), Runtime::ExplodRules::Mugen11);
        QCOMPARE(EmulatorSession::explodRules(3, dir), Runtime::ExplodRules::Mugen11);
        QCOMPARE(EmulatorSession::explodRules(4, dir), Runtime::ExplodRules::PlayerVersion);
        MugenEngine mugen;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = dir;
        options.explodMode = 2;
        QString error;
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        QCOMPARE(session.match().explodRules(), Runtime::ExplodRules::Mugen11);
    }

    void training()
    {
        EngineFolder engine;
        MugenEngine mugen;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
        QVERIFY(project);
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = engine.dir.path();
        options.training = true;
        options.trainingOptions.control = TrainingOptions::Control::AI;
        options.trainingOptions.aiLevel = 6;
        QString error;
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        QVERIFY(session.match().noKo());
        QCOMPARE(session.fightScreen().callTime(), 0);
        QCOMPARE(session.players()[1].character->aiLevel(), 6);
        QCOMPARE(session.players()[0].character->aiLevel(), 0);
        for (int i = 0; i < 40 && session.match().roundState() < 2; ++i)
            session.tick({}, {});
        QCOMPARE(session.match().roundState(), 2);
        QCOMPARE(session.match().roundTime(), -1);
        TrainingOptions cooperative;
        session.setTrainingOptions(cooperative);
        QCOMPARE(session.players()[1].character->aiLevel(), 0);
        QCOMPARE(session.training().options().control, TrainingOptions::Control::Cooperative);
    }

    void renderEffects()
    {
        // Var(10) picks the effect the -1 states apply, over a gray EnvColor screen.
        EngineFolder engine;
        Formats::Test::FixtureFactory fixtures;
        SpriteDocument sprites = SpriteDocument::fromSff(fixtures.sff(Formats::SffVersion::V2, 1, 8));
        Formats::Palette own(256);
        own[1] = Formats::Rgba{100, 50, 200, 255};
        Formats::Palette other(256);
        other[1] = Formats::Rgba{10, 200, 10, 255};
        sprites.palettes() = {SpriteDocument::makePalette(1, 1, own), SpriteDocument::makePalette(1, 2, other)};
        SpriteEdits::setImage(sprites, 0, Formats::Image::indexed(10, 10, std::vector<std::uint8_t>(100, 1), own));
        sprites.sprites()[0].palette = sprites.palettes()[0];
        SpriteEdits::setIdentifiers(sprites, 0, 0, 0);
        SpriteEdits::setAxis(sprites, 0, 5, 10);
        QVERIFY(sprites.toSff().save(engine.dir.filePath("chars/test/test.sff").toStdWString()).ok());
        writeFile(engine.dir.filePath("chars/test/test.air"),
                  "[Begin Action 0]\nClsn2: 1\n Clsn2[0] = -20,-30,20,0\n0,0, 0,0, -1\n");
        writeFile(engine.dir.filePath("chars/test/test.cmd"),
                  "[Statedef -1]\n"
                  "[State -1]\ntype = EnvColor\ntrigger1 = 1\nvalue = 200,200,200\ntime = 1\nunder = 1\n"
                  "[State -1]\ntype = PalFX\ntrigger1 = var(10) = 1\nadd = 50,0,0\nmul = 256,128,256\ntime = 1\n"
                  "[State -1]\ntype = Trans\ntrigger1 = var(10) = 2\ntrans = sub\n"
                  "[State -1]\ntype = Trans\ntrigger1 = var(10) = 3\ntrans = add1\n"
                  "[State -1]\ntype = RemapPal\ntrigger1 = var(10) = 4\nsource = 1,1\ndest = 1,2\n"
                  "[State -1]\ntype = RemapPal\ntrigger1 = var(10) != 4\nsource = 1,1\ndest = 1,1\n"
                  "[State -1]\ntype = AfterImage\ntrigger1 = var(10) = 5 && var(11) = 0\ntime = -1\n"
                  "timegap = 1\nframegap = 2\nlength = 10\n"
                  "[State -1]\ntype = VarSet\ntrigger1 = var(10) = 5\nv = 11\nvalue = 1\n"
                  "[State -1]\ntype = PosAdd\ntrigger1 = var(10) = 5 && roundstate = 2\nx = 3\n");
        MugenEngine mugen;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
        QVERIFY(project);
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = engine.dir.path();
        options.training = true;
        QString error;
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        for (int i = 0; i < 40 && session.match().roundState() < 2; ++i)
            session.tick({}, {});
        Runtime::Character& p1 = *session.players()[0].character;
        EmulatorRenderer renderer;
        auto sample = [&](int effect) {
            p1.setVar(10, effect);
            session.tick({}, {});
            session.tick({}, {});
            const QImage frame = renderer.render(session);
            const QPointF at(p1.pos().x() - session.match().cameraX() + 160, p1.pos().y() + 200 - 5);
            return frame.pixel(at.toPoint());
        };
        auto rgb = [](QRgb c) {
            return QList<int>{qRed(c), qGreen(c), qBlue(c)};
        };
        QCOMPARE(rgb(sample(0)), QList<int>({100, 50, 200}));
        // PalFX: (color + add) * mul / 256.
        QCOMPARE(rgb(sample(1)), QList<int>({150, 25, 200}));
        // Subtraction from the gray, and A1: added to the gray darkened by half.
        QCOMPARE(rgb(sample(2)), QList<int>({100, 150, 0}));
        QCOMPARE(rgb(sample(3)), QList<int>({200, 150, 255}));
        QCOMPARE(rgb(sample(4)), QList<int>({10, 200, 10}));
        QCOMPARE(rgb(sample(0)), QList<int>({100, 50, 200}));
        for (int i = 0; i < 6; ++i)
            sample(5);
        QVERIFY(p1.afterImages().size() >= 6);
        const QImage frame = renderer.render(session);
        const int x = int(p1.pos().x() - session.match().cameraX() + 160);
        const QRgb trail = frame.pixel(x - 12, 195);
        QVERIFY(trail != qRgb(200, 200, 200));
        QVERIFY(qBlue(trail) < 200 && qRed(trail) < 100);
        QCOMPARE(rgb(frame.pixel(x, 195)), QList<int>({100, 50, 200}));

        EmulatorRenderer::Options boxes;
        boxes.collisionBoxes = true;
        boxes.collisionColor = QColor(0, 255, 255);
        const QImage withBoxes = renderer.render(session, boxes);
        QCOMPARE(rgb(withBoxes.pixel(x - 20, 200 - 30)), QList<int>({0, 255, 255}));
        QVERIFY(withBoxes.pixel(x, 200 - 30) == qRgb(0, 255, 255));
        QVERIFY(renderer.render(session).pixel(x - 20, 200 - 30) != qRgb(0, 255, 255));
    }

    void actPalettes()
    {
        EngineFolder engine;
        Formats::Test::FixtureFactory fixtures;
        Formats::SffDocument sff = fixtures.sff(Formats::SffVersion::V1, 2, 24);
        sff.sprites[1].samePalette = true;
        sff.sprites[1].paletteIndex = sff.sprites[0].paletteIndex;
        QVERIFY(sff.save(engine.dir.filePath("chars/test/test.sff").toStdWString()).ok());
        Formats::Palette act(256);
        act[1] = Formats::Rgba{1, 2, 3, 255};
        const Formats::Bytes bytes = Formats::writeAct(act, Formats::ActOrder::Reversed);
        writeFile(engine.dir.filePath("chars/test/test.act"),
                  QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())));
        writeFile(engine.def, "[Info]\nname = \"Tester\"\n[Files]\nsprite = test.sff\nanim = test.air\ncns = test.cns\n"
                              "st = test.cns\ncmd = test.cmd\nstcommon = common1.cns\npal1 = test.act\n");
        MugenEngine mugen;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = engine.dir.path();
        QString error;
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        const EmulatorSession::Player& player = session.players()[0];
        QVERIFY(player.acts[0]);
        const auto& entries = player.sprites->sprites();
        const Formats::Palette* palette = session.paletteOf(*player.character, entries[1].group(), entries[1].number());
        QVERIFY(palette);
        QCOMPARE(int((*palette)[1].b), 3);
    }

    void cameraZoom()
    {
        EngineFolder engine;
        writeFile(engine.dir.filePath("stages/stage0.def"),
                  "[StageInfo]\nzoffset = 200\n[Camera]\nboundleft = -200\nboundright = 200\nzoomout = 0.5\n"
                  "zoomin = 1\n[PlayerInfo]\np1startx = -150\np2startx = 150\n[BGdef]\nspr = stage0.sff\n"
                  "[BG back]\ntype = normal\nspriteno = 0, 0\nstart = 0, 0\n");
        writeStageSprite(engine.dir.filePath("stages/stage0.sff"), qRgb(255, 0, 0));
        writeSquareCharacter(engine, "[State -1]\ntype = VarSet\ntrigger1 = 1\nfv = 0\nvalue = CameraZoom\n"
                                     "[State -1]\ntype = Zoom\ntrigger1 = var(10) = 1\nscale = 2\npos = -150, 0\n");
        MugenEngine mugen;
        EmulatorSession session;
        const std::unique_ptr<Project> project = startTraining(engine, mugen, session);
        QVERIFY(project);
        QCOMPARE(session.stage().camera.zoomOut, 0.5f);
        Runtime::Character& p1 = *session.players()[0].character;
        session.tick({}, {});
        session.tick({}, {});
        QCOMPARE(session.match().cameraZoom(), 0.8f); // 320 / (300 + 2 * 50)
        QCOMPARE(p1.fvar(0), 0.8f);
        EmulatorRenderer renderer;
        QImage frame = renderer.render(session);
        // The stage's 320x240 sprite is 256x192 now: from x 32 to 288, and from y 40 down.
        QCOMPARE(QColor(frame.pixel(20, 100)), QColor(0, 0, 0));
        QCOMPARE(QColor(frame.pixel(40, 100)), QColor(255, 0, 0));
        QCOMPARE(QColor(frame.pixel(160, 30)), QColor(0, 0, 0));
        QCOMPARE(QColor(frame.pixel(160, 50)), QColor(255, 0, 0));
        // P1's 10x10 square is 8x8, at 160 + x * 0.8 on the ground line.
        QCOMPARE(pixelsOf(frame, kOwn, QRect(0, 0, 160, 240)), 64);
        QCOMPARE(QColor(frame.pixel(40, 196)), QColor(kOwn));

        // The Zoom controller looks at P1 twice as close, so P1 is in the middle at 16x16.
        p1.setVar(10, 1);
        session.tick({}, {});
        QCOMPARE(session.match().view().scale, 1.6f);
        QCOMPARE(session.match().cameraZoom(), 0.8f);
        frame = renderer.render(session);
        QCOMPARE(pixelsOf(frame, kOwn, QRect(0, 0, 320, 240)), 256);
        QCOMPARE(QColor(frame.pixel(160, 190)), QColor(kOwn));
        p1.setVar(10, 0);
        session.tick({}, {});
        QCOMPARE(pixelsOf(renderer.render(session), kOwn, QRect(0, 0, 160, 240)), 64);
    }

    void stageLocalCoord()
    {
        EngineFolder engine;
        writeFile(engine.dir.filePath("stages/stage0.def"),
                  "[StageInfo]\nzoffset = 400\nlocalcoord = 640, 480\n[Camera]\nboundleft = -300\n"
                  "boundright = 300\n[PlayerInfo]\np1startx = -140\np2startx = 140\n[BGdef]\nspr = stage0.sff\n"
                  "[BG back]\ntype = normal\nspriteno = 0, 0\nstart = 0, 0\n");
        writeStageSprite(engine.dir.filePath("stages/stage0.sff"), qRgb(255, 0, 0), 640, 480);
        writeSquareCharacter(engine, QByteArray());
        MugenEngine mugen;
        EmulatorSession session;
        std::unique_ptr<Project> project = startTraining(engine, mugen, session);
        QVERIFY(project);
        QCOMPARE(session.stage().localScale, 0.5f);
        QCOMPARE(session.stage().zoffset, 200.f);
        QCOMPARE(session.stage().boundLeft, -150.f);
        QCOMPARE(session.stage().p1x, -70.f);
        EmulatorRenderer renderer;
        QImage frame = renderer.render(session);
        QCOMPARE(QColor(frame.pixel(1, 1)), QColor(255, 0, 0));
        QCOMPARE(QColor(frame.pixel(318, 238)), QColor(255, 0, 0));
        QCOMPARE(QColor(frame.pixel(90, 195)), QColor(kOwn));

        // A 1280x720 stage is 320x180 in the game, drawn from the screen's bottom, its ground line 60
        // lower.
        writeFile(engine.dir.filePath("stages/stage0.def"),
                  "[StageInfo]\nzoffset = 640\nlocalcoord = 1280, 720\n[Camera]\nboundleft = -400\n"
                  "boundright = 400\n[PlayerInfo]\np1startx = -280\np2startx = 280\n[BGdef]\nspr = stage0.sff\n"
                  "[BG back]\ntype = normal\nspriteno = 0, 0\nstart = 0, 0\n");
        writeStageSprite(engine.dir.filePath("stages/stage0.sff"), qRgb(0, 0, 255), 1280, 720);
        EmulatorSession wide;
        project = startTraining(engine, mugen, wide);
        QVERIFY(project);
        QCOMPARE(wide.stage().drawShift, 60.f);
        QCOMPARE(wide.stage().zoffset, 220.f); // 640 / 4 + 60
        QCOMPARE(wide.stage().p1x, -70.f);
        frame = renderer.render(wide);
        QCOMPARE(QColor(frame.pixel(160, 50)), QColor(0, 0, 0));
        QCOMPARE(QColor(frame.pixel(160, 70)), QColor(0, 0, 255));
        QCOMPARE(QColor(frame.pixel(1, 238)), QColor(0, 0, 255));
        QCOMPARE(QColor(frame.pixel(90, 215)), QColor(kOwn));

        // overdrawlow 20 shows 5 more game rows.
        writeFile(engine.dir.filePath("stages/stage0.def"),
                  "[StageInfo]\nzoffset = 640\nlocalcoord = 1280, 720\n[Camera]\noverdrawlow = 20\n[BGdef]\n"
                  "spr = stage0.sff\n[BG back]\ntype = normal\nspriteno = 0, 0\nstart = 0, 0\n");
        EmulatorSession raised;
        project = startTraining(engine, mugen, raised);
        QVERIFY(project);
        QCOMPARE(raised.stage().drawShift, 55.f);
        QCOMPARE(raised.stage().zoffset, 215.f);
    }

    void characterLocalCoord()
    {
        EngineFolder engine;
        writeSquareCharacter(engine, QByteArray());
        QFile file(engine.def);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QString def = QString::fromUtf8(file.readAll());
        file.close();
        def.replace(QStringLiteral("[Info]\n"), QStringLiteral("[Info]\nlocalcoord = 640, 480\n"));
        QVERIFY(def.contains(QStringLiteral("localcoord")));
        writeFile(engine.def, def.toUtf8());
        MugenEngine mugen;
        EmulatorSession session;
        const std::unique_ptr<Project> project = startTraining(engine, mugen, session);
        QVERIFY(project);
        const Runtime::Character& p1 = *session.players()[0].character;
        QCOMPARE(p1.scale(), 0.5f);
        QCOMPARE(p1.gamePos().x(), -50.0); // in game units
        QCOMPARE(p1.pos().x(), -100.0);    // in its own units
        EmulatorRenderer renderer;
        const QImage frame = renderer.render(session);
        QCOMPARE(pixelsOf(frame, kOwn, QRect(0, 0, 160, 240)), 25);
    }

    void shadows()
    {
        // Intensity 128 halves the ground's brightness and color = 0,0,100 takes away the blue.
        EngineFolder engine;
        writeFile(engine.dir.filePath("stages/stage0.def"),
                  "[StageInfo]\nzoffset = 200\n[Camera]\nboundleft = -100\nboundright = 100\n"
                  "[PlayerInfo]\np1startx = -50\np2startx = 50\n[Shadow]\nintensity = 128\ncolor = 0, 0, 100\n"
                  "yscale = 0.4\nfade.range = -30, -10\n[BGdef]\nspr = stage0.sff\n"
                  "[BG back]\ntype = normal\nspriteno = 0, 0\nstart = 0, 0\n");
        writeStageSprite(engine.dir.filePath("stages/stage0.sff"), qRgb(200, 200, 200));
        writeSquareCharacter(
            engine, "[State -1]\ntype = AssertSpecial\ntrigger1 = var(10) = 1\nflag = noshadow\n"
                    "[State -1]\ntype = AssertSpecial\ntrigger1 = var(10) = 2\nflag = globalnoshadow\n"
                    "[State -1]\ntype = PosSet\ntrigger1 = var(10) = 3\ny = -20\n"
                    "[State -1]\ntype = PosSet\ntrigger1 = var(10) != 3\ny = 0\n"
                    "[State -1]\ntype = Explod\ntrigger1 = var(10) = 4 && numexplod = 0\nanim = 0\npos = 40, 0\n"
                    "shadow = 0, 200, 0\nremovetime = -1\n"
                    "[State -1]\ntype = Projectile\ntrigger1 = var(10) = 5 && numproj = 0\nprojanim = 0\n"
                    "offset = 70, 0\nprojshadow = -1, 0, 0\n");
        MugenEngine mugen;
        EmulatorSession session;
        const std::unique_ptr<Project> project = startTraining(engine, mugen, session);
        QVERIFY(project);
        Runtime::Character& p1 = *session.players()[0].character;
        EmulatorRenderer renderer;
        auto frameWith = [&](int effect) {
            p1.setVar(10, effect);
            session.tick({}, {});
            session.tick({}, {});
            return renderer.render(session);
        };
        const QRgb ground = qRgb(200, 200, 200);
        const QRgb shadow = qRgb(100, 100, 0);
        // P1's square is x 105 to 114, y 190 to 199.
        QImage frame = frameWith(0);
        QVERIFY(near(frame.pixel(110, 201), shadow));
        QVERIFY(near(frame.pixel(110, 203), shadow));
        QCOMPARE(frame.pixel(110, 206), ground);
        QCOMPARE(frame.pixel(100, 201), ground);
        QVERIFY(near(frame.pixel(210, 201), shadow));
        frame = frameWith(1);
        QCOMPARE(frame.pixel(110, 201), ground);
        QVERIFY(near(frame.pixel(210, 201), shadow));
        frame = frameWith(2);
        QCOMPARE(frame.pixel(110, 201), ground);
        QCOMPARE(frame.pixel(210, 201), ground);
        // 20 pixels up, between fade.range's -30 and -10: half the shadow, and lower down.
        frame = frameWith(3);
        QVERIFY(near(frame.pixel(110, 209), qRgb(150, 150, 100)));
        QCOMPARE(frame.pixel(110, 201), ground);
        // An explod's shadow takes away its own color (shadow = 0,200,0).
        frame = frameWith(4);
        QVERIFY(near(frame.pixel(150, 201), qRgb(100, 0, 100)));
        // projshadow r -1 uses the stage's shadow.
        frame = frameWith(5);
        QVERIFY(near(frame.pixel(180, 201), shadow));

        writeFile(engine.dir.filePath("stages/stage0.def"),
                  "[Info]\nmugenversion = 1.1\n[StageInfo]\nzoffset = 200\n[Camera]\nboundleft = -100\n"
                  "boundright = 100\n[PlayerInfo]\np1startx = -50\np2startx = 50\n[Shadow]\nintensity = 0\n"
                  "color = 0, 0, 100\n[Reflection]\nintensity = 64\n[BGdef]\nspr = stage0.sff\n"
                  "[BG back]\ntype = normal\nspriteno = 0, 0\nstart = 0, 0\n");
        EmulatorSession shiny;
        const std::unique_ptr<Project> again = startTraining(engine, mugen, shiny);
        QVERIFY(again);
        QVERIFY((shiny.stage().shadows.color == std::array<int, 3>{0, 0, 0}));
        QCOMPARE(shiny.stage().shadows.reflection, 64);
        EmulatorRenderer other;
        frame = other.render(shiny);
        QVERIFY(near(frame.pixel(110, 205), qRgb(175, 162, 200)));
        QCOMPARE(frame.pixel(110, 212), ground);
        writeFile(engine.dir.filePath("stages/stage0.def"),
                  "[StageInfo]\nzoffset = 200\n[Reflection]\nreflect = 1\n[BGdef]\nspr = stage0.sff\n");
        EmulatorSession mirrored;
        const std::unique_ptr<Project> third = startTraining(engine, mugen, mirrored);
        QVERIFY(third);
        QCOMPARE(mirrored.stage().shadows.reflection, 128);
    }

    void explodRotation()
    {
        EngineFolder engine;
        writeSquareCharacter(
            engine, "[State -1]\ntype = RemoveExplod\ntrigger1 = var(10) != var(11)\n"
                    "[State -1]\ntype = Explod\ntrigger1 = var(10) = 1 && var(11) != 1\nanim = 0\npos = 0, -60\n"
                    "removetime = -1\n"
                    "[State -1]\ntype = Explod\ntrigger1 = var(10) = 2 && var(11) != 2\nanim = 0\npos = 0, -60\n"
                    "xangle = 60\nremovetime = -1\n"
                    "[State -1]\ntype = Explod\ntrigger1 = var(10) = 3 && var(11) != 3\nanim = 0\npos = 0, -60\n"
                    "yangle = 60\nremovetime = -1\n"
                    "[State -1]\ntype = VarSet\ntrigger1 = 1\nv = 11\nvalue = var(10)\n");
        MugenEngine mugen;
        EmulatorSession session;
        const std::unique_ptr<Project> project = startTraining(engine, mugen, session);
        QVERIFY(project);
        Runtime::Character& p1 = *session.players()[0].character;
        EmulatorRenderer renderer;
        auto frameWith = [&](int explod) {
            p1.setVar(10, explod);
            session.tick({}, {});
            session.tick({}, {});
            return renderer.render(session);
        };
        // At P1 (x -50) 60 pixels up: x 105 to 114, y 130 to 139 unturned.
        QImage frame = frameWith(1);
        QCOMPARE(rowsOf(frame, kOwn, 110, 100, 160), 10);
        QCOMPARE(pixelsOf(frame, kOwn, QRect(80, 100, 60, 60)), 100);
        frame = frameWith(2);
        QVERIFY(std::abs(rowsOf(frame, kOwn, 110, 100, 160) - 5) <= 1);
        QCOMPARE(frame.pixel(110, 138), kOwn);
        QVERIFY(frame.pixel(110, 131) != kOwn);
        frame = frameWith(3);
        QCOMPARE(rowsOf(frame, kOwn, 110, 100, 160), 10);
        const int pixels = pixelsOf(frame, kOwn, QRect(80, 100, 60, 60));
        QVERIFY2(pixels >= 40 && pixels <= 60, qPrintable(QString::number(pixels)));
        QVERIFY(frame.pixel(106, 135) != kOwn);
        QVERIFY(frame.pixel(113, 135) != kOwn);
    }

    void ownPalettes()
    {
        EngineFolder engine;
        writeSquareCharacter(
            engine,
            "[State -1]\ntype = Helper\ntrigger1 = var(10) = 1 && numhelper(5) = 0\nid = 5\nstateno = 1000\n"
            "ownpal = 1\nremappal = 1, 2\npos = 60, 0\n"
            "[State -1]\ntype = Explod\ntrigger1 = var(10) = 1 && numexplod(6) = 0\nid = 6\nanim = 0\npos = 0, -40\n"
            "ownpal = 1\nremappal = 1, 2\nremovetime = -1\n"
            "[State -1]\ntype = Explod\ntrigger1 = var(10) = 1 && numexplod(7) = 0\nid = 7\nanim = 0\npos = 20, -40\n"
            "ownpal = 1\nremovetime = -1\n"
            "[State -1]\ntype = Explod\ntrigger1 = var(10) = 1 && numexplod(8) = 0\nid = 8\nanim = 0\npos = 40, -40\n"
            "removetime = -1\n"
            "[State -1]\ntype = Projectile\ntrigger1 = var(10) = 1 && numproj = 0\nprojanim = 0\noffset = 0, -80\n"
            "ownpal = 1\nremappal = 1, 2\n"
            "[State -1]\ntype = RemapPal\ntrigger1 = var(10) = 2\nsource = 1, 1\ndest = 1, 2\n",
            "[Statedef 1000]\ntype = S\nanim = 0\n[State 1000]\ntype = Null\ntrigger1 = 1\n");
        MugenEngine mugen;
        EmulatorSession session;
        const std::unique_ptr<Project> project = startTraining(engine, mugen, session);
        QVERIFY(project);
        Runtime::Character& p1 = *session.players()[0].character;
        EmulatorRenderer renderer;
        p1.setVar(10, 1);
        session.tick({}, {});
        session.tick({}, {});
        QImage frame = renderer.render(session);
        QCOMPARE(frame.pixel(110, 195), kOwn);
        QCOMPARE(frame.pixel(170, 195), kOther);
        QCOMPARE(frame.pixel(110, 155), kOther);
        QCOMPARE(frame.pixel(130, 155), kOwn);
        QCOMPARE(frame.pixel(150, 155), kOwn);
        QCOMPARE(frame.pixel(110, 115), kOther);
        p1.setVar(10, 2);
        session.tick({}, {});
        frame = renderer.render(session);
        QCOMPARE(frame.pixel(110, 195), kOther);
        QCOMPARE(frame.pixel(170, 195), kOther);
        QCOMPARE(frame.pixel(130, 155), kOwn);
        QCOMPARE(frame.pixel(150, 155), kOther);
        QCOMPARE(frame.pixel(110, 115), kOther);
    }

    void projectileAfterImages()
    {
        EngineFolder engine;
        writeSquareCharacter(engine,
                             "[State -1]\ntype = EnvColor\ntrigger1 = 1\nvalue = 200,200,200\ntime = 1\nunder = 1\n"
                             "[State -1]\ntype = Projectile\ntrigger1 = var(10) = 1 && numproj = 0\nprojanim = 0\n"
                             "offset = 0, -60\nvelocity = 3, 0\nafterimage.time = -1\nafterimage.length = 10\n"
                             "afterimage.framegap = 2\n"
                             "[State -1]\ntype = Projectile\ntrigger1 = var(10) = 2 && numproj = 0\nprojanim = 0\n"
                             "offset = 0, -60\nvelocity = 3, 0\n");
        MugenEngine mugen;
        EmulatorRenderer renderer;
        auto flight = [&](int kind) {
            EmulatorSession session;
            const std::unique_ptr<Project> project = startTraining(engine, mugen, session);
            if (!project)
                return std::pair<QRgb, QRgb>();
            Runtime::Character& p1 = *session.players()[0].character;
            p1.setVar(10, kind);
            for (int i = 0; i < 8; ++i)
                session.tick({}, {});
            const QImage frame = renderer.render(session);
            renderer.clearCache();
            const int x = int(p1.projectiles().at(0).pos.x - session.match().cameraX() + 160);
            return std::pair(frame.pixel(x, 135), frame.pixel(x - 12, 135));
        };
        const auto [shot, trail] = flight(1);
        QCOMPARE(shot, kOwn);
        QVERIFY(trail != qRgb(200, 200, 200));
        QVERIFY(qBlue(trail) < 200 && qRed(trail) < 100);
        const auto [plainShot, behind] = flight(2);
        QCOMPARE(plainShot, kOwn);
        QCOMPARE(behind, qRgb(200, 200, 200));
    }

    void debugger()
    {
        EngineFolder engine;
        writeFile(engine.dir.filePath("chars/test/test.cmd"), kDebugCmd);
        const QString cmd = QDir::cleanPath(engine.dir.filePath("chars/test/test.cmd"));
        const QString common = QDir::cleanPath(engine.dir.filePath("data/common1.cns"));
        MugenEngine mugen;
        std::unique_ptr<Project> project(mugen.openProject(engine.def, nullptr));
        AppContext context;
        Debug::BreakpointList breakpoints;
        EmulatorWidget emulator(*project, context);
        emulator.setBreakpoints(&breakpoints);
        QVERIFY2(emulator.start(), qPrintable(emulator.lastError()));
        QCOMPARE(emulator.debugState(), Debug::SessionState::Running);
        for (int i = 0; i < 30 && emulator.session().match().roundState() < 2; ++i)
            emulator.step();
        const int p1 = emulator.session().players()[0].character->id();
        const int p2 = emulator.session().players()[1].character->id();
        QList<std::pair<QString, int>> lines;
        connect(&emulator, &EngineWorkspace::debugLineChanged, this,
                [&lines](const QString& file, int line) { lines << std::pair(file, line); });

        breakpoints.toggle(cmd, 4);
        auto at = [&emulator]() {
            return emulator.debugger().location().value_or(EmulatorDebugger::Location());
        };
        int answered = 0;
        whileStopped(
            emulator,
            {[&] {
                 QCOMPARE(at().line, 4);
                 QCOMPARE(at().file, cmd);
                 QCOMPARE(at().characterId, p1);
                 QCOMPARE(at().stateNo, -1);
                 QCOMPARE(emulator.debugStack().size(), 2);
                 QCOMPARE(emulator.debugStack().at(0).line, 4);
                 QCOMPARE(emulator.debugStack().at(1).line, 1);
                 const auto var0 = emulator.debugVariable(QStringLiteral("%1.var(0)").arg(p1));
                 QVERIFY(var0);
                 QCOMPARE(var0->type, QStringLiteral("int"));
                 QVERIFY(emulator.debugVariables().size() >= 3);
                 emulator.perform("debug_step_into");
             },
             [&] {
                 QCOMPARE(at().line, 7);
                 emulator.perform("debug_step_over");
             },
             [&] {
                 QCOMPARE(at().line, 9);
                 emulator.perform("debug_step_out");
             },
             [&] {
                 QCOMPARE(at().stateNo, 0);
                 QCOMPARE(at().file, common);
                 emulator.perform("debug_continue");
             },
             [&] {
                 QCOMPARE(at().characterId, p2);
                 QCOMPARE(at().line, 4);
                 breakpoints.removeAll();
                 emulator.perform("debug_continue");
             }},
            [&] { emulator.step(); }, &answered);
        QCOMPARE(answered, 5);
        QCOMPARE(emulator.debugState(), Debug::SessionState::Running);
        QVERIFY(!lines.isEmpty());
        QCOMPARE(lines.first(), std::pair(cmd, 4));
        QCOMPARE(lines.last(), std::pair(QString(), 0));

        Debug::Breakpoint conditional;
        conditional.file = cmd;
        conditional.line = 10;
        conditional.condition = QStringLiteral("var(0) % 2 = 0");
        conditional.ignoreCount = 1;
        conditional.oneShot = true;
        const int number = breakpoints.add(conditional);
        QList<int> stoppedAt;
        whileStopped(
            emulator, {[&] {
                stoppedAt << emulator.session().match().playerById(at().characterId)->var(0);
                emulator.perform("debug_continue");
            }},
            [&] {
                for (int i = 0; i < 6; ++i)
                    emulator.step();
            },
            &answered);
        QCOMPARE(answered, 1);
        QCOMPARE(stoppedAt.size(), 1);
        QCOMPARE(stoppedAt.first() % 2, 0);
        QVERIFY(!breakpoints.find(number)->enabled);
        breakpoints.removeAll();

        Debug::Breakpoint data;
        data.type = Debug::BreakpointType::Memory;
        data.address = QStringLiteral("%1.var(1)").arg(p2);
        breakpoints.add(data);
        int before = 0;
        whileStopped(
            emulator, {[&] {
                QVERIFY(emulator.session().match().playerById(p2)->var(1) != before);
                breakpoints.removeAll();
                emulator.perform("debug_continue");
            }},
            [&] {
                emulator.step();
                before = emulator.session().match().playerById(p2)->var(1);
                emulator.step();
            },
            &answered);
        QCOMPARE(answered, 1);

        emulator.perform("debug_interrupt");
        int time = emulator.session().match().gameTime();
        emulator.step();
        QCOMPARE(emulator.debugState(), Debug::SessionState::Interrupted);
        QVERIFY(!emulator.debugger().location());
        QCOMPARE(emulator.session().match().gameTime(), time);
        emulator.perform("debug_step_frame");
        emulator.step();
        QCOMPARE(emulator.session().match().gameTime(), time + 1);
        emulator.step();
        QCOMPARE(emulator.debugState(), Debug::SessionState::Interrupted);
        QCOMPARE(emulator.session().match().gameTime(), time + 1);
        whileStopped(
            emulator, {[&] {
                QCOMPARE(at().line, 2);
                emulator.perform("debug_continue");
            }},
            [&] {
                emulator.perform("debug_step_into");
                emulator.step();
            },
            &answered);
        QCOMPARE(answered, 1);
        time = emulator.session().match().gameTime();
        emulator.step();
        QCOMPARE(emulator.session().match().gameTime(), time + 1);

        breakpoints.toggle(cmd, 4);
        whileStopped(
            emulator, {[&] {
                emulator.perform("debug_stop");
            }},
            [&] { emulator.step(); }, &answered);
        QCOMPARE(answered, 1);
        QVERIFY(!emulator.isRunning());
        QCOMPARE(emulator.debugState(), Debug::SessionState::None);

        auto* doomed = new EmulatorWidget(*project, context);
        doomed->setBreakpoints(&breakpoints);
        QVERIFY(doomed->start());
        QPointer<EmulatorWidget> watch(doomed);
        whileStopped(
            *doomed, {[&] {
                delete doomed;
            }},
            [&] { doomed->step(); }, &answered);
        QCOMPARE(answered, 1);
        QVERIFY(!watch);
    }

    void otherProjects()
    {
        EngineFolder engine;
        writeFile(engine.dir.filePath("data/fight.def"),
                  "[Lifebar]\np1.pos = 140,12\n[Round]\nmatch.wins = 1\nstart.waittime = 3\nctrl.time = 3\n");
        QCOMPARE(QFileInfo(EmulatorSession::defaultCharacter(engine.dir.path())).fileName(),
                 QStringLiteral("test.def"));
        QVERIFY(EmulatorSession::canPlay("stage"));
        QVERIFY(!EmulatorSession::canPlay("storyboard"));
        MugenEngine mugen;
        QString error;

        const QString stageDef = QDir::cleanPath(engine.dir.filePath("stages/stage0.def"));
        std::unique_ptr<Project> stage(mugen.openProject(stageDef, &error));
        QVERIFY2(stage, qPrintable(error));
        QCOMPARE(stage->typeId(), QStringLiteral("stage"));
        CodeFile* stageText = stage->codeFile(stageDef, "definitions");
        QVERIFY(stageText);
        QTextCursor cursor(stageText->document());
        cursor.select(QTextCursor::Document);
        cursor.insertText("[StageInfo]\nzoffset = 180\n[Camera]\nboundleft = -100\nboundright = 100\n"
                          "[PlayerInfo]\np1startx = -30\np2startx = 30\n[BGdef]\nspr = stage0.sff\n");
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = engine.dir.path();
        QVERIFY2(session.start(*stage, options, &error), qPrintable(error));
        QCOMPARE(session.players()[0].name, QStringLiteral("Tester"));
        QCOMPARE(session.stage().zoffset, 180.f);
        QCOMPARE(session.stage().path, stageDef);

        const QString fightDef = QDir::cleanPath(engine.dir.filePath("data/fight.def"));
        std::unique_ptr<Project> fight(mugen.openProject(fightDef, &error));
        QVERIFY2(fight, qPrintable(error));
        QCOMPARE(fight->typeId(), QStringLiteral("fight"));
        CodeFile* fightText = fight->codeFile(fightDef, "definitions");
        QVERIFY(fightText);
        QTextCursor fightCursor(fightText->document());
        fightCursor.select(QTextCursor::Document);
        fightCursor.insertText("[Lifebar]\np1.pos = 140,12\n[Round]\nmatch.wins = 1\nstart.waittime = 3\n"
                               "ctrl.time = 3\nround.time = 10\n");
        EmulatorSession fighting;
        QVERIFY2(fighting.start(*fight, options, &error), qPrintable(error));
        QCOMPARE(fighting.fightScreen().callTime(), 70);

        AppContext context;
        EmulatorWidget emulator(*stage, context);
        QVERIFY2(emulator.start(), qPrintable(emulator.lastError()));
        emulator.stop();
    }

    void storyboard()
    {
        EngineFolder engine;
        QDir().mkpath(engine.dir.filePath("story"));
        SpriteDocument sprites;
        Formats::Palette colors(256);
        colors[1] = Formats::Rgba{30, 160, 90, 255};
        colors[2] = Formats::Rgba{250, 250, 250, 255};
        sprites.palettes() << SpriteDocument::makePalette(1, 1, colors);
        SpriteEntry square;
        square.header.axisX = 5;
        square.header.axisY = 5;
        square.pixels =
            SpriteDocument::makePixels(Formats::Image::indexed(10, 10, std::vector<std::uint8_t>(100, 1), colors));
        square.palette = sprites.palettes().first();
        sprites.sprites() << square;
        SpriteEntry wide = square;
        wide.header.group = 5;
        wide.pixels =
            SpriteDocument::makePixels(Formats::Image::indexed(40, 4, std::vector<std::uint8_t>(160, 2), colors));
        sprites.sprites() << wide;
        QVERIFY(sprites.toSff().save(engine.dir.filePath("story/intro.sff").toStdWString()).ok());
        writeSounds(engine.dir.filePath("story/intro.snd"), {{1, 0, 0.5}});
        Formats::Palette white(256);
        white[1] = Formats::Rgba{255, 255, 255, 255};
        Formats::FntDocument fnt;
        fnt.pcx = *Formats::encodePcx(Formats::Image::indexed(30, 5, std::vector<std::uint8_t>(150, 1), white));
        fnt.text = "[Def]\nSize = 3,5\nSpacing = 1,0\nColors = 1\nOffset = 0,0\nType = Variable\n[Map]\n";
        for (int digit = 0; digit < 10; ++digit)
            fnt.text += std::to_string(digit) + " " + std::to_string(digit * 3) + " 3\n";
        QVERIFY(fnt.save(engine.dir.filePath("story/digits.fnt").toStdWString()).ok());
        const QString def = engine.dir.filePath("story/intro.def");
        writeFile(def, "[Info]\nlocalcoord = 320,240\n"
                       "[SceneDef]\nspr = intro.sff\nsnd = intro.snd\nfont1 = digits.fnt\n"
                       "[Scene 0]\nclearcolor = 0,0,0\nlayerall.pos = 160,120\nlayer0.anim = 0\n"
                       "layer1.text = \"12\\n34\"\nlayer1.font = 1,0,1\nlayer1.offset = 20,0\nlayer1.textdelay = 2\n"
                       "sound0.value = 1,0\nsound0.starttime = 3\nfadein.time = 10\nend.time = 20\n"
                       "[Scene 1]\nlayer0.anim = 0\nlayer0.starttime = 5\nend.time = 10\nbg.name = sceneBg\n"
                       "[sceneBgDef]\n[sceneBg wide]\ntype = normal\nspriteno = 5,0\nstart = 0,200\n"
                       "[Begin Action 0]\n0,0, 0,0, -1\n");
        MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(def, &error));
        QVERIFY2(project, qPrintable(error));
        QCOMPARE(project->typeId(), QStringLiteral("storyboard"));
        AppContext context;
        EmulatorWidget emulator(*project, context);
        QVERIFY2(emulator.start(), qPrintable(emulator.lastError()));
        QVERIFY(emulator.playsStoryboard());
        const StoryboardPlayer& story = emulator.storyboard();
        QCOMPARE(story.scenes().size(), 2);
        QCOMPARE(story.canvasSize(), QSize(320, 240));
        QImage frame = emulator.frame();
        QCOMPARE(qGreen(frame.pixel(160, 120)), 0);
        for (int i = 0; i < 3; ++i)
            emulator.step();
        QVERIFY(emulator.mixer()->voices() > 0);
        frame = emulator.frame();
        QVERIFY(qGreen(frame.pixel(160, 120)) > 0 && qGreen(frame.pixel(160, 120)) < 160);
        for (int i = 0; i < 9; ++i)
            emulator.step();
        frame = emulator.frame();
        QCOMPARE(qGreen(frame.pixel(160, 120)), 160);
        QVERIFY(qRed(frame.pixel(181, 118)) == 255); // "1" at x 180..182, above the base line
        QVERIFY(qRed(frame.pixel(181, 118 + 6)) == 255);
        for (int i = 0; i < 8; ++i)
            emulator.step();
        QCOMPARE(story.sceneIndex(), 1);
        frame = emulator.frame();
        QCOMPARE(qRed(frame.pixel(160, 198)), 250);
        QCOMPARE(qGreen(frame.pixel(160, 120)), 0);
        for (int i = 0; i < 6; ++i)
            emulator.step();
        QCOMPARE(qGreen(emulator.frame().pixel(160, 120)), 160);
        for (int i = 0; i < 5 && emulator.isRunning(); ++i)
            emulator.step();
        QVERIFY(story.isFinished());
        QVERIFY(!emulator.isRunning());
        QVERIFY(!emulator.frame().isNull());
    }

    void motifScreens()
    {
        EngineFolder engine;
        Formats::Test::FixtureFactory fixtures;
        QVERIFY(
            fixtures.sff(Formats::SffVersion::V1, 1).save(engine.dir.filePath("data/system.sff").toStdWString()).ok());
        writeSounds(engine.dir.filePath("data/system.snd"), {{100, 0, 0.5}, {100, 1, 0.5}});
        const QString system = engine.dir.filePath("data/system.def");
        writeFile(system, "[Info]\nlocalcoord = 320,240\n[Files]\nspr = system.sff\nsnd = system.snd\n"
                          "[Title Info]\nmenu.pos = 160,150\nmenu.item.spacing = 0,13\nmenu.itemname.teamcoop =\n"
                          "menu.window.visibleitems = 3\nmenu.window.margins.y = 12,8\n"
                          "cursor.move.snd = 100,0\ncursor.done.snd = 100,1\n[TitleBGdef]\n");
        MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> motif(mugen.openProject(system, &error));
        QVERIFY2(motif, qPrintable(error));
        QCOMPARE(motif->typeId(), QStringLiteral("motif"));
        MotifScreen menu;
        QVERIFY2(menu.start(*motif, system, engine.dir.path(), MotifScreen::Screen::Menu, &error), qPrintable(error));
        QCOMPARE(menu.menuItems().size(), 10);
        QCOMPARE(menu.menuItems().first(), QStringLiteral("ARCADE"));
        QVERIFY(!menu.menuItems().contains("TEAM CO-OP"));
        qputenv("OFS_AUDIO_BACKEND", "null");
        AudioMixer mixer(AudioEngine::Backend::Null);
        Runtime::InputState up;
        up.up = true;
        menu.tick(up);
        menu.playSounds(mixer);
        QCOMPARE(menu.menuIndex(), 9);
        QCOMPARE(mixer.voices(), 1);
        menu.tick(up);
        QCOMPARE(menu.menuIndex(), 9);
        menu.tick({});
        menu.tick(up);
        QCOMPARE(menu.menuIndex(), 8);
        QCOMPARE(menu.canvasSize(), QSize(320, 240));

        AppContext context;
        EmulatorWidget emulator(*motif, context);
        QWidget panel;
        auto* screens = new QComboBox(&panel);
        screens->setObjectName("emul_screen");
        emulator.bindPanel(&panel);
        QVERIFY(screens->isEnabled());
        QCOMPARE(screens->count(), 6);
        QVERIFY2(emulator.start(), qPrintable(emulator.lastError()));
        QVERIFY(emulator.showsMotif());
        QCOMPARE(emulator.motifScreen().screen(), MotifScreen::Screen::Menu);
        screens->setCurrentIndex(1);
        QCOMPARE(emulator.motifScreen().screen(), MotifScreen::Screen::Versus);
        emulator.step();
        QVERIFY(!emulator.frame().isNull());
        emulator.stop();
        std::unique_ptr<Project> character(mugen.openProject(engine.def, nullptr));
        EmulatorWidget fighter(*character, context);
        QWidget otherPanel;
        auto* off = new QComboBox(&otherPanel);
        off->setObjectName("emul_screen");
        fighter.bindPanel(&otherPanel);
        QVERIFY(!off->isEnabled());
    }

    void kungFuMan()
    {
        // Set OFS_EMULATOR_FRAME to save the frame for a look.
        const QString engineDir = qEnvironmentVariable("OFS_CORPUS_MUGEN");
        const QString def = QDir(engineDir).filePath("chars/kfm/kfm.def");
        if (engineDir.isEmpty() || !QFileInfo::exists(def))
            QSKIP("OFS_CORPUS_MUGEN is not set to a M.U.G.E.N folder with chars/kfm");
        MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(def, &error));
        QVERIFY2(project, qPrintable(error));
        EmulatorSession session;
        EmulatorSession::Options options;
        options.engineDir = EmulatorSession::engineFolderOf(def);
        QVERIFY2(session.start(*project, options, &error), qPrintable(error));
        QVERIFY(session.fightFx());
        QVERIFY(session.stage().sprites);
        const SoundDocument* sounds = session.players()[0].sounds;
        QVERIFY(sounds && sounds->count() > 0);
        const SoundEntry& first = sounds->sounds().first();
        QVERIFY(session.sound(session.players()[0].character->id(), false, first.group, first.number));
        QVERIFY(session.sound(0, true, 5, 0));
        EmulatorRenderer renderer;
        QImage frame;
        const QString out = qEnvironmentVariable("OFS_EMULATOR_FRAME");
        QVERIFY(session.fightScreen().isLoaded());
        bool roundCalled = false;
        bool fightCalled = false;
        for (int i = 0; i < 400 && session.match().roundState() < 2; ++i) {
            session.tick({}, {});
            const QList<FightScreen::Item> items = session.fightScreen().items(session.match(), session.sides());
            for (const FightScreen::Item& item : items) {
                const bool round = item.font && item.text == QLatin1String("Round 1");
                const bool fight = !item.font && item.group == 80;
                if ((round && !roundCalled) || (fight && !fightCalled)) {
                    if (!out.isEmpty())
                        renderer.render(session).scaled(960, 720).save(
                            QString(out).replace(".png", round ? "_round.png" : "_fight.png"));
                }
                roundCalled = roundCalled || round;
                fightCalled = fightCalled || fight;
            }
        }
        QVERIFY(roundCalled);
        QVERIFY(fightCalled);
        QCOMPARE(session.match().roundState(), 2);
        for (int i = 0; i < 30; ++i)
            session.tick({}, {});
        frame = renderer.render(session, true);
        QVERIFY(litPixels(frame) > 320 * 240 / 2);
        if (!out.isEmpty())
            frame.scaled(960, 720).save(out);

        const QString intro = QDir(engineDir).filePath("data/kfm/intro.def");
        if (QFileInfo::exists(intro)) {
            std::unique_ptr<Project> story(mugen.openProject(intro, &error));
            QVERIFY2(story, qPrintable(error));
            StoryboardPlayer player;
            QVERIFY2(player.start(*story, intro, engineDir, &error), qPrintable(error));
            QVERIFY(player.scenes().size() > 1);
            QImage mountains;
            QImage title;
            for (int i = 0; i < 2000 && !player.isFinished(); ++i) {
                player.tick();
                if (i == 150)
                    mountains = player.render();
                if (i == 480)
                    title = player.render();
            }
            QVERIFY(player.isFinished());
            QVERIFY(litPixels(mountains) > 0);
            if (!out.isEmpty()) {
                mountains.scaled(mountains.size() * 2).save(QString(out).replace(".png", "_story1.png"));
                title.scaled(title.size() * 2).save(QString(out).replace(".png", "_story2.png"));
            }
        }

        const QString system = QDir(engineDir).filePath("data/system.def");
        if (QFileInfo::exists(system)) {
            std::unique_ptr<Project> motif(mugen.openProject(system, &error));
            QVERIFY2(motif, qPrintable(error));
            QCOMPARE(motif->typeId(), QStringLiteral("motif"));
            const char* names[] = {"menu", "versus", "continue", "victory", "win", "survival"};
            for (int screen = 0; screen < 6; ++screen) {
                MotifScreen shown;
                QVERIFY2(shown.start(*motif, system, engineDir, MotifScreen::Screen(screen), &error),
                         qPrintable(error));
                Runtime::InputState down;
                down.down = true;
                for (int i = 0; i < 40; ++i)
                    shown.tick(screen == 0 && (i == 20 || i == 22) ? down : Runtime::InputState());
                if (screen == 0) {
                    QVERIFY(shown.menuItems().size() >= 5);
                    QCOMPARE(shown.menuIndex(), 2);
                }
                const QImage picture = shown.render();
                QVERIFY(litPixels(picture) > 0);
                if (!out.isEmpty())
                    picture.scaled(picture.size() * 2)
                        .save(
                            QString(out).replace(".png", QStringLiteral("_%1.png").arg(QLatin1String(names[screen]))));
            }
        }
    }
};

QTEST_MAIN(EmulatorTest)
#include "EmulatorTest.moc"
