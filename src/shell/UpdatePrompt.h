#pragma once

#include "shell/Updater.h"

#include <QList>
#include <QString>

#include <functional>

class QWidget;

namespace OFS {

// `closeWindow` closes the main window, asking about unsaved work, and returns false when the user keeps it open.
void offerUpdate(QWidget* parent, const QList<Updater::Asset>& assets, const QString& version, const QString& pageUrl,
                 const std::function<bool()>& closeWindow);

} // namespace OFS
