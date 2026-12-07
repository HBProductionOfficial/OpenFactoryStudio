#pragma once

#include "core/engine/Engine.h"

#include <QPointer>
#include <QWidget>

#include <optional>

class QButtonGroup;
class QCheckBox;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QScrollArea;
class QToolButton;

namespace OFS {

class AnimationPlayer;
class AppContext;
class GraphicsView;
class Project;
class SoundPlayer;
class WaveformView;

// One card per copy of the picked item, in its editor's view. A card says only what differs from the first one.
class OptimizeComparePane : public QWidget
{
    Q_OBJECT

public:
    explicit OptimizeComparePane(AppContext* context, QWidget* parent = nullptr);

    // Nothing shows for a null item.
    void showItem(Project* project, const OptimizeItem* item);

Q_SIGNALS:
    void staysChanged(int stays, bool takeAxis, bool takePalette);
    void withSpritesChanged(bool on);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    struct Place
    {
        QString path;
        int position = 0;
        int length = 0;
        QString title;
        QString mustStay;
    };
    struct Card
    {
        int column = 0;
        QLabel* info = nullptr;
        QHBoxLayout* buttons = nullptr;
    };

    QList<Place> places(const OptimizeItem& item) const;
    Card addCard(const Place& place, int copy, QWidget* view);
    QToolButton* addButton(const Card& card, const QString& action, const QString& tip, const QString& name);
    void clearCards();
    void fitViews();
    void showSprites(Project* project, const OptimizeItem& item);
    void showPalettes(Project* project, const OptimizeItem& item);
    void showSounds(Project* project, const OptimizeItem& item);
    void showAnimations(Project* project, const OptimizeItem& item);
    void showCode(Project* project, const OptimizeItem& item);
    void showEdit(Project* project, const OptimizeItem& item);
    void showFile(const OptimizeItem& item);
    void showTakes(Project* project, const OptimizeItem& item);
    void chooseStays(int copy);
    void takesEdited();

    AppContext* m_context = nullptr;
    QLabel* m_title = nullptr;
    QPushButton* m_codeButton = nullptr;
    QLabel* m_check = nullptr;
    QScrollArea* m_scroll = nullptr;
    QWidget* m_cards = nullptr;
    QGridLayout* m_grid = nullptr;
    QButtonGroup* m_staysGroup = nullptr;
    QCheckBox* m_takeAxis = nullptr;
    QCheckBox* m_takePalette = nullptr;
    QCheckBox* m_withSprites = nullptr;
    SoundPlayer* m_player = nullptr;
    QPointer<WaveformView> m_playing;
    QList<QPointer<GraphicsView>> m_views;
    QList<QPointer<AnimationPlayer>> m_players;
    QPointer<Project> m_project;
    std::optional<OptimizeItem> m_item;
    int m_columns = 0;
};

} // namespace OFS
