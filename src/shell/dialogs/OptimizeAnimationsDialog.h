#pragma once

#include "core/anims/AirEdits.h"

#include <QDialog>

class QLabel;
class QPlainTextEdit;
class QTreeWidget;

namespace OFS {

class OptimizeAnimationsDialog : public QDialog
{
    Q_OBJECT

public:
    OptimizeAnimationsDialog(const QStringList& lines, const QList<AirEdits::OptimizeChange>& changes,
                             QWidget* parent = nullptr);

    QList<AirEdits::OptimizeChange> checkedChanges() const;

private:
    void showChange();
    void updateCount();

    QStringList m_lines;
    QList<AirEdits::OptimizeChange> m_changes;
    QTreeWidget* m_tree = nullptr;
    QPlainTextEdit* m_before = nullptr;
    QPlainTextEdit* m_after = nullptr;
    QLabel* m_count = nullptr;
};

} // namespace OFS
