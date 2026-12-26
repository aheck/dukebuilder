#pragma once

#include <QString>
#include <cmath>
#include <limits>
#include <optional>

namespace DukeScale {
// Approximate standing sprite height, independent of eye height and collision.
constexpr double units = 48;
constexpr double zPerUnit = 256;
constexpr double zPerDuke = units * zPerUnit;

/** Format a height in game units as a number of standing Dukes. */
inline QString count(double height)
{
    const double value = height / units;
    if (value != 0 && std::abs(value) < 0.005) {
        return value < 0 ? ">−0.01" : "<0.01";
    }
    QString text = QString::number(value, 'f', 2);
    while (text.endsWith('0')) { text.chop(1); }
    if (text.endsWith('.')) { text.chop(1); }
    return text;
}

/** Describe a single height or a sloped range in both display units. */
inline QString describe(double height, std::optional<double> maximum = {})
{
    const bool range = maximum && !qFuzzyCompare(height, *maximum);
    QString native = QString::number(height, 'g', 6);
    QString dukes = count(height);
    if (range) {
        native += "–" + QString::number(*maximum, 'g', 6);
        dukes += "–" + count(*maximum);
    }
    return native + " units (" + dukes + (!range && std::abs(height) == units ? " Duke)" : " Dukes)");
}

/** Parse signed Build Z, or game units for a room height. A d suffix always denotes Dukes. */
inline std::optional<double> parseZ(QString text, bool roomHeight = false)
{
    text = text.trimmed();
    const bool dukes = text.endsWith('d', Qt::CaseInsensitive);
    if (dukes) { text.chop(1); }
    bool ok = false;
    double z = text.toDouble(&ok);
    if (dukes || roomHeight) {
        z = std::round(z * (dukes ? zPerDuke : zPerUnit));
    }
    if (!ok || !std::isfinite(z) || z < std::numeric_limits<qint32>::min()
        || z > std::numeric_limits<qint32>::max() || (roomHeight && z <= 0)) {
        return {};
    }
    return z;
}
}
