#include "shell/dialogs/OptimizeSearchWindow.h"

#include "core/engine/Engine.h"
#include "shell/dialogs/OptimizeProjectDialog.h"

#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace OFS {

namespace {

constexpr int ShowAfterMs = 400;

} // namespace

OptimizeSearchWindow::OptimizeSearchWindow(OptimizeProgress& progress, QWidget* parent)
    : QDialog(parent)
    , m_progress(progress)
    , m_label(new QLabel(OptimizeProjectDialog::tr("Searching the project..."), this))
    , m_bar(new QProgressBar(this))
    , m_cancel(new QPushButton(OptimizeProjectDialog::tr("Cancel"), this))
{
    setObjectName(QStringLiteral("optimizeSearching"));
    setWindowTitle(OptimizeProjectDialog::tr("Optimize project"));
    setWindowModality(Qt::WindowModal);
    m_bar->setRange(0, 0);
    m_bar->setTextVisible(false);
    connect(m_cancel, &QPushButton::clicked, this, &OptimizeSearchWindow::cancel);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(m_label);
    layout->addWidget(m_bar);
    layout->addWidget(m_cancel, 0, Qt::AlignRight);
    setMinimumWidth(360);
    setWindowOpacity(0.0);
    QTimer::singleShot(ShowAfterMs, this, [this] { setWindowOpacity(1.0); });
    auto* poll = new QTimer(this);
    connect(poll, &QTimer::timeout, this, &OptimizeSearchWindow::follow);
    poll->start(100);
}

void OptimizeSearchWindow::reject()
{
    cancel();
}

void OptimizeSearchWindow::cancel()
{
    m_progress.canceled = true;
    m_cancel->setEnabled(false);
    m_label->setText(OptimizeProjectDialog::tr("Stopping..."));
}

void OptimizeSearchWindow::follow()
{
    if (m_progress.canceled)
        return;
    if (const int steps = m_progress.steps; steps > 0) {
        m_bar->setRange(0, steps);
        m_bar->setValue(std::clamp(m_progress.step - 1, 0, steps));
    }
    if (const QString text = m_progress.text(); !text.isEmpty())
        m_label->setText(text);
}

} // namespace OFS
