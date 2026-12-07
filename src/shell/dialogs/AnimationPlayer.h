#pragma once

#include "core/anims/AirDocument.h"

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QRectF>
#include <QWidget>

class QTimer;

namespace OFS {

class Config;
class GraphicsView;
class SpriteDocument;

// The frame follows the time since play started, so players started together stay together.
class AnimationPlayer : public QWidget
{
    Q_OBJECT

public:
    explicit AnimationPlayer(QWidget* parent = nullptr);

    void applySettings(const Config& config);
    // Without sprites only the boxes show.
    void setAnimation(const AirAnimation& animation, const SpriteDocument* sprites);
    void clear();

    const AirAnimation& animation() const { return m_animation; }
    int currentFrame() const { return m_current; }
    bool hasSprite(int frame) const;
    bool hasBoxes() const;
    bool isPlaying() const;
    void setPlaying(bool playing);
    // Stops at the first frame.
    void stop();
    // Zooms so every frame fits, once the player has its size.
    void fit();

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

Q_SIGNALS:
    void frameChanged(int frame);
    void playingChanged(bool playing);

private:
    void tick();
    void showFrame(int frame);
    qint64 tickNow() const;
    int frameAt(qint64 tick) const;

    GraphicsView* m_view = nullptr;
    AirAnimation m_animation;
    QHash<int, QImage> m_images; // by sprite
    QList<int> m_sprites;        // the sprite of each frame, or -1
    QList<QPoint> m_axes;
    QRectF m_canvas;
    int m_current = -1;
    QElapsedTimer m_clock;
    qint64 m_startTick = 0;
    QTimer* m_timer = nullptr;
};

} // namespace OFS
