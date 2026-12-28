#include "effectplan.h"
#include "effectchannels.h"
#include "dukescale.h"
#include "spritelotags.h"

#include <QLineF>
#include <QPainterPath>
#include <algorithm>

namespace
{
using Id = MapDocument::SectorId;

// Try the center first, then sample the interior for concave rooms and rooms with holes.
// Keep the rounded Build coordinates off the boundary.
std::optional<QPointF> interior(const QPainterPath &path)
{
    const auto bounds = path.boundingRect();
    for (int divisions : {1, 3, 9, 27}) {
        for (int y = 0; y < divisions; ++y) {
            for (int x = 0; x < divisions; ++x) {
                const QPointF point = (bounds.topLeft() + QPointF(bounds.width() * (x + .5) / divisions,
                                                                  bounds.height() * (y + .5) / divisions)).toPoint();
                if (path.contains(QRectF(point - QPointF(1, 1), QSizeF(2, 2)))) {
                    return point;
                }
            }
        }
    }
    return std::nullopt;
}

MapDocument::SpriteId addSprite(MapDocument &map, Id sector, QPointF position, int tile, int low, int high)
{
    MapDocument::Sprite sprite;
    sprite.position = position;
    sprite.sectorId = sector;
    sprite.z = map.sectors()[sector].floorz;
    sprite.texture = tile;
    sprite.lotag = low;
    sprite.hitag = high;
    const auto id = map.addSprite(position);
    map.setSprite(id, sprite);
    return id;
}

bool mountSwitch(MapDocument &map, Id room, MapDocument::WallId wallId, int channel)
{
    const auto &sector = map.sectors()[room];
    if (std::find(sector.walls.begin(), sector.walls.end(), wallId) == sector.walls.end()) {
        return false;
    }
    const auto &wall = map.walls()[wallId];
    const auto &side = wall.forwardSector == room ? wall.forwardSide : wall.reverseSide;
    const QLineF edge(map.vertices()[wall.start].position, map.vertices()[wall.end].position);
    if (wall.isTwoSided() || edge.length() < 128 || side.lotag || side.hitag || isSwitchTile(side.texture)
        || sector.floorz - sector.ceilingz < 40 * DukeScale::zPerUnit) {
        return false;
    }

    // Seed the existing wall alignment tool just inside the chosen wall.
    const auto path = map.sectorPath(room);
    const auto normal = edge.normalVector().unitVector();
    const auto offset = (normal.p2() - normal.p1()) * 4;
    auto point = edge.center() + offset;
    if (!path.contains(point)) {
        point = edge.center() - offset;
    }
    if (!path.contains(point)) {
        return false;
    }
    for (const auto &sprite : map.sprites()) {
        if (QLineF(sprite.position, point).length() < 64) {
            return false;
        }
    }
    const auto id = addSprite(map, room, point, 134, channel, 0);
    QString error;
    if (!map.stickSpriteToWall(id, error)) {
        return false;
    }
    auto sprite = map.sprites()[id];
    sprite.z -= 32 * DukeScale::zPerUnit;
    sprite.cstat |= 128 | 256; // Centered vertically and hittable.
    sprite.xrepeat = sprite.yrepeat = 32;
    map.setSprite(id, sprite);
    return true;
}
}

