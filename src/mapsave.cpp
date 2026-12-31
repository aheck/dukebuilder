#include "mapsave.h"
#include "mapdocument.h"
#include <libduke/map.h>

#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryFile>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {
void require(bool condition, const QString &message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}

// Only Check Map can recover from invalid fields. Substitute zero in its
// temporary records and never pass those records to a consumer.
struct ExportChecks {
    MapCheckResult *issue;
    std::vector<MapCheckResult> *errors;

    bool check(bool ok, const QString &message)
    {
        if (!ok) {
            require(errors != nullptr, message);
            auto problem = *issue;
            problem.message = message;
            errors->push_back(problem);
        }
        return ok;
    }

    template<typename T> T number(qreal value, const QString &label)
    {
        const double rounded = std::round(value);
        if (!check(std::isfinite(rounded) && rounded >= std::numeric_limits<T>::lowest()
                && rounded <= std::numeric_limits<T>::max(), label + ": value is outside the Build field range.")) { return {}; }
        return static_cast<T>(rounded);
    }

    int16_t bits(int value, const QString &label)
    {
        if (!check(value >= -32768 && value <= 65535, label + ": expected a 16-bit value.")) { return {}; }
        return static_cast<int16_t>(value > 32767 ? value - 65536 : value);
    }

    int16_t tile(int value, const QString &label)
    {
        // Original Duke 3D BUILD.H defines MAXTILES as 6144.
        if (!check(value >= 0 && value < 6144, label + ": choose a Duke 3D texture (0–6143).")) { return {}; }
        return static_cast<int16_t>(value);
    }

    int16_t angle(qreal degrees, const QString &label)
    {
        if (!check(std::isfinite(degrees), label + ": angle must be finite.")) { return {}; }
        double wrapped = std::fmod(degrees, 360.0);
        if (wrapped < 0) { wrapped += 360; }
        return static_cast<int16_t>(std::lround(wrapped * 2048.0 / 360.0) % 2048);
    }
};

// Use the rounded, exported geometry, including boundary points. An ambiguous
// interior requires explicit geometry repair; a shared boundary uses its first
// adjoining sector deterministically.
int16_t containingSector(const DukeMapFile &map, int32_t x, int32_t y, const QString &label,
                         std::optional<MapDocument::SectorId> preferred)
{
    int interior = -1, boundary = -1, interiorCount = 0;
    for (int s = 0; s < map.numsectors; ++s) {
        const auto location = duke_map_sector_classify_point(&map, s, x, y);
        require(location != DUKE_MAP_POINT_INVALID, label + ": invalid sector geometry.");
        const bool inside = location == DUKE_MAP_POINT_INSIDE;
        const bool onBoundary = location == DUKE_MAP_POINT_BOUNDARY;
        if ((onBoundary || inside) && preferred && *preferred == static_cast<std::size_t>(s))
            return static_cast<int16_t>(s);
        if (onBoundary) {
            if (boundary < 0) boundary = s;
        } else if (inside) {
            ++interiorCount;
            interior = s;
        }
    }
    require(interiorCount <= 1, label + ": lies in overlapping sectors; sector membership is ambiguous.");
    const int result = interior >= 0 ? interior : boundary;
    require(result >= 0, label + ": place it inside a closed sector.");
    return static_cast<int16_t>(result);
}
}

