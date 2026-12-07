#pragma once

#include <QString>

namespace OFS {

// Windows only. Empty elsewhere and when the engine shows no message box.
QString engineMessageBoxText(qint64 processId);

} // namespace OFS
