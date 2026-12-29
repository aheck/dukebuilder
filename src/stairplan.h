#pragma once

#include "mapdocument.h"
#include <QLineF>
#include <cmath>
#include <set>

/** Round each absolute height once, including when a landing span is indivisible. */
inline double gradientHeight(double first, double last, std::size_t i, std::size_t intervals)
{
    return std::round((first * (intervals - i) + last * i) / intervals);
}

struct StairPlan {
    enum class Ceiling { Keep, Follow, Match };
    std::optional<MapDocument::SectorId> corridor;
    MapDocument::SectorId source = 0;
    std::optional<MapDocument::SectorId> destination;
    QLineF start, end;
    int rises = 8;
    int rise = 1024;
    int bend = 0;
    int widthPercent = 100;
    int skewPercent = 0;
    bool match = false;
    bool level = false;
    Ceiling ceiling = Ceiling::Keep;

    struct Tread {
        QLineF front, back;
        double floor, ceiling;
        QPointF center() const { return (front.center() + back.center()) / 2; }
    };
    std::vector<Tread> treads;

    /** Recompute the preview, counting a fitted destination as the final rise. */
    void generate(const MapDocument &map);

    /** Stage connected treads in a separate document. Only use the outputs on success. */
    bool build(const MapDocument &map, const QRectF &bounds,
               std::optional<std::set<MapDocument::SectorId>> scope, MapDocument &candidate,
               std::set<MapDocument::SectorId> &selected, QString &error) const;
};