static bool buildMap(const MapDocument &document, QString &error,
                  const std::function<bool(DukeMapFile &, QString &)> &consume, MapCheckResult *issue,
                  BuildMapValidation validation, std::vector<MapCheckResult> *errors = nullptr)
{
    ExportChecks fields{issue, errors};
    const auto failed = [errors] { return errors && !errors->empty(); };
    error.clear();
    using Target = MapCheckResult::Target;
    const auto target = [issue](Target kind, std::size_t id = 0, bool reversed = false) {
        if (issue) { issue->target = kind; issue->id = id; issue->reversed = reversed; }
    };
    try {
        require(document.validateTror(error, validation == BuildMapValidation::Strict), error);
        const auto &sectors = document.sectors();
        require(!sectors.empty(), "The map has no closed sectors.");
        require(sectors.size() <= MAPV8_MAXSECTORS, "Version 8 supports at most 4096 sectors.");
        require(document.sprites().size() <= MAPV8_MAXSPRITES, "Version 8 supports at most 16384 sprites.");
        std::size_t wallCount = 0;
        for (std::size_t id = 0; id < sectors.size(); ++id) {
            target(Target::Sector, id);
            const auto &sector = sectors[id];
            require(sector.walls.size() >= 3 && sector.walls.size() == sector.vertices.size(),
                    "A sector has an incomplete boundary.");
            wallCount += sector.walls.size();
        }
        target(Target::Map);
        require(wallCount <= MAPV8_MAXWALLS, "Version 8 supports at most 16384 wall sides (shared lines count twice).");

        // Storage owns the records; libduke borrows the pointer arrays below.
        std::vector<DukeMapSector> sectorRecords(sectors.size());
        std::vector<DukeMapWall> wallRecords(wallCount);
        std::vector<DukeMapSprite> spriteRecords(document.sprites().size());
        std::vector<DukeMapSector *> sectorPointers;
        std::vector<DukeMapWall *> wallPointers;
        std::vector<DukeMapSprite *> spritePointers;
        for (auto &record : sectorRecords) sectorPointers.push_back(&record);
        for (auto &record : wallRecords) wallPointers.push_back(&record);
        for (auto &record : spriteRecords) spritePointers.push_back(&record);
        DukeMapFile map{};
        map.mapversion = sectors.size() <= MAPV7_MAXSECTORS && wallCount <= MAPV7_MAXWALLS
            && spriteRecords.size() <= MAPV7_MAXSPRITES ? 7 : 8;
        if (document.hasTror()) { map.mapversion = 9; }
        map.numsectors = static_cast<int16_t>(sectors.size());
        map.numwalls = static_cast<uint16_t>(wallCount);
        map.numsprites = static_cast<uint16_t>(spriteRecords.size());
        map.sectors = sectorPointers.data();
        map.walls = wallPointers.data();
        map.sprites = spritePointers.data();

        std::vector<std::array<int, 2>> sideIndices(document.walls().size(), {-1, -1});
        std::vector<int> wallOwners(wallCount, -1);
        bool geometryReady = true;
        int nextWall = 0;
        for (std::size_t id = 0; id < sectors.size(); ++id) {
            target(Target::Sector, id);
            const auto &source = sectors[id];
            auto &out = sectorRecords[id];
            const QString label = QString("Sector %1").arg(id);
            out.wallptr = static_cast<int16_t>(nextWall);
            out.wallnum = static_cast<int16_t>(source.walls.size());
            out.ceilingz = fields.number<decltype(out.ceilingz)>(source.ceilingz, label + " ceilingz");
            out.floorz = fields.number<decltype(out.floorz)>(source.floorz, label + " floorz");
            out.ceilingheinum = fields.number<decltype(out.ceilingheinum)>(source.ceilingheinum, label + " ceilingheinum");
            out.floorheinum = fields.number<decltype(out.floorheinum)>(source.floorheinum, label + " floorheinum");
            out.ceilingshade = fields.number<decltype(out.ceilingshade)>(source.ceilingshade, label + " ceilingshade");
            out.floorshade = fields.number<decltype(out.floorshade)>(source.floorshade, label + " floorshade");
            out.ceilingpal = fields.number<decltype(out.ceilingpal)>(source.ceilingpal, label + " ceilingpal");
            out.floorpal = fields.number<decltype(out.floorpal)>(source.floorpal, label + " floorpal");
            out.ceilingxpanning = fields.number<decltype(out.ceilingxpanning)>(source.ceilingxpanning, label + " ceilingxpanning");
            out.ceilingypanning = fields.number<decltype(out.ceilingypanning)>(source.ceilingypanning, label + " ceilingypanning");
            out.floorxpanning = fields.number<decltype(out.floorxpanning)>(source.floorxpanning, label + " floorxpanning");
            out.floorypanning = fields.number<decltype(out.floorypanning)>(source.floorypanning, label + " floorypanning");
            out.visibility = fields.number<decltype(out.visibility)>(source.visibility, label + " visibility");
            out.extra = fields.number<decltype(out.extra)>(source.extra, label + " extra");
            out.filler = fields.number<uint8_t>(source.filler, label + " filler");
            out.ceilingstat = fields.bits(source.ceilingstat, label + " ceilingstat");
            out.floorstat = fields.bits(source.floorstat, label + " floorstat");
            out.lotag = fields.bits(source.lotag, label + " lotag");
            out.hitag = fields.bits(source.hitag, label + " hitag");
            out.ceilingpicnum = fields.tile(source.ceilingTexture, label + " ceiling texture");
            out.floorpicnum = fields.tile(source.floorTexture, label + " floor texture");
            if (source.ceilingBunch) {
                out.ceilingstat |= 1024;
                out.ceilingxpanning = fields.number<uint8_t>(*source.ceilingBunch, label + " ceiling bunch");
            }
            if (source.floorBunch) {
                out.floorstat |= 1024;
                out.floorxpanning = fields.number<uint8_t>(*source.floorBunch, label + " floor bunch");
            }
            for (std::size_t j = 0; j < source.walls.size(); ++j, ++nextWall) {
                target(Target::Sector, id);
                const auto wallId = source.walls[j];
                const auto vertexId = source.vertices[j];
                const auto endId = source.vertices[source.nextWallIndex(j)];
                require(wallId < document.walls().size() && vertexId < document.vertices().size()
                        && endId < document.vertices().size(), label + ": invalid boundary reference.");
                const auto &wall = document.walls()[wallId];
                const bool reversed = wall.end == vertexId && wall.start == endId;
                require(reversed || (wall.start == vertexId && wall.end == endId), label + ": disconnected boundary.");
                auto &index = sideIndices[wallId][reversed ? 1 : 0];
                require(index < 0, label + ": a wall side belongs to multiple sectors.");
                index = nextWall;
                wallOwners[nextWall] = static_cast<int>(id);
                target(Target::Wall, wallId, reversed);
                const auto &side = reversed ? wall.reverseSide : wall.forwardSide;
                auto &record = wallRecords[nextWall];
                const QString wallLabel = QString("Line %1, sector %2").arg(wallId).arg(id);
                const auto &position = document.vertices()[vertexId].position;
                const auto beforeVertex = errors ? errors->size() : 0;
                record.x = fields.number<int32_t>(position.x(), wallLabel + " X");
                record.y = fields.number<int32_t>(position.y(), wallLabel + " Y");
                if (errors && beforeVertex != errors->size()) {
                    geometryReady = false;
                }
                record.point2 = static_cast<int16_t>(out.wallptr + source.nextWallIndex(j));
                record.nextwall = record.nextsector = -1;
                record.picnum = fields.tile(side.texture, wallLabel + " texture");
                fields.check(side.overlayTexture == -1 || (side.overlayTexture >= 0 && side.overlayTexture < 6144),
                        wallLabel + ": overlay texture must be -1 (none) or a Duke 3D texture (0–6143).");
                record.overpicnum = static_cast<int16_t>(side.overlayTexture);
                record.shade = fields.number<decltype(record.shade)>(side.shade, wallLabel + " shade");
                record.pal = fields.number<decltype(record.pal)>(side.palette, wallLabel + " palette");
                record.xrepeat = fields.number<decltype(record.xrepeat)>(side.xrepeat, wallLabel + " xrepeat");
                record.yrepeat = fields.number<decltype(record.yrepeat)>(side.yrepeat, wallLabel + " yrepeat");
                record.xpanning = fields.number<decltype(record.xpanning)>(side.xpanning, wallLabel + " xpanning");
                record.ypanning = fields.number<decltype(record.ypanning)>(side.ypanning, wallLabel + " ypanning");
                record.extra = fields.number<decltype(record.extra)>(side.extra, wallLabel + " extra");
                record.cstat = fields.bits(side.cstat, wallLabel + " cstat");
                record.lotag = fields.bits(side.lotag, wallLabel + " lotag");
                record.hitag = fields.bits(side.hitag, wallLabel + " hitag");
            }
        }
        for (std::size_t id = 0; id < sideIndices.size(); ++id) {
            target(Target::Wall, id);
            const auto &indices = sideIndices[id];
            fields.check(indices[0] >= 0 || indices[1] >= 0,
                    QString("Line %1 is not part of a closed sector.").arg(id));
            if (indices[0] < 0 || indices[1] < 0) continue;
            for (int side = 0; side < 2; ++side) {
                auto &wall = wallRecords[indices[side]];
                wall.nextwall = static_cast<int16_t>(indices[1 - side]);
                wall.nextsector = static_cast<int16_t>(wallOwners[indices[1 - side]]);
            }
        }
        // Encode explicit vertical links using the final exported side indices.
        for (std::size_t w = 0; w < sideIndices.size(); ++w) {
            for (int reversed = 0; reversed < 2; ++reversed) {
                const int index = sideIndices[w][reversed];
                if (index < 0) { continue; }
                const auto &side = reversed ? document.walls()[w].reverseSide : document.walls()[w].forwardSide;
                for (bool floor : {false, true}) {
                    const auto &link = floor ? side.downLink : side.upLink;
                    if (!link) { continue; }
                    target(Target::Wall, w, reversed != 0);
                    require(link->wall < sideIndices.size(), "Invalid TROR wall reference.");
                    const int peer = sideIndices[link->wall][link->reversed ? 1 : 0];
                    require(peer >= 0, "TROR wall side has no sector owner.");
                    auto &record = wallRecords[index];
                    record.cstat |= floor ? 2048 : 1024;
                    (floor ? record.extra : record.lotag) = static_cast<int16_t>(peer);
                }
            }
        }
        // libduke exposes textual diagnostics. Translate exported wall numbers
        // back to editor lines/sides here; never treat them as editor IDs.
        const auto libraryFailure = [&] {
            target(Target::Map);
            const QString diagnostic = QString::fromUtf8(map.last_error);
            if (diagnostic.startsWith("Starting ") || diagnostic.startsWith("Invalid starting ")) {
                target(Target::PlayerStart);
            } else {
                const auto match = QRegularExpression("\\b(Sector|Wall(?:s| loop beginning at)?|Sprite|wall) ([0-9]+)\\b").match(diagnostic);
                if (match.hasMatch()) {
                    const auto id = match.captured(2).toULongLong();
                    if (match.captured(1) == "Sector" && id < sectors.size()) target(Target::Sector, id);
                    else if (match.captured(1) == "Sprite" && id < document.sprites().size()) target(Target::Sprite, id);
                    else if ((match.captured(1).startsWith("Wall") || match.captured(1) == "wall") && id < wallCount) {
                        for (std::size_t line = 0; line < sideIndices.size(); ++line)
                            for (int side = 0; side < 2; ++side)
                                if (sideIndices[line][side] == static_cast<int>(id)) target(Target::Wall, line, side != 0);
                    }
                }
            }
            fields.check(false, diagnostic);
        };
        // Do not classify points against incomplete or invalid geometry.
        if (geometryReady && validation == BuildMapValidation::Strict) {
            if (!duke_map_file_validate_vertical_sectors(&map) || !duke_map_file_validate_portals(&map)) {
                libraryFailure();
                geometryReady = false;
            }
        }
        // Imported effect sprites may lie outside their sector's polygon. The
        // renderer needs a valid sector index, not strict geometric membership.
        const auto membership = [&](int32_t x, int32_t y, const QString &label,
                                    std::optional<MapDocument::SectorId> preferred) {
            if (validation == BuildMapValidation::Preview && preferred && *preferred < sectors.size()) {
                return static_cast<int16_t>(*preferred);
            }
            if (geometryReady) {
                try {
                    return containingSector(map, x, y, label, preferred);
                } catch (const std::runtime_error &failure) {
                    fields.check(false, QString::fromUtf8(failure.what()));
                }
            }
            return int16_t{0};
        };

        for (std::size_t id = 0; id < spriteRecords.size(); ++id) {
            target(Target::Sprite, id);
            const auto &source = document.sprites()[id];
            auto &out = spriteRecords[id];
            const QString label = QString("Sprite %1").arg(id);
            const auto beforePosition = errors ? errors->size() : 0;
            out.x = fields.number<int32_t>(source.position.x(), label + " X");
            out.y = fields.number<int32_t>(source.position.y(), label + " Y");
            const bool positionValid = !errors || beforePosition == errors->size();
            out.z = fields.number<int32_t>(source.z, label + " Z");
            out.ang = fields.angle(source.angle, label);
            out.picnum = fields.tile(source.texture, label + " texture");
            if (positionValid) {
                out.sectnum = membership(out.x, out.y, label, source.sectorId);
            }
            out.shade = fields.number<decltype(out.shade)>(source.shade, label + " shade");
            out.pal = fields.number<decltype(out.pal)>(source.palette, label + " palette");
            out.clipdist = fields.number<decltype(out.clipdist)>(source.clipdist, label + " clipdist");
            out.xrepeat = fields.number<decltype(out.xrepeat)>(source.xrepeat, label + " xrepeat");
            out.yrepeat = fields.number<decltype(out.yrepeat)>(source.yrepeat, label + " yrepeat");
            // EDuke32 alignment 48 is a sloped floor sprite. Its signed slope
            // occupies xoffset (low byte) and yoffset (high byte); keep both raw.
            out.xoffset = fields.number<decltype(out.xoffset)>(source.xoffset, label + " xoffset");
            out.yoffset = fields.number<decltype(out.yoffset)>(source.yoffset, label + " yoffset");
            out.statnum = fields.number<decltype(out.statnum)>(source.statnum, label + " statnum");
            // libduke reports only the first invalid status during final validation.
            if (errors) {
                fields.check(out.statnum >= 0 && out.statnum < MAP_MAXSTATUS,
                             label + QString(" has invalid status %1").arg(out.statnum));
            }
            out.owner = fields.number<decltype(out.owner)>(source.owner, label + " owner");
            out.xvel = fields.number<decltype(out.xvel)>(source.xvel, label + " xvel");
            out.yvel = fields.number<decltype(out.yvel)>(source.yvel, label + " yvel");
            out.zvel = fields.number<decltype(out.zvel)>(source.zvel, label + " zvel");
            out.extra = fields.number<decltype(out.extra)>(source.extra, label + " extra");
            out.filler = fields.number<uint8_t>(source.filler, label + " filler");
            out.cstat = fields.bits(source.cstat, label + " cstat");
            out.lotag = fields.bits(source.lotag, label + " lotag");
            out.hitag = fields.bits(source.hitag, label + " hitag");
        }
        target(Target::PlayerStart);
        const auto &start = document.playerStart();
        const auto beforeStart = errors ? errors->size() : 0;
        map.posx = fields.number<int32_t>(start.position.x(), "Player start X");
        map.posy = fields.number<int32_t>(start.position.y(), "Player start Y");
        const bool startValid = !errors || beforeStart == errors->size();
        map.posz = fields.number<int32_t>(start.z, "Player start Z");
        map.ang = fields.angle(start.angle, "Player start");
        if (startValid) {
            map.cursectnum = membership(map.posx, map.posy, "Player start", start.sectorId);
        }
        if (failed()) {
            // An unrelated bad sprite should not hide a player height error.
            if (geometryReady && beforeStart == errors->size() && !duke_map_file_validate_start_position(&map)) {
                libraryFailure();
            }
            return false;
        }
        if (validation == BuildMapValidation::Strict) {
            if (!duke_map_file_validate(&map)) {
                libraryFailure();
                return false;
            }
        } else if (!duke_map_file_validate_references(&map) || !duke_map_file_validate_tror(&map)) {
            libraryFailure();
        }

        return consume(map, error);
    } catch (const std::exception &exception) {
        error = QString::fromUtf8(exception.what());
        if (errors) {
            fields.check(false, error);
        }
        return false;
    }
}

