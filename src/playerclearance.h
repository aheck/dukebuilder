#pragma once

#include "mapdocument.h"
#include <QBrush>
#include <QLinearGradient>
#include <algorithm>
#include <cmath>

namespace PlayerClearance {
// Stock EDuke32, premap.cpp and P_ProcessInput. Standing eyes are 40 units
// above the floor. Ground smoothing halves the displacement each tick before
// crouch adds 11, so the settled eye drops 22 units. clipmove needs 4 above it.
constexpr double maxStep = 20;
constexpr double standing = 40 + 4;
constexpr double crouching = standing - 2 * 11;

enum class Fit { TooLow, Crouching, Standing };

/** Classify the vertical gap in game units for a normal, stationary player. */
inline Fit classify(double height)
{
    if (height >= standing) { return Fit::Standing; }
    if (height >= crouching) { return Fit::Crouching; }
    return Fit::TooLow;
}

/** Return the posture label shared by the inspector and 3D status bar. */
inline QString label(Fit fit)
{
    if (fit == Fit::Standing) { return "Standing"; }
    if (fit == Fit::Crouching) { return "Crouching"; }
    return "Too low";
}

/** Return the legend color for a clearance band. */
inline QColor color(Fit fit)
{
    if (fit == Fit::Standing) { return QColor("#329969"); }
    if (fit == Fit::Crouching) { return QColor("#e6b23c"); }
    return QColor("#d95151");
}

/** Explain the limits of the geometry estimate in the editor. */
inline QString legend()
{
    return QString("Player Clearance\nGreen — Standing: %1 units or more\n"
                   "Yellow — Crouching: %2 to under %1 units\nRed — Too low: under %2 units\n"
                   "Local floor-to-ceiling gap only. Steps, sprites and game effects can change passage.")
        .arg(standing).arg(crouching);
}

/** Sample either Build Z plane at the cursor, including the first-wall slope. */
inline qreal surfaceZ(const MapDocument &document, MapDocument::SectorId id, const QPointF &position, bool floor = true)
{
    const auto &sector = document.sectors()[id];
    qreal z = floor ? sector.floorz : sector.ceilingz;
    if (((floor ? sector.floorstat : sector.ceilingstat) & 2) == 0 || sector.vertices.empty()) {
        return z;
    }
    const QPointF a = document.vertices()[sector.vertices[0]].position;
    const QPointF b = document.vertices()[sector.vertices[sector.nextWallIndex(0)]].position;
    const QPointF delta = b - a;
    const qreal length = std::hypot(delta.x(), delta.y());
    if (length > 0.0) {
        z += (floor ? sector.floorheinum : sector.ceilingheinum)
             * (delta.x() * (position.y() - a.y()) - delta.y() * (position.x() - a.x())) / (length * 256.0);
    }
    return z;
}

/** Floor-to-ceiling gap as a linear function of map position, in game units. */
struct Gap {
    double base;
    QPointF origin;
    QPointF gradient;

    /** Build both slopes relative to the same directed first wall. */
    Gap(const MapDocument &map, const MapDocument::Sector &sector)
        : base((sector.floorz - sector.ceilingz) / 256.0)
    {
        const int slope = ((sector.floorstat & 2) ? sector.floorheinum : 0)
                        - ((sector.ceilingstat & 2) ? sector.ceilingheinum : 0);
        if (!slope || sector.vertices.size() < 2) { return; }
        origin = map.vertices()[sector.vertices.front()].position;
        const auto edge = map.vertices()[sector.vertices[sector.nextWallIndex(0)]].position - origin;
        const double length = std::hypot(edge.x(), edge.y());
        if (length > 0) {
            gradient = QPointF(-edge.y(), edge.x()) * (slope / (length * 256.0 * 256.0));
        }
    }

    /** Evaluate the local height at a Build XY coordinate. */
    double at(QPointF point) const
    {
        return base + QPointF::dotProduct(point - origin, gradient);
    }

    /** Find exact extrema of the linear gap over all polygon loops. */
    std::pair<double, double> range(const MapDocument &map, const MapDocument::Sector &sector) const
    {
        double low = base, high = base;
        if (!gradient.isNull()) {
            for (auto id : sector.vertices) {
                const double height = at(map.vertices()[id].position);
                low = std::min(low, height);
                high = std::max(high, height);
            }
        }
        return {low, high};
    }

    /** Paint hard bands perpendicular to the height gradient in scene coordinates. */
    QBrush brush() const
    {
        if (gradient.isNull()) { return color(classify(base)); }
        const auto step = gradient / QPointF::dotProduct(gradient, gradient);
        const auto boundary = [&](double height) { return origin + step * (height - base); };
        QLinearGradient bands(boundary(crouching - 1), boundary(standing + 1));
        const double span = standing - crouching + 2;
        bands.setColorAt(1 / span - 0.0001, color(Fit::TooLow));
        bands.setColorAt(1 / span, color(Fit::Crouching));
        bands.setColorAt(1 - 1 / span - 0.0001, color(Fit::Crouching));
        bands.setColorAt(1 - 1 / span, color(Fit::Standing));
        return bands;
    }
};
}
