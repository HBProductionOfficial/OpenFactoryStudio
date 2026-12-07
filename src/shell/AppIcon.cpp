#include "shell/AppIcon.h"

#include <QEvent>
#include <QImage>

#include <algorithm>

namespace OFS::AppIcon {

namespace {

QImage logo()
{
    return QImage(QStringLiteral(":/ofs/data/icons/ofs.png"));
}

QPixmap times(const QImage& image, int scale)
{
    return QPixmap::fromImage(image.scaled(image.size() * scale, Qt::IgnoreAspectRatio, Qt::FastTransformation));
}

} // namespace

QIcon icon()
{
    const QImage image = logo();
    QIcon icon;
    if (image.isNull())
        return icon;
    // Qt averages the 32 for smaller sizes and the next one up for in-between sizes.
    for (int scale : {1, 2, 3, 4, 8})
        icon.addPixmap(times(image, scale));
    return icon;
}

QPixmap pixmap(int size, qreal ratio)
{
    const QImage image = logo();
    if (image.isNull())
        return {};
    QPixmap pixmap = times(image, std::max(1, int(size * ratio) / image.width()));
    pixmap.setDevicePixelRatio(ratio);
    return pixmap;
}

Logo::Logo(int size, QWidget* parent)
    : QLabel(parent)
    , m_size(size)
{
    refresh();
}

bool Logo::event(QEvent* event)
{
    if (event->type() == QEvent::Show || event->type() == QEvent::DevicePixelRatioChange)
        refresh();
    return QLabel::event(event);
}

void Logo::refresh()
{
    const qreal ratio = devicePixelRatioF();
    if (pixmap().isNull() || pixmap().devicePixelRatio() != ratio)
        setPixmap(AppIcon::pixmap(m_size, ratio));
}

} // namespace OFS::AppIcon