bool withBuildMap(const MapDocument &document, QString &error,
                  const std::function<bool(DukeMapFile &, QString &)> &consume, BuildMapValidation validation)
{
    return buildMap(document, error, consume, nullptr, validation);
}

namespace {
void inspectStarts(const DukeMapFile &map, MultiplayerTargets targets, MultiplayerReport &report)
{
    using Target = MapCheckResult::Target;
    struct Start {
        QPointF point;
        int sector;
        int z;
        int mode;
        std::size_t id;
        QString label;
    };
    // The map header supplies one shared start. Only compare sprites that
    // can appear together, even when both modes are being checked.
    const std::array<int, 2> requested{targets.dukeMatch, targets.cooperative};
    std::array<int, 2> counts{1, 1};
    std::vector<Start> starts{{QPointF(map.posx, map.posy), map.cursectnum, map.posz, -1, 0, "Player start"}};
    for (int i = 0; i < map.numsprites; ++i) {
        const auto &sprite = *map.sprites[i];
        if (sprite.picnum != 1405) {
            continue;
        }
        const int mode = sprite.lotag;
        const auto id = static_cast<std::size_t>(i);
        if (mode < 0 || mode > 1) {
            report.issues.push_back({false, QString("Warning: Sprite %1 has unsupported APLAYER lotag %2.")
                .arg(i).arg(static_cast<quint16>(mode)), Target::Sprite, id});
        } else if (requested[mode]) {
            ++counts[mode];
            starts.push_back({QPointF(sprite.x, sprite.y), sprite.sectnum, sprite.z, mode, id,
                              QString("Sprite %1").arg(i)});
        }
    }
    for (int mode = 0; mode < 2; ++mode) {
        if (!requested[mode]) {
            continue;
        }
        const QString name = mode == 0 ? "DukeMatch" : "Cooperative";
        report.summary += QString("%1: %2 starts for %3 players. ").arg(name).arg(counts[mode]).arg(requested[mode]);
        if (counts[mode] < requested[mode]) {
            report.issues.push_back({false, QString("Warning: Add %1 more %2 start(s).")
                .arg(requested[mode] - counts[mode]).arg(name)});
        } else if (counts[mode] > 16) {
            report.issues.push_back({false, "Warning: " + name + " exceeds 16 classic starts including the player start."});
        }
    }

    // Approximate a standing player in Build units. These checks are
    // advisory because mods and moving sectors can change actual clearance.
    constexpr double radius = 164;
    constexpr double height = 40 * 256;
    for (const auto &start : starts) {
        const auto issue = [&](const QString &message) {
            report.issues.push_back({false, message.arg(start.label),
                start.mode < 0 ? Target::PlayerStart : Target::Sprite, start.id});
        };
        const auto &sector = *map.sectors[start.sector];
        const auto vertex = [&](int index) {
            return QPointF(map.walls[index]->x, map.walls[index]->y);
        };
        const auto origin = vertex(sector.wallptr);
        const auto axis = vertex(map.walls[sector.wallptr]->point2) - origin;
        const auto offset = start.point - origin;
        const double slope = (axis.x()*offset.y() - axis.y()*offset.x()) / (256 * std::hypot(axis.x(), axis.y()));
        const double floor = sector.floorz + ((sector.floorstat & 2) ? slope * sector.floorheinum : 0);
        const double ceiling = sector.ceilingz + ((sector.ceilingstat & 2) ? slope * sector.ceilingheinum : 0);
        if (start.z < ceiling || start.z > floor || floor - ceiling < height) {
            issue("Error: %1 lacks vertical clearance or is outside the sector height.");
        }
        // FLOORSLIME, HURTRAIL, FLOORPLASMA and PURPLELAVA.
        const int tile = sector.floorpicnum;
        if (tile == 200 || tile == 859 || tile == 1082 || tile == 4240) {
            issue("Warning: %1 is above a potentially damaging floor.");
        }
        for (int i = sector.wallptr; i < sector.wallptr + sector.wallnum; ++i) {
            const auto &wall = *map.walls[i];
            if (wall.nextsector >= 0 && !(wall.cstat & 1)) {
                continue;
            }
            const auto a = vertex(i);
            const auto edge = vertex(wall.point2) - a;
            const double t = QPointF::dotProduct(start.point - a, edge) / QPointF::dotProduct(edge, edge);
            const auto delta = start.point - (a + std::clamp(t, 0.0, 1.0) * edge);
            if (QPointF::dotProduct(delta, delta) < radius * radius) {
                issue("Error: %1 intersects a blocking wall.");
                break;
            }
        }
        for (const auto &other : starts) {
            if (&other == &start) {
                break;
            }
            if ((other.mode >= 0 && other.mode != start.mode) || other.sector != start.sector
                || std::abs(double(other.z) - start.z) >= height) {
                continue;
            }
            const auto delta = start.point - other.point;
            if (QPointF::dotProduct(delta, delta) < 4 * radius * radius) {
                issue("Warning: %1 overlaps " + other.label + ".");
                break;
            }
        }
    }
}
}

