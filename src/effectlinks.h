#pragma once

#include "mapdocument.h"
#include <set>

namespace EffectLinks
{
struct Selection {
    std::set<size_t> sprites, walls, sectors;
    bool reversed = false;
};

struct Endpoint {
    QPointF position;
    std::optional<size_t> sector;
    std::optional<size_t> wall;
};

struct Link {
    Endpoint from, to;
    bool directed;
};

/** Resolve direct effect connections touching selected sprites, wall sides or sectors.
 * Directed links retain their source-to-target orientation even when inspecting a target.
 */
std::vector<Link> resolve(const MapDocument &doc, const Selection &selection,
                          const std::set<size_t> &hidden = {});
} // namespace EffectLinks
