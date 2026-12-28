#pragma once

#include "mapdocument.h"

namespace Effects
{
enum class Kind { CeilingDoor, FloorLift, Teleporter, LightSwitch };

struct Options {
    Kind kind = Kind::CeilingDoor;
    int closeDelay = 200;
    int firstExitAngle = 0;
    int secondExitAngle = 180;
    int darkShade = 32;
    int switchWall = 0;
};

// A valid preview owns the exact snapshot that Apply will commit.
struct Plan {
    QString description;
    std::optional<MapDocument> result;
    std::vector<MapDocument::SectorId> sectors;
    size_t firstSprite = 0;
};

/** Plan a Duke effect without editing the map. Invalid selections return an explanation and no result. */
Plan create(const MapDocument &map, const std::vector<MapDocument::SectorId> &selection, Options options);
}
