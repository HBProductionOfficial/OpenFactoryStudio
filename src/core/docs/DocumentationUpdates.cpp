#include "core/docs/DocumentationUpdates.h"

namespace OFS {

DocumentationUpdates& DocumentationUpdates::instance()
{
    static DocumentationUpdates updates;
    return updates;
}

} // namespace OFS
