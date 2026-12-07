#pragma once

#include "core/sprites/SpriteDocument.h"

#include <QDialog>

class QLabel;
class QTreeWidget;

namespace OFS {

// Each sprite keeps its own axis and palette, and a group says when those differ.
class LinkIdenticalDialog : public QDialog
{
    Q_OBJECT

public:
    LinkIdenticalDialog(const SpriteDocument& doc, const QList<QList<int>>& groups, QWidget* parent = nullptr);

    QList<QList<int>> checkedGroups() const;

private:
    void showPicture();

    SpriteDocument m_doc;
    QList<QList<int>> m_groups;
    QTreeWidget* m_tree = nullptr;
    QLabel* m_picture = nullptr;
};

} // namespace OFS
