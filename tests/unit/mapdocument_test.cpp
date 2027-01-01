#include "mapdocument.h"

#include <algorithm>
#include <limits>
#include <cmath>
#include <set>
#include <vector>
#include <QPainterPath>

// Stop the current test even when an assertion fails in a fixture that returns a document.
#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

namespace {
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

void checkDocumentConsistency(const MapDocument &document)
{
    const auto &walls = document.walls();
    const auto &sectors = document.sectors();
    const auto vertexCount = document.vertices().size();

    // Reconstruct ownership from the loops so stale or duplicate side references cannot go unnoticed.
    struct Owners {
        std::optional<MapDocument::SectorId> forward;
        std::optional<MapDocument::SectorId> reverse;
    };
    std::vector<Owners> owners(walls.size());

    for (MapDocument::SectorId id = 0; id < sectors.size(); ++id) {
        const auto &sector = sectors[id];
        QCOMPARE(sector.vertices.size(), sector.walls.size());

        // A single loop may omit its start. Validate each range before indexing either boundary array.
        auto starts = sector.loopStarts;
        if (starts.empty()) {
            starts.push_back(0);
        }
        QCOMPARE(starts.front(), 0u);
        starts.push_back(sector.walls.size());

        for (std::size_t loop = 1; loop < starts.size(); ++loop) {
            const auto begin = starts[loop - 1];
            const auto end = starts[loop];
            QVERIFY2(end <= sector.walls.size() && begin < end, "Loop boundaries must increase within the sector");
            QVERIFY2(end - begin >= 3, "A loop needs at least three edges");

            std::set<MapDocument::VertexId> vertices;
            for (auto i = begin; i < end; ++i) {
                const auto wallId = sector.walls[i];
                QVERIFY2(wallId < walls.size(), "Sector references a missing wall");
                const auto next = i + 1 == end ? begin : i + 1;
                QCOMPARE(sector.nextWallIndex(i), next);
                const auto from = sector.vertices[i];
                const auto to = sector.vertices[next];
                QVERIFY2(from < vertexCount && to < vertexCount, "Sector references a missing vertex");
                QVERIFY2(from != to, "A boundary edge must have distinct endpoints");
                vertices.insert(from);

                const auto &wall = walls[wallId];
                const bool forward = wall.start == from && wall.end == to;
                QVERIFY2(forward || (wall.start == to && wall.end == from),
                         "Wall endpoints must follow the loop, including its closing edge");
                auto &owner = forward ? owners[wallId].forward : owners[wallId].reverse;
                QVERIFY2(!owner, "A wall side appears more than once in sector boundaries");
                owner = id;
            }
            QVERIFY2(vertices.size() >= 3, "A loop needs at least three distinct vertices");
        }
    }

    // Check both directions, including sides that no sector traversed.
    for (MapDocument::WallId id = 0; id < walls.size(); ++id) {
        const auto &wall = walls[id];
        QVERIFY2(wall.start < vertexCount && wall.end < vertexCount, "Wall references a missing vertex");
        QVERIFY2(wall.forwardSector || wall.reverseSector, "Wall has no owning sector");
        QVERIFY2(wall.forwardSector != wall.reverseSector, "A shared wall must connect different sectors");
        QCOMPARE(wall.forwardSector, owners[id].forward);
        QCOMPARE(wall.reverseSector, owners[id].reverse);
    }

    for (const auto &sprite : document.sprites()) {
        QVERIFY2(!sprite.sectorId || *sprite.sectorId < sectors.size(), "Sprite references a missing sector");
    }
    const auto playerSector = document.playerStart().sectorId;
    QVERIFY2(!playerSector || *playerSector < sectors.size(), "Player start references a missing sector");
}

// Keep the top-left vertex first so tests can address walls by their original IDs.
MapDocument createRectangularRoom(qreal width = 1024, qreal height = 1024)
{
    MapDocument document;
    QVERIFY2(document.addPolyline({{0, 0}, {width, 0}, {width, height}, {0, height}}, true), "Create rectangular room");
    return document;
}

MapDocument createAdjacentRooms(qreal side = 1024)
{
    auto document = createRectangularRoom(side, side);
    QVERIFY2(document.addPolyline({{side, 0}, {2 * side, 0}, {2 * side, side}, {side, side}}, true),
             "Create adjacent room sharing the right wall");
    return document;
}

MapDocument createSeparatedRooms()
{
    auto document = createRectangularRoom(100, 100);
    QVERIFY2(document.addPolyline({{300, 0}, {400, 0}, {400, 100}, {300, 100}}, true), "Create detached room");
    return document;
}

// Sector 1 fills the hole in sector 0. Both squares use the same bounds on X and Y.
MapDocument createNestedRooms(qreal outerSize, qreal innerMin, qreal innerMax)
{
    auto document = createRectangularRoom(outerSize, outerSize);
    QVERIFY2(document.addPolyline(
                 {{innerMin, innerMin}, {innerMax, innerMin}, {innerMax, innerMax}, {innerMin, innerMax}}, true),
             "Create inner sector");
    return document;
}

}

class MapDocumentTest : public QObject {
    Q_OBJECT

private slots:
    void testPasteEmptyFragment();
    void testPasteSectorConnections();
    void testSpriteSlopeEncoding_data();
    void testSpriteSlopeEncoding();
    void testSpriteSlopeClampingAndAlignment();
    void testSlopedSpriteAlignmentAndTransforms();
    void testSpriteAlignmentAfterMovingBetweenSectors();
    void testTransformInvalidSelection_data();
    void testTransformInvalidSelection();
    void testTransformNonFiniteParameters_data();
    void testTransformNonFiniteParameters();
    void testRotateAndMirrorSlopedSector();
    void testMirrorConnectedSectorsAndHoles();
    void testCopyAndPasteSectors();
    void testCopyInvalidSectorSelection_data();
    void testCopyInvalidSectorSelection();
    void testScopedEditsInOverlappingSectors();
    void testAttachSectorToPartialWall_data();
    void testAttachSectorToPartialWall();
    void testAttachedWallsInheritClosestTexture();
    void testAttachedSectorsInheritHeights();
    void testRejectInvalidWallSplit_data();
    void testRejectInvalidWallSplit();
    void testSplitWallRepeatedly();
    void testSplitSharedWall();
    void testSplitDiagonalWall();
    void testNestedSectorBoundaries();
    void testDocumentEqualityAfterEdits();
    void testRemoveEachRectangleWall_data();
    void testRemoveEachRectangleWall();
    void testPreserveGeometryIdsAcrossEdits();
    void testReverseSectorWinding();
    void testRejectZeroLengthWall();
    void testRejectSelfIntersectingSectorMove();
    void testRejectHoleOutsideParent();
    void testRejectOverlappingHoles();
    void testRemoveWallsAndCompactGeometry();
    void testRemoveSharedWall();
    void testCollapseMultipleEdges();
    void testCollapseTrianglePreservesNeighbor();
    void testSubdivideRaisedInnerSector_data();
    void testSubdivideRaisedInnerSector();
    void testNestedSectorHeightInheritance();
    void testWallTextureDensityDuringDrag();
    void testStickSpriteToWall();
    void testStickSpriteToHoleBoundaryAndJoinInnerSector();
    void testJoinDuplicateSelection();
    void testJoinAdjacentSectors();
    void testJoinSectorsWithHoles();
    void testRemoveMultipleSectors();
    void testRemoveAdjacentSector();
    void testRemoveSectorRemapsPlayerStart();
    void testDeleteInnerSectorAndEditHole();
    void testRemoveSpritesUpdatesOwners_data();
    void testRemoveSpritesUpdatesOwners();
    void testRemoveSpritesDuplicateIds();
    void testRemoveMultipleSpritesWithForwardOwner();
    void testRemoveSingleCorner_data();
    void testRemoveSingleCorner();
    void testRemoveMultipleVerticesAtomically();
    void testRemoveVertices();
    void testRemoveSharedWallVertex();
};

void MapDocumentTest::testPasteEmptyFragment()
{
    auto document = createRectangularRoom();
    const auto original = document;
    QString error;
    QVERIFY(!document.pasteSectors(MapDocument{}, {1024, 0}, error));
    QVERIFY(!error.isEmpty());
    QVERIFY(document == original);
    checkDocumentConsistency(document);
}

