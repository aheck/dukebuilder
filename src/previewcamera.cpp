#include "previewcamera.h"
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
