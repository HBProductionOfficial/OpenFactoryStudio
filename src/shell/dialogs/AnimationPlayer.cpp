#include "shell/dialogs/AnimationPlayer.h"

#include "core/GameTime.h"
#include "core/settings/Config.h"
#include "core/sprites/QtImages.h"
#include "core/sprites/SpriteDocument.h"
#include "core/widgets/GraphicsView.h"

#include <QTimer>
#include <QTransform>
#include <QVBoxLayout>

#include <algorithm>

namespace OFS {

namespace {

constexpr int PreferredSize = 240;
constexpr int SmallestSize = 120;

QRect boxRect(const AirBox& box)
{
    QRect r;
    const AirBox b = box.normalized();
    r.setCoords(b.left, b.top, b.right, b.bottom);
    return r;
}

QTransform placement(const AirFrame& frame)
{
    QTransform transform;
    transform.translate(frame.x, frame.y);
    transform.rotate(-frame.angle);
    transform.scale(frame.xScale * (frame.flipH ? -1 : 1), frame.yScale * (frame.flipV ? -1 : 1));
    return transform;
}

} // namespace

AnimationPlayer::AnimationPlayer(QWidget* parent)
    : QWidget(parent)
    , m_view(new GraphicsView(this))
    , m_timer(new QTimer(this))
{
    m_view->setObjectName(QStringLiteral("optimizeAnimationView"));
    m_view->setRulersVisible(false);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_view);
    m_timer->setInterval(1000 / TicksPerSecond);
    connect(m_timer, &QTimer::timeout, this, &AnimationPlayer::tick);
}

void AnimationPlayer::applySettings(const Config& config)
{
    m_view->applyGraphicsSettings(config);
    m_view->setBoxesOverCrosses(config.boolValue(QStringLiteral("contact_over_cross"), false));
    m_view->setRulersVisible(false);
}

void AnimationPlayer::setAnimation(const AirAnimation& animation, const SpriteDocument* sprites)
{
    clear();
    m_animation = animation;
    for (int f = 0; f < animation.frames.size(); ++f) {
        const AirFrame& frame = animation.frames.at(f);
        const int index = sprites && frame.group >= 0 ? sprites->findSprite(frame.group, frame.number) : -1;
        QPoint axis;
        if (index >= 0) {
            if (!m_images.contains(index))
                m_images.insert(index, toQImage(sprites->imageRgba(index)));
            const auto& header = sprites->sprites().at(index).header;
            axis = QPoint(header.axisX, header.axisY);
            const QImage& image = m_images.value(index);
            m_canvas |= placement(frame).mapRect(QRectF(-axis.x(), -axis.y(), image.width(), image.height()));
        }
        for (int type : {1, 2}) {
            for (const AirBox& box : animation.boxes(f, type))
                m_canvas |= QRectF(boxRect(box));
        }
        m_sprites << index;
        m_axes << axis;
    }
    m_canvas |= QRectF(-8, -8, 16, 16); // the axis cross
    m_view->setFitArea(m_canvas.adjusted(-8, -8, 8, 8));
    m_view->zoomFit();
    showFrame(m_animation.frames.isEmpty() ? -1 : 0);
    setPlaying(!m_animation.frames.isEmpty() &&
               (m_animation.frames.size() > 1 || m_animation.frames.first().time >= 0));
}

void AnimationPlayer::clear()
{
    m_timer->stop();
    m_animation = {};
    m_images.clear();
    m_sprites.clear();
    m_axes.clear();
    m_canvas = {};
    m_current = -1;
    m_startTick = 0;
    m_view->setImages({});
    m_view->setBoxes({});
}

bool AnimationPlayer::hasSprite(int frame) const
{
    return m_sprites.value(frame, -1) >= 0;
}

bool AnimationPlayer::hasBoxes() const
{
    for (int f = 0; f < m_animation.frames.size(); ++f) {
        if (!m_animation.boxes(f, 1).isEmpty() || !m_animation.boxes(f, 2).isEmpty())
            return true;
    }
    return false;
}

bool AnimationPlayer::isPlaying() const
{
    return m_timer->isActive();
}

void AnimationPlayer::setPlaying(bool playing)
{
    playing = playing && !m_animation.frames.isEmpty();
    if (playing == isPlaying())
        return;
    if (playing) {
        // A frame that shows for ever ends the animation, so playing again starts over.
        if (m_animation.frames.value(m_current).time < 0) {
            m_startTick = 0;
            showFrame(0);
        }
        m_clock.start();
        m_timer->start();
    } else {
        m_startTick = tickNow();
        m_timer->stop();
    }
    Q_EMIT playingChanged(playing);
}

void AnimationPlayer::stop()
{
    setPlaying(false);
    m_startTick = 0;
    showFrame(m_animation.frames.isEmpty() ? -1 : 0);
}

void AnimationPlayer::fit()
{
    m_view->zoomFit();
}

qint64 AnimationPlayer::tickNow() const
{
    return m_startTick + (isPlaying() && m_clock.isValid() ? m_clock.elapsed() * TicksPerSecond / 1000 : 0);
}

int AnimationPlayer::frameAt(qint64 tick) const
{
    const QList<AirFrame>& frames = m_animation.frames;
    if (frames.isEmpty())
        return -1;
    qint64 end = 0;
    for (int f = 0; f < frames.size(); ++f) {
        if (frames.at(f).time < 0)
            return f;
        end += std::max(frames.at(f).time, 1);
        if (tick < end)
            return f;
    }
    const int loop = std::clamp(m_animation.loopStartFrame(), 0, int(frames.size()) - 1);
    qint64 loopLength = 0;
    for (int f = loop; f < frames.size(); ++f)
        loopLength += std::max(frames.at(f).time, 1);
    qint64 into = (tick - end) % loopLength;
    for (int f = loop; f < frames.size(); ++f) {
        into -= std::max(frames.at(f).time, 1);
        if (into < 0)
            return f;
    }
    return int(frames.size()) - 1;
}

void AnimationPlayer::tick()
{
    const int frame = frameAt(tickNow());
    showFrame(frame);
    if (frame >= 0 && m_animation.frames.at(frame).time < 0)
        setPlaying(false);
}

void AnimationPlayer::showFrame(int frame)
{
    if (frame == m_current)
        return;
    m_current = frame;
    QList<GraphicsView::Image> images;
    QList<GraphicsView::Box> boxes;
    if (frame >= 0) {
        const AirFrame& f = m_animation.frames.at(frame);
        if (const int sprite = m_sprites.value(frame, -1); sprite >= 0) {
            const QPoint axis = m_axes.value(frame);
            images << GraphicsView::Image{
                m_images.value(sprite), QPoint(-axis.x(), -axis.y()), 1.0, false, placement(f), {}, {}};
        }
        for (int type : {2, 1}) {
            for (const AirBox& box : m_animation.boxes(frame, type))
                boxes << GraphicsView::Box{boxRect(box), type == 1 ? QColor(255, 0, 0) : QColor(0, 0, 255), false,
                                           false};
        }
    }
    m_view->setImages(images);
    m_view->setBoxes(boxes);
    Q_EMIT frameChanged(frame);
}

QSize AnimationPlayer::sizeHint() const
{
    return {PreferredSize, PreferredSize};
}

QSize AnimationPlayer::minimumSizeHint() const
{
    return {SmallestSize, SmallestSize};
}

} // namespace OFS
