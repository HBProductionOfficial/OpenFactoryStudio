#pragma once

#include "core/CoreExport.h"

#include <QObject>

namespace OFS {

class OFS_CORE_EXPORT DocumentationUpdates : public QObject
{
    Q_OBJECT

public:
    static DocumentationUpdates& instance();

Q_SIGNALS:
    void changed();
};

} // namespace OFS
