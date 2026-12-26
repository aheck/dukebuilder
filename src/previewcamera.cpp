#include "previewcamera.h"
#include "playerclearance.h"
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {
QPainterPath sectorPath(const MapDocument &snapshot, const MapDocument::Sector &sector)
{
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    for (std::size_t i = 0; i < sector.vertices.size(); ++i) {
        const auto p = snapshot.vertices()[sector.vertices[i]].position;
        if (i == 0 || std::find(sector.loopStarts.begin(), sector.loopStarts.end(), i) != sector.loopStarts.end()) {
            if (i != 0) { path.closeSubpath(); }
            path.moveTo(p);
        } else { path.lineTo(p); }
    }
    path.closeSubpath();
    return path;
}

bool insideSector(const MapDocument &snapshot, const MapDocument::Sector &sector,
                  const QPainterPath &path, const QPointF &p)
{
    if (!path.contains(p)) { return false; }
    // QPainterPath can include some boundary points. Keep the camera
    // strictly inside, including after rounding to Build coordinates.
    for (std::size_t j = 0; j < sector.vertices.size(); ++j) {
        const auto a = snapshot.vertices()[sector.vertices[j]].position;
        const auto b = snapshot.vertices()[sector.vertices[sector.nextWallIndex(j)]].position;
        const auto edge = b-a;
        const double length2 = QPointF::dotProduct(edge, edge);
        if (length2 == 0) { continue; }
        const auto nearest = a + std::clamp(QPointF::dotProduct(p-a, edge)/length2, 0.0, 1.0)*edge;
        const auto delta = p-nearest;
        if (QPointF::dotProduct(delta,delta) < 1.0) { return false; }
    }
    return true;
}

double surfaceZ(const MapDocument &snapshot, const MapDocument::Sector &sector,
                const QPointF &position, bool floor)
{
    double z = floor ? sector.floorz : sector.ceilingz;
    if ((floor ? sector.floorstat : sector.ceilingstat) & 2) {
        const auto a = snapshot.vertices()[sector.vertices[0]].position;
        const auto b = snapshot.vertices()[sector.vertices[sector.nextWallIndex(0)]].position;
        const auto d = b-a;
        double length = std::hypot(d.x(), d.y());
        if (length > 0) {
            z += (floor ? sector.floorheinum : sector.ceilingheinum)
                * (d.x()*(position.y()-a.y()) - d.y()*(position.x()-a.x())) / (length*256.0);
        }
    }
    return z;
}
}

bool placePreviewCamera(MapDocument &snapshot, const QPointF &pointer, QString &error,
    const std::optional<std::set<MapDocument::SectorId>> &scope)
{
    double best = std::numeric_limits<double>::infinity();
    QPointF position;
    const MapDocument::Sector *selected = nullptr;
    for (const auto &sector : snapshot.sectors()) {
        const auto id = static_cast<MapDocument::SectorId>(&sector-snapshot.sectors().data());
        if (scope && !scope->empty() && !scope->count(id)) { continue; }
        if (sector.vertices.size() < 3) { continue; }
        const auto path = sectorPath(snapshot, sector);
        auto consider = [&](QPointF p) {
            // Match the integer coordinates used in the Build snapshot.
            p = QPointF(std::round(p.x()), std::round(p.y()));
            if (!insideSector(snapshot, sector, path, p)) { return; }
            const auto delta = p - pointer;
            double distance = QPointF::dotProduct(delta, delta);
            if (distance < best) { best = distance; position = p; selected = &sector; }
        };
        consider(pointer);
        if (best == 0) { break; }
        for (std::size_t i = 0; i < sector.vertices.size(); ++i) {
            const auto a = snapshot.vertices()[sector.vertices[i]].position;
            const auto b = snapshot.vertices()[sector.vertices[sector.nextWallIndex(i)]].position;
            const auto edge = b - a;
            const auto length2 = QPointF::dotProduct(edge, edge);
            if (length2 == 0) { continue; }
            auto p = a + std::clamp(QPointF::dotProduct(pointer-a, edge)/length2, 0.0, 1.0)*edge;
            // Test both sides so winding, hole loops and concave corners work.
            const QPointF normal(-edge.y()/std::sqrt(length2), edge.x()/std::sqrt(length2));
            for (double offset : {2.0, 8.0, 32.0}) {
                consider(p + normal*offset); consider(p - normal*offset);
                const double inset = std::min(0.5, offset/std::sqrt(length2));
                const double t = std::clamp(QPointF::dotProduct(pointer-a, edge)/length2,
                                            inset, 1.0-inset);
                const auto cornerInset = a + t*edge;
                consider(cornerInset + normal*offset); consider(cornerInset - normal*offset);
            }
        }
    }
    if (!selected) { error = "Create a closed sector with room for a camera before entering 3D mode."; return false; }
    const double floor = surfaceZ(snapshot, *selected, position, true);
    const double ceiling = surfaceZ(snapshot, *selected, position, false);
    if (floor <= ceiling) { error = "The nearest sector has no vertical space for a camera."; return false; }
    snapshot.setPlayerStartPosition(position);
    snapshot.setPlayerStartSector(static_cast<MapDocument::SectorId>(selected-snapshot.sectors().data()));
    snapshot.setPlayerStartZ(floor - std::min(6144.0, (floor-ceiling)*0.5));
    return true;
}

