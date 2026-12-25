#pragma once
#include "mapdocument.h"

// Recovery's binary layout depends on this order. Prefab JSON uses the same
// fields by name. Keep the TROR additions optional for legacy snapshots.
namespace DocumentFields
{
template <class Visitor> void visit(MapDocument::Vertex &value, Visitor field, bool)
{
    field("position", value.position);
}

template <class Visitor> void visit(MapDocument::WallSideRef &value, Visitor field, bool)
{
    field("wall", value.wall);
    field("reversed", value.reversed);
}

template <class Visitor> void visit(MapDocument::WallSide &value, Visitor field, bool tror)
{
    field("texture", value.texture);
    field("overlayTexture", value.overlayTexture);
    field("shade", value.shade);
    field("palette", value.palette);
    field("xrepeat", value.xrepeat);
    field("yrepeat", value.yrepeat);
    field("xpanning", value.xpanning);
    field("ypanning", value.ypanning);
    field("cstat", value.cstat);
    field("hitag", value.hitag);
    field("lotag", value.lotag);
    field("extra", value.extra);
    if (tror) {
        field("upLink", value.upLink);
        field("downLink", value.downLink);
    }
}

template <class Visitor> void visit(MapDocument::Wall &value, Visitor field, bool)
{
    field("start", value.start);
    field("end", value.end);
    field("forwardSide", value.forwardSide);
    field("reverseSide", value.reverseSide);
    field("forwardSector", value.forwardSector);
    field("reverseSector", value.reverseSector);
}

template <class Visitor> void visit(MapDocument::Sector &value, Visitor field, bool tror)
{
    field("walls", value.walls);
    field("vertices", value.vertices);
    field("loopStarts", value.loopStarts);
    field("floorz", value.floorz);
    field("ceilingz", value.ceilingz);
    field("floorTexture", value.floorTexture);
    field("ceilingTexture", value.ceilingTexture);
    field("hitag", value.hitag);
    field("lotag", value.lotag);
    field("floorstat", value.floorstat);
    field("ceilingstat", value.ceilingstat);
    field("floorheinum", value.floorheinum);
    field("ceilingheinum", value.ceilingheinum);
    field("floorshade", value.floorshade);
    field("ceilingshade", value.ceilingshade);
    field("floorpal", value.floorpal);
    field("ceilingpal", value.ceilingpal);
    field("floorxpanning", value.floorxpanning);
    field("floorypanning", value.floorypanning);
    field("ceilingxpanning", value.ceilingxpanning);
    field("ceilingypanning", value.ceilingypanning);
    field("visibility", value.visibility);
    field("extra", value.extra);
    field("filler", value.filler);
    if (tror) {
        field("ceilingBunch", value.ceilingBunch);
        field("floorBunch", value.floorBunch);
    }
}

template <class Visitor> void visit(MapDocument::Sprite &value, Visitor field, bool)
{
    field("position", value.position);
    field("z", value.z);
    field("angle", value.angle);
    field("texture", value.texture);
    field("hitag", value.hitag);
    field("lotag", value.lotag);
    field("cstat", value.cstat);
    field("shade", value.shade);
    field("palette", value.palette);
    field("clipdist", value.clipdist);
    field("xrepeat", value.xrepeat);
    field("yrepeat", value.yrepeat);
    field("xoffset", value.xoffset);
    field("yoffset", value.yoffset);
    field("statnum", value.statnum);
    field("owner", value.owner);
    field("xvel", value.xvel);
    field("yvel", value.yvel);
    field("zvel", value.zvel);
    field("extra", value.extra);
    field("filler", value.filler);
    field("sectorId", value.sectorId);
}

template <class Visitor> void visit(MapDocument::PlayerStart &value, Visitor field, bool)
{
    field("position", value.position);
    field("z", value.z);
    field("angle", value.angle);
    field("sectorId", value.sectorId);
}

} // namespace DocumentFields