void MapDocumentTest::testPasteSectorConnections()
{
    auto room = createRectangularRoom();
    MapDocument fragment;
    QString error;
    QVERIFY2(room.copySectors({0}, fragment, error), "Connection fragment");
    for (MapDocument::WallId w = 0; w < room.walls().size(); ++w) {
        auto side = room.walls()[w].forwardSide;
        side.texture = 7;
        room.setWallSide(w, false, side);
        side.texture = 23;
        fragment.setWallSide(w, false, side);
    }
    fragment.setSectorFloorTexture(0, 42);
    auto connected = room;
    QVERIFY2(connected.pasteSectors(fragment, {1024, 0}, error, true), "Connect adjoining paste");
    QVERIFY2(connected.walls().size() == 7 && connected.vertices().size() == 6,
             "Connect welds only the common boundary");
    // Connect retains pasted material
    QCOMPARE(connected.sectors()[1].floorTexture, 42);
    checkDocumentConsistency(connected);
    QVERIFY2(connected.sectors()[0] == room.sectors()[0], "Connection retains existing boundary IDs");
    for (const auto &wall : connected.walls()) {
        if (wall.isTwoSided()) {
            QVERIFY2(wall.forwardSide.texture == 7 && wall.reverseSide.texture == 23,
                     "Connection keeps destination and copied wall-side materials");
        }
    }
    auto independent = room;
    QVERIFY2(independent.pasteSectors(fragment, {1024, 0}, error, false), "Independent adjoining paste");
    QVERIFY2(independent.walls().size() == 8 && independent.vertices().size() == 8,
             "Independent keeps touching boundaries separate");
    checkDocumentConsistency(independent);
    auto scoped = room;
    QVERIFY2(scoped.pasteSectors(fragment, {1024, 0}, error, true, std::set<MapDocument::SectorId>{}),
             "Paste with no editable destination");
    // Connect ignores excluded destination geometry
    QCOMPARE(scoped.walls().size(), 8);
    checkDocumentConsistency(scoped);
    auto small = createRectangularRoom(512, 512);
    auto partial = room;
    QVERIFY2(partial.pasteSectors(small, {1024, 256}, error, true), "Connect partial boundary");
    QVERIFY2(std::count_if(partial.walls().begin(), partial.walls().end(),
                           [](const auto &w) {
                               return w.isTwoSided();
                           })
                 == 1,
             "Partial boundary becomes a portal");
    // Destination edge is split at both paste corners
    QCOMPARE(partial.sectors()[0].walls.size(), 6);
    checkDocumentConsistency(partial);
    auto longEdge = createRectangularRoom(1024, 16384);
    auto narrow = createRectangularRoom(512, 4);
    QVERIFY2(longEdge.pasteSectors(narrow, {1024, 256}, error, true), "Connect a short span on a long edge");
    QVERIFY2(std::count_if(longEdge.walls().begin(), longEdge.walls().end(),
                           [](const auto &w) {
                               return w.isTwoSided();
                           })
                 == 1,
             "Connection tolerance uses map units, not edge fraction");
    checkDocumentConsistency(longEdge);
    auto ambiguous = room;
    QVERIFY2(ambiguous.pasteSectors(room, {}, error), "Coincident destination fixture");
    const auto before = ambiguous;
    QVERIFY2(!ambiguous.pasteSectors(fragment, {1024, 0}, error, true) && ambiguous == before,
             "Ambiguous connection fails atomically");
    QVERIFY2(ambiguous.pasteSectors(fragment, {1024, 0}, error, true, std::set<MapDocument::SectorId>{0}),
             "Isolating a destination resolves connection ambiguity");
    checkDocumentConsistency(ambiguous);
}

void MapDocumentTest::testSpriteSlopeEncoding_data()
{
    QTest::addColumn<int>("slope");
    QTest::newRow("minimum") << -32768;
    QTest::newRow("negative") << -4096;
    QTest::newRow("minus one") << -1;
    QTest::newRow("zero") << 0;
    QTest::newRow("low byte") << 255;
    QTest::newRow("positive") << 4096;
    QTest::newRow("maximum") << 32767;
}

void MapDocumentTest::testSpriteSlopeEncoding()
{
    QFETCH(int, slope);
    MapDocument::Sprite sprite;
    sprite.cstat = 32 | 64 | 4;
    sprite.setSlope(slope);
    QCOMPARE(sprite.slope(), slope);
    QCOMPARE(sprite.cstat & 68, 68);
}

void MapDocumentTest::testSpriteSlopeClampingAndAlignment()
{
    MapDocument::Sprite sprite;
    sprite.cstat = 32 | 64 | 4;

    sprite.setSlope(90000);
    // Slope clamps upper limit
    QCOMPARE(sprite.slope(), 32767);
    sprite.setAlignment(1);
    QVERIFY2(sprite.xoffset == 0 && sprite.yoffset == 0 && sprite.slope() == 0,
             "Changing alignment clears packed slope offsets");
    sprite.setSlope(4096);
    // Wall sprites cannot acquire a slope
    QCOMPARE((sprite.cstat & 48), 16);
}

void MapDocumentTest::testSlopedSpriteAlignmentAndTransforms()
{
    auto doc = createRectangularRoom(4096, 4096);
    QString error;
    const auto id = doc.addSprite({1024, 2048});
    auto sector = doc.sectors()[0];
    sector.floorstat = sector.ceilingstat = 2;
    sector.floorheinum = 512;
    sector.ceilingheinum = -256;
    sector.ceilingz = -16384;
    doc.setSector(0, sector);
    QVERIFY2(doc.alignSpriteToSurface(id, true, error), "Align sprite to slope");
    auto aligned = doc.sprites()[id];
    QVERIFY2(aligned.angle == 270 && aligned.slope() == 512 && aligned.z == 4096 && !(aligned.cstat & 8),
             "Floor alignment matches plane and faces up");
    QVERIFY2(doc.alignSpriteToSurface(id, false, error), "Align sprite to ceiling");
    QVERIFY2(doc.sprites()[id].slope() == -256 && doc.sprites()[id].z == -18432 && (doc.sprites()[id].cstat & 8),
             "Ceiling alignment matches negative slope and faces down");
    doc.setSprite(id, aligned);
    const auto before = doc;
    MapDocument::TransformSelection selection;
    selection.sprites.insert(id);
    QVERIFY2(doc.transformSelection(selection, {2048, 2048}, 0, true, error), "Mirror sloped sprite");
    QVERIFY2(doc.sprites()[id].angle == 90 && doc.sprites()[id].slope() == 512 && (doc.sprites()[id].cstat & 4),
             "Mirror reflects slope direction and texture axis");
    QVERIFY2(doc.transformSelection(selection, {2048, 2048}, 0, true, error) && doc == before,
             "Double mirror restores sloped sprite exactly");
    QVERIFY2(doc.transformSelection(selection, {2048, 2048}, 90, false, error), "Rotate sloped sprite");
    QVERIFY2(doc.sprites()[id].angle == 0 && doc.sprites()[id].slope() == 512, "Rotation preserves signed slope");
    const auto valid = doc;
    QVERIFY2(!doc.alignSpriteToSurface(99, true, error) && doc == valid, "Invalid alignment is atomic");
    checkDocumentConsistency(doc);
}

void MapDocumentTest::testSpriteAlignmentAfterMovingBetweenSectors()
{
    auto doc = createRectangularRoom();
    QString error;
    QVERIFY2(doc.addPolyline({{2048, 0}, {3072, 0}, {3072, 1024}, {2048, 1024}}, true), "Destination room");
    doc.setSectorFloorZ(0, 100);
    doc.setSectorFloorZ(1, 500);
    const auto id = doc.addSprite({256, 256});
    QVERIFY2(doc.alignSpriteToSurface(id, true, error) && doc.sprites()[id].z == 100,
             "Initial alignment assigns the source sector");
    doc.setSpritePositions({{id, {2304, 256}}});
    QVERIFY2(doc.alignSpriteToSurface(id, true, error) && doc.sprites()[id].z == 500 && doc.sprites()[id].sectorId == 1,
             "Moved sprite aligns to the destination floor");
    checkDocumentConsistency(doc);
    doc.setSpritePositions({{id, {1536, 256}}});
    const auto outside = doc;
    QVERIFY2(!doc.alignSpriteToSurface(id, false, error) && doc == outside,
             "A previous sector cannot supply a ceiling outside all rooms");
}

void MapDocumentTest::testTransformInvalidSelection_data()
{
    QTest::addColumn<MapDocument::TransformSelection>("selection");

    // Keep a valid sector selected so the transform would otherwise change the document.
    MapDocument::TransformSelection selection;
    selection.sectors = {0, 99};
    QTest::newRow("invalid sector") << selection;
    selection.sectors = {0};
    selection.vertices = {99};
    QTest::newRow("invalid vertex") << selection;
    selection.vertices.clear();
    selection.sprites = {99};
    QTest::newRow("invalid sprite") << selection;
}

void MapDocumentTest::testTransformInvalidSelection()
{
    QFETCH(MapDocument::TransformSelection, selection);
    auto document = createRectangularRoom();
    const auto original = document;
    QString error;
    QVERIFY(!document.transformSelection(selection, {}, 90, false, error));
    QVERIFY(!error.isEmpty());
    QVERIFY(document == original);
    checkDocumentConsistency(document);
}

void MapDocumentTest::testTransformNonFiniteParameters_data()
{
    QTest::addColumn<QPointF>("pivot");
    QTest::addColumn<qreal>("angle");
    const auto nan = std::numeric_limits<qreal>::quiet_NaN();
    const auto infinity = std::numeric_limits<qreal>::infinity();
    QTest::newRow("NaN pivot X") << QPointF(nan, 0) << qreal(90);
    QTest::newRow("infinite pivot Y") << QPointF(0, -infinity) << qreal(90);
    QTest::newRow("NaN angle") << QPointF() << nan;
    QTest::newRow("infinite angle") << QPointF() << infinity;
}

void MapDocumentTest::testTransformNonFiniteParameters()
{
    QFETCH(QPointF, pivot);
    QFETCH(qreal, angle);
    auto document = createRectangularRoom();
    const auto original = document;
    MapDocument::TransformSelection selection;
    selection.sectors = {0};
    QString error;
    QVERIFY(!document.transformSelection(selection, pivot, angle, false, error));
    QVERIFY(!error.isEmpty());
    QVERIFY(document == original);
    checkDocumentConsistency(document);
}