bool placePlaytestStart(MapDocument &snapshot, const QPointF &position,
    std::optional<double> cameraZ, QString &error,
    const std::optional<std::set<MapDocument::SectorId>> &scope)
{
    const QPointF point(std::round(position.x()), std::round(position.y()));
    std::optional<MapDocument::SectorId> selected;
    double startZ = 0;
    bool tooLow = false;
    for (MapDocument::SectorId id = 0; id < snapshot.sectors().size(); ++id) {
        const auto &sector = snapshot.sectors()[id];
        if ((scope && !scope->count(id)) || sector.vertices.size() < 3) {
            continue;
        }
        if (!insideSector(snapshot, sector, sectorPath(snapshot, sector), point)) {
            continue;
        }

        // A free-flying camera can be outside the room even when XY is inside.
        const double floor = surfaceZ(snapshot, sector, point, true);
        const double ceiling = surfaceZ(snapshot, sector, point, false);
        if (cameraZ && (std::round(*cameraZ) <= ceiling || std::round(*cameraZ) >= floor)) {
            continue;
        }
        if (selected) {
            error = "Overlapping sectors at the start. Isolate the desired sector first.";
            return false;
        }
        selected = id;
        // Allow at least the editor's default player start offset above the floor.
        tooLow = floor - ceiling < 4096;
        startZ = cameraZ.value_or(floor - std::min(6144.0, (floor - ceiling) * 0.5));
    }
    if (!selected) {
        error = cameraZ ? "Move the camera inside a sector to test the map."
                        : "Place the cursor inside a visible sector to test the map.";
        return false;
    }
    if (tooLow) {
        error = "Not enough vertical space for the player at this position.";
        return false;
    }
    snapshot.setPlayerStartPosition(point);
    snapshot.setPlayerStartSector(*selected);
    snapshot.setPlayerStartZ(startZ);
    return true;
}

std::optional<double> playerStartFloor(const MapDocument &document, const MapDocument::PlayerStart &start)
{
    // An explicit sector disambiguates stacked rooms, even after a floor moves past the saved Z.
    const auto rooms = document.sectorsAt(start.position);
    std::optional<double> result;
    bool ambiguous = false;
    for (auto id : rooms) {
        const auto &sector = document.sectors()[id];
        const auto floor = surfaceZ(document, sector, start.position, true);
        const auto ceiling = surfaceZ(document, sector, start.position, false);
        if (start.sectorId == id || rooms.size() == 1) {
            if (floor <= ceiling) {
                return std::nullopt;
            }
            return floor;
        }
        if (start.z >= ceiling && start.z < floor) {
            ambiguous = result.has_value();
            result = floor;
        }
    }
    return ambiguous ? std::nullopt : result;
}

std::optional<GravityCamera> GravityCamera::locate(const MapDocument &map, const MapDocument::PlayerStart &eye)
{
    std::optional<GravityCamera> result;
    double nearest = std::numeric_limits<double>::infinity();
    for (auto id : map.sectorsAt(eye.position)) {
        const auto &room = map.sectors()[id];
        const double floor = surfaceZ(map, room, eye.position, true);
        const double ceiling = surfaceZ(map, room, eye.position, false);
        const double distance = std::max({0.0, eye.z - floor, ceiling - eye.z});
        if (floor > ceiling && distance < nearest) {
            nearest = distance;
            result = GravityCamera{eye.position, eye.z, id};
        }
    }
    return result;
}

