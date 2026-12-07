#pragma once

#include "core/engine/Engine.h"

#include <QDialog>
#include <QPointer>

class QAction;
class QLabel;
class QPushButton;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace OFS {

class AppContext;
class ProjectView;
class OptimizeComparePane;

// Right-click > Always keep takes an unused item off the list for good, and it shows under Kept by you.
class OptimizeProjectDialog : public QDialog
{
    Q_OBJECT

public:
    OptimizeProjectDialog(ProjectView* view, AppContext& context, QWidget* parent = nullptr);

    // Reuses the last search while nothing it depends on changed, unless `fresh` is set.
    // Returns false when Cancel in the search window closed this window.
    bool refresh(bool fresh = false);
    const OptimizeReport& report() const { return m_report; }
    void checkAll(bool checked);
    int applyChecked(bool ask = true);

private:
    void showItem(QTreeWidgetItem* row);
    void rowChanged(QTreeWidgetItem* row, int column);
    void staysChanged(int stays, bool takeAxis, bool takePalette);
    void withSpritesChanged(bool on);
    void updateCount();
    QList<OptimizeItem> checkedItems() const;
    int addKeptRows(QTreeWidgetItem* area, int areaNumber);
    QList<OptimizeKept> selectedToKeep() const;
    QList<OptimizeKept> selectedKept() const;
    void updateKeepActions();
    void keepSelected();
    void stopKeepingSelected();
    void refreshInPlace();
    void showReport(OptimizeReport report);
    OptimizeReport runSearch(bool fresh);
    void closeLater();
    void tickAgain(const QList<OptimizeItem>& checked);
    QString projectPath() const;
    void fitColumns();
    bool eventFilter(QObject* watched, QEvent* event) override;

    AppContext* m_context = nullptr;
    QPointer<ProjectView> m_view;
    OptimizeReport m_report;
    QList<OptimizeKept> m_keptItems;
    QLabel* m_summary = nullptr;
    QToolButton* m_keptButton = nullptr;
    QLabel* m_kept = nullptr;
    QTreeWidget* m_tree = nullptr;
    OptimizeComparePane* m_pane = nullptr;
    QLabel* m_count = nullptr;
    QPushButton* m_apply = nullptr;
    QAction* m_keep = nullptr;
    QAction* m_stopKeeping = nullptr;
    bool m_syncing = false; // while rows follow a row that was ticked
    QList<int> m_wanted;
    bool m_fitting = false;
    bool m_widthsByHand = false;
};

} // namespace OFS
