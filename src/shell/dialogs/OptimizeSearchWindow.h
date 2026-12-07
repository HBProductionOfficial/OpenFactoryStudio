#pragma once

#include <QDialog>

class QLabel;
class QProgressBar;
class QPushButton;

namespace OFS {

struct OptimizeProgress;

// Blocks the windows below from the start, so the project can't close during the search, but shows only after a moment.
class OptimizeSearchWindow : public QDialog
{
public:
    OptimizeSearchWindow(OptimizeProgress& progress, QWidget* parent);

    // Esc and the close button cancel too.
    void reject() override;

private:
    void cancel();
    void follow();

    OptimizeProgress& m_progress;
    QLabel* m_label;
    QProgressBar* m_bar;
    QPushButton* m_cancel;
};

} // namespace OFS