void GravityCamera::move(const MapDocument &map, QPointF displacement, double seconds)
{
    // EDuke32's normal standing offsets, in Build Z coordinates (positive down).
    constexpr double eyeHeight = 40 * 256;
    constexpr double stepHeight = PlayerClearance::maxStep * 256;
    constexpr double clearance = 4 * 256;
    auto standingZ = [&](const MapDocument::Sector &room, QPointF p) {
        const double floor = surfaceZ(map, room, p, true);
        const double ceiling = surfaceZ(map, room, p, false);
        return std::max(floor - eyeHeight, std::min(ceiling + clearance, (floor + ceiling) / 2));
    };

    const auto &initial = map.sectors()[sector];
    const double initialTarget = standingZ(initial, position);
    z = std::min(initialTarget, std::max(z, surfaceZ(map, initial, position, false) + clearance));

    // Process portals in travel order so even a sprint cannot skip a narrow stair.
    constexpr double inset = 0.01;
    for (int pass = 0; pass < 64 && displacement.manhattanLength() > inset; ++pass) {
        const auto &room = map.sectors()[sector];
        const QLineF travel(position, position + displacement);
        const auto direction = displacement / travel.length();
        const MapDocument::Wall *hit = nullptr;
        double distance = travel.length();
        for (auto id : room.walls) {
            const auto &wall = map.walls()[id];
            QLineF edge(map.vertices()[wall.start].position, map.vertices()[wall.end].position);
            QPointF point;
            if (travel.intersects(edge, &point) != QLineF::BoundedIntersection) { continue; }
            const double along = QLineF(position, point).length();
            if (along < 1e-8 && sectorPath(map, room).contains(position + direction * inset)) { continue; }
            if (along <= distance) {
                distance = along;
                hit = &wall;
            }
        }

        const auto edgePoint = position + direction * distance;
        const double floor = surfaceZ(map, room, edgePoint, true);
        const double ceiling = surfaceZ(map, room, edgePoint, false);
        if (floor <= ceiling) { break; }
        const bool grounded = z >= standingZ(room, position);
        if (grounded || z > standingZ(room, edgePoint)) {
            z = standingZ(room, edgePoint);
        }
        if (!hit) {
            position = edgePoint;
            break;
        }

        const bool forward = hit->forwardSector == sector;
        const auto next = forward ? hit->reverseSector : hit->forwardSector;
        const auto &side = forward ? hit->forwardSide : hit->reverseSide;
        const QPointF beyond = edgePoint + direction * inset;
        if (next && !(side.cstat & 1) && distance + inset <= travel.length()) {
            const auto &other = map.sectors()[*next];
            const double nextFloor = surfaceZ(map, other, edgePoint, true);
            const double nextCeiling = surfaceZ(map, other, edgePoint, false);
            if (std::min(floor, nextFloor) > std::max(ceiling, nextCeiling)
                && floor - nextFloor <= stepHeight
                && (nextCeiling <= ceiling || z >= nextCeiling + clearance)
                && sectorPath(map, other).contains(beyond)) {
                sector = *next;
                position = beyond;
                displacement = travel.p2() - position;
                z = std::min(z, standingZ(other, position));
                continue;
            }
        }

        // Stop just inside a blocking wall and slide along its tangent.
        position += direction * std::max(0.0, distance - inset);
        const auto tangent = map.vertices()[hit->end].position - map.vertices()[hit->start].position;
        const double lengthSquared = QPointF::dotProduct(tangent, tangent);
        if (lengthSquared == 0) { break; }
        displacement = tangent * (QPointF::dotProduct(travel.p2() - position, tangent) / lengthSquared);
    }

    // Use game ticks independently of the viewport refresh rate.
    const auto &room = map.sectors()[sector];
    const double target = standingZ(room, position);
    z = std::max(z, std::min(target, surfaceZ(map, room, position, false) + clearance));
    ticks += seconds * 30;
    while (ticks >= 1) {
        ticks -= 1;
        velocity = std::min(6144.0, velocity + 256);
        z = std::min(target, z + velocity);
    }
    if (z >= target) {
        z = target;
        velocity = 0;
    }
}
