#pragma once

#include <QIcon>
#include <QLabel>
#include <QPixmap>

// The logo is 32x32 pixel art, so it is only ever drawn bigger by whole multiples, pixel by pixel.
namespace OFS::AppIcon {

QIcon icon();

// The biggest whole multiple that fits in size x size at the device pixel ratio, and never less than 32 pixels.
QPixmap pixmap(int size, qreal ratio);

// Shows the logo at size x size and draws it again when the window moves to a screen with another scale.
class Logo : public QLabel
{
public:
    Logo(int size, QWidget* parent);

protected:
    bool event(QEvent* event) override;

private:
    void refresh();

    int m_size;
};

} // namespace OFS::AppIcon
