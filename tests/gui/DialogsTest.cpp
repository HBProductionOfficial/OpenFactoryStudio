#include "core/Version.h"
#include "core/app/Messages.h"
#include "core/settings/Config.h"
#include "core/tools/ClipboardStore.h"
#include "shell/AppIcon.h"
#include "shell/dialogs/AboutDialog.h"
#include "shell/dialogs/CalculatorDialog.h"
#include "shell/dialogs/ClipboardContainer.h"
#include "shell/dialogs/ModelPreviewDialog.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMimeData>
#include <QOpenGLContext>
#include <QOpenGLWidget>
#include <QPixmap>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QSet>
#include <QSignalSpy>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>

using namespace OFS;

class DialogsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void storedAnswers()
    {
        Config config;
        const QString key = QStringLiteral("showmsg_crop_spr");
        for (const auto& [value, answer] :
             std::initializer_list<std::pair<const char*, StoredAnswer>>{{"", StoredAnswer::Ask},
                                                                         {"0", StoredAnswer::Ask},
                                                                         {"1", StoredAnswer::Always},
                                                                         {"2", StoredAnswer::Never},
                                                                         {"x", StoredAnswer::Never}}) {
            config.setValue(key, QString::fromLatin1(value));
            QCOMPARE(storedAnswer(config, key), answer);
        }
        config.setValue(key, "1");
        QVERIFY(askQuestion(nullptr, config, key, "unused"));
        config.setValue(key, "2");
        QVERIFY(!askQuestion(nullptr, config, key, "unused"));
    }

    // The HiDPI runs of the widget tests set the screen scale they expect.
    void screenScale()
    {
        const QByteArray expected = qgetenv("OFS_EXPECT_DPR");
        if (expected.isEmpty())
            QSKIP("not a HiDPI run");
        QCOMPARE(QGuiApplication::primaryScreen()->devicePixelRatio(), expected.toDouble());
    }

    void about()
    {
        AboutDialog dialog;
        QCOMPARE(dialog.windowTitle(), QStringLiteral("About..."));
        QCOMPARE(dialog.findChild<QLabel*>("name")->text(), QStringLiteral("Open Factory Studio"));
        QVERIFY(dialog.findChild<QLabel*>("name")->font().bold());
        QCOMPARE(dialog.findChild<QLabel*>("ver")->text(),
                 QStringLiteral(OFS_VERSION_STRING " (Qt %1)").arg(QString::fromLatin1(qVersion())));
        QVERIFY(!dialog.findChild<QLabel*>("icon")->pixmap().isNull());
        QCOMPARE(dialog.tabs()->count(), 2);
        QCOMPARE(dialog.tabs()->tabText(0), QStringLiteral("Legal information"));
        QCOMPARE(dialog.tabs()->tabText(1), QStringLiteral("Licenses"));
        QVERIFY(dialog.legalText()->toPlainText().contains(QStringLiteral("GPL-3.0")));
        QVERIFY(dialog.legalText()->toPlainText().contains(QStringLiteral(OFS_HOMEPAGE)));

        QVERIFY(AboutDialog::licenseText().contains(QStringLiteral("GNU GENERAL PUBLIC LICENSE")));
        const QString licenses = dialog.licensesText()->toPlainText();
        QVERIFY(licenses.contains(QStringLiteral("Lua")));
        QVERIFY(licenses.contains(QStringLiteral("Third party notices.pdf")));
        QVERIFY(licenses.contains(QStringLiteral("GNU GENERAL PUBLIC LICENSE")));
        QVERIFY(licenses.trimmed().endsWith(QStringLiteral("END OF TERMS AND CONDITIONS")));
        QVERIFY(!licenses.contains(QStringLiteral("<name of author>")));

        QStringList texts;
        for (const QLabel* label : dialog.findChildren<QLabel*>())
            texts << label->text();
        texts << dialog.legalText()->toPlainText();
        QVERIFY(!texts.join('\n').contains(QStringLiteral("Fighter Factory")));

        auto* buttons = dialog.findChild<QDialogButtonBox*>();
        QVERIFY(buttons->button(QDialogButtonBox::Ok));
    }

    void logoScalesPixelByPixel()
    {
        const QImage logo =
            QImage(QStringLiteral(":/ofs/data/icons/ofs.png")).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QCOMPARE(logo.size(), QSize(32, 32));
        const QList<std::pair<qreal, int>> cases = {{1.0, 64}, {1.25, 64}, {1.5, 96}, {1.75, 96}, {2.0, 128}};
        for (const auto& [ratio, device] : cases) {
            const QPixmap pixmap = AppIcon::pixmap(64, ratio);
            QCOMPARE(pixmap.size(), QSize(device, device));
            QCOMPARE(pixmap.devicePixelRatio(), ratio);
            const QImage image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
            const int scale = device / logo.width();
            for (int y = 0; y < device; ++y) {
                for (int x = 0; x < device; ++x) {
                    if (image.pixel(x, y) != logo.pixel(x / scale, y / scale))
                        QFAIL(qPrintable(QStringLiteral("pixel %1,%2 at %3").arg(x).arg(y).arg(ratio)));
                }
            }
        }
        const QList<QSize> sizes = AppIcon::icon().availableSizes();
        QCOMPARE(sizes.size(), 5);
        QVERIFY(sizes.contains(QSize(32, 32)));
        QVERIFY(sizes.contains(QSize(96, 96)));
        QVERIFY(sizes.contains(QSize(256, 256)));

        AppIcon::Logo label(64, nullptr);
        const qreal ratio = label.devicePixelRatioF();
        QCOMPARE(label.pixmap().devicePixelRatio(), ratio);
        // As if the window had been on a screen at three times the scale before.
        label.setPixmap(AppIcon::pixmap(64, ratio * 3));
        QEvent change(QEvent::DevicePixelRatioChange);
        QApplication::sendEvent(&label, &change);
        QCOMPARE(label.pixmap().devicePixelRatio(), ratio);
        QCOMPARE(label.pixmap().size(), AppIcon::pixmap(64, ratio).size());
    }

    void calculatorLayout()
    {
        Config config;
        CalculatorDialog dialog(&config);
        QCOMPARE(dialog.windowTitle(), QStringLiteral("Calculator"));
        auto* display = dialog.findChild<QLineEdit*>("display");
        QVERIFY(display->isReadOnly());
        QCOMPARE(display->text(), QStringLiteral("0"));
        QVERIFY(display->alignment() & Qt::AlignRight);

        QStringList captions;
        for (const QPushButton* button : dialog.findChildren<QPushButton*>())
            captions << button->text();
        QCOMPARE(captions, (QStringList{"7",  "8",   "9", "/",  "%",   "sqrt", "&&", "4",     "5",    "6", "*",
                                        "**", "sin", "|", "1",  "2",   "3",    "-",  "1/x",   "cos",  "^", "0",
                                        ".",  "±",   "+", "!n", "tan", "~",    "pi", "clear", "back", "="}));
    }

    void calculatorButtonsAndKeys()
    {
        Config config;
        CalculatorDialog dialog(&config);
        auto click = [&dialog](const char* name) {
            QTest::mouseClick(dialog.findChild<QPushButton*>(name), Qt::LeftButton);
        };
        click("digit7");
        click("add");
        click("digit8");
        click("equals");
        QCOMPARE(dialog.display(), QStringLiteral("15"));
        click("sqrt");
        QCOMPARE(dialog.display(), QStringLiteral("3.87298334620742"));
        click("clear");
        QCOMPARE(dialog.display(), QStringLiteral("0"));
        click("digit5");
        click("factorial");
        QCOMPARE(dialog.display(), QStringLiteral("120"));
        click("bitNot");
        QCOMPARE(dialog.display(), QStringLiteral("-121"));

        click("clear");
        QTest::keyClicks(&dialog, "12*3");
        QTest::keyClick(&dialog, Qt::Key_Return);
        QCOMPARE(dialog.display(), QStringLiteral("36"));
        QTest::keyClicks(&dialog, "45");
        QTest::keyClick(&dialog, Qt::Key_Backspace);
        QCOMPARE(dialog.display(), QStringLiteral("4"));
        QTest::keyClick(&dialog, Qt::Key_Delete);
        QCOMPARE(dialog.display(), QStringLiteral("0"));

        QTest::keyClicks(&dialog, "42");
        QTest::keyClick(&dialog, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("42"));
    }

    void calculatorPosition()
    {
        Config config;
        config.setValue("calculator_x", 120);
        config.setValue("calculator_y", 130);
        {
            CalculatorDialog dialog(&config);
            QSignalSpy visible(&dialog, &CalculatorDialog::visibilityChanged);
            dialog.show();
            QVERIFY(QTest::qWaitForWindowExposed(&dialog));
            QCOMPARE(dialog.pos(), QPoint(120, 130));
            dialog.move(140, 150);
            QTRY_COMPARE(config.intValue("calculator_x"), dialog.pos().x());
            QCOMPARE(config.intValue("calculator_y"), dialog.pos().y());
            dialog.hide();
            QCOMPARE(visible.count(), 2);
            QCOMPARE(visible.last().first().toBool(), false);
        }

        config.setValue("calculator_x", 50000);
        CalculatorDialog far(&config);
        far.show();
        QVERIFY(QTest::qWaitForWindowExposed(&far));
        QVERIFY(QGuiApplication::primaryScreen()->availableGeometry().contains(far.pos()));
    }

    void calculatorSingleton()
    {
        QWidget owner;
        CalculatorDialog* first = CalculatorDialog::showCalculator(&owner);
        QVERIFY(first);
        QCOMPARE(CalculatorDialog::showCalculator(&owner), first);
        QCOMPARE(CalculatorDialog::instance(), first);
        QVERIFY(first->isVisible());
    }

    void clipboardContainer()
    {
        ClipboardContainer container;
        QCOMPARE(container.windowTitle(), QStringLiteral("Clipboard"));
        QStringList captions;
        for (const char* name : {"bCut", "bCopy", "bPaste", "bRemove"})
            captions << container.findChild<QPushButton*>(name)->text();
        QCOMPARE(captions, (QStringList{"Cut", "Copy", "Paste", "Remove"}));
        QVERIFY(!container.findChild<QPushButton*>("bPaste")->isEnabled());

        container.setEditActions(nullptr, nullptr, nullptr);
        QClipboard* clipboard = QApplication::clipboard();
        clipboard->setText(QStringLiteral("hello"));
        QTest::mouseClick(container.findChild<QPushButton*>("bCopy"), Qt::LeftButton);
        QCOMPARE(container.store().count(), 1);
        QCOMPARE(container.store().name(0), QStringLiteral("Text: hello"));
        QCOMPARE(container.currentRow(), 0);
        QVERIFY(container.findChild<QPushButton*>("bPaste")->isEnabled());

        QAction cut;
        QAction copy;
        QAction paste;
        int cuts = 0;
        int pastes = 0;
        connect(&cut, &QAction::triggered, this, [&] {
            ++cuts;
            clipboard->setText(QStringLiteral("cut from the editor"));
        });
        connect(&copy, &QAction::triggered, this, [&] {
            auto* data = new QMimeData;
            data->setText(QStringLiteral("frames"));
            data->setData(QStringLiteral("application/x-ofs-frames"), QByteArray("\x01\x02\x03", 3));
            clipboard->setMimeData(data);
        });
        connect(&paste, &QAction::triggered, this, [&] { ++pastes; });
        container.setEditActions(&cut, &copy, &paste);

        container.cut();
        QCOMPARE(cuts, 1);
        QCOMPARE(container.store().count(), 2);
        QCOMPARE(container.store().name(1), QStringLiteral("Text: cut from the editor"));
        container.copy();
        QCOMPARE(container.store().count(), 3);
        QCOMPARE(container.currentRow(), 2);

        clipboard->setText(QStringLiteral("something else"));
        container.paste();
        QCOMPARE(pastes, 1);
        QCOMPARE(clipboard->text(), QStringLiteral("frames"));
        QCOMPARE(clipboard->mimeData()->data(QStringLiteral("application/x-ofs-frames")),
                 QByteArray("\x01\x02\x03", 3));

        QVERIFY(container.store().rename(0, QStringLiteral("Greeting")));
        QCOMPARE(container.store().data(container.store().index(0)).toString(), QStringLiteral("Greeting"));
        QVERIFY(container.putBack(0));
        QCOMPARE(clipboard->text(), QStringLiteral("hello"));
        QCOMPARE(pastes, 1);
        container.setCurrentRow(1);
        QTest::mouseClick(container.findChild<QPushButton*>("bRemove"), Qt::LeftButton);
        QCOMPARE(container.store().count(), 2);
        QCOMPARE(container.store().name(1), QStringLiteral("Text: frames"));
        container.clearAll();
        QCOMPARE(container.store().count(), 0);
        QVERIFY(!container.findChild<QPushButton*>("bRemove")->isEnabled());

        clipboard->clear();
        container.setEditActions(nullptr, nullptr, nullptr);
        container.copy();
        QCOMPARE(container.store().count(), 0);
    }

    void modelPreview()
    {
        ModelPreviewDialog missing(QDir::temp().filePath("none/none.glb"), {}, nullptr);
        QVERIFY(!missing.isLoaded());
        QVERIFY(!missing.findChild<QLabel*>("modelStatus")->text().isEmpty());
        QVERIFY(!missing.findChild<QOpenGLWidget*>("modelView"));

        QTemporaryDir dir;
        QString file = dir.filePath("square.gltf");
        GltfModel::Placement placement;
        const QString ikemen = qEnvironmentVariable("OFS_IKEMEN_DIR");
        if (!ikemen.isEmpty()) {
            file = QDir(ikemen).filePath("stages/stage3d.glb");
            QFile def(QDir(ikemen).filePath("stages/stage3d.def"));
            QVERIFY(def.open(QIODevice::ReadOnly));
            placement = GltfModel::Placement::fromStage(QString::fromUtf8(def.readAll()));
        } else {
            QByteArray bin;
            for (float f :
                 {-1.f, -1.f, -4.f, 1.f, -1.f, -4.f, 1.f, 1.f, -4.f, -1.f, -1.f, -4.f, 1.f, 1.f, -4.f, -1.f, 1.f, -4.f})
                bin.append(reinterpret_cast<const char*>(&f), sizeof f);
            QFile gltf(file);
            QVERIFY(gltf.open(QIODevice::WriteOnly));
            gltf.write(R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],)"
                       R"("meshes":[{"primitives":[{"attributes":{"POSITION":0},"material":0}]}],)"
                       R"("materials":[{"pbrMetallicRoughness":{"baseColorFactor":[0,1,0,1]}}],)"
                       R"("accessors":[{"bufferView":0,"componentType":5126,"count":6,"type":"VEC3"}],)"
                       R"("bufferViews":[{"buffer":0,"byteLength":72}],)"
                       R"("buffers":[{"byteLength":72,"uri":"data:application/octet-stream;base64,)" +
                       bin.toBase64() + R"("}]})");
            gltf.close();
        }
        ModelPreviewDialog dialog(file, placement, nullptr);
        QVERIFY2(dialog.isLoaded(), qPrintable(dialog.error()));
        QVERIFY(dialog.findChild<QLabel*>("modelStatus")->text().contains("triangles"));
        auto* view = dialog.findChild<QOpenGLWidget*>("modelView");
        QVERIFY(view);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto distinctColors = [](const QImage& image) {
            QSet<QRgb> colors;
            for (int y = 0; y < image.height(); y += 7) {
                for (int x = 0; x < image.width(); x += 7)
                    colors.insert(image.pixel(x, y));
            }
            return colors.size();
        };
        const QImage engineView = view->grabFramebuffer();
        if (!view->context() || !view->context()->isValid() || engineView.isNull())
            QSKIP("No OpenGL here to draw the model with.");
        QVERIFY(distinctColors(engineView) > 1);
        dialog.findChild<QRadioButton*>("freeView")->setChecked(true);
        const QImage freeView = view->grabFramebuffer();
        QVERIFY(distinctColors(freeView) > 1);
        if (const QString shots = qEnvironmentVariable("OFS_MODEL_SHOTS"); !shots.isEmpty()) {
            engineView.save(QDir(shots).filePath("engine.png"));
            freeView.save(QDir(shots).filePath("free.png"));
        }
    }

    void clipboardSingleton()
    {
        QWidget owner;
        ClipboardContainer* first = ClipboardContainer::showClipboard(&owner);
        QCOMPARE(ClipboardContainer::showClipboard(&owner), first);
        QCOMPARE(ClipboardContainer::instance(), first);
    }
};

QTEST_MAIN(DialogsTest)
#include "DialogsTest.moc"
