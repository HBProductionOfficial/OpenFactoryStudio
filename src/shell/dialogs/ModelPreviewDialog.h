#pragma once

#include "core/bg/GltfModel.h"

#include <QDialog>

#include <memory>

class QLabel;

namespace OFS {

class ModelView;

class ModelPreviewDialog : public QDialog
{
    Q_OBJECT

public:
    ModelPreviewDialog(const QString& modelFile, const GltfModel::Placement& placement, QWidget* parent = nullptr);
    ~ModelPreviewDialog() override;

    bool isLoaded() const { return m_model != nullptr; }
    QString error() const { return m_error; }
    // What the view shows: the engine's view at the start of a round, or a view turned with the mouse.
    void setEngineView(bool engineView);

private:
    std::shared_ptr<const GltfModel> m_model;
    QString m_error;
    ModelView* m_view = nullptr;
    QLabel* m_status = nullptr;
};

} // namespace OFS