static MultiplayerReport inspectMap(const MapDocument &document, MultiplayerTargets targets, bool collect)
{
    MultiplayerReport report;
    auto &result = report.validation;
    result.valid = buildMap(document, result.message, [&](DukeMapFile &map, QString &) {
        if (targets.dukeMatch || targets.cooperative) {
            inspectStarts(map, targets, report);
        }
        return true;
    }, &result, BuildMapValidation::Strict, collect ? &report.errors : nullptr);
    if (!report.errors.empty()) {
        result = report.errors.front();
    }
    if (result.valid) {
        result.target = MapCheckResult::Target::Map;
        result.message = "No errors found by Build map save validation.";
    }
    return report;
}

MultiplayerReport checkMapProblems(const MapDocument &document, MultiplayerTargets targets)
{
    return inspectMap(document, targets, true);
}

MultiplayerReport checkMultiplayer(const MapDocument &document, MultiplayerTargets targets)
{
    return inspectMap(document, targets, false);
}

MapCheckResult checkMap(const MapDocument &document)
{
    return checkMultiplayer(document, {}).validation;
}

bool saveBuildMap(const MapDocument &document, const QString &filename, QString &error)
{
    return withBuildMap(document, error, [&](DukeMapFile &map, QString &) {
        // libduke writes a filename, so stage its output before atomically
        // replacing the user's destination through QSaveFile.
        QTemporaryFile temporary;
        if (!temporary.open()) throw std::runtime_error(temporary.errorString().toStdString());
        const QString temporaryName = temporary.fileName();
        temporary.close();
        const QByteArray nativeName = QFile::encodeName(temporaryName);
        if (!duke_map_file_write_to_filename(&map, nativeName.constData())) throw std::runtime_error(map.last_error);
        QFile input(temporaryName);
        if (!input.open(QIODevice::ReadOnly)) throw std::runtime_error(input.errorString().toStdString());
        const QByteArray bytes = input.readAll();
        require(input.error() == QFileDevice::NoError, input.errorString());
        QSaveFile output(filename);
        if (!output.open(QIODevice::WriteOnly)) throw std::runtime_error(output.errorString().toStdString());
        if (output.write(bytes) != bytes.size()) throw std::runtime_error(output.errorString().toStdString());
        if (!output.commit()) throw std::runtime_error(output.errorString().toStdString());
        return true;
    });
}
