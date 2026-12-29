#include "stairplan.h"
#include <QPainterPath>
#include <QPolygonF>
#include <algorithm>

// A matched upper landing supplies the final walking surface itself.
void StairPlan::generate(const MapDocument &map)
{
    treads.clear();
    const auto &base = map.sectors()[corridor.value_or(source)];
    const auto &from = map.sectors()[source];
    const auto &to = map.sectors()[destination.value_or(source)];
    const int count = rises - (match && !level ? 1 : 0);
    const auto across = start.unitVector().p2() - start.p1();
    const auto travel = end.center() - start.center();
    const double angle = bend * std::acos(-1.0) / 180;
    auto previous = start;
    for (int i = 1; i <= count; ++i) {
        const double t = double(i) / count;
        const auto point = [&](QPointF a, QPointF b) {
            auto p = a + (b - a) * t;
            if (!corridor && !destination) {
                // Integrate the turning travel direction along a circular centerline.
                const auto lateral = (a - start.center()) * (1 + t * (widthPercent / 100.0 - 1));
                p = start.center() + travel * t + lateral;
                if (bend) {
                    const double s = std::sin(angle*t), c = std::cos(angle*t);
                    p = start.center() + (travel*s + across*(QLineF({}, travel).length()*(1-c))) / angle
                        + lateral*c - travel * (s * QPointF::dotProduct(lateral, across)
                                                / std::max(1.0, QLineF({}, travel).length()));
                }
                p += across * (t * skewPercent * start.length() / 100);
            }
            return QPointF(std::round(p.x()), std::round(p.y()));
        };
        const QLineF next(point(start.p1(), end.p1()), point(start.p2(), end.p2()));
        const double floor = level ? base.floorz : match ? gradientHeight(from.floorz, to.floorz, i, rises)
                                                         : from.floorz - i * rise;
        double z = base.ceilingz;
        if (ceiling == Ceiling::Follow) {
            z += floor - base.floorz;
        } else if (ceiling == Ceiling::Match) {
            z = gradientHeight(from.ceilingz, to.ceilingz, i, count + 1);
        }
        treads.push_back({previous, next, floor, z});
        previous = next;
    }
}

bool StairPlan::build(const MapDocument &map, const QRectF &bounds,
                      std::optional<std::set<MapDocument::SectorId>> scope, MapDocument &candidate,
                      std::set<MapDocument::SectorId> &selected, QString &error) const
{
    candidate = map;
    selected.clear();
    error.clear();
    const auto originalCount = candidate.sectors().size();
    if (!scope) {
        scope.emplace();
        for (std::size_t i = 0; i < originalCount; ++i) {
            scope->insert(i);
        }
    }

    // A folded tread or a run through an existing room must never become a split.
    QPainterPath occupied;
    for (const auto &step : treads) {
        const QPolygonF polygon{step.front.p1(), step.front.p2(), step.back.p2(), step.back.p1()};
        double winding = 0;
        for (int i = 0; i < 4; ++i) {
            const auto u = polygon[(i+1)%4] - polygon[i];
            const auto v = polygon[(i+2)%4] - polygon[(i+1)%4];
            const auto cross = u.x()*v.y() - u.y()*v.x();
            if (!cross || cross*winding < 0) {
                error = "Treads fold or collapse. Lengthen the run or reduce the bend or count.";
                return false;
            }
            winding = cross;
        }
        QPainterPath shape;
        shape.addPolygon(polygon);
        shape.closeSubpath();
        if (!corridor) {
            for (auto id : *scope) {
                if (!candidate.sectorPath(id).intersected(shape).toFillPolygons().isEmpty()) {
                    error = "Extend stairs into empty space outside the sector.";
                    return false;
                }
            }
        }
        if (!occupied.intersected(shape).toFillPolygons().isEmpty()) {
            error = "Stair treads overlap. Reduce the bend or width.";
            return false;
        }
        occupied.addPath(shape);
    }

    // Scoped drawing keeps existing sector IDs stable and updates sprite ownership.
    for (const auto &step : treads) {
        const auto a = step.front.p1(), b = step.front.p2(), c = step.back.p2(), d = step.back.p1();
        if (step.floor < step.ceiling || !bounds.contains(c) || !bounds.contains(d)) {
            error = "Stairs exceed the map bounds or cross the ceiling.";
            return false;
        }
        if (corridor && &step == &treads.back()) {
            break;
        }
        const auto id = candidate.sectors().size();
        const std::vector<QPointF> points = corridor ? std::vector<QPointF>{c,d} : std::vector<QPointF>{a,b,c,d};
        if (!candidate.addPolyline(points, !corridor, &error, scope) || candidate.sectors().size() != id + 1) {
            error = error.isEmpty() ? "Cannot fit stairs here. Try fewer steps or a longer run." : error;
            return false;
        }
        scope->insert(id);
    }

    // Check the exact preview footprints. Never assign heights to an adjacent room.
    std::set<MapDocument::SectorId> remaining;
    if (corridor) {
        remaining.insert(*corridor);
    }
    for (auto id = originalCount; id < candidate.sectors().size(); ++id) {
        remaining.insert(id);
    }
    std::optional<MapDocument::SectorId> previous;
    if (source != corridor) {
        previous = source;
    }
    for (const auto &step : treads) {
        const auto found = std::find_if(remaining.begin(), remaining.end(), [&](auto id) {
            const auto &vertices = candidate.sectors()[id].vertices;
            if (vertices.size() != 4 || !candidate.sectorPath(id).contains(step.center())) {
                return false;
            }
            for (auto point : {step.front.p1(), step.front.p2(), step.back.p1(), step.back.p2()}) {
                if (std::none_of(vertices.begin(), vertices.end(), [&](auto v) {
                        return candidate.vertices()[v].position == point;
                    })) {
                    return false;
                }
            }
            return true;
        });
        if (found == remaining.end()) {
            error = "Stair boundaries do not fit. Try fewer steps or a different shape.";
            return false;
        }
        const auto id = *found;
        remaining.erase(found);
        selected.insert(id);
        auto sector = candidate.sectors()[id];
        const auto connects = [&](auto other) {
            return std::any_of(sector.walls.begin(), sector.walls.end(), [&](auto w) {
                const auto &wall = candidate.walls()[w];
                return wall.isTwoSided() && (wall.forwardSector == other || wall.reverseSector == other);
            });
        };
        if ((previous && !connects(*previous))
            || (&step == &treads.back() && destination && !connects(*destination))) {
            error = "The stair run could not connect to its landing.";
            return false;
        }
        previous = id;
        if (!corridor) {
            sector.floorTexture = map.sectors()[source].floorTexture;
            sector.ceilingTexture = map.sectors()[source].ceilingTexture;
        }
        sector.floorz = step.floor;
        sector.ceilingz = step.ceiling;
        candidate.setSector(id, sector);
    }
    return candidate.validateTror(error, true, &map);
}
