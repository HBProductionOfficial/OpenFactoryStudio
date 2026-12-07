#include "shell/dialogs/LinkIdenticalDialog.h"

#include "core/sprites/QtImages.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace OFS {

namespace {

constexpr int GroupRole = Qt::UserRole + 1;
constexpr int PictureSize = 200;
constexpr int ExpandLimit = 30;

enum Column
{
    SpriteColumn,
    IndexColumn,
    AxisColumn,
    PaletteColumn,
    CheckColumn,
};

QString paletteText(const SpriteDocument& doc, const SpriteEntry& sprite)
{
    // In SFF v1 the sprites of a group have the same palette.
    if (doc.version() == Formats::SffVersion::V1 || !sprite.palette)
        return {};
    return QStringLiteral("%1,%2").arg(sprite.palette->palette.group).arg(sprite.palette->palette.number);
}

} // namespace

LinkIdenticalDialog::LinkIdenticalDialog(const SpriteDocument& doc, const QList<QList<int>>& groups, QWidget* parent)
    : QDialog(parent)
    , m_doc(doc)
    , m_groups(groups)
{
    setWindowTitle(tr("Link identical sprites"));
    auto* summary = new QLabel(tr("These sprites show the same picture. Linked, each picture is stored once when you "
                                  "save. Every sprite keeps its group, number, axis and palette, and changing the "
                                  "picture of one later asks whether the others change too. Untick a group to leave "
                                  "it as it is."),
                               this);
    summary->setWordWrap(true);
    m_tree = new QTreeWidget(this);
    m_tree->setObjectName(QStringLiteral("linkGroups"));
    m_tree->setHeaderLabels({tr("Sprite"), tr("Index"), tr("Axis"), tr("Palette"), tr("Check")});
    m_tree->header()->setStretchLastSection(true);
    QFont bold = m_tree->font();
    bold.setBold(true);
    for (int g = 0; g < m_groups.size(); ++g) {
        const QList<int>& group = m_groups.at(g);
        const SpriteEntry& first = m_doc.sprites().at(group.first());
        auto* top = new QTreeWidgetItem(m_tree);
        top->setText(SpriteColumn,
                     tr("%1,%2 and %3 more").arg(first.group()).arg(first.number()).arg(group.size() - 1));
        top->setData(SpriteColumn, GroupRole, g);
        top->setFlags(top->flags() | Qt::ItemIsUserCheckable);
        top->setCheckState(SpriteColumn, Qt::Checked);
        bool axes = false;
        bool palettes = false;
        for (int index : group) {
            const SpriteEntry& sprite = m_doc.sprites().at(index);
            auto* row = new QTreeWidgetItem(top);
            row->setFlags(row->flags() & ~Qt::ItemIsUserCheckable);
            row->setData(SpriteColumn, GroupRole, g);
            row->setText(SpriteColumn, QStringLiteral("%1,%2").arg(sprite.group()).arg(sprite.number()));
            row->setText(IndexColumn, QString::number(index));
            row->setText(AxisColumn, QStringLiteral("%1,%2").arg(sprite.header.axisX).arg(sprite.header.axisY));
            row->setText(PaletteColumn, paletteText(m_doc, sprite));
            if (index == group.first())
                continue;
            if (sprite.header.axisX != first.header.axisX || sprite.header.axisY != first.header.axisY) {
                row->setFont(AxisColumn, bold);
                axes = true;
            }
            if (paletteText(m_doc, sprite) != paletteText(m_doc, first)) {
                row->setFont(PaletteColumn, bold);
                palettes = true;
            }
        }
        top->setText(CheckColumn, axes && palettes ? tr("Other axes and palettes: each sprite keeps its own.")
                                  : axes           ? tr("Other axes: each sprite keeps its own.")
                                  : palettes       ? tr("Other palettes: each sprite keeps its own.")
                                                   : tr("Same axis and palette."));
        top->setExpanded(m_groups.size() <= ExpandLimit);
    }
    m_tree->resizeColumnToContents(SpriteColumn);
    m_picture = new QLabel(this);
    m_picture->setObjectName(QStringLiteral("linkPicture"));
    m_picture->setAlignment(Qt::AlignCenter);
    m_picture->setMinimumWidth(PictureSize);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, &LinkIdenticalDialog::showPicture);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QPushButton* link = buttons->button(QDialogButtonBox::Ok);
    link->setText(tr("Link checked"));
    link->setObjectName(QStringLiteral("linkChecked"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* middle = new QHBoxLayout;
    middle->addWidget(m_tree, 1);
    middle->addWidget(m_picture);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(summary);
    layout->addLayout(middle, 1);
    layout->addWidget(buttons);
    resize(860, 520);
    if (m_tree->topLevelItemCount() > 0)
        m_tree->setCurrentItem(m_tree->topLevelItem(0));
}

QList<QList<int>> LinkIdenticalDialog::checkedGroups() const
{
    QList<QList<int>> out;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        const QTreeWidgetItem* top = m_tree->topLevelItem(i);
        const int g = top->data(SpriteColumn, GroupRole).toInt();
        if (top->checkState(SpriteColumn) == Qt::Checked && g >= 0 && g < m_groups.size())
            out << m_groups.at(g);
    }
    return out;
}

void LinkIdenticalDialog::showPicture()
{
    const QTreeWidgetItem* item = m_tree->currentItem();
    const int g = item ? item->data(SpriteColumn, GroupRole).toInt() : -1;
    if (g < 0 || g >= m_groups.size()) {
        m_picture->clear();
        return;
    }
    QImage image = toQImage(m_doc.imageRgba(m_groups.at(g).first()));
    if (image.width() > PictureSize || image.height() > PictureSize)
        image = image.scaled(PictureSize, PictureSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    m_picture->setPixmap(QPixmap::fromImage(image));
}

} // namespace OFS
