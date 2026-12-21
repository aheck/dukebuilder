#include "mapdocument.h"

#include <algorithm>
#include <limits>
#include <cmath>
#include <QPainterPath>
#include <cstdlib>
#include <iostream>

namespace {
void require(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool occupied(const MapDocument &document, QPointF point)
{
    for (const auto &sector : document.sectors()) {
        QPainterPath path;
        path.setFillRule(Qt::OddEvenFill);
        for (std::size_t i = 0; i < sector.vertices.size(); ++i) {
            const auto p = document.vertices()[sector.vertices[i]].position;
            if (i == 0 || std::find(sector.loopStarts.begin(), sector.loopStarts.end(), i) != sector.loopStarts.end()) {
                path.moveTo(p);
            } else {
                path.lineTo(p);
            }
            if (sector.nextWallIndex(i) <= i) {
                path.closeSubpath();
            }
        }
        if (path.contains(point)) {
            return true;
        }
    }
    return false;
}

void checkSideReferences(const MapDocument &document)
{
    for (std::size_t id = 0; id < document.sectors().size(); ++id) {
        const auto &sector = document.sectors()[id];
        for (std::size_t i = 0; i < sector.walls.size(); ++i) {
            const auto &wall = document.walls()[sector.walls[i]];
            const auto next = sector.vertices[sector.nextWallIndex(i)];
            require((wall.start == sector.vertices[i] && wall.end == next)
                        || (wall.end == sector.vertices[i] && wall.start == next),
                    "Sector boundary must remain connected and closed");
            const auto owner = wall.start == sector.vertices[i] ? wall.forwardSector : wall.reverseSector;
            require(owner && *owner == id, "Wall side has incorrect sector number");
        }
    }
}

void testPasteSectorConnections()
{
    MapDocument room, fragment;
    QString error;
    require(room.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Connection room");
    require(room.copySectors({0}, fragment, error), "Connection fragment");
    for (MapDocument::WallId w = 0; w < room.walls().size(); ++w) {
        auto side = room.walls()[w].forwardSide;
        side.texture = 7;
        room.setWallSide(w, false, side);
        side.texture = 23;
        fragment.setWallSide(w, false, side);
    }
    fragment.setSectorFloorTexture(0, 42);
    auto connected = room;
    require(connected.pasteSectors(fragment, {1024, 0}, error, true), "Connect adjoining paste");
    require(connected.walls().size() == 7 && connected.vertices().size() == 6,
            "Connect welds only the common boundary");
    require(connected.sectors()[1].floorTexture == 42, "Connect retains pasted material");
    checkSideReferences(connected);
    require(connected.sectors()[0] == room.sectors()[0], "Connection retains existing boundary IDs");
    for (const auto &wall : connected.walls()) {
        if (wall.isTwoSided()) {
            require(wall.forwardSide.texture == 7 && wall.reverseSide.texture == 23,
                    "Connection keeps destination and copied wall-side materials");
        }
    }
    auto independent = room;
    require(independent.pasteSectors(fragment, {1024, 0}, error, false), "Independent adjoining paste");
    require(independent.walls().size() == 8 && independent.vertices().size() == 8,
            "Independent keeps touching boundaries separate");
    auto scoped = room;
    require(scoped.pasteSectors(fragment, {1024, 0}, error, true, std::set<MapDocument::SectorId>{}),
            "Paste with no editable destination");
    require(scoped.walls().size() == 8, "Connect ignores excluded destination geometry");
    MapDocument small;
    require(small.addPolyline({{0, 0}, {512, 0}, {512, 512}, {0, 512}}, true), "Partial-edge fragment");
    auto partial = room;
    require(partial.pasteSectors(small, {1024, 256}, error, true), "Connect partial boundary");
    require(std::count_if(partial.walls().begin(), partial.walls().end(),
                          [](const auto &w) {
                              return w.isTwoSided();
                          })
                == 1,
            "Partial boundary becomes a portal");
    require(partial.sectors()[0].walls.size() == 6, "Destination edge is split at both paste corners");
    checkSideReferences(partial);
    MapDocument longEdge, narrow;
    require(longEdge.addPolyline({{0, 0}, {1024, 0}, {1024, 16384}, {0, 16384}}, true), "Long destination edge");
    require(narrow.addPolyline({{0, 0}, {512, 0}, {512, 4}, {0, 4}}, true), "Short pasted edge");
    require(longEdge.pasteSectors(narrow, {1024, 256}, error, true), "Connect a short span on a long edge");
    require(std::count_if(longEdge.walls().begin(), longEdge.walls().end(),
                          [](const auto &w) {
                              return w.isTwoSided();
                          })
                == 1,
            "Connection tolerance uses map units, not edge fraction");
    checkSideReferences(longEdge);
    auto ambiguous = room;
    require(ambiguous.pasteSectors(room, {}, error), "Coincident destination fixture");
    const auto before = ambiguous;
    require(!ambiguous.pasteSectors(fragment, {1024, 0}, error, true) && ambiguous == before,
            "Ambiguous connection fails atomically");
    require(ambiguous.pasteSectors(fragment, {1024, 0}, error, true, std::set<MapDocument::SectorId>{0}),
            "Isolating a destination resolves connection ambiguity");
    checkSideReferences(ambiguous);
}

void testSpriteSlopeEncoding()
{
    MapDocument::Sprite sprite;
    sprite.cstat = 32 | 64 | 4;
    for (int slope : {-32768, -4096, -1, 0, 255, 4096, 32767}) {
        sprite.setSlope(slope);
        require(sprite.slope() == slope && (sprite.cstat & 68) == 68, "Slope codec preserves signed range and flags");
    }
    sprite.setSlope(90000);
    require(sprite.slope() == 32767, "Slope clamps upper limit");
    sprite.setAlignment(1);
    require(sprite.xoffset == 0 && sprite.yoffset == 0 && sprite.slope() == 0,
            "Changing alignment clears packed slope offsets");
    sprite.setSlope(4096);
    require((sprite.cstat & 48) == 16, "Wall sprites cannot acquire a slope");
}

void testSlopedSpriteAlignmentAndTransforms()
{
    MapDocument doc;
    QString error;
    require(doc.addPolyline({{0, 0}, {4096, 0}, {4096, 4096}, {0, 4096}}, true), "Slope alignment room");
    const auto id = doc.addSprite({1024, 2048});
    auto sector = doc.sectors()[0];
    sector.floorstat = sector.ceilingstat = 2;
    sector.floorheinum = 512;
    sector.ceilingheinum = -256;
    sector.ceilingz = -16384;
    doc.setSector(0, sector);
    require(doc.alignSpriteToSurface(id, true, error), "Align sprite to slope");
    auto aligned = doc.sprites()[id];
    require(aligned.angle == 270 && aligned.slope() == 512 && aligned.z == 4096 && !(aligned.cstat & 8),
            "Floor alignment matches plane and faces up");
    require(doc.alignSpriteToSurface(id, false, error), "Align sprite to ceiling");
    require(doc.sprites()[id].slope() == -256 && doc.sprites()[id].z == -18432 && (doc.sprites()[id].cstat & 8),
            "Ceiling alignment matches negative slope and faces down");
    doc.setSprite(id, aligned);
    const auto before = doc;
    MapDocument::TransformSelection selection;
    selection.sprites.insert(id);
    require(doc.transformSelection(selection, {2048, 2048}, 0, true, error), "Mirror sloped sprite");
    require(doc.sprites()[id].angle == 90 && doc.sprites()[id].slope() == 512 && (doc.sprites()[id].cstat & 4),
            "Mirror reflects slope direction and texture axis");
    require(doc.transformSelection(selection, {2048, 2048}, 0, true, error) && doc == before,
            "Double mirror restores sloped sprite exactly");
    require(doc.transformSelection(selection, {2048, 2048}, 90, false, error), "Rotate sloped sprite");
    require(doc.sprites()[id].angle == 0 && doc.sprites()[id].slope() == 512, "Rotation preserves signed slope");
    const auto valid = doc;
    require(!doc.alignSpriteToSurface(99, true, error) && doc == valid, "Invalid alignment is atomic");
}

void testSpriteAlignmentAfterMovingBetweenSectors()
{
    MapDocument doc;
    QString error;
    require(doc.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Source room");
    require(doc.addPolyline({{2048, 0}, {3072, 0}, {3072, 1024}, {2048, 1024}}, true), "Destination room");
    doc.setSectorFloorZ(0, 100);
    doc.setSectorFloorZ(1, 500);
    const auto id = doc.addSprite({256, 256});
    require(doc.alignSpriteToSurface(id, true, error) && doc.sprites()[id].z == 100,
            "Initial alignment assigns the source sector");
    doc.setSpritePositions({{id, {2304, 256}}});
    require(doc.alignSpriteToSurface(id, true, error) && doc.sprites()[id].z == 500 && doc.sprites()[id].sectorId == 1,
            "Moved sprite aligns to the destination floor");
    doc.setSpritePositions({{id, {1536, 256}}});
    const auto outside = doc;
    require(!doc.alignSpriteToSurface(id, false, error) && doc == outside,
            "A previous sector cannot supply a ceiling outside all rooms");
}

void testRotateAndMirrorSlopedSector()
{
    MapDocument transformed;
    QString error;
    require(transformed.addPolyline({{0, 0}, {1024, 0}, {1024, 512}, {0, 512}}, true), "Transform source");
    const auto sprite = transformed.addSprite({256, 128});
    transformed.setSpriteAngle(sprite, 30);
    transformed.setPlayerStartPosition({512, 128});
    auto slope = transformed.sectors()[0];
    slope.floorstat = 2;
    slope.floorheinum = 256;
    transformed.setSector(0, slope);
    auto side = transformed.walls()[0].forwardSide;
    side.texture = 123;
    side.xpanning = 29;
    transformed.setWallSide(0, false, side);
    const auto original = transformed;
    MapDocument::TransformSelection targets;
    targets.sectors = {0};
    for (int i = 0; i < 4; ++i) {
        require(transformed.transformSelection(targets, {512, 256}, 90, false, error), "Quarter turn succeeds");
    }
    require(transformed == original, "Four quarter turns restore all geometry and directional objects");
    require(transformed.transformSelection(targets, {512, 256}, 90, true, error), "Mirror sloped sector");
    checkSideReferences(transformed);
    require(transformed.sprites()[0].position == QPointF(768, 128) && transformed.sprites()[0].angle == 150,
            "Mirror includes sprite position and facing");
    require(transformed.sectors()[0].walls.front() == original.sectors()[0].walls.front()
                && transformed.sectors()[0].floorheinum == 256,
            "Mirror preserves slope first wall and steepness");
    require(transformed.transformSelection(targets, {512, 256}, 90, true, error), "Second mirror succeeds");
    require(transformed == original, "Two mirrors restore loops, wall sides and objects");
    require(!transformed.transformSelection(targets, {200000, 0}, 180, false, error) && transformed == original,
            "Out of bounds transform is atomic");
    auto relative = transformed.sectors()[0];
    relative.floorstat |= 64;
    transformed.setSector(0, relative);
    const auto beforeRelative = transformed;
    require(!transformed.transformSelection(targets, {}, 0, true, error) && transformed == beforeRelative,
            "Unsupported mirrored alignment is rejected atomically");
    MapDocument::TransformSelection partial;
    partial.vertices = {0};
    require(!transformed.transformSelection(partial, {512, 256}, 90, false, error),
            "Partial slope transforms are rejected");
}

void testMirrorConnectedSectorsAndHoles()
{
    MapDocument connected;
    QString error;
    require(connected.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Transform adjacent first");
    require(connected.addPolyline({{1024, 0}, {2048, 0}, {2048, 1024}, {1024, 1024}}, true),
            "Transform adjacent second");
    MapDocument::TransformSelection targets;
    targets.sectors = {0, 1};
    const auto original = connected;
    require(connected.transformSelection(targets, {1024, 512}, 0, true, error), "Mirror connected sectors");
    checkSideReferences(connected);
    require(std::count_if(connected.walls().begin(), connected.walls().end(),
                          [](const auto &w) {
                              return w.isTwoSided();
                          })
                == 1,
            "Mirror retains portal");
    require(connected.transformSelection(targets, {1024, 512}, 0, true, error) && connected == original,
            "Double mirror restores shared side properties");
    targets.sectors = {0};
    require(!connected.transformSelection(targets, {512, 512}, 0, true, error) && connected == original,
            "Reject mirroring across an unselected neighbor connection");
    MapDocument holes, fragment;
    require(holes.addPolyline({{0, 0}, {4096, 0}, {4096, 4096}, {0, 4096}}, true), "Transform hole outer");
    require(holes.addPolyline({{1024, 1024}, {2048, 1024}, {2048, 2048}, {1024, 2048}}, true), "Transform hole inner");
    require(holes.copySectors({0}, fragment, error), "Independent sector with hole");
    const auto ring = fragment;
    require(fragment.transformSelection(targets, {2048, 2048}, 90, true, error), "Mirror hole loops");
    checkSideReferences(fragment);
    require(!occupied(fragment, {2560, 1536}), "Mirrored hole stays empty");
    require(fragment.transformSelection(targets, {2048, 2048}, 90, true, error) && fragment == ring,
            "Double mirror restores hole ordering");
}

void testCopyAndPasteSectors()
{
    MapDocument source, fragment;
    QString error;
    require(source.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Copy source room");
    require(source.addPolyline({{1024, 0}, {2048, 0}, {2048, 1024}, {1024, 1024}}, true), "Copy adjacent room");
    auto sector = source.sectors()[0];
    sector.floorTexture = 42;
    sector.lotag = 7;
    sector.floorheinum = 512;
    sector.floorstat = 2;
    source.setSector(0, sector);
    const auto spriteId = source.addSprite({256, 256});
    auto sprite = source.sprites()[spriteId];
    sprite.texture = 123;
    sprite.hitag = 17;
    sprite.owner = static_cast<int>(spriteId);
    source.setSprite(spriteId, sprite);
    require(source.copySectors({0, 1, 0}, fragment, error), "Copy adjacent sectors with duplicate selection IDs");
    require(fragment.sectors().size() == 2 && fragment.walls().size() == 7 && fragment.vertices().size() == 6,
            "Copy deduplicates shared walls and vertices");
    require(fragment.sprites().size() == 1 && fragment.sprites()[0].sectorId == 0,
            "Copy includes newly created sprites by location");
    require(fragment.sectors()[0].floorTexture == 42 && fragment.sectors()[0].floorheinum == 512,
            "Copy preserves surface properties");
    checkSideReferences(fragment);
    const auto before = source;
    require(source.pasteSectors(fragment, {4096, 0}, error), "Paste connected fragment");
    require(source.sectors().size() == 4 && source.vertices().size() == 12 && source.walls().size() == 14,
            "Paste appends fresh geometry");
    checkSideReferences(source);
    require(source.sprites()[1].position == QPointF(4352, 256) && source.sprites()[1].sectorId == 2
                && source.sprites()[1].owner == 1 && source.sprites()[1].hitag == 17,
            "Pasted sprite references are remapped");
    require(source.vertices()[0] == before.vertices()[0] && source.sectors()[0] == before.sectors()[0],
            "Paste leaves source geometry unchanged");
    MapDocument single;
    require(before.copySectors({1}, single, error), "Copy only one side of a portal");
    require(std::none_of(single.walls().begin(), single.walls().end(),
                         [](const auto &w) {
                             return w.isTwoSided();
                         }),
            "External portals become solid walls");
    checkSideReferences(single);
    const auto settled = source;
    require(!source.pasteSectors(fragment, {std::numeric_limits<qreal>::quiet_NaN(), 0}, error) && source == settled,
            "Invalid paste is transactional");
    require(source.pasteSectors(single, {0, 0}, error), "Coincident independent sectors can be pasted");
    require(source.vertices().size() == settled.vertices().size() + 4, "Coincident paste never welds vertices");

    MapDocument holes;
    require(holes.addPolyline({{0, 0}, {4096, 0}, {4096, 4096}, {0, 4096}}, true), "Hole outer room");
    require(holes.addPolyline({{1024, 1024}, {2048, 1024}, {2048, 2048}, {1024, 2048}}, true), "Hole inner room");
    require(holes.copySectors({0}, fragment, error), "Copy sector containing a hole");
    require(fragment.sectors()[0].loopStarts == holes.sectors()[0].loopStarts, "Copy preserves hole loops");
    require(holes.pasteSectors(fragment, {8192, 0}, error), "Paste sector containing a hole");
    require(holes.sectorsAt({9728, 1536}).empty(), "Pasted hole remains empty");
    checkSideReferences(holes);
}

void testScopedEditsInOverlappingSectors()
{
    MapDocument stacked;
    QString error;
    const std::vector<QPointF> outline{{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}};
    require(stacked.addPolyline(outline, true), "Create lower room");
    stacked.setPlayerStartPosition({256, 256});
    require(stacked.addPolyline(outline, true, &error, std::set<MapDocument::SectorId>{}),
            "Create independent coincident room");
    stacked.setSectorCeilingZ(1, -16384);
    stacked.setSectorFloorZ(1, -12288);
    require(stacked.sectorsAt({512, 512}).size() == 2, "Picking reports both overlapping sectors");
    require(stacked.vertices().size() == 8 && stacked.walls().size() == 8,
            "Independent drawing does not weld coincident geometry");
    auto sprite = MapDocument::Sprite{};
    sprite.position = {256, 512};
    sprite.z = -14000;
    sprite.texture = 1;
    sprite.sectorId = 1;
    const auto spriteId = stacked.addSprite(sprite.position);
    stacked.setSprite(spriteId, sprite);
    auto moved = stacked;
    moved.setSpritePositions({{spriteId, {768, 512}}});
    require(moved.alignSpriteToSurface(spriteId, true, error) && moved.sprites()[spriteId].sectorId == 1
                && moved.sprites()[spriteId].z == -12288,
            "Alignment preserves a valid layer in overlapping rooms");
    const auto before = stacked;
    require(!stacked.addPolyline({{512, 0}, {512, 1024}}, false, &error) && stacked == before,
            "Unfiltered ambiguous split fails transactionally");
    require(!stacked.addPolyline({{512, 0}, {512, 1024}}, false, &error, std::set<MapDocument::SectorId>{0, 1})
                && stacked == before,
            "An ambiguous filter cannot merge independent rooms");
    require(stacked.addPolyline({{512, 0}, {512, 1024}}, false, &error, std::set<MapDocument::SectorId>{0}),
            "Split only lower room");
    require(stacked.sectors().size() == 3 && stacked.sectors()[1] == before.sectors()[1],
            "Upper room boundary and properties unchanged");
    for (auto w : before.sectors()[1].walls) {
        require(stacked.walls()[w] == before.walls()[w], "Upper walls unchanged");
    }
    for (auto v : before.sectors()[1].vertices) {
        require(stacked.vertices()[v] == before.vertices()[v], "Upper vertices unchanged");
    }
    require(stacked.sprites()[spriteId] == before.sprites()[spriteId], "Upper sprite membership unchanged");
    checkSideReferences(stacked);
    const auto split = stacked;
    require(!stacked.addPolyline({{100, 100}, {900, 900}, {100, 900}, {900, 100}}, true, &error,
                                 std::set<MapDocument::SectorId>{0})
                && stacked == split,
            "Invalid drawing rolls back inserted boundary points too");
    require(!stacked.addPolyline(outline, true, &error, std::set<MapDocument::SectorId>{999}) && stacked == split,
            "Stale scope is rejected");

    MapDocument portal;
    require(portal.addPolyline(outline, true), "Portal source");
    require(portal.addPolyline({{1024, 0}, {2048, 0}, {2048, 1024}, {1024, 1024}}, true), "Portal neighbor");
    require(portal.addPolyline(outline, true, &error, std::set<MapDocument::SectorId>{}),
            "Independent room over portal source");
    const auto protectedSector = portal.sectors()[2];
    const auto protectedWalls = portal.walls();
    const auto neighborCount = portal.sectors()[1].walls.size();
    require(portal.addPolyline({{512, 0}, {1024, 512}}, false, &error, std::set<MapDocument::SectorId>{0}),
            "Split attached to a real portal midpoint");
    require(portal.sectors()[1].walls.size() == neighborCount + 1,
            "Real portal counterpart is split consistently even outside filter");
    require(portal.sectors()[2] == protectedSector, "Independent overlapping room is not a portal counterpart");
    for (auto w : protectedSector.walls) {
        require(portal.walls()[w] == protectedWalls[w], "Portal edit preserves independent wall");
    }
    checkSideReferences(portal);
}

void testAttachSectorToPartialWall()
{
    for (bool closed : {false, true}) {
        for (bool subdivided : {false, true}) {
            MapDocument attached;
            require(attached.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Wall attachment source");
            attached.setSectorFloorZ(0, -4096);
            attached.setSectorCeilingZ(0, -16384);
            attached.setSectorLotag(0, 17);
            if (subdivided) {
                require(attached.splitWall(1, {1024, 512}).has_value(), "Subdivide attachment wall");
            }
            const auto before = attached;
            require(!attached.addPolyline({{1024, 256}, {1536, 256}}, false),
                    "Unfinished attachment creates no sector");
            require(attached == before, "Unfinished attachment rolls back wall splits");
            require(attached.addPolyline({{1024, 256}, {1536, 256}, {1536, 768}, {1024, 768}}, closed),
                    "Attach room to two points inside the same wall");
            require(attached.sectors().size() == 2, "Attachment creates exactly one new room");
            require(attached.walls().size() == (subdivided ? 10u : 9u), "Attachment reuses shared wall segments");
            require(attached.sectors()[0].lotag == 17, "Splitting boundary preserves source properties");
            require(attached.sectors()[1].floorz == -4096 && attached.sectors()[1].ceilingz == -16384,
                    "New room inherits heights at wall attachment");
            int portals = 0;
            for (const auto &wall : attached.walls()) {
                if (!wall.isTwoSided()) {
                    continue;
                }
                ++portals;
                require(attached.vertices()[wall.start].position.x() == 1024
                            && attached.vertices()[wall.end].position.x() == 1024,
                        "Shared wall becomes the portal");
            }
            require(portals == (subdivided ? 2 : 1), "Every shared segment is two-sided");
            checkSideReferences(attached);
        }
    }
}

void testAttachedWallsInheritClosestTexture()
{
    MapDocument textured;
    require(textured.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Textured attachment source");
    for (std::size_t wall = 0; wall < textured.walls().size(); ++wall) {
        auto front = textured.walls()[wall].forwardSide;
        auto back = textured.walls()[wall].reverseSide;
        front.texture = 100 + static_cast<int>(wall);
        back.texture = 200 + static_cast<int>(wall);
        textured.setWallSide(wall, false, front);
        textured.setWallSide(wall, true, back);
    }
    auto closest = textured.walls()[1].forwardSide;
    closest.texture = 701;
    textured.setWallSide(1, false, closest);
    require(textured.addPolyline({{1024, 400}, {1300, 400}, {1300, 600}, {1024, 600}}, true),
            "Draw neighboring room beside textured wall");
    require(textured.sectors().size() == 2, "Neighboring room attaches to source sector");
    int inheritedWalls = 0;
    for (std::size_t wall = 6; wall < textured.walls().size(); ++wall) {
        ++inheritedWalls;
        require(textured.walls()[wall].forwardSide.texture == 701 && textured.walls()[wall].reverseSide.texture == 701,
                "New boundary inherits texture from its closest connected wall");
    }
    require(inheritedWalls == 3, "All three new boundary walls inherit a texture");
}

void testAttachedSectorsInheritHeights()
{
    MapDocument attached;
    require(attached.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Attachment source");
    attached.setSectorFloorZ(0, -4096);
    attached.setSectorCeilingZ(0, -16384);
    attached.setSectorFloorTexture(0, 123);
    attached.setSectorCeilingTexture(0, 456);
    attached.setSectorLotag(0, 17);
    require(attached.addPolyline({{1024, 0}, {2048, 0}, {2048, 1024}, {1024, 1024}}, true), "Draw attached room");
    require(attached.sectors()[1].floorz == -4096 && attached.sectors()[1].ceilingz == -16384,
            "Shared-edge attachment inherits both heights");
    require(attached.sectors()[1].floorTexture == 123 && attached.sectors()[1].ceilingTexture == 456,
            "Shared-edge attachment inherits both textures");
    require(attached.sectors()[1].lotag == 0, "Attachment does not copy unrelated properties");
    attached.setSectorFloorZ(1, 4096);
    attached.setSectorCeilingZ(1, -2048);
    attached.setSectorFloorTexture(1, 789);
    attached.setSectorCeilingTexture(1, 890);
    require(attached.addPolyline({{2048, 1024}, {2048, 2048}, {0, 2048}, {0, 1024}, {1024, 1024}}, true),
            "Draw room attached to sources with different heights");
    require(attached.sectors()[2].floorz == 4096 && attached.sectors()[2].ceilingz == -2048,
            "First drawn attachment chooses height source");
    require(attached.sectors()[2].floorTexture == 789 && attached.sectors()[2].ceilingTexture == 890,
            "Textures use the same first attachment as heights");
    require(attached.sectors()[0].floorTexture == 123 && attached.sectors()[0].ceilingTexture == 456,
            "Existing sector textures remain unchanged");
    require(attached.sectors()[0].floorz == -4096 && attached.sectors()[1].floorz == 4096,
            "Existing sectors retain independent heights");
    require(attached.addPolyline({{0, 0}, {-1024, 0}, {-1024, -1024}, {0, -1024}}, true), "Draw corner-attached room");
    require(attached.sectors()[3].floorz == -4096 && attached.sectors()[3].ceilingz == -16384,
            "Single-vertex attachment inherits heights");
    require(attached.sectors()[3].floorTexture == 123 && attached.sectors()[3].ceilingTexture == 456,
            "Single-vertex attachment inherits textures");
    require(attached.addPolyline({{4096, 0}, {5120, 0}, {5120, 1024}, {4096, 1024}}, true), "Draw detached room");
    require(attached.sectors()[4].floorz == 0 && attached.sectors()[4].ceilingz == -8192,
            "Detached room retains default heights");
    checkSideReferences(attached);
}

void testSplitSharedWall()
{
    MapDocument split;
    require(split.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Split outer room");
    require(split.addPolyline({{256, 256}, {768, 256}, {768, 768}, {256, 768}}, true), "Split inner room");
    split.setSectorLotag(0, 17);
    split.setSectorFloorZ(1, 4096);
    const auto before = split;
    require(!split.splitWall(0, {0, 0}), "Do not split at an endpoint");
    require(!split.splitWall(0, {512, 1}), "Do not bend a wall to an off-line point");
    require(!split.splitWall(999, {512, 0}), "Reject unknown wall");
    require(split == before, "Rejected splits leave document unchanged");
    require(split.splitWall(0, {512, 0}).has_value(), "Split outer wall");
    require(split.sectors()[0].loopStarts == std::vector<std::size_t>({0, 5}),
            "Splitting outer loop shifts hole start");
    checkSideReferences(split);
    const auto wallId = split.sectors()[1].walls.front();
    const auto wall = split.walls()[wallId];
    auto front = wall.forwardSide;
    auto back = wall.reverseSide;
    front.texture = 123;
    front.xpanning = 37;
    back.texture = 456;
    back.lotag = 42;
    split.setWallSide(wallId, false, front);
    split.setWallSide(wallId, true, back);
    const auto position = (split.vertices()[wall.start].position + split.vertices()[wall.end].position) / 2.0;
    const auto vertexId = split.splitWall(wallId, position);
    require(vertexId.has_value(), "Split shared wall");
    require(split.vertices()[*vertexId].position == position, "Inserted vertex position");
    auto firstFront = front, lastFront = front, firstBack = back, lastBack = back;
    firstFront.xrepeat = lastFront.xrepeat = front.xrepeat / 2;
    firstBack.xrepeat = lastBack.xrepeat = back.xrepeat / 2;
    lastFront.xpanning = (front.xpanning + firstFront.xrepeat * 8) % 256;
    firstBack.xpanning = (back.xpanning + lastBack.xrepeat * 8) % 256;
    require(split.walls()[wallId].forwardSide == firstFront && split.walls().back().forwardSide == lastFront
                && split.walls()[wallId].reverseSide == firstBack && split.walls().back().reverseSide == lastBack,
            "Split preserves density and continues both sides' texture coordinates");
    require(split.sectors()[0].walls.size() == 10 && split.sectors()[1].walls.size() == 5,
            "Shared wall split updates both sectors");
    require(split.sectors()[0].lotag == 17 && split.sectors()[1].floorz == 4096, "Sector properties survive splits");
    checkSideReferences(split);
}

void testSplitDiagonalWall()
{
    MapDocument diagonal;
    require(diagonal.addPolyline({{0, 0}, {1024, 1024}, {0, 1024}}, true), "Diagonal room");
    require(diagonal.splitWall(0, {256, 256}).has_value(), "Split diagonal wall");
    checkSideReferences(diagonal);
}

void testNestedSectorBoundaries()
{
    MapDocument islands;
    require(islands.addPolyline({{0, 0}, {1000, 0}, {1000, 1000}, {0, 1000}}, true), "Outer room");
    islands.setSectorLotag(0, 17);
    require(islands.addPolyline({{100, 100}, {400, 100}, {400, 400}, {100, 400}}, true), "Inner box");
    islands.setSectorFloorZ(1, -1024);
    require(islands.sectors()[0].loopStarts == std::vector<std::size_t>({0, 4}), "Room gets a hole");
    for (auto wall : islands.sectors()[1].walls) {
        require(islands.walls()[wall].isTwoSided(), "Box connects to surrounding room");
    }
    require(islands.addPolyline({{600, 600}, {800, 600}, {800, 800}, {600, 800}}, true), "Second box");
    require(islands.sectors()[0].loopStarts.size() == 3, "Multiple boxes produce separate holes");
    require(islands.sectors()[0].lotag == 17 && islands.sectors()[1].floorz == -1024,
            "Rebuilding holes retains sector properties");
    require(islands.addPolyline({{150, 150}, {250, 150}, {250, 250}, {150, 250}}, true), "Box on box");
    require(islands.sectors()[1].loopStarts.size() == 2 && islands.sectors()[0].loopStarts.size() == 3,
            "Nested box attaches only to its immediate parent");
    islands.setVertexPositions({{4, {90, 100}}});
    checkSideReferences(islands);
    islands.removeWalls({12});
    checkSideReferences(islands);
    require(islands.sectors()[0].lotag == 17 && islands.sectors()[1].floorz == -1024,
            "Deleting an island edge retains properties");
}

void testDocumentEqualityAfterEdits()
{
    MapDocument edited;
    require(edited == MapDocument{}, "New documents have no changes");
    require(edited.addPolyline({{0, 0}, {100, 0}, {100, 100}, {0, 100}}, true),
            "Create document for saved-state comparison");
    const auto saved = edited;
    require(edited == saved, "Saved snapshot matches document");
    edited.setSectorFloorTexture(0, 42);
    require(!(edited == saved), "Texture changes differ from saved snapshot");
    edited.setSectorFloorTexture(0, saved.sectors()[0].floorTexture);
    require(edited == saved, "Restoring a property removes unsaved changes");
    auto changedSide = edited.walls()[0].reverseSide;
    changedSide.shade = 12;
    edited.setWallSide(0, true, changedSide);
    require(!(edited == saved), "Wall back-side changes are tracked");
    edited = saved;
    edited.setVertexPositions({{0, {-10, 0}}});
    require(!(edited == saved), "Vertex movement is tracked");
    edited = saved;
    const auto sprite = edited.addSprite({50, 50});
    require(!(edited == saved), "Sprite insertion is tracked");
    const auto withSprite = edited;
    edited.setSpriteAngle(sprite, 90);
    require(!(edited == withSprite), "Sprite properties are tracked");
    edited.removeSprites({sprite});
    require(edited == saved, "Removing an added sprite restores saved state");
    edited.setPlayerStartAngle(90);
    require(!(edited == saved), "Player start changes are tracked");
}

void testRemoveEachRectangleWall()
{
    // Every edge (including the closing edge) must remove only its own wall.
    for (MapDocument::WallId deleted = 0; deleted < 4; ++deleted) {
        MapDocument rectangle;
        require(rectangle.addPolyline({{0, 0}, {100, 0}, {100, 100}, {0, 100}}, true),
                "Rectangle for individual edge deletion");
        for (MapDocument::WallId id = 0; id < 4; ++id) {
            auto side = rectangle.walls()[id].forwardSide;
            side.texture = 100 + id;
            rectangle.setWallSide(id, false, side);
        }
        rectangle.removeWalls({deleted});
        require(rectangle.walls().size() == 3 && rectangle.sectors().size() == 1,
                "Single rectangle edge deletion must preserve the other three walls");
        for (MapDocument::WallId id = 0; id < 4; ++id) {
            const bool retained =
                std::any_of(rectangle.walls().begin(), rectangle.walls().end(), [&](const auto &wall) {
                    return wall.forwardSide.texture == static_cast<int>(100 + id);
                });
            require(retained == (id != deleted), "Only the selected wall's properties should disappear");
        }
        checkSideReferences(rectangle);
    }
}

void testPreserveGeometryIdsAcrossEdits()
{
    MapDocument document;
    require(document.addPolyline({{0, 0}, {100, 0}, {100, 100}, {0, 100}}, true), "First sector");
    require(document.addPolyline({{300, 0}, {400, 0}, {400, 100}, {300, 100}}, true), "Second sector");
    auto first = document.sectors()[0];
    std::rotate(first.walls.begin(), first.walls.begin() + 1, first.walls.end());
    std::rotate(first.vertices.begin(), first.vertices.begin() + 1, first.vertices.end());
    first.lotag = 42;
    first.floorheinum = 256;
    document.setSector(0, first);
    const auto secondWalls = document.sectors()[1].walls;

    // This neighbor is discovered through sector 0's first geometric edge,
    // before the disconnected sector 1 in the wall traversal.
    require(document.addPolyline({{100, 0}, {0, 0}, {0, -100}, {100, -100}}, true), "Neighbor sector");
    require(document.sectors().size() == 3, "Expected three sectors");
    require(document.sectors()[0].walls == first.walls, "First sector and first wall must stay stable");
    require(document.sectors()[1].walls == secondWalls, "Neighbor must not renumber second sector");
    require(document.sectors()[0].lotag == 42 && document.sectors()[0].floorheinum == 256,
            "Sector properties must survive rebuilding");
    const auto neighborWalls = document.sectors()[2].walls;
    checkSideReferences(document);

    document.setVertexPositions({{first.vertices[0], {120, 0}}});
    require(document.sectors()[0].walls == first.walls && document.sectors()[1].walls == secondWalls
                && document.sectors()[2].walls == neighborWalls,
            "Moving a vertex must preserve numbers");
    checkSideReferences(document);

    require(!document.addPolyline({{600, 0}, {700, 0}}, false), "Open isolated line must be rejected");
    require(document.sectors()[1].walls == secondWalls && document.sectors()[2].walls == neighborWalls,
            "Rejected geometry must preserve numbers");
    checkSideReferences(document);

    // Moving geometry must never silently delete a sector or rebuild its neighbors.
    const auto beforeCollapse = document;
    std::vector<std::pair<MapDocument::VertexId, QPointF>> collapsed;
    for (const auto vertex : document.sectors()[1].vertices) {
        collapsed.push_back({vertex, {300, 0}});
    }
    document.setVertexPositions(collapsed);
    require(document.sectors().size() == beforeCollapse.sectors().size(),
            "Moving coordinates retains explicit sectors");
    QString collapseError;
    require(!document.validateTopologyChange(beforeCollapse, collapseError),
            "Reject collapsing a sector before committing the edit");
    document = beforeCollapse;
    checkSideReferences(document);
}

void testRemoveWallsAndCompactGeometry()
{
    MapDocument deletion;
    require(deletion.addPolyline({{0, 0}, {100, 0}, {100, 100}, {0, 100}}, true), "Deletion sector");
    require(deletion.addPolyline({{300, 0}, {400, 0}, {400, 100}, {300, 100}}, true), "Unaffected sector");
    deletion.setSectorLotag(0, 42);
    deletion.setSectorLotag(1, 77);
    auto side = deletion.walls()[4].forwardSide;
    side.texture = 123;
    deletion.setWallSide(4, false, side);
    deletion.removeWalls({0});
    require(deletion.walls().size() == 7 && deletion.sectors().size() == 2 && deletion.sectors()[0].walls.size() == 3,
            "Deleting an outer line must leave a closed triangle");
    require(deletion.sectors()[0].lotag == 42 && deletion.sectors()[1].lotag == 77
                && deletion.walls()[3].forwardSide.texture == 123,
            "Wall compaction must preserve unaffected sector and side properties");
    checkSideReferences(deletion);
    deletion.removeWalls({2, 0, 2, 999});
    require(deletion.walls().size() == 4 && deletion.vertices().size() == 4,
            "Multiple deletion must deduplicate IDs and remove orphaned vertices");
    require(deletion.sectors()[0].lotag == 77, "Unaffected sector survives repeated deletion");
    checkSideReferences(deletion);
    deletion.removeWalls({});
    deletion.removeWalls({999});
    require(deletion.walls().size() == 4, "Empty and invalid selections must be harmless");
    deletion.removeWalls({0, 1, 2, 3, 4});
    require(deletion.walls().empty() && deletion.vertices().empty() && deletion.sectors().empty(),
            "Deleting every line must clear geometry");
}

void testRemoveSharedWall()
{
    MapDocument shared;
    require(shared.addPolyline({{0, 0}, {100, 0}, {100, 100}, {0, 100}}, true), "Shared first sector");
    require(shared.addPolyline({{100, 0}, {200, 0}, {200, 100}, {100, 100}}, true), "Shared second sector");
    require(shared.walls()[1].isTwoSided(), "Expected shared line");
    shared.removeWalls({1});
    require(shared.walls().size() == 6 && shared.sectors().size() == 2 && shared.sectors()[0].walls.size() == 3
                && shared.sectors()[1].walls.size() == 3,
            "Deleting shared line must keep both sectors closed");
    require(std::none_of(shared.walls().begin(), shared.walls().end(),
                         [](const auto &wall) {
                             return wall.isTwoSided();
                         }),
            "Deleted portal must leave no stale two-sided references");
    checkSideReferences(shared);
}

void testCollapseMultipleEdges()
{
    MapDocument multiple;
    require(multiple.addPolyline({{0, 0}, {100, 0}, {200, 100}, {100, 200}, {0, 200}}, true), "Multi-edge sector");
    multiple.setSectorLotag(0, 91);
    multiple.removeWalls({1, 0, 1});
    require(multiple.sectors().size() == 1 && multiple.walls().size() == 3 && multiple.sectors()[0].lotag == 91,
            "Adjacent selected edges collapse to a closed triangle");
    require(multiple.vertices()[0].position == QPointF(0, 0), "Collapse keeps the lowest-numbered endpoint");
    checkSideReferences(multiple);

    multiple.removeWalls({0});
    require(multiple.sectors().empty() && multiple.walls().empty() && multiple.vertices().empty(),
            "Deleting one edge of a triangle must leave no stray line or vertices");
}

void testCollapseTrianglePreservesNeighbor()
{
    MapDocument adjacentTriangle;
    require(adjacentTriangle.addPolyline({{0, 0}, {100, 0}, {0, 100}}, true), "Triangle to collapse");
    require(adjacentTriangle.addPolyline({{100, 0}, {100, 100}, {0, 100}}, true), "Neighbor to preserve");
    adjacentTriangle.setSectorLotag(1, 73);
    adjacentTriangle.removeWalls({0});
    require(adjacentTriangle.sectors().size() == 1 && adjacentTriangle.walls().size() == 3
                && adjacentTriangle.vertices().size() == 3 && adjacentTriangle.sectors()[0].lotag == 73,
            "Collapsed triangle cleanup must preserve the neighbor's boundary");
    checkSideReferences(adjacentTriangle);
}

void testSubdivideRaisedInnerSector()
{
    for (const auto &cut :
         std::vector<std::pair<std::vector<QPointF>, bool>>{{{{1024, 1024}, {3072, 3072}}, false},
                                                            {{{2048, 1024}, {2048, 3072}}, false},
                                                            {{{1024, 1024}, {3072, 1024}, {2048, 2048}}, true}}) {
        for (bool reverse : {false, true}) {
            MapDocument raised;
            require(raised.addPolyline({{0, 0}, {4096, 0}, {4096, 4096}, {0, 4096}}, true),
                    "Raised subdivision outer room");
            require(raised.addPolyline({{1024, 1024}, {3072, 1024}, {3072, 3072}, {1024, 3072}}, true),
                    "Raised subdivision inner room");
            raised.setSectorFloorZ(1, -2048);
            raised.setSectorCeilingZ(1, -6144);
            raised.setSectorFloorTexture(1, 123);
            raised.setSectorCeilingTexture(1, 456);
            auto points = cut.first;
            if (reverse) {
                std::reverse(points.begin(), points.end());
            }
            require(raised.addPolyline(points, cut.second), "Subdivide raised inner sector");
            require(raised.sectors().size() == 3, "Inner subdivision produces two pieces and the surrounding room");
            require(raised.sectors()[0].floorz == 0 && raised.sectors()[0].ceilingz == -8192,
                    "Inner subdivision preserves surrounding room heights");
            for (std::size_t s = 1; s < raised.sectors().size(); ++s) {
                require(raised.sectors()[s].floorz == -2048 && raised.sectors()[s].ceilingz == -6144,
                        "Both inner pieces retain the original floor and ceiling heights");
                require(raised.sectors()[s].floorTexture == 123 && raised.sectors()[s].ceilingTexture == 456,
                        "Inner pieces inherit textures from the subdivided sector");
            }
            checkSideReferences(raised);
        }
    }
}

void testNestedSectorHeightInheritance()
{
    MapDocument nestedHeights;
    require(nestedHeights.addPolyline({{0, 0}, {1000, 0}, {1000, 1000}, {0, 1000}}, true), "Parent room");
    nestedHeights.setSectorFloorZ(0, 4096);
    nestedHeights.setSectorCeilingZ(0, -16384);
    require(nestedHeights.addPolyline({{100, 100}, {900, 100}, {900, 900}, {100, 900}}, true), "Child room");
    require(nestedHeights.sectors()[1].floorz == 4096 && nestedHeights.sectors()[1].ceilingz == -16384,
            "Child inherits parent heights");
    nestedHeights.setSectorFloorZ(1, 2048);
    nestedHeights.setSectorCeilingZ(1, -12288);
    require(nestedHeights.addPolyline({{200, 200}, {800, 200}, {800, 800}, {200, 800}}, true), "Grandchild room");
    require(nestedHeights.sectors()[2].floorz == 2048 && nestedHeights.sectors()[2].ceilingz == -12288,
            "Nearest parent supplies heights");
    require(nestedHeights.addPolyline({{2000, 0}, {3000, 0}, {3000, 1000}, {2000, 1000}}, true), "Outside room");
    require(nestedHeights.sectors()[3].floorz == 0 && nestedHeights.sectors()[3].ceilingz == -8192,
            "Outside room uses defaults");
    require(nestedHeights.sectors()[0].floorz == 4096 && nestedHeights.sectors()[1].floorz == 2048
                && nestedHeights.sectors()[2].ceilingz == -12288,
            "Rebuild preserves existing heights");
    checkSideReferences(nestedHeights);

    nestedHeights.setSectorFloorZ(2, -2048);
    nestedHeights.setSectorCeilingZ(2, -6144);
    require(nestedHeights.addPolyline({{200, 500}, {800, 500}}, false), "Split raised sector nested two levels deep");
    require(std::count_if(nestedHeights.sectors().begin(), nestedHeights.sectors().end(),
                          [](const auto &sector) {
                              return sector.floorz == -2048 && sector.ceilingz == -6144;
                          })
                == 2,
            "Deeply nested subdivision preserves both inner pieces' heights");
    require(nestedHeights.sectors()[0].floorz == 4096 && nestedHeights.sectors()[0].ceilingz == -16384
                && nestedHeights.sectors()[1].floorz == 2048 && nestedHeights.sectors()[1].ceilingz == -12288,
            "Deep subdivision preserves both enclosing sectors' heights");
    checkSideReferences(nestedHeights);
}

void testWallTextureDensityDuringDrag()
{
    MapDocument density;
    require(density.addPolyline({{0, 0}, {2048, 0}, {2048, 1024}, {0, 1024}}, true), "Density room");
    require(density.walls()[0].forwardSide.xrepeat == 16 && density.walls()[1].forwardSide.xrepeat == 8,
            "New walls have length-based density");
    auto custom = density.walls()[0].forwardSide;
    custom.xrepeat = 32;
    custom.yrepeat = 21;
    density.setWallSide(0, false, custom);
    const auto dragStart = density;
    density.setVertexPositions({{1, {2050, 0}}}, &dragStart);
    density.setVertexPositions({{1, {4096, 0}}}, &dragStart);
    require(density.walls()[0].forwardSide.xrepeat == 64 && density.walls()[0].reverseSide.xrepeat == 32
                && density.walls()[0].forwardSide.yrepeat == 21,
            "Resize preserves custom density on both sides");
    density.setVertexPositions({{1, {2048, 0}}}, &dragStart);
    require(density.walls()[0].forwardSide.xrepeat == 32, "Drag back restores exact repeat");
    require(density.defaultWallXRepeat(0) == 16, "Reset computes default independent of custom density");
}

void testStickSpriteToWall()
{
    MapDocument ornament;
    require(ornament.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Ornament room");
    const auto decoration = ornament.addSprite({900, 512});
    auto decorationValues = ornament.sprites()[decoration];
    decorationValues.z = -2048;
    decorationValues.angle = 0;
    decorationValues.texture = 123;
    decorationValues.lotag = 42;
    decorationValues.cstat = 32 | 1 | 64;
    decorationValues.xrepeat = 37;
    ornament.setSprite(decoration, decorationValues);
    QString error;
    require(ornament.stickSpriteToWall(decoration, error), "Ornament to nearest wall");
    const auto attached = ornament.sprites()[decoration];
    require(attached.position == QPointF(1023, 512) && attached.angle == 180,
            "Hits nearest wall regardless of sprite angle");
    require(attached.z == decorationValues.z && attached.texture == decorationValues.texture && attached.lotag == 42
                && attached.xrepeat == 37 && attached.cstat == (16 | 1 | 64) && attached.sectorId == 0,
            "Wall alignment preserves other sprite properties and sets sector");
    require(ornament.stickSpriteToWall(decoration, error) && ornament.sprites()[decoration] == attached,
            "Repeated ornament is stable");
    ornament.setSpritePositions({{decoration, {2000, 2000}}});
    const auto outside = ornament;
    require(!ornament.stickSpriteToWall(decoration, error) && ornament == outside,
            "Outside sprite fails without changes");
}

void testStickSpriteToHoleBoundaryAndJoinInnerSector()
{
    QString error;
    MapDocument holes;
    require(holes.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Outer ornament room");
    require(holes.addPolyline({{256, 256}, {768, 256}, {768, 768}, {256, 768}}, true), "Inner ornament room");
    const auto holeSprite = holes.addSprite({200, 512});
    holes.setSpriteAngle(holeSprite, 180);
    require(holes.stickSpriteToWall(holeSprite, error), "Ornament onto shared hole boundary");
    require(holes.sprites()[holeSprite].position == QPointF(255, 512) && holes.sprites()[holeSprite].angle == 180
                && holes.sprites()[holeSprite].sectorId == 0,
            "Stops at two-sided wall and faces back into owning sector");

    require(holes.joinSectors({0, 1}, error).has_value() && holes.sectors().size() == 1 && holes.walls().size() == 4
                && holes.vertices().size() == 4,
            "Join inner sector removes hole boundary and orphan vertices");
    checkSideReferences(holes);
}

void testJoinAdjacentSectors()
{
    QString error;
    MapDocument joining;
    require(joining.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Join first room");
    require(joining.addPolyline({{1024, 0}, {2048, 0}, {2048, 1024}, {1024, 1024}}, true), "Join second room");
    require(joining.addPolyline({{2048, 0}, {3072, 0}, {3072, 1024}, {2048, 1024}}, true), "Join third room");
    auto donor = joining.sectors()[1];
    donor.floorz = -1024;
    donor.ceilingz = -16384;
    donor.lotag = 15;
    donor.floorTexture = 42;
    donor.floorpal = 3;
    donor.extra = 100;
    joining.setSector(1, donor);
    const auto sp = joining.addSprite({512, 512});
    auto assigned = joining.sprites()[sp];
    assigned.sectorId = 0;
    joining.setSprite(sp, assigned);
    const auto disconnected = joining;
    require(!joining.joinSectors({0, 2}, error) && joining == disconnected, "Disconnected join is transactional");
    auto joinedId = joining.joinSectors({1, 0}, error);
    require(joinedId && *joinedId == 0 && joining.sectors().size() == 2,
            "Join preserves first-selected higher-numbered source");
    auto expected = donor;
    expected.walls = joining.sectors()[0].walls;
    expected.vertices = joining.sectors()[0].vertices;
    expected.loopStarts = joining.sectors()[0].loopStarts;
    require(joining.sectors()[0] == expected, "Join copies all source properties");
    require(joining.sprites()[sp].sectorId == 0, "Join remaps sprite sector");
    checkSideReferences(joining);
    require(joining.joinSectors({0, 1}, error).has_value() && joining.sectors().size() == 1,
            "Join preserves external portal for later join");
    checkSideReferences(joining);
}

void testJoinSectorsWithHoles()
{
    QString error;
    MapDocument ringJoin;
    require(ringJoin.addPolyline({{0, 0}, {4096, 0}, {4096, 4096}, {0, 4096}}, true), "Ring join outer");
    require(ringJoin.addPolyline({{512, 512}, {1024, 512}, {1024, 1024}, {512, 1024}}, true), "Ring join first hole");
    require(ringJoin.addPolyline({{2048, 2048}, {3072, 2048}, {3072, 3072}, {2048, 3072}}, true),
            "Ring join second hole");
    auto sloped = ringJoin.sectors()[1];
    sloped.floorstat = 2;
    sloped.floorheinum = 256;
    ringJoin.setSector(1, sloped);
    const auto beforeUnsafeJoin = ringJoin;
    require(!ringJoin.joinSectors({1, 0}, error) && ringJoin == beforeUnsafeJoin,
            "Reject deleting slope first wall transactionally");
    require(ringJoin.joinSectors({0, 1}, error).has_value() && ringJoin.sectors().size() == 2
                && ringJoin.sectors()[0].loopStarts.size() == 2,
            "Join retains unselected hole");
    checkSideReferences(ringJoin);
}

void testDeleteInnerSectorAndEditHole()
{
    QString error;
    MapDocument deletion;
    require(deletion.addPolyline({{0, 0}, {4096, 0}, {4096, 4096}, {0, 4096}}, true), "Delete outer fixture");
    require(deletion.addPolyline({{1024, 1024}, {3072, 1024}, {3072, 3072}, {1024, 3072}}, true),
            "Delete inner fixture");
    const auto outerBefore = deletion.sectors()[0];
    const auto inside = deletion.addSprite({2048, 2048});
    const auto outside = deletion.addSprite({512, 512});
    auto outsideSprite = deletion.sprites()[outside];
    outsideSprite.owner = static_cast<int>(inside);
    deletion.setSprite(outside, outsideSprite);
    require(deletion.removeSectors({1}, error), "Delete inner sector");
    require(deletion.sectors().size() == 1 && deletion.walls().size() == 8
                && deletion.sectors()[0].loopStarts.size() == 2,
            "Deletion retains hole loop");
    require(deletion.sprites().size() == 1 && deletion.sprites()[0].position == QPointF(512, 512)
                && deletion.sprites()[0].owner == -1,
            "Deletion removes contained sprites and remaps owners");
    require(deletion.sectors()[0].floorz == outerBefore.floorz, "Deletion retains outer properties");
    require(std::none_of(deletion.walls().begin(), deletion.walls().end(),
                         [](const auto &w) {
                             return w.isTwoSided();
                         }),
            "Hole walls are solid");
    checkSideReferences(deletion);
    require(deletion.supportsTopologyEditing(), "Void loops remain editable");
    const auto holeMap = deletion;
    auto editable = holeMap;
    require(editable.addPolyline({{4096, 0}, {5120, 0}, {5120, 4096}, {4096, 4096}}, true),
            "Add neighboring room beside map with void");
    require(editable.sectors().size() == 2 && !occupied(editable, {2048, 2048}), "Neighbor does not fill void");
    require(editable.addPolyline({{128, 128}, {384, 128}, {384, 384}, {128, 384}}, true),
            "Add nested platform beside void");
    require(!occupied(editable, {2048, 2048}) && editable.sectors()[0].loopStarts.size() == 3,
            "Platform and void have separate loops");
    require(editable.addPolyline({{1536, 1536}, {2560, 1536}, {2560, 2560}, {1536, 2560}}, true),
            "Add isolated room inside void");
    require(occupied(editable, {2048, 2048}) && !occupied(editable, {1200, 1200}),
            "Island inside void leaves surrounding void empty");
    require(editable.sectors()[0].loopStarts.size() == 3, "Island does not add redundant surrounding-sector hole");
    checkSideReferences(editable);
    auto splitHole = holeMap;
    require(splitHole.addPolyline({{4096, 0}, {3500, 2048}, {4096, 4096}}, false),
            "Split surrounding room without crossing void");
    require(splitHole.sectors().size() == 2 && !occupied(splitHole, {2048, 2048}), "Split retains void");
    checkSideReferences(splitHole);
    auto dividedRing = holeMap;
    require(dividedRing.addPolyline({{0, 0}, {1024, 1024}}, false) == false, "Single bridge does not create sector");
    require(dividedRing == holeMap, "Rejected bridge restores complete topology and sprite membership");
    require(dividedRing.addPolyline({{0, 0}, {1024, 1024}, {3072, 1024}, {4096, 0}}, false),
            "Split ring using hole boundary");
    require(dividedRing.sectors().size() == 2 && !occupied(dividedRing, {2048, 2048}),
            "Divided ring retains empty face");
    require(dividedRing.addPolyline({{6000, 0}, {7000, 0}, {7000, 1000}, {6000, 1000}}, true),
            "Draw again after void is shared by sectors");
    require(!occupied(dividedRing, {2048, 2048}), "Shared void survives subsequent rebuild");
    checkSideReferences(dividedRing);
    auto movedHole = holeMap;
    movedHole.setVertexPositions({{4, {900, 1024}}});
    require(movedHole.sectors().size() == 1 && !occupied(movedHole, {2048, 2048}),
            "Moving hole vertex keeps void empty");
    checkSideReferences(movedHole);
    auto deletedEdge = holeMap;
    deletedEdge.removeWalls({4});
    require(deletedEdge.walls().size() == 7 && deletedEdge.sectors().size() == 1,
            "Collapse hole edge without creating a sector");
    require(!occupied(deletedEdge, {1500, 2500}), "Collapsed hole remains empty");
    checkSideReferences(deletedEdge);
    const auto deletionBefore = deletion;
    require(!deletion.removeSectors({99}, error) && deletion == deletionBefore, "Invalid deletion does not mutate map");
    require(deletion.removeSectors({0}, error) && deletion.sectors().empty() && deletion.walls().empty()
                && deletion.vertices().empty(),
            "Delete final sector cleans up geometry");
}

void testRemoveVertices()
{
    QString error;
    MapDocument vertexDelete;
    require(vertexDelete.addPolyline({{0, 0}, {512, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true),
            "Vertex delete fixture");
    require(vertexDelete.removeVertices({1}, error), "Delete inserted vertex");
    require(vertexDelete.vertices().size() == 4 && vertexDelete.walls().size() == 4
                && vertexDelete.sectors()[0].vertices.size() == 4,
            "Reconnect neighbors after deletion");
    checkSideReferences(vertexDelete);
    require(vertexDelete.removeVertices({0}, error), "Delete first vertex");
    checkSideReferences(vertexDelete);
    const auto before = vertexDelete;
    require(!vertexDelete.removeVertices({0}, error) && vertexDelete == before, "Cannot collapse triangle");
}

void testRemoveSharedWallVertex()
{
    QString error;
    MapDocument portalDelete;
    require(portalDelete.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Portal vertex left");
    require(portalDelete.addPolyline({{1024, 0}, {2048, 0}, {2048, 1024}, {1024, 1024}}, true), "Portal vertex right");
    const auto inserted = portalDelete.splitWall(1, {1024, 512});
    require(inserted && portalDelete.removeVertices({*inserted}, error), "Delete shared wall midpoint");
    require(portalDelete.walls().size() == 7, "Shared boundary reconnects both sectors");
    checkSideReferences(portalDelete);
    const auto beforeJunction = portalDelete;
    require(!portalDelete.removeVertices({1}, error) && portalDelete == beforeJunction,
            "Reject junction transactionally");
}
}

int main()
{
    testPasteSectorConnections();
    testSpriteSlopeEncoding();
    testSlopedSpriteAlignmentAndTransforms();
    testSpriteAlignmentAfterMovingBetweenSectors();
    testRotateAndMirrorSlopedSector();
    testMirrorConnectedSectorsAndHoles();
    testCopyAndPasteSectors();
    testScopedEditsInOverlappingSectors();
    testAttachSectorToPartialWall();
    testAttachedWallsInheritClosestTexture();
    testAttachedSectorsInheritHeights();
    testSplitSharedWall();
    testSplitDiagonalWall();
    testNestedSectorBoundaries();
    testDocumentEqualityAfterEdits();
    testRemoveEachRectangleWall();
    testPreserveGeometryIdsAcrossEdits();
    testRemoveWallsAndCompactGeometry();
    testRemoveSharedWall();
    testCollapseMultipleEdges();
    testCollapseTrianglePreservesNeighbor();
    testSubdivideRaisedInnerSector();
    testNestedSectorHeightInheritance();
    testWallTextureDensityDuringDrag();
    testStickSpriteToWall();
    testStickSpriteToHoleBoundaryAndJoinInnerSector();
    testJoinAdjacentSectors();
    testJoinSectorsWithHoles();
    testDeleteInnerSectorAndEditHole();
    testRemoveVertices();
    testRemoveSharedWallVertex();

    return EXIT_SUCCESS;
}
