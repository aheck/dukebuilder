#pragma once
#include <QString>
class MapDocument;
#include <cstddef>
#include <vector>

struct MapCheckResult {
    enum class Target { Map, Sector, Wall, Sprite, PlayerStart, Drawing };
    bool valid = false;
    QString message;
    Target target = Target::Map;
    std::size_t id = 0;
    bool reversed = false;
};
// Runs exactly the export validation, without writing a file. Reports the first
// blocker; callers can navigate to its editor object and check again after fixing.
MapCheckResult checkMap(const MapDocument &document);

struct MultiplayerTargets {
    int dukeMatch = 0;
    int cooperative = 0;
};

struct MultiplayerReport {
    std::vector<MapCheckResult> errors;
    MapCheckResult validation;
    QString summary;
    std::vector<MapCheckResult> issues;
};

/** Run save validation, then inspect standard Duke starts for each requested
 * player count (zero disables that mode). Issues never prevent export. */
MultiplayerReport checkMultiplayer(const MapDocument &document, MultiplayerTargets targets);

/** Collect independent export errors and, on a valid snapshot, multiplayer advisories.
 * Structural failures can prevent dependent checks from running. */
MultiplayerReport checkMapProblems(const MapDocument &document, MultiplayerTargets targets = {});

// Export a validated Build map: version 7 when its limits suffice, otherwise 8.
// Failure leaves the destination intact
// and returns a diagnostic in error. Editor coordinates are Build coordinates;
// fractional coordinates are rounded, and angles are expressed in degrees.
bool saveBuildMap(const MapDocument &document, const QString &filename, QString &error);

#include <functional>
#include <libduke/map.h>
// Preview retains reference/range and TROR connection checks but permits
// intersecting effect geometry and inverted rooms, using existing sector
// membership. Save and Check Map always remain strict.
enum class BuildMapValidation { Strict, Preview };
// Supply a validated, borrowed in-memory snapshot for the duration of consume.
// The consumer must not retain map pointers; it can report failures via error.
bool withBuildMap(const MapDocument &document, QString &error,
                  const std::function<bool(DukeMapFile &, QString &)> &consume,
                  BuildMapValidation validation = BuildMapValidation::Strict);