Effects::Plan Effects::create(const MapDocument &map, const std::vector<Id> &selection, Options options)
{
    const auto reject = [](const QString &reason) {
        Plan invalid;
        invalid.description = reason;
        return invalid;
    };
    const bool door = options.kind == Kind::CeilingDoor;
    const bool lift = options.kind == Kind::FloorLift;
    const bool light = options.kind == Kind::LightSwitch;
    const bool teleport = options.kind == Kind::Teleporter;
    if (selection.empty() && light) {
        return reject("Select a room for the light.");
    }
    if (selection.size() == 2 && selection.front() == selection.back()) {
        return reject("Choose two distinct sectors.");
    }
    if (teleport && selection.size() != 2) {
        return reject("Select two sectors for the teleporter.");
    }
    if (light && selection.size() > 2) {
        return reject("Select the room to light, then optionally a second room for the switch.");
    }
    if ((door || lift) && selection.size() != 1) {
        return reject("Select one sector in Sectors mode.");
    }

    // Reject incompatible geometry and existing controllers before making a copy.
    std::vector<QPointF> points;
    for (const auto id : selection) {
        if (id >= map.sectors().size()) {
            return reject("Select a sector in the current map.");
        }
        const auto &sector = map.sectors()[id];
        if (sector.lotag || sector.hitag || sector.floorBunch || sector.ceilingBunch
            || (sector.floorstat & 2) || (sector.ceilingstat & 2) || sector.ceilingz > sector.floorz
            || (!door && sector.ceilingz == sector.floorz)) {
            return reject(QString("Sector %1 needs to be untagged, flat and independent of TROR, with usable clearance.").arg(id));
        }
        const auto path = map.sectorPath(id);
        const auto belongs = [&](const auto &object) {
            return object.sectorId ? *object.sectorId == id : path.contains(object.position);
        };
        if (door && belongs(map.playerStart())) {
            return reject("Move the player start outside the door before closing it.");
        }
        for (const auto &sprite : map.sprites()) {
            if (belongs(sprite) && (door || (sprite.texture >= 1 && sprite.texture <= 10))) {
                return reject(door ? "Move existing sprites out of the door first."
                                   : "The selection already contains a controller sprite.");
            }
        }
        if (teleport || (light && points.empty()) || (door && options.closeDelay)) {
            const auto point = interior(path);
            if (!point) {
                return reject("No safe interior position for the sector effector.");
            }
            points.push_back(*point);
        }
    }

    const auto first = selection.front();
    auto sector = map.sectors()[first];
    MapDocument result = map;
    QString summary;
    if (door || lift) {
        // Duke searches adjacent floors again on every activation. A two-stop
        // lift needs a neighbor at its starting height for the return trip.
        std::set<qreal> heights;
        for (auto wallId : sector.walls) {
            const auto &wall = map.walls()[wallId];
            if (!wall.isTwoSided()) {
                continue;
            }
            const auto other = wall.forwardSector == first ? wall.reverseSector : wall.forwardSector;
            const auto &neighbor = map.sectors()[*other];
            if (lift && (neighbor.floorstat & 2)) {
                return reject("Choose a lift with flat landings.");
            }
            heights.insert(door ? neighbor.ceilingz : neighbor.floorz);
        }
        if (door) {
            if (heights.empty() || *heights.begin() >= sector.floorz) {
                return reject("Connect the door to a sector with a ceiling above the door floor.");
            }
            sector.lotag = 20;
            sector.ceilingz = sector.floorz;
            summary = QString("Sector %1 · lotag 20\nLower the ceiling to the floor. Use opens the door.").arg(first);
            if (options.closeDelay) {
                addSprite(result, first, points.front(), 1, 10, options.closeDelay);
                summary += QString("\nAdd SE 10 · auto-close delay %1 ticks.").arg(options.closeDelay);
            }
        } else {
            if (heights.size() != 2 || !heights.count(sector.floorz)) {
                return reject("Connect two landing heights. One must match the lift floor for the return trip.");
            }
            if (*heights.begin() <= sector.ceilingz) {
                return reject("Raise the lift ceiling above the upper landing.");
            }
            const bool above = *heights.begin() < sector.floorz;
            sector.lotag = above ? 17 : 16;
            const auto travel = (*heights.rbegin() - *heights.begin()) / DukeScale::zPerUnit;
            summary = QString("Sector %1 · lotag %2\nMove the floor %3 by %4 and back on use.")
                          .arg(first).arg(sector.lotag).arg(above ? "up" : "down").arg(DukeScale::describe(travel));
        }
        result.setSector(first, sector);
    } else {
        EffectChannels::Analysis request;
        request.uses[0].append("New effect");
        const auto mapping = EffectChannels::fresh(request, map);
        if (!mapping) {
            return reject("No free positive effect channel remains.");
        }
        const int channel = mapping->at(0);
        if (teleport) {
            for (size_t i = 0; i < selection.size(); ++i) {
                const auto id = addSprite(result, selection[i], points[i], 1, 7, channel);
                auto sprite = result.sprites()[id];
                sprite.angle = i == 0 ? options.firstExitAngle : options.secondExitAngle;
                result.setSprite(id, sprite);
            }
            summary = QString("Sectors %1 ↔ %2\nAdd two floor-level SE 7 sprites with hitag %3. Exits face %4° and %5°.")
                          .arg(first).arg(selection.back()).arg(channel)
                          .arg(options.firstExitAngle).arg(options.secondExitAngle);
        } else {
            if (!mountSwitch(result, selection.back(), options.switchWall, channel)) {
                return reject("Choose a clear, untagged solid wall at least 128 units long in a room at least 40 units high.");
            }
            // SE 12 restores the map shades when switched off. Keep the original floor shade for on.
            if (options.darkShade <= sector.floorshade) {
                return reject("Choose an off shade greater than the current floor shade.");
            }
            const auto id = addSprite(result, first, points.front(), 1, 12, channel);
            auto sprite = result.sprites()[id];
            sprite.shade = sector.floorshade;
            sprite.palette = sector.floorpal;
            result.setSprite(id, sprite);
            sector.floorshade = sector.ceilingshade = options.darkShade;
            result.setSector(first, sector);
            for (auto wallId : sector.walls) {
                const auto &wall = map.walls()[wallId];
                const bool reverse = wall.forwardSector != first;
                auto side = reverse ? wall.reverseSide : wall.forwardSide;
                side.shade = options.darkShade;
                result.setWallSide(wallId, reverse, side);
            }
            summary = QString("Sector %1 · set floor, ceiling and walls to shade %2 (off).\n"
                              "Add SE 12 (on shade %3) and switch tile 134 on wall %4. Channel %5.")
                          .arg(first).arg(options.darkShade).arg(sprite.shade).arg(options.switchWall).arg(channel);
        }
    }
    if (result.sprites().size() > 16384) {
        return reject("This effect would exceed the map sprite limit.");
    }
    QString error;
    if (!result.validateTopologyChange(map, error)) {
        return reject(error);
    }
    return {summary, std::move(result), selection, map.sprites().size()};
}
