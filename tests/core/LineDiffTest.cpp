#include "core/code/LineDiff.h"

#include <QTest>

using namespace OFS;

class LineDiffTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void comparableLine()
    {
        QCOMPARE(OFS::comparableLine(QStringLiteral("  Type = S   ; standing"), QLatin1Char(';')),
                 QStringLiteral("type=s"));
        QCOMPARE(OFS::comparableLine(QStringLiteral("name = \"a;b\" ; x"), QLatin1Char(';')),
                 QStringLiteral("name=\"a;b\""));
        QCOMPARE(OFS::comparableLine(QStringLiteral("value = 1 # zss"), QLatin1Char('#')), QStringLiteral("value=1"));
        // Command names are case sensitive.
        QCOMPARE(OFS::comparableLine(QStringLiteral("Trigger1 = Command = \"QCF_X\""), QLatin1Char(';')),
                 QStringLiteral("trigger1=command=\"QCF_X\""));
    }

    void sameText()
    {
        const LineDiff diff = diffLines({"[Statedef 200]", "type = S", "", "; note"},
                                        {"[statedef 200]  ; idle", "", "TYPE=S"}, QLatin1Char(';'));
        QVERIFY(diff.same());
        QCOMPARE(diff.leftChanged, (QList<bool>{false, false, false, false}));
        QCOMPARE(diff.rightChanged, (QList<bool>{false, false, false}));
    }

    void changedLines()
    {
        const LineDiff diff = diffLines({"[Statedef 300]", "type = S", "ctrl = 1", "anim = 0"},
                                        {"[Statedef 300]", "type = S", "ctrl = 0"}, QLatin1Char(';'));
        QCOMPARE(diff.changes, 2);
        QCOMPARE(diff.leftChanged, (QList<bool>{false, false, true, true}));
        QCOMPARE(diff.rightChanged, (QList<bool>{false, false, true}));
    }

    void movedLine()
    {
        // The longest common run keeps b and c, so only a counts as changed on each side.
        const LineDiff diff = diffLines({"a", "b", "c"}, {"b", "c", "a"}, QLatin1Char(';'));
        QCOMPARE(diff.changes, 1);
        QCOMPARE(diff.leftChanged, (QList<bool>{true, false, false}));
        QCOMPARE(diff.rightChanged, (QList<bool>{false, false, true}));
    }
};

QTEST_MAIN(LineDiffTest)
#include "LineDiffTest.moc"