void MapDocumentTest::testRotateAndMirrorSlopedSector()
{
    auto transformed = createRectangularRoom(1024, 512);
    QString error;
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
        QVERIFY2(transformed.transformSelection(targets, {512, 256}, 90, false, error), "Quarter turn succeeds");
    }
    QVERIFY2(transformed == original, "Four quarter turns restore all geometry and directional objects");
    QVERIFY2(transformed.transformSelection(targets, {512, 256}, 90, true, error), "Mirror sloped sector");
    checkDocumentConsistency(transformed);
    QVERIFY2(transformed.sprites()[0].position == QPointF(768, 128) && transformed.sprites()[0].angle == 150,
             "Mirror includes sprite position and facing");
    QVERIFY2(transformed.sectors()[0].walls.front() == original.sectors()[0].walls.front()
                 && transformed.sectors()[0].floorheinum == 256,
             "Mirror preserves slope first wall and steepness");
    QVERIFY2(transformed.transformSelection(targets, {512, 256}, 90, true, error), "Second mirror succeeds");
    QVERIFY2(transformed == original, "Two mirrors restore loops, wall sides and objects");
    QVERIFY2(!transformed.transformSelection(targets, {200000, 0}, 180, false, error) && transformed == original,
             "Out of bounds transform is atomic");
    auto relative = transformed.sectors()[0];
    relative.floorstat |= 64;
    transformed.setSector(0, relative);
    const auto beforeRelative = transformed;
    QVERIFY2(!transformed.transformSelection(targets, {}, 0, true, error) && transformed == beforeRelative,
             "Unsupported mirrored alignment is rejected atomically");
    MapDocument::TransformSelection partial;
    partial.vertices = {0};
    QVERIFY2(!transformed.transformSelection(partial, {512, 256}, 90, false, error),
             "Partial slope transforms are rejected");
    checkDocumentConsistency(transformed);
}

void MapDocumentTest::testMirrorConnectedSectorsAndHoles()
{
    auto connected = createAdjacentRooms();
    QString error;
    MapDocument::TransformSelection targets;
    targets.sectors = {0, 1};
    const auto original = connected;
    QVERIFY2(connected.transformSelection(targets, {1024, 512}, 0, true, error), "Mirror connected sectors");
    checkDocumentConsistency(connected);
    QVERIFY2(std::count_if(connected.walls().begin(), connected.walls().end(),
                           [](const auto &w) {
                               return w.isTwoSided();
                           })
                 == 1,
             "Mirror retains portal");
    QVERIFY2(connected.transformSelection(targets, {1024, 512}, 0, true, error) && connected == original,
             "Double mirror restores shared side properties");
    targets.sectors = {0};
    QVERIFY2(!connected.transformSelection(targets, {512, 512}, 0, true, error) && connected == original,
             "Reject mirroring across an unselected neighbor connection");
    auto holes = createNestedRooms(4096, 1024, 2048);
    MapDocument fragment;
    QVERIFY2(holes.copySectors({0}, fragment, error), "Independent sector with hole");
    const auto ring = fragment;
    QVERIFY2(fragment.transformSelection(targets, {2048, 2048}, 90, true, error), "Mirror hole loops");
    checkDocumentConsistency(fragment);
    QVERIFY2(!occupied(fragment, {2560, 1536}), "Mirrored hole stays empty");
    QVERIFY2(fragment.transformSelection(targets, {2048, 2048}, 90, true, error) && fragment == ring,
             "Double mirror restores hole ordering");
}

void MapDocumentTest::testCopyAndPasteSectors()
{
    auto source = createAdjacentRooms();
    MapDocument fragment;
    QString error;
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
    QVERIFY2(source.copySectors({0, 1, 0}, fragment, error), "Copy adjacent sectors with duplicate selection IDs");
    QVERIFY2(fragment.sectors().size() == 2 && fragment.walls().size() == 7 && fragment.vertices().size() == 6,
             "Copy deduplicates shared walls and vertices");
    QVERIFY2(fragment.sprites().size() == 1 && fragment.sprites()[0].sectorId == 0,
             "Copy includes newly created sprites by location");
    QVERIFY2(fragment.sectors()[0].floorTexture == 42 && fragment.sectors()[0].floorheinum == 512,
             "Copy preserves surface properties");
    checkDocumentConsistency(fragment);
    const auto before = source;
    QVERIFY2(source.pasteSectors(fragment, {4096, 0}, error), "Paste connected fragment");
    QVERIFY2(source.sectors().size() == 4 && source.vertices().size() == 12 && source.walls().size() == 14,
             "Paste appends fresh geometry");
    checkDocumentConsistency(source);
    QVERIFY2(source.sprites()[1].position == QPointF(4352, 256) && source.sprites()[1].sectorId == 2
                 && source.sprites()[1].owner == 1 && source.sprites()[1].hitag == 17,
             "Pasted sprite references are remapped");
    QVERIFY2(source.vertices()[0] == before.vertices()[0] && source.sectors()[0] == before.sectors()[0],
             "Paste leaves source geometry unchanged");
    MapDocument single;
    QVERIFY2(before.copySectors({1}, single, error), "Copy only one side of a portal");
    QVERIFY2(std::none_of(single.walls().begin(), single.walls().end(),
                          [](const auto &w) {
                              return w.isTwoSided();
                          }),
             "External portals become solid walls");
    checkDocumentConsistency(single);
    const auto settled = source;
    QVERIFY2(!source.pasteSectors(fragment, {std::numeric_limits<qreal>::quiet_NaN(), 0}, error) && source == settled,
             "Invalid paste is transactional");
    QVERIFY2(source.pasteSectors(single, {0, 0}, error), "Coincident independent sectors can be pasted");
    // Coincident paste never welds vertices
    QCOMPARE(source.vertices().size(), settled.vertices().size() + 4);
    checkDocumentConsistency(source);

    auto holes = createNestedRooms(4096, 1024, 2048);
    QVERIFY2(holes.copySectors({0}, fragment, error), "Copy sector containing a hole");
    // Copy preserves hole loops
    QCOMPARE(fragment.sectors()[0].loopStarts, holes.sectors()[0].loopStarts);
    QVERIFY2(holes.pasteSectors(fragment, {8192, 0}, error), "Paste sector containing a hole");
    QVERIFY2(holes.sectorsAt({9728, 1536}).empty(), "Pasted hole remains empty");
    checkDocumentConsistency(holes);
}

void MapDocumentTest::testCopyInvalidSectorSelection_data()
{
    QTest::addColumn<std::vector<MapDocument::SectorId>>("ids");
    QTest::newRow("empty") << std::vector<MapDocument::SectorId>{};
    // Start with a valid sector to catch a partially overwritten clipboard.
    QTest::newRow("invalid after valid") << std::vector<MapDocument::SectorId>{0, 99};
}

void MapDocumentTest::testCopyInvalidSectorSelection()
{
    QFETCH(std::vector<MapDocument::SectorId>, ids);
    auto source = createAdjacentRooms();
    const auto original = source;
    auto fragment = createRectangularRoom(256, 512);
    const auto clipboard = fragment;

    QString error;
    QVERIFY(!source.copySectors(ids, fragment, error));
    QVERIFY(!error.isEmpty());
    QVERIFY(source == original);
    QVERIFY(fragment == clipboard);
    checkDocumentConsistency(source);
    checkDocumentConsistency(fragment);
}

void MapDocumentTest::testScopedEditsInOverlappingSectors()
{
    MapDocument stacked;
    QString error;
    const std::vector<QPointF> outline{{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}};
    QVERIFY2(stacked.addPolyline(outline, true), "Create lower room");
    stacked.setPlayerStartPosition({256, 256});
    QVERIFY2(stacked.addPolyline(outline, true, &error, std::set<MapDocument::SectorId>{}),
             "Create independent coincident room");
    stacked.setSectorCeilingZ(1, -16384);
    stacked.setSectorFloorZ(1, -12288);
    // Picking reports both overlapping sectors
    QCOMPARE(stacked.sectorsAt({512, 512}).size(), 2);
    QVERIFY2(stacked.vertices().size() == 8 && stacked.walls().size() == 8,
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
    QVERIFY2(moved.alignSpriteToSurface(spriteId, true, error) && moved.sprites()[spriteId].sectorId == 1
                 && moved.sprites()[spriteId].z == -12288,
             "Alignment preserves a valid layer in overlapping rooms");
    const auto before = stacked;
    QVERIFY2(!stacked.addPolyline({{512, 0}, {512, 1024}}, false, &error) && stacked == before,
             "Unfiltered ambiguous split fails transactionally");
    QVERIFY2(!stacked.addPolyline({{512, 0}, {512, 1024}}, false, &error, std::set<MapDocument::SectorId>{0, 1})
                 && stacked == before,
             "An ambiguous filter cannot merge independent rooms");
    QVERIFY2(stacked.addPolyline({{512, 0}, {512, 1024}}, false, &error, std::set<MapDocument::SectorId>{0}),
             "Split only lower room");
    QVERIFY2(stacked.sectors().size() == 3 && stacked.sectors()[1] == before.sectors()[1],
             "Upper room boundary and properties unchanged");
    for (auto w : before.sectors()[1].walls) {
        QVERIFY2(stacked.walls()[w] == before.walls()[w], "Upper walls unchanged");
    }
    for (auto v : before.sectors()[1].vertices) {
        QVERIFY2(stacked.vertices()[v] == before.vertices()[v], "Upper vertices unchanged");
    }
    QVERIFY2(stacked.sprites()[spriteId] == before.sprites()[spriteId], "Upper sprite membership unchanged");
    checkDocumentConsistency(stacked);
    const auto split = stacked;
    QVERIFY2(!stacked.addPolyline({{100, 100}, {900, 900}, {100, 900}, {900, 100}}, true, &error,
                                  std::set<MapDocument::SectorId>{0})
                 && stacked == split,
             "Invalid drawing rolls back inserted boundary points too");
    QVERIFY2(!stacked.addPolyline(outline, true, &error, std::set<MapDocument::SectorId>{999}) && stacked == split,
             "Stale scope is rejected");

    auto portal = createAdjacentRooms();
    QVERIFY2(portal.addPolyline(outline, true, &error, std::set<MapDocument::SectorId>{}),
             "Independent room over portal source");
    const auto protectedSector = portal.sectors()[2];
    const auto protectedWalls = portal.walls();
    const auto neighborCount = portal.sectors()[1].walls.size();
    QVERIFY2(portal.addPolyline({{512, 0}, {1024, 512}}, false, &error, std::set<MapDocument::SectorId>{0}),
             "Split attached to a real portal midpoint");
    // Real portal counterpart is split consistently even outside filter
    QCOMPARE(portal.sectors()[1].walls.size(), neighborCount + 1);
    QVERIFY2(portal.sectors()[2] == protectedSector, "Independent overlapping room is not a portal counterpart");
    for (auto w : protectedSector.walls) {
        QVERIFY2(portal.walls()[w] == protectedWalls[w], "Portal edit preserves independent wall");
    }
    checkDocumentConsistency(portal);
}

void MapDocumentTest::testAttachSectorToPartialWall_data()
{
    QTest::addColumn<bool>("closed");
    QTest::addColumn<bool>("subdivided");
    QTest::newRow("open on whole wall") << false << false;
    QTest::newRow("open on split wall") << false << true;
    QTest::newRow("closed on whole wall") << true << false;
    QTest::newRow("closed on split wall") << true << true;
}

void MapDocumentTest::testAttachSectorToPartialWall()
{
    QFETCH(bool, closed);
    QFETCH(bool, subdivided);

    auto attached = createRectangularRoom();
    attached.setSectorFloorZ(0, -4096);
    attached.setSectorCeilingZ(0, -16384);
    attached.setSectorLotag(0, 17);
    if (subdivided) {
        QVERIFY2(attached.splitWall(1, {1024, 512}).has_value(), "Subdivide attachment wall");
    }
    const auto before = attached;
    QVERIFY2(!attached.addPolyline({{1024, 256}, {1536, 256}}, false),
             "Unfinished attachment creates no sector");
    QVERIFY2(attached == before, "Unfinished attachment rolls back wall splits");
    QVERIFY2(attached.addPolyline({{1024, 256}, {1536, 256}, {1536, 768}, {1024, 768}}, closed),
             "Attach room to two points inside the same wall");
    // Attachment creates exactly one new room
    QCOMPARE(attached.sectors().size(), 2);
    // Attachment reuses shared wall segments
    QCOMPARE(attached.walls().size(), (subdivided ? 10u : 9u));
    // Splitting boundary preserves source properties
    QCOMPARE(attached.sectors()[0].lotag, 17);
    QVERIFY2(attached.sectors()[1].floorz == -4096 && attached.sectors()[1].ceilingz == -16384,
             "New room inherits heights at wall attachment");
    int portals = 0;
    for (const auto &wall : attached.walls()) {
        if (!wall.isTwoSided()) {
            continue;
        }
        ++portals;
        QVERIFY2(attached.vertices()[wall.start].position.x() == 1024
                     && attached.vertices()[wall.end].position.x() == 1024,
                 "Shared wall becomes the portal");
    }
    QVERIFY2(portals == (subdivided ? 2 : 1), "Every shared segment is two-sided");
    checkDocumentConsistency(attached);
}

void MapDocumentTest::testAttachedWallsInheritClosestTexture()
{
    auto textured = createRectangularRoom();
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
    QVERIFY2(textured.addPolyline({{1024, 400}, {1300, 400}, {1300, 600}, {1024, 600}}, true),
             "Draw neighboring room beside textured wall");
    // Neighboring room attaches to source sector
    QCOMPARE(textured.sectors().size(), 2);
    int inheritedWalls = 0;
    for (std::size_t wall = 6; wall < textured.walls().size(); ++wall) {
        ++inheritedWalls;
        QVERIFY2(textured.walls()[wall].forwardSide.texture == 701 && textured.walls()[wall].reverseSide.texture == 701,
                 "New boundary inherits texture from its closest connected wall");
    }
    // All three new boundary walls inherit a texture
    QCOMPARE(inheritedWalls, 3);
    checkDocumentConsistency(textured);
}

void MapDocumentTest::testAttachedSectorsInheritHeights()
{
    auto attached = createRectangularRoom();
    attached.setSectorFloorZ(0, -4096);
    attached.setSectorCeilingZ(0, -16384);
    attached.setSectorFloorTexture(0, 123);
    attached.setSectorCeilingTexture(0, 456);
    attached.setSectorLotag(0, 17);
    QVERIFY2(attached.addPolyline({{1024, 0}, {2048, 0}, {2048, 1024}, {1024, 1024}}, true), "Draw attached room");
    QVERIFY2(attached.sectors()[1].floorz == -4096 && attached.sectors()[1].ceilingz == -16384,
             "Shared-edge attachment inherits both heights");
    QVERIFY2(attached.sectors()[1].floorTexture == 123 && attached.sectors()[1].ceilingTexture == 456,
             "Shared-edge attachment inherits both textures");
    // Attachment does not copy unrelated properties
    QCOMPARE(attached.sectors()[1].lotag, 0);
    attached.setSectorFloorZ(1, 4096);
    attached.setSectorCeilingZ(1, -2048);
    attached.setSectorFloorTexture(1, 789);
    attached.setSectorCeilingTexture(1, 890);
    QVERIFY2(attached.addPolyline({{2048, 1024}, {2048, 2048}, {0, 2048}, {0, 1024}, {1024, 1024}}, true),
             "Draw room attached to sources with different heights");
    QVERIFY2(attached.sectors()[2].floorz == 4096 && attached.sectors()[2].ceilingz == -2048,
             "First drawn attachment chooses height source");
    QVERIFY2(attached.sectors()[2].floorTexture == 789 && attached.sectors()[2].ceilingTexture == 890,
             "Textures use the same first attachment as heights");
    QVERIFY2(attached.sectors()[0].floorTexture == 123 && attached.sectors()[0].ceilingTexture == 456,
             "Existing sector textures remain unchanged");
    QVERIFY2(attached.sectors()[0].floorz == -4096 && attached.sectors()[1].floorz == 4096,
             "Existing sectors retain independent heights");
    QVERIFY2(attached.addPolyline({{0, 0}, {-1024, 0}, {-1024, -1024}, {0, -1024}}, true), "Draw corner-attached room");
    QVERIFY2(attached.sectors()[3].floorz == -4096 && attached.sectors()[3].ceilingz == -16384,
             "Single-vertex attachment inherits heights");
    QVERIFY2(attached.sectors()[3].floorTexture == 123 && attached.sectors()[3].ceilingTexture == 456,
             "Single-vertex attachment inherits textures");
    QVERIFY2(attached.addPolyline({{4096, 0}, {5120, 0}, {5120, 1024}, {4096, 1024}}, true), "Draw detached room");
    QVERIFY2(attached.sectors()[4].floorz == 0 && attached.sectors()[4].ceilingz == -16384,
             "Detached room retains default heights");
    checkDocumentConsistency(attached);
}

void MapDocumentTest::testRejectInvalidWallSplit_data()
{
    QTest::addColumn<QPointF>("position");
    QTest::newRow("before start") << QPointF(-128, 0);
    QTest::newRow("beyond end") << QPointF(1152, 0);
    QTest::newRow("NaN X") << QPointF(std::numeric_limits<qreal>::quiet_NaN(), 0);
    QTest::newRow("infinite Y") << QPointF(512, std::numeric_limits<qreal>::infinity());
}

void MapDocumentTest::testRejectInvalidWallSplit()
{
    QFETCH(QPointF, position);
    auto document = createRectangularRoom();
    const auto original = document;
    QVERIFY(!document.splitWall(0, position));
    QVERIFY(document == original);
    checkDocumentConsistency(document);
}

void MapDocumentTest::testSplitWallRepeatedly()
{
    auto document = createRectangularRoom();
    auto side = document.walls()[0].forwardSide;
    side.texture = 42;
    side.xrepeat = 32;
    side.xpanning = 80;
    document.setWallSide(0, false, side);

    // Each split shortens the original wall, leaving four equal segments in traversal order.
    for (int x : {768, 512, 256}) {
        QVERIFY(document.splitWall(0, {qreal(x), 0}).has_value());
        checkDocumentConsistency(document);
    }

    QCOMPARE(document.vertices().size(), 7u);
    QCOMPARE(document.walls().size(), 7u);
    const auto &sector = document.sectors().front();
    QCOMPARE(sector.walls.size(), 7u);
    for (int i = 0; i < 4; ++i) {
        const auto &wall = document.walls()[sector.walls[i]];
        QCOMPARE(document.vertices()[wall.start].position, QPointF(i * 256, 0));
        QCOMPARE(document.vertices()[wall.end].position, QPointF((i + 1) * 256, 0));
        QCOMPARE(wall.forwardSide.texture, side.texture);
        QCOMPARE(wall.forwardSide.xrepeat, 8);
        QCOMPARE(wall.forwardSide.xpanning, (side.xpanning + i * 64) % 256);
    }
}

void MapDocumentTest::testSplitSharedWall()
{
    auto split = createNestedRooms(1024, 256, 768);
    split.setSectorLotag(0, 17);
    split.setSectorFloorZ(1, 4096);
    const auto before = split;
    QVERIFY2(!split.splitWall(0, {0, 0}), "Do not split at an endpoint");
    QVERIFY2(!split.splitWall(0, {512, 1}), "Do not bend a wall to an off-line point");
    QVERIFY2(!split.splitWall(999, {512, 0}), "Reject unknown wall");
    QVERIFY2(split == before, "Rejected splits leave document unchanged");
    QVERIFY2(split.splitWall(0, {512, 0}).has_value(), "Split outer wall");
    // Splitting outer loop shifts hole start
    QCOMPARE(split.sectors()[0].loopStarts, std::vector<std::size_t>({0, 5}));
    checkDocumentConsistency(split);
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
    QVERIFY2(vertexId.has_value(), "Split shared wall");
    // Inserted vertex position
    QCOMPARE(split.vertices()[*vertexId].position, position);
    auto firstFront = front, lastFront = front, firstBack = back, lastBack = back;
    firstFront.xrepeat = lastFront.xrepeat = front.xrepeat / 2;
    firstBack.xrepeat = lastBack.xrepeat = back.xrepeat / 2;
    lastFront.xpanning = (front.xpanning + firstFront.xrepeat * 8) % 256;
    firstBack.xpanning = (back.xpanning + lastBack.xrepeat * 8) % 256;
    QVERIFY2(split.walls()[wallId].forwardSide == firstFront && split.walls().back().forwardSide == lastFront
                 && split.walls()[wallId].reverseSide == firstBack && split.walls().back().reverseSide == lastBack,
             "Split preserves density and continues both sides' texture coordinates");
    QVERIFY2(split.sectors()[0].walls.size() == 10 && split.sectors()[1].walls.size() == 5,
             "Shared wall split updates both sectors");
    QVERIFY2(split.sectors()[0].lotag == 17 && split.sectors()[1].floorz == 4096, "Sector properties survive splits");
    checkDocumentConsistency(split);
}

void MapDocumentTest::testSplitDiagonalWall()
{
    MapDocument diagonal;
    QVERIFY2(diagonal.addPolyline({{0, 0}, {1024, 1024}, {0, 1024}}, true), "Diagonal room");
    QVERIFY2(diagonal.splitWall(0, {256, 256}).has_value(), "Split diagonal wall");
    checkDocumentConsistency(diagonal);
}

void MapDocumentTest::testNestedSectorBoundaries()
{
    auto islands = createRectangularRoom(1000, 1000);
    islands.setSectorLotag(0, 17);
    QVERIFY2(islands.addPolyline({{100, 100}, {400, 100}, {400, 400}, {100, 400}}, true), "Inner box");
    islands.setSectorFloorZ(1, -1024);
    // Room gets a hole
    QCOMPARE(islands.sectors()[0].loopStarts, std::vector<std::size_t>({0, 4}));
    for (auto wall : islands.sectors()[1].walls) {
        QVERIFY2(islands.walls()[wall].isTwoSided(), "Box connects to surrounding room");
    }
    QVERIFY2(islands.addPolyline({{600, 600}, {800, 600}, {800, 800}, {600, 800}}, true), "Second box");
    // Multiple boxes produce separate holes
    QCOMPARE(islands.sectors()[0].loopStarts.size(), 3);
    QVERIFY2(islands.sectors()[0].lotag == 17 && islands.sectors()[1].floorz == -1024,
             "Rebuilding holes retains sector properties");
    QVERIFY2(islands.addPolyline({{150, 150}, {250, 150}, {250, 250}, {150, 250}}, true), "Box on box");
    QVERIFY2(islands.sectors()[1].loopStarts.size() == 2 && islands.sectors()[0].loopStarts.size() == 3,
             "Nested box attaches only to its immediate parent");
    islands.setVertexPositions({{4, {90, 100}}});
    checkDocumentConsistency(islands);
    islands.removeWalls({12});
    checkDocumentConsistency(islands);
    QVERIFY2(islands.sectors()[0].lotag == 17 && islands.sectors()[1].floorz == -1024,
             "Deleting an island edge retains properties");
}

void MapDocumentTest::testDocumentEqualityAfterEdits()
{
    MapDocument edited;
    QVERIFY2(edited == MapDocument{}, "New documents have no changes");
    QVERIFY2(edited.addPolyline({{0, 0}, {100, 0}, {100, 100}, {0, 100}}, true),
             "Create document for saved-state comparison");
    const auto saved = edited;
    QVERIFY2(edited == saved, "Saved snapshot matches document");
    edited.setSectorFloorTexture(0, 42);
    QVERIFY2(!(edited == saved), "Texture changes differ from saved snapshot");
    edited.setSectorFloorTexture(0, saved.sectors()[0].floorTexture);
    QVERIFY2(edited == saved, "Restoring a property removes unsaved changes");
    auto changedSide = edited.walls()[0].reverseSide;
    changedSide.shade = 12;
    edited.setWallSide(0, true, changedSide);
    QVERIFY2(!(edited == saved), "Wall back-side changes are tracked");
    edited = saved;
    edited.setVertexPositions({{0, {-10, 0}}});
    QVERIFY2(!(edited == saved), "Vertex movement is tracked");
    edited = saved;
    const auto sprite = edited.addSprite({50, 50});
    QVERIFY2(!(edited == saved), "Sprite insertion is tracked");
    const auto withSprite = edited;
    edited.setSpriteAngle(sprite, 90);
    QVERIFY2(!(edited == withSprite), "Sprite properties are tracked");
    edited.removeSprites({sprite});
    QVERIFY2(edited == saved, "Removing an added sprite restores saved state");
    edited.setPlayerStartAngle(90);
    QVERIFY2(!(edited == saved), "Player start changes are tracked");
}

void MapDocumentTest::testRemoveEachRectangleWall_data()
{
    QTest::addColumn<MapDocument::WallId>("deleted");
    QTest::newRow("top") << MapDocument::WallId{0};
    QTest::newRow("right") << MapDocument::WallId{1};
    QTest::newRow("bottom") << MapDocument::WallId{2};
    QTest::newRow("left closing edge") << MapDocument::WallId{3};
}

void MapDocumentTest::testRemoveEachRectangleWall()
{
    QFETCH(MapDocument::WallId, deleted);

    auto rectangle = createRectangularRoom(100, 100);
    for (MapDocument::WallId id = 0; id < 4; ++id) {
        auto side = rectangle.walls()[id].forwardSide;
        side.texture = 100 + static_cast<int>(id);
        rectangle.setWallSide(id, false, side);
    }
    rectangle.removeWalls({deleted});
    QVERIFY2(rectangle.walls().size() == 3 && rectangle.sectors().size() == 1,
             "Single rectangle edge deletion must preserve the other three walls");
    for (MapDocument::WallId id = 0; id < 4; ++id) {
        const bool retained =
            std::any_of(rectangle.walls().begin(), rectangle.walls().end(), [&](const auto &wall) {
                return wall.forwardSide.texture == static_cast<int>(100 + id);
            });
        QVERIFY2(retained == (id != deleted), "Only the selected wall's properties should disappear");
    }
    checkDocumentConsistency(rectangle);
}

void MapDocumentTest::testPreserveGeometryIdsAcrossEdits()
{
    auto document = createSeparatedRooms();
    auto first = document.sectors()[0];
    std::rotate(first.walls.begin(), first.walls.begin() + 1, first.walls.end());
    std::rotate(first.vertices.begin(), first.vertices.begin() + 1, first.vertices.end());
    first.lotag = 42;
    first.floorheinum = 256;
    document.setSector(0, first);
    const auto secondWalls = document.sectors()[1].walls;

    // This neighbor is discovered through sector 0's first geometric edge,
    // before the disconnected sector 1 in the wall traversal.
    QVERIFY2(document.addPolyline({{100, 0}, {0, 0}, {0, -100}, {100, -100}}, true), "Neighbor sector");
    // Expected three sectors
    QCOMPARE(document.sectors().size(), 3);
    QVERIFY2(document.sectors()[0].walls == first.walls, "First sector and first wall must stay stable");
    QVERIFY2(document.sectors()[1].walls == secondWalls, "Neighbor must not renumber second sector");
    QVERIFY2(document.sectors()[0].lotag == 42 && document.sectors()[0].floorheinum == 256,
             "Sector properties must survive rebuilding");
    const auto neighborWalls = document.sectors()[2].walls;
    checkDocumentConsistency(document);

    document.setVertexPositions({{first.vertices[0], {120, 0}}});
    QVERIFY2(document.sectors()[0].walls == first.walls && document.sectors()[1].walls == secondWalls
                 && document.sectors()[2].walls == neighborWalls,
             "Moving a vertex must preserve numbers");
    checkDocumentConsistency(document);

    QVERIFY2(!document.addPolyline({{600, 0}, {700, 0}}, false), "Open isolated line must be rejected");
    QVERIFY2(document.sectors()[1].walls == secondWalls && document.sectors()[2].walls == neighborWalls,
             "Rejected geometry must preserve numbers");
    checkDocumentConsistency(document);

    // Moving geometry must never silently delete a sector or rebuild its neighbors.
    const auto beforeCollapse = document;
    std::vector<std::pair<MapDocument::VertexId, QPointF>> collapsed;
    for (const auto vertex : document.sectors()[1].vertices) {
        collapsed.push_back({vertex, {300, 0}});
    }
    document.setVertexPositions(collapsed);
    // Moving coordinates retains explicit sectors
    QCOMPARE(document.sectors().size(), beforeCollapse.sectors().size());
    QString collapseError;
    QVERIFY2(!document.validateTopologyChange(beforeCollapse, collapseError),
             "Reject collapsing a sector before committing the edit");
    document = beforeCollapse;
    checkDocumentConsistency(document);
}

void MapDocumentTest::testReverseSectorWinding()
{
    const auto original = createRectangularRoom();
    auto reversed = original;
    // Swap opposite corners to reverse the loop without crossing or collapsing any edges.
    reversed.setVertexPositions({{1, original.vertices()[3].position}, {3, original.vertices()[1].position}});
    checkDocumentConsistency(reversed);
    QString error;
    QVERIFY(!reversed.validateTopologyChange(original, error));
    QVERIFY(!error.isEmpty());
}

void MapDocumentTest::testRejectZeroLengthWall()
{
    const auto original = createRectangularRoom();
    auto moved = original;
    moved.setVertexPositions({{0, original.vertices()[1].position}});

    QString error;
    QVERIFY(!moved.validateTopologyChange(original, error));
    QVERIFY(!error.isEmpty());
}

void MapDocumentTest::testRejectSelfIntersectingSectorMove()
{
    const auto original = createRectangularRoom();
    auto moved = original;
    // Cross the opposite wall while retaining positive signed area.
    moved.setVertexPositions({{0, {768, 1152}}});

    QString error;
    QVERIFY(!moved.validateTopologyChange(original, error));
    QVERIFY(!error.isEmpty());
}

void MapDocumentTest::testRejectHoleOutsideParent()
{
    const auto original = createNestedRooms(4096, 1024, 2048);
    auto moved = original;
    // Move the entire loop beyond the outer wall without intersecting it.
    std::vector<std::pair<MapDocument::VertexId, QPointF>> positions;
    for (const auto id : original.sectors()[1].vertices) {
        positions.emplace_back(id, original.vertices()[id].position + QPointF(4096, 0));
    }
    moved.setVertexPositions(positions);

    QString error;
    QVERIFY(!moved.validateTopologyChange(original, error));
    QVERIFY(!error.isEmpty());
}

void MapDocumentTest::testRejectOverlappingHoles()
{
    auto original = createNestedRooms(4096, 512, 2048);
    QVERIFY(original.addPolyline({{2560, 768}, {3072, 768}, {3072, 1280}, {2560, 1280}}, true));
    QCOMPARE(original.sectors().size(), 3u);
    QCOMPARE(original.sectors()[0].loopStarts.size(), 3u);
    checkDocumentConsistency(original);

    // Fully contain the smaller hole in the larger one so no edges cross.
    auto moved = original;
    std::vector<std::pair<MapDocument::VertexId, QPointF>> positions;
    for (const auto id : original.sectors()[2].vertices) {
        positions.emplace_back(id, original.vertices()[id].position - QPointF(1792, 0));
    }
    moved.setVertexPositions(positions);

    QString error;
    QVERIFY(!moved.validateTopologyChange(original, error));
    QVERIFY(!error.isEmpty());
}

void MapDocumentTest::testRemoveWallsAndCompactGeometry()
{
    auto deletion = createSeparatedRooms();
    deletion.setSectorLotag(0, 42);
    deletion.setSectorLotag(1, 77);
    auto side = deletion.walls()[4].forwardSide;
    side.texture = 123;
    deletion.setWallSide(4, false, side);
    deletion.removeWalls({0});
    QVERIFY2(deletion.walls().size() == 7 && deletion.sectors().size() == 2 && deletion.sectors()[0].walls.size() == 3,
             "Deleting an outer line must leave a closed triangle");
    QVERIFY2(deletion.sectors()[0].lotag == 42 && deletion.sectors()[1].lotag == 77
                 && deletion.walls()[3].forwardSide.texture == 123,
             "Wall compaction must preserve unaffected sector and side properties");
    checkDocumentConsistency(deletion);
    deletion.removeWalls({2, 0, 2, 999});
    QVERIFY2(deletion.walls().size() == 4 && deletion.vertices().size() == 4,
             "Multiple deletion must deduplicate IDs and remove orphaned vertices");
    // Unaffected sector survives repeated deletion
    QCOMPARE(deletion.sectors()[0].lotag, 77);
    checkDocumentConsistency(deletion);
    deletion.removeWalls({});
    deletion.removeWalls({999});
    // Empty and invalid selections must be harmless
    QCOMPARE(deletion.walls().size(), 4);
    deletion.removeWalls({0, 1, 2, 3, 4});
    QVERIFY2(deletion.walls().empty() && deletion.vertices().empty() && deletion.sectors().empty(),
             "Deleting every line must clear geometry");
    checkDocumentConsistency(deletion);
}

void MapDocumentTest::testRemoveSharedWall()
{
    auto shared = createAdjacentRooms(100);
    QVERIFY2(shared.walls()[1].isTwoSided(), "Expected shared line");
    shared.removeWalls({1});
    QVERIFY2(shared.walls().size() == 6 && shared.sectors().size() == 2 && shared.sectors()[0].walls.size() == 3
                 && shared.sectors()[1].walls.size() == 3,
             "Deleting shared line must keep both sectors closed");
    QVERIFY2(std::none_of(shared.walls().begin(), shared.walls().end(),
                          [](const auto &wall) {
                              return wall.isTwoSided();
                          }),
             "Deleted portal must leave no stale two-sided references");
    checkDocumentConsistency(shared);
}

void MapDocumentTest::testCollapseMultipleEdges()
{
    MapDocument multiple;
    QVERIFY2(multiple.addPolyline({{0, 0}, {100, 0}, {200, 100}, {100, 200}, {0, 200}}, true), "Multi-edge sector");
    multiple.setSectorLotag(0, 91);
    multiple.removeWalls({1, 0, 1});
    QVERIFY2(multiple.sectors().size() == 1 && multiple.walls().size() == 3 && multiple.sectors()[0].lotag == 91,
             "Adjacent selected edges collapse to a closed triangle");
    QVERIFY2(multiple.vertices()[0].position == QPointF(0, 0), "Collapse keeps the lowest-numbered endpoint");
    checkDocumentConsistency(multiple);

    multiple.removeWalls({0});
    QVERIFY2(multiple.sectors().empty() && multiple.walls().empty() && multiple.vertices().empty(),
             "Deleting one edge of a triangle must leave no stray line or vertices");
    checkDocumentConsistency(multiple);
}

void MapDocumentTest::testCollapseTrianglePreservesNeighbor()
{
    MapDocument adjacentTriangle;
    QVERIFY2(adjacentTriangle.addPolyline({{0, 0}, {100, 0}, {0, 100}}, true), "Triangle to collapse");
    QVERIFY2(adjacentTriangle.addPolyline({{100, 0}, {100, 100}, {0, 100}}, true), "Neighbor to preserve");
    adjacentTriangle.setSectorLotag(1, 73);
    adjacentTriangle.removeWalls({0});
    QVERIFY2(adjacentTriangle.sectors().size() == 1 && adjacentTriangle.walls().size() == 3
                 && adjacentTriangle.vertices().size() == 3 && adjacentTriangle.sectors()[0].lotag == 73,
             "Collapsed triangle cleanup must preserve the neighbor's boundary");
    checkDocumentConsistency(adjacentTriangle);
}

void MapDocumentTest::testSubdivideRaisedInnerSector_data()
{
    QTest::addColumn<std::vector<QPointF>>("points");
    QTest::addColumn<bool>("closed");

    const auto addCut = [](const char *name, std::vector<QPointF> points, bool closed) {
        QTest::newRow(name) << points << closed;
        std::reverse(points.begin(), points.end());
        QTest::addRow("%s reversed", name) << points << closed;
    };
    addCut("diagonal", {{1024, 1024}, {3072, 3072}}, false);
    addCut("vertical", {{2048, 1024}, {2048, 3072}}, false);
    addCut("triangle", {{1024, 1024}, {3072, 1024}, {2048, 2048}}, true);
}

void MapDocumentTest::testSubdivideRaisedInnerSector()
{
    QFETCH(std::vector<QPointF>, points);
    QFETCH(bool, closed);

    auto raised = createNestedRooms(4096, 1024, 3072);
    raised.setSectorFloorZ(1, -2048);
    raised.setSectorCeilingZ(1, -6144);
    raised.setSectorFloorTexture(1, 123);
    raised.setSectorCeilingTexture(1, 456);
    QVERIFY2(raised.addPolyline(points, closed), "Subdivide raised inner sector");
    // Inner subdivision produces two pieces and the surrounding room
    QCOMPARE(raised.sectors().size(), 3);
    QVERIFY2(raised.sectors()[0].floorz == 0 && raised.sectors()[0].ceilingz == -16384,
             "Inner subdivision preserves surrounding room heights");
    for (std::size_t s = 1; s < raised.sectors().size(); ++s) {
        QVERIFY2(raised.sectors()[s].floorz == -2048 && raised.sectors()[s].ceilingz == -6144,
                 "Both inner pieces retain the original floor and ceiling heights");
        QVERIFY2(raised.sectors()[s].floorTexture == 123 && raised.sectors()[s].ceilingTexture == 456,
                 "Inner pieces inherit textures from the subdivided sector");
    }
    checkDocumentConsistency(raised);
}

void MapDocumentTest::testNestedSectorHeightInheritance()
{
    auto nestedHeights = createRectangularRoom(1000, 1000);
    nestedHeights.setSectorFloorZ(0, 4096);
    nestedHeights.setSectorCeilingZ(0, -16384);
    QVERIFY2(nestedHeights.addPolyline({{100, 100}, {900, 100}, {900, 900}, {100, 900}}, true), "Child room");
    QVERIFY2(nestedHeights.sectors()[1].floorz == 4096 && nestedHeights.sectors()[1].ceilingz == -16384,
             "Child inherits parent heights");
    nestedHeights.setSectorFloorZ(1, 2048);
    nestedHeights.setSectorCeilingZ(1, -12288);
    QVERIFY2(nestedHeights.addPolyline({{200, 200}, {800, 200}, {800, 800}, {200, 800}}, true), "Grandchild room");
    QVERIFY2(nestedHeights.sectors()[2].floorz == 2048 && nestedHeights.sectors()[2].ceilingz == -12288,
             "Nearest parent supplies heights");
    QVERIFY2(nestedHeights.addPolyline({{2000, 0}, {3000, 0}, {3000, 1000}, {2000, 1000}}, true), "Outside room");
    QVERIFY2(nestedHeights.sectors()[3].floorz == 0 && nestedHeights.sectors()[3].ceilingz == -16384,
             "Outside room uses defaults");
    QVERIFY2(nestedHeights.sectors()[0].floorz == 4096 && nestedHeights.sectors()[1].floorz == 2048
                 && nestedHeights.sectors()[2].ceilingz == -12288,
             "Rebuild preserves existing heights");
    checkDocumentConsistency(nestedHeights);

    nestedHeights.setSectorFloorZ(2, -2048);
    nestedHeights.setSectorCeilingZ(2, -6144);
    QVERIFY2(nestedHeights.addPolyline({{200, 500}, {800, 500}}, false), "Split raised sector nested two levels deep");
    QVERIFY2(std::count_if(nestedHeights.sectors().begin(), nestedHeights.sectors().end(),
                           [](const auto &sector) {
                               return sector.floorz == -2048 && sector.ceilingz == -6144;
                           })
                 == 2,
             "Deeply nested subdivision preserves both inner pieces' heights");
    QVERIFY2(nestedHeights.sectors()[0].floorz == 4096 && nestedHeights.sectors()[0].ceilingz == -16384
                 && nestedHeights.sectors()[1].floorz == 2048 && nestedHeights.sectors()[1].ceilingz == -12288,
             "Deep subdivision preserves both enclosing sectors' heights");
    checkDocumentConsistency(nestedHeights);
}

void MapDocumentTest::testWallTextureDensityDuringDrag()
{
    auto density = createRectangularRoom(2048, 1024);
    QVERIFY2(density.walls()[0].forwardSide.xrepeat == 16 && density.walls()[1].forwardSide.xrepeat == 8,
             "New walls have length-based density");
    auto custom = density.walls()[0].forwardSide;
    custom.xrepeat = 32;
    custom.yrepeat = 21;
    density.setWallSide(0, false, custom);
    const auto dragStart = density;
    density.setVertexPositions({{1, {2050, 0}}}, &dragStart);
    density.setVertexPositions({{1, {4096, 0}}}, &dragStart);
    QVERIFY2(density.walls()[0].forwardSide.xrepeat == 64 && density.walls()[0].reverseSide.xrepeat == 32
                 && density.walls()[0].forwardSide.yrepeat == 21,
             "Resize preserves custom density on both sides");
    density.setVertexPositions({{1, {2048, 0}}}, &dragStart);
    // Drag back restores exact repeat
    QCOMPARE(density.walls()[0].forwardSide.xrepeat, 32);
    // Reset computes default independent of custom density
    QCOMPARE(density.defaultWallXRepeat(0), 16);
    checkDocumentConsistency(density);
}

void MapDocumentTest::testStickSpriteToWall()
{
    auto ornament = createRectangularRoom();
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
    QVERIFY2(ornament.stickSpriteToWall(decoration, error), "Ornament to nearest wall");
    const auto attached = ornament.sprites()[decoration];
    QVERIFY2(attached.position == QPointF(1023, 512) && attached.angle == 180,
             "Hits nearest wall regardless of sprite angle");
    QVERIFY2(attached.z == decorationValues.z && attached.texture == decorationValues.texture && attached.lotag == 42
                 && attached.xrepeat == 37 && attached.cstat == (16 | 1 | 64) && attached.sectorId == 0,
             "Wall alignment preserves other sprite properties and sets sector");
    QVERIFY2(ornament.stickSpriteToWall(decoration, error) && ornament.sprites()[decoration] == attached,
             "Repeated ornament is stable");
    checkDocumentConsistency(ornament);
    ornament.setSpritePositions({{decoration, {2000, 2000}}});
    const auto outside = ornament;
    QVERIFY2(!ornament.stickSpriteToWall(decoration, error) && ornament == outside,
             "Outside sprite fails without changes");
}

void MapDocumentTest::testStickSpriteToHoleBoundaryAndJoinInnerSector()
{
    QString error;
    auto holes = createNestedRooms(1024, 256, 768);
    const auto holeSprite = holes.addSprite({200, 512});
    holes.setSpriteAngle(holeSprite, 180);
    QVERIFY2(holes.stickSpriteToWall(holeSprite, error), "Ornament onto shared hole boundary");
    QVERIFY2(holes.sprites()[holeSprite].position == QPointF(255, 512) && holes.sprites()[holeSprite].angle == 180
                 && holes.sprites()[holeSprite].sectorId == 0,
             "Stops at two-sided wall and faces back into owning sector");

    QVERIFY2(holes.joinSectors({0, 1}, error).has_value() && holes.sectors().size() == 1 && holes.walls().size() == 4
                 && holes.vertices().size() == 4,
             "Join inner sector removes hole boundary and orphan vertices");
    checkDocumentConsistency(holes);
}

void MapDocumentTest::testJoinDuplicateSelection()
{
    auto document = createAdjacentRooms();
    const auto original = document;
    QString error;
    QVERIFY(!document.joinSectors({1, 1}, error));
    QVERIFY(!error.isEmpty());
    QVERIFY(document == original);
    checkDocumentConsistency(document);
}

void MapDocumentTest::testJoinAdjacentSectors()
{
    QString error;
    auto joining = createAdjacentRooms();
    QVERIFY2(joining.addPolyline({{2048, 0}, {3072, 0}, {3072, 1024}, {2048, 1024}}, true), "Join third room");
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
    QVERIFY2(!joining.joinSectors({0, 2}, error) && joining == disconnected, "Disconnected join is transactional");
    auto joinedId = joining.joinSectors({1, 0}, error);
    QVERIFY2(joinedId && *joinedId == 0 && joining.sectors().size() == 2,
             "Join preserves first-selected higher-numbered source");
    auto expected = donor;
    expected.walls = joining.sectors()[0].walls;
    expected.vertices = joining.sectors()[0].vertices;
    expected.loopStarts = joining.sectors()[0].loopStarts;
    QVERIFY2(joining.sectors()[0] == expected, "Join copies all source properties");
    // Join remaps sprite sector
    QCOMPARE(joining.sprites()[sp].sectorId, 0);
    checkDocumentConsistency(joining);
    QVERIFY2(joining.joinSectors({0, 1}, error).has_value() && joining.sectors().size() == 1,
             "Join preserves external portal for later join");
    checkDocumentConsistency(joining);
}

void MapDocumentTest::testJoinSectorsWithHoles()
{
    QString error;
    auto ringJoin = createRectangularRoom(4096, 4096);
    QVERIFY2(ringJoin.addPolyline({{512, 512}, {1024, 512}, {1024, 1024}, {512, 1024}}, true), "Ring join first hole");
    QVERIFY2(ringJoin.addPolyline({{2048, 2048}, {3072, 2048}, {3072, 3072}, {2048, 3072}}, true),
             "Ring join second hole");
    auto sloped = ringJoin.sectors()[1];
    sloped.floorstat = 2;
    sloped.floorheinum = 256;
    ringJoin.setSector(1, sloped);
    const auto beforeUnsafeJoin = ringJoin;
    QVERIFY2(!ringJoin.joinSectors({1, 0}, error) && ringJoin == beforeUnsafeJoin,
             "Reject deleting slope first wall transactionally");
    QVERIFY2(ringJoin.joinSectors({0, 1}, error).has_value() && ringJoin.sectors().size() == 2
                 && ringJoin.sectors()[0].loopStarts.size() == 2,
             "Join retains unselected hole");
    checkDocumentConsistency(ringJoin);
}

void MapDocumentTest::testRemoveMultipleSectors()
{
    auto document = createAdjacentRooms();
    QVERIFY(document.addPolyline({{2048, 0}, {3072, 0}, {3072, 1024}, {2048, 1024}}, true));
    document.setSectorLotag(1, 42);
    document.addSprite({512, 512});
    document.addSprite({1536, 512});
    document.addSprite({2560, 512});
    document.setPlayerStartPosition({1280, 256});
    document.setPlayerStartSector(1);

    // Remove both neighbors. The middle room loses two portals and becomes sector zero.
    QString error;
    QVERIFY2(document.removeSectors({2, 0}, error), qPrintable(error));
    checkDocumentConsistency(document);
    QCOMPARE(document.sectors().size(), 1u);
    QCOMPARE(document.sectors()[0].lotag, 42);
    QCOMPARE(document.vertices().size(), 4u);
    QCOMPARE(document.walls().size(), 4u);
    QVERIFY(occupied(document, {1536, 512}));
    QVERIFY(!occupied(document, {512, 512}));
    QVERIFY(!occupied(document, {2560, 512}));
    QCOMPARE(document.sprites().size(), 1u);
    QCOMPARE(document.sprites()[0].position, QPointF(1536, 512));
    QCOMPARE(document.sprites()[0].sectorId, 0);
    QCOMPARE(document.playerStart().sectorId, 0);
}

void MapDocumentTest::testRemoveAdjacentSector()
{
    auto document = createAdjacentRooms();
    QVERIFY(document.walls()[1].isTwoSided());

    QString error;
    QVERIFY2(document.removeSectors({1}, error), qPrintable(error));
    checkDocumentConsistency(document);
    QCOMPARE(document.sectors().size(), 1u);
    QCOMPARE(document.walls().size(), 4u);
    QCOMPARE(document.vertices().size(), 4u);
    const auto &boundary = document.walls()[1];
    QVERIFY(!boundary.isTwoSided());
    QCOMPARE(document.vertices()[boundary.start].position, QPointF(1024, 0));
    QCOMPARE(document.vertices()[boundary.end].position, QPointF(1024, 1024));
    QVERIFY(occupied(document, {512, 512}));
    QVERIFY(!occupied(document, {1536, 512}));
}

void MapDocumentTest::testRemoveSectorRemapsPlayerStart()
{
    auto document = createAdjacentRooms();
    document.setPlayerStartPosition({1536, 512});
    document.setPlayerStartSector(1);

    QString error;
    QVERIFY2(document.removeSectors({0}, error), qPrintable(error));
    checkDocumentConsistency(document);
    QCOMPARE(document.playerStart().sectorId, 0);
    QCOMPARE(document.playerStart().position, QPointF(1536, 512));

    QVERIFY2(document.removeSectors({0}, error), qPrintable(error));
    checkDocumentConsistency(document);
    QVERIFY(!document.playerStart().sectorId);
}

void MapDocumentTest::testDeleteInnerSectorAndEditHole()
{
    QString error;
    auto deletion = createNestedRooms(4096, 1024, 3072);
    const auto outerBefore = deletion.sectors()[0];
    const auto inside = deletion.addSprite({2048, 2048});
    const auto outside = deletion.addSprite({512, 512});
    auto outsideSprite = deletion.sprites()[outside];
    outsideSprite.owner = static_cast<int>(inside);
    deletion.setSprite(outside, outsideSprite);
    QVERIFY2(deletion.removeSectors({1}, error), "Delete inner sector");
    QVERIFY2(deletion.sectors().size() == 1 && deletion.walls().size() == 8
                 && deletion.sectors()[0].loopStarts.size() == 2,
             "Deletion retains hole loop");
    QVERIFY2(deletion.sprites().size() == 1 && deletion.sprites()[0].position == QPointF(512, 512)
                 && deletion.sprites()[0].owner == -1,
             "Deletion removes contained sprites and remaps owners");
    QVERIFY2(deletion.sectors()[0].floorz == outerBefore.floorz, "Deletion retains outer properties");
    QVERIFY2(std::none_of(deletion.walls().begin(), deletion.walls().end(),
                          [](const auto &w) {
                              return w.isTwoSided();
                          }),
             "Hole walls are solid");
    checkDocumentConsistency(deletion);
    QVERIFY2(deletion.supportsTopologyEditing(), "Void loops remain editable");
    const auto holeMap = deletion;
    auto editable = holeMap;
    QVERIFY2(editable.addPolyline({{4096, 0}, {5120, 0}, {5120, 4096}, {4096, 4096}}, true),
             "Add neighboring room beside map with void");
    QVERIFY2(editable.sectors().size() == 2 && !occupied(editable, {2048, 2048}), "Neighbor does not fill void");
    QVERIFY2(editable.addPolyline({{128, 128}, {384, 128}, {384, 384}, {128, 384}}, true),
             "Add nested platform beside void");
    QVERIFY2(!occupied(editable, {2048, 2048}) && editable.sectors()[0].loopStarts.size() == 3,
             "Platform and void have separate loops");
    QVERIFY2(editable.addPolyline({{1536, 1536}, {2560, 1536}, {2560, 2560}, {1536, 2560}}, true),
             "Add isolated room inside void");
    QVERIFY2(occupied(editable, {2048, 2048}) && !occupied(editable, {1200, 1200}),
             "Island inside void leaves surrounding void empty");
    // Island does not add redundant surrounding-sector hole
    QCOMPARE(editable.sectors()[0].loopStarts.size(), 3);
    checkDocumentConsistency(editable);
    auto splitHole = holeMap;
    QVERIFY2(splitHole.addPolyline({{4096, 0}, {3500, 2048}, {4096, 4096}}, false),
             "Split surrounding room without crossing void");
    QVERIFY2(splitHole.sectors().size() == 2 && !occupied(splitHole, {2048, 2048}), "Split retains void");
    checkDocumentConsistency(splitHole);
    auto dividedRing = holeMap;
    QVERIFY2(dividedRing.addPolyline({{0, 0}, {1024, 1024}}, false) == false, "Single bridge does not create sector");
    QVERIFY2(dividedRing == holeMap, "Rejected bridge restores complete topology and sprite membership");
    QVERIFY2(dividedRing.addPolyline({{0, 0}, {1024, 1024}, {3072, 1024}, {4096, 0}}, false),
             "Split ring using hole boundary");
    QVERIFY2(dividedRing.sectors().size() == 2 && !occupied(dividedRing, {2048, 2048}),
             "Divided ring retains empty face");
    QVERIFY2(dividedRing.addPolyline({{6000, 0}, {7000, 0}, {7000, 1000}, {6000, 1000}}, true),
             "Draw again after void is shared by sectors");
    QVERIFY2(!occupied(dividedRing, {2048, 2048}), "Shared void survives subsequent rebuild");
    checkDocumentConsistency(dividedRing);
    auto movedHole = holeMap;
    movedHole.setVertexPositions({{4, {900, 1024}}});
    QVERIFY2(movedHole.sectors().size() == 1 && !occupied(movedHole, {2048, 2048}),
             "Moving hole vertex keeps void empty");
    checkDocumentConsistency(movedHole);
    auto deletedEdge = holeMap;
    deletedEdge.removeWalls({4});
    QVERIFY2(deletedEdge.walls().size() == 7 && deletedEdge.sectors().size() == 1,
             "Collapse hole edge without creating a sector");
    QVERIFY2(!occupied(deletedEdge, {1500, 2500}), "Collapsed hole remains empty");
    checkDocumentConsistency(deletedEdge);
    const auto deletionBefore = deletion;
    QVERIFY2(!deletion.removeSectors({99}, error) && deletion == deletionBefore,
             "Invalid deletion does not mutate map");
    QVERIFY2(deletion.removeSectors({0}, error) && deletion.sectors().empty() && deletion.walls().empty()
                 && deletion.vertices().empty(),
             "Delete final sector cleans up geometry");
    checkDocumentConsistency(deletion);
}

void MapDocumentTest::testRemoveSpritesUpdatesOwners_data()
{
    QTest::addColumn<int>("removedId");
    QTest::addColumn<int>("expectedOwner");

    QTest::newRow("renumber surviving owner") << 0 << 0;
    QTest::newRow("clear deleted owner") << 1 << -1;
}

void MapDocumentTest::testRemoveSpritesUpdatesOwners()
{
    QFETCH(int, removedId);
    QFETCH(int, expectedOwner);

    auto document = createRectangularRoom();
    document.addSprite({128, 128});
    const auto ownerId = document.addSprite({256, 256});
    const auto childId = document.addSprite({512, 512});
    auto child = document.sprites()[childId];
    child.owner = static_cast<int>(ownerId);
    document.setSprite(childId, child);

    document.removeSprites({static_cast<MapDocument::SpriteId>(removedId)});

    QCOMPARE(document.sprites().size(), 2u);
    QCOMPARE(document.sprites()[1].position, child.position);
    QCOMPARE(document.sprites()[1].owner, expectedOwner);
    checkDocumentConsistency(document);
}

void MapDocumentTest::testRemoveSpritesDuplicateIds()
{
    auto document = createRectangularRoom();
    document.addSprite({128, 128});
    document.addSprite({256, 256});
    document.addSprite({384, 384});
    auto expected = document;
    expected.removeSprites({1});

    document.removeSprites({1, 99, 1});
    QCOMPARE(document.sprites().size(), 2u);
    QVERIFY(document == expected);
    checkDocumentConsistency(document);
}

void MapDocumentTest::testRemoveMultipleSpritesWithForwardOwner()
{
    auto document = createRectangularRoom();
    const auto childId = document.addSprite({128, 128});
    document.addSprite({256, 256});
    document.addSprite({384, 384});
    const auto ownerId = document.addSprite({512, 512});
    auto child = document.sprites()[childId];
    child.owner = static_cast<int>(ownerId);
    document.setSprite(childId, child);

    document.removeSprites({2, 1, 2, 99});

    QCOMPARE(document.sprites().size(), 2u);
    QCOMPARE(document.sprites()[0].position, child.position);
    QCOMPARE(document.sprites()[0].owner, 1);
    QCOMPARE(document.sprites()[1].position, QPointF(512, 512));
    QCOMPARE(document.sprites()[1].owner, -1);
    checkDocumentConsistency(document);
}

void MapDocumentTest::testRemoveSingleCorner_data()
{
    QTest::addColumn<MapDocument::VertexId>("id");
    QTest::newRow("top left") << MapDocument::VertexId{0};
    QTest::newRow("top right") << MapDocument::VertexId{1};
}

void MapDocumentTest::testRemoveSingleCorner()
{
    QFETCH(MapDocument::VertexId, id);
    auto document = createRectangularRoom();
    QString error;
    QVERIFY2(document.removeVertices({id}, error), qPrintable(error));
    QCOMPARE(document.vertices().size(), 3u);
    checkDocumentConsistency(document);
}

void MapDocumentTest::testRemoveMultipleVerticesAtomically()
{
    auto document = createRectangularRoom();
    const auto original = document;
    QString error;

    // Either corner can be removed alone, but removing both would leave only two edges.
    QVERIFY(!document.removeVertices({0, 1}, error));
    QVERIFY(!error.isEmpty());
    QVERIFY(document == original);
    checkDocumentConsistency(document);
}

void MapDocumentTest::testRemoveVertices()
{
    QString error;
    MapDocument vertexDelete;
    QVERIFY2(vertexDelete.addPolyline({{0, 0}, {512, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true),
             "Vertex delete fixture");
    QVERIFY2(vertexDelete.removeVertices({1}, error), "Delete inserted vertex");
    QVERIFY2(vertexDelete.vertices().size() == 4 && vertexDelete.walls().size() == 4
                 && vertexDelete.sectors()[0].vertices.size() == 4,
             "Reconnect neighbors after deletion");
    checkDocumentConsistency(vertexDelete);
    QVERIFY2(vertexDelete.removeVertices({0}, error), "Delete first vertex");
    checkDocumentConsistency(vertexDelete);
    const auto before = vertexDelete;
    QVERIFY2(!vertexDelete.removeVertices({0}, error) && vertexDelete == before, "Cannot collapse triangle");
}

void MapDocumentTest::testRemoveSharedWallVertex()
{
    QString error;
    auto portalDelete = createAdjacentRooms();
    const auto inserted = portalDelete.splitWall(1, {1024, 512});
    QVERIFY2(inserted && portalDelete.removeVertices({*inserted}, error), "Delete shared wall midpoint");
    // Shared boundary reconnects both sectors
    QCOMPARE(portalDelete.walls().size(), 7);
    checkDocumentConsistency(portalDelete);
    const auto beforeJunction = portalDelete;
    QVERIFY2(!portalDelete.removeVertices({1}, error) && portalDelete == beforeJunction,
             "Reject junction transactionally");
}

int main(int argc, char **argv)
{
    MapDocumentTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "mapdocument_test.moc"
