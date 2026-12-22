#include "mapdocument.h"
#include "mapsave.h"
#include <libduke/map.h>
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <algorithm>
#include <limits>
#include <memory>

#include <QFileInfo>

#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

namespace {
QByteArray read(const QString &path)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::ReadOnly), "Read exported file");
    return file.readAll();
}

MapDocument room()
{
    MapDocument document;
    QVERIFY2(document.addPolyline({{-1024, -1024}, {1024, -1024}, {1024, 1024}, {-1024, 1024}}, true), "Create room");
    document.setPlayerStartPosition({32.4, -64.6});
    document.setPlayerStartZ(-4096);
    document.setPlayerStartAngle(90);
    return document;
}

MapDocument roomWithRaisedBox()
{
    MapDocument box = room();
    box.setPlayerStartPosition({700, 700});
    QVERIFY2(box.addPolyline({{-256, -256}, {256, -256}, {256, 256}, {-256, 256}}, true), "Draw raised box");
    box.setSectorFloorZ(1, -2048);
    box.setSectorFloorTexture(1, 899);
    return box;
}

MapDocument reopenRaisedBox(const QTemporaryDir &directory)
{
    QString error;
    const auto path = directory.filePath("box.map");
    QVERIFY2(saveBuildMap(roomWithRaisedBox(), path, error), qPrintable(error));
    MapDocument loaded;
    QVERIFY2(loaded.openMap(path, error), qPrintable(error));
    return loaded;
}

MapDocument createLegacyOverlap(const QTemporaryDir &directory)
{
    QString error;
    const auto box = roomWithRaisedBox();
    const QString boxPath = directory.filePath("box.map");
    QVERIFY2(saveBuildMap(box, boxPath, error), qPrintable(error));
    std::unique_ptr<DukeMapFile, decltype(&duke_map_file_free)> exportedBox(duke_map_file_new(), duke_map_file_free);
    QVERIFY2(duke_map_file_read_from_filename(exportedBox.get(), QFile::encodeName(boxPath).constData()),
             "Read box export");
    QCOMPARE(exportedBox->numwalls, 12);
    QCOMPARE(exportedBox->numsectors, 2);
    // Reproduce the disconnected overlapping square saved by older versions.
    exportedBox->sectors[0]->wallnum = 4;
    exportedBox->sectors[1]->wallptr = 4;
    for (int i = 0; i < 4; ++i) {
        *exportedBox->walls[4 + i] = *exportedBox->walls[8 + i];
        exportedBox->walls[4 + i]->point2 = 4 + (i + 1) % 4;
        exportedBox->walls[4 + i]->nextwall = -1;
        exportedBox->walls[4 + i]->nextsector = -1;
    }
    const auto originalWallCount = exportedBox->numwalls;
    exportedBox->numwalls = 8;
    const QString overlapPath = directory.filePath("legacy-overlap.map");
    QVERIFY2(duke_map_file_write_to_filename(exportedBox.get(), QFile::encodeName(overlapPath).constData()),
             "Write disconnected legacy box fixture");
    exportedBox->numwalls = originalWallCount; // Free every allocated record.
    MapDocument legacy;
    QVERIFY2(legacy.openMap(overlapPath, error), qPrintable(error));
    QVERIFY2(!legacy.supportsTopologyEditing() && legacy.supportsLineDeletion(),
             "Overlapping single-loop sectors support local deletion without rebuilding faces");
    return legacy;
}

void assertVersion(const MapDocument &source, int expected, const QString &versionPath)
{
    QString error;
    QVERIFY2(checkMap(source).valid, "Version fixture passes Check Map");
    QVERIFY2(withBuildMap(
                 source, error,
                 [&](DukeMapFile &snapshot, QString &) {
                     return snapshot.mapversion == expected;
                 },
                 BuildMapValidation::Preview),
             qPrintable("Preview selects expected version: " + error));
    QVERIFY2(saveBuildMap(source, versionPath, error), qPrintable(error));
    std::unique_ptr<DukeMapFile, decltype(&duke_map_file_free)> saved(duke_map_file_new(), duke_map_file_free);
    QVERIFY2(duke_map_file_read_from_filename(saved.get(), QFile::encodeName(versionPath).constData()),
             "Read version fixture");
    QCOMPARE(saved->mapversion, expected);
    MapDocument loaded;
    QVERIFY2(loaded.openMap(versionPath, error), qPrintable(error));
    QVERIFY2(loaded.sectors().size() == source.sectors().size() && loaded.sprites().size() == source.sprites().size(),
             "Version roundtrip preserves counts");
    const auto contents = read(versionPath);
    QVERIFY2(saveBuildMap(loaded, versionPath, error) && read(versionPath) == contents,
             "Version roundtrip preserves serialized properties");
}

MapDocument roomWithProperties()
{
    MapDocument document = room();
    QVERIFY2(document.addPolyline({{1024, -1024}, {3072, -1024}, {3072, 1024}, {1024, 1024}}, true), "Neighbor");
    auto sector = document.sectors()[0];
    std::rotate(sector.walls.begin(), sector.walls.begin() + 1, sector.walls.end());
    std::rotate(sector.vertices.begin(), sector.vertices.begin() + 1, sector.vertices.end());
    sector.floorTexture = 80;
    sector.ceilingTexture = 81;
    sector.floorstat = 66;
    sector.ceilingstat = 64;
    sector.floorheinum = 16;
    sector.ceilingheinum = -17;
    sector.floorshade = -128;
    sector.ceilingshade = 127;
    sector.floorpal = 12;
    sector.ceilingpal = 13;
    sector.floorxpanning = 255;
    sector.floorypanning = 23;
    sector.ceilingxpanning = 24;
    sector.ceilingypanning = 25;
    sector.visibility = 192;
    sector.lotag = 65535;
    sector.hitag = -32768;
    sector.extra = 9;
    document.setSector(0, sector);
    auto side = document.walls()[1].forwardSide;
    side.texture = 123;
    side.overlayTexture = 124;
    side.cstat = 32769;
    side.shade = -32;
    side.palette = 255;
    side.xrepeat = 11;
    side.yrepeat = 12;
    side.xpanning = 13;
    side.ypanning = 14;
    side.lotag = -1;
    side.hitag = 234;
    side.extra = 56;
    document.setWallSide(1, false, side);
    side.texture = 321;
    document.setWallSide(1, true, side);
    const auto spriteId = document.addSprite({2000, 100});
    auto sprite = document.sprites()[spriteId];
    sprite.texture = 1405;
    sprite.z = -512;
    sprite.angle = 270;
    sprite.cstat = 32784;
    sprite.shade = -127;
    sprite.palette = 15;
    sprite.clipdist = 17;
    sprite.xrepeat = 18;
    sprite.yrepeat = 19;
    sprite.xoffset = -128;
    sprite.yoffset = 127;
    sprite.statnum = 3;
    sprite.owner = -1;
    sprite.xvel = -20;
    sprite.yvel = 21;
    sprite.zvel = -22;
    sprite.lotag = -32768;
    sprite.hitag = 32767;
    sprite.extra = -123;
    document.setSprite(spriteId, sprite);
    return document;
}
}

class MapSaveTest : public QObject {
    Q_OBJECT

public:
    QStringList mapFiles;

private slots:
    void testImportSpriteSlopes();
    void testRaisedBoxPortals();
    void testSubdivideImportedBox();
    void testSplitImportedPortal();
    void testDeleteImportedBoxWall();
    void testSplitLegacySector();
    void testScopedEditsAroundStackedRooms();
    void testIndependentCoincidentVertices();
    void testDeleteLegacyWall();
    void testExportVersionSevenFields();
    void testMissingOverlay();
    void testSaveFailuresPreserveDestination_data();
    void testSaveFailuresPreserveDestination();
    void testRetryAfterIoFailure();
    void testReverseWindingAndWrapAngle();
    void testOpenAndRejectMalformedMaps();
    void testImportedHole();
    void testCheckMapDiagnostics();
    void testPreviewCrossingWalls();
    void testPreviewCollinearWalls();
    void testSmallMapsUseVersionSeven();
    void testSpriteVersionLimits();
    void testGeometryVersionLimits();
    void testImportMap_data();
    void testImportMap();
};

void MapSaveTest::testImportSpriteSlopes()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    // EDuke32 spriteSetSlope encoding: signed slope, low byte in xoffset.
    // Import a binary fixture through libduke so the test does not depend on
    // Duke Builder generating the representation that its own loader expects.
    const QString fixturePath = directory.filePath("eduke-slopes.map");
    auto fixture = room();
    for (int i = 0; i < 7; ++i) {
        const auto id = fixture.addSprite({i * 32.0, 0});
        fixture.setSpriteTexture(id, 1);
    }
    QVERIFY2(saveBuildMap(fixture, fixturePath, error), qPrintable(error));
    std::unique_ptr<DukeMapFile, decltype(&duke_map_file_free)> raw(duke_map_file_new(), duke_map_file_free);
    QVERIFY2(duke_map_file_read_from_filename(raw.get(), QFile::encodeName(fixturePath).constData()),
             "Read slope fixture");
    const int slopes[] = {0, 4096, -4096, 32767, -32768, 255, -1};
    for (int i = 0; i < 7; ++i) {
        auto &s = *raw->sprites[i];
        const unsigned bits = static_cast<unsigned>(slopes[i]) & 65535;
        s.cstat = 48 | 64 | ((i % 4) << 2);
        s.xoffset = static_cast<int8_t>(bits & 255);
        s.yoffset = static_cast<int8_t>(bits >> 8);
        s.ang = i * 256;
    }
    QVERIFY2(duke_map_file_write_to_filename(raw.get(), QFile::encodeName(fixturePath).constData()),
             "Write EDuke32 slope bytes");
    const auto original = read(fixturePath);
    MapDocument loaded;
    QVERIFY2(loaded.openMap(fixturePath, error), qPrintable(error));
    for (int i = 0; i < 7; ++i) {
        const auto &s = loaded.sprites()[i];
        QVERIFY2(s.cstat == raw->sprites[i]->cstat && s.xoffset == raw->sprites[i]->xoffset
                     && s.yoffset == raw->sprites[i]->yoffset,
                 "Import preserves slope bytes and flags");
    }
    QVERIFY2(saveBuildMap(loaded, fixturePath, error), qPrintable(error));
    QVERIFY2(read(fixturePath) == original, "EDuke32 sloped sprites round trip byte for byte");
}

void MapSaveTest::testRaisedBoxPortals()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    const auto box = roomWithRaisedBox();
    const QString boxPath = directory.filePath("box.map");
    QVERIFY2(saveBuildMap(box, boxPath, error), qPrintable(error));
    std::unique_ptr<DukeMapFile, decltype(&duke_map_file_free)> exportedBox(duke_map_file_new(), duke_map_file_free);
    QVERIFY2(duke_map_file_read_from_filename(exportedBox.get(), QFile::encodeName(boxPath).constData()),
             "Read box export");
    QVERIFY2(exportedBox->numwalls == 12 && exportedBox->sectors[0]->wallnum == 8,
             "Export surrounding room with inner loop");
    for (int w = 8; w < 12; ++w) {
        const auto &wall = *exportedBox->walls[w];
        QVERIFY2(wall.nextsector == 0 && wall.nextwall >= 4 && wall.nextwall < 8
                     && exportedBox->walls[wall.nextwall]->nextwall == w,
                 "Box has reciprocal portals visible from surrounding room");
    }
    MapDocument reopenedBox;
    QVERIFY2(reopenedBox.openMap(boxPath, error), qPrintable(error));
    QVERIFY2(reopenedBox.sectors()[1].floorz == -2048 && reopenedBox.sectors()[1].floorTexture == 899,
             "Raised box height and texture survive reopening");
    QVERIFY2(saveBuildMap(reopenedBox, directory.filePath("box-copy.map"), error), qPrintable(error));
    QVERIFY2(read(boxPath) == read(directory.filePath("box-copy.map")), "Box portals survive round trip");
}

void MapSaveTest::testSubdivideImportedBox()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    auto reopenedBox = reopenRaisedBox(directory);
    MapDocument subdivided = reopenedBox;
    subdivided.setSectorCeilingZ(1, -6144);
    QVERIFY2(subdivided.addPolyline({{-256, 0}, {256, 0}}, false), "Subdivide imported raised box");
    QVERIFY2(subdivided.addPolyline({{0, -256}, {0, 0}}, false), "Subdivide raised box a second time");
    QCOMPARE(subdivided.sectors().size(), 4);
    const QString subdividedPath = directory.filePath("subdivided-box.map");
    QVERIFY2(saveBuildMap(subdivided, subdividedPath, error), qPrintable(error));
    MapDocument loaded;
    QVERIFY2(loaded.openMap(subdividedPath, error), qPrintable(error));
    QVERIFY2(loaded.sectors().size() == 4 && loaded.sectors()[0].floorz == 0 && loaded.sectors()[0].ceilingz == -8192,
             "Subdivision preserves enclosing room after reload");
    for (std::size_t s = 1; s < loaded.sectors().size(); ++s) {
        QVERIFY2(loaded.sectors()[s].floorz == -2048 && loaded.sectors()[s].ceilingz == -6144
                     && loaded.sectors()[s].floorTexture == 899,
                 "All subdivided inner sectors retain heights and texture after save/reload");
    }
}

void MapSaveTest::testSplitImportedPortal()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    auto reopenedBox = reopenRaisedBox(directory);
    MapDocument splitBox = reopenedBox;
    const auto id = splitBox.sectors()[1].walls.front();
    const auto &wall = splitBox.walls()[id];
    const QPointF midpoint = (splitBox.vertices()[wall.start].position + splitBox.vertices()[wall.end].position) / 2.0;
    QVERIFY2(splitBox.splitWall(id, midpoint).has_value(), "Split imported shared wall");
    const QString splitPath = directory.filePath("split-box.map");
    QVERIFY2(saveBuildMap(splitBox, splitPath, error), qPrintable(error));
    MapDocument loadedSplit;
    QVERIFY2(loadedSplit.openMap(splitPath, error), qPrintable(error));
    QVERIFY2(loadedSplit.sectors()[0].walls.size() == 9 && loadedSplit.sectors()[1].walls.size() == 5,
             "Split portal is retained on both sides after export/import");
    QVERIFY2(saveBuildMap(loadedSplit, directory.filePath("split-copy.map"), error), qPrintable(error));
    QVERIFY2(read(splitPath) == read(directory.filePath("split-copy.map")), "Split map round trip preserves bytes");
}

void MapSaveTest::testDeleteImportedBoxWall()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    auto reopenedBox = reopenRaisedBox(directory);
    QVERIFY2(reopenedBox.supportsTopologyEditing(), "Reopened connected box supports line editing");
    const auto boxWall = reopenedBox.sectors()[1].walls.front();
    reopenedBox.removeWalls({boxWall});
    QVERIFY2(reopenedBox.walls().size() == 7 && reopenedBox.sectors()[1].walls.size() == 3,
             "Delete a box edge after reopening");
    QVERIFY2(reopenedBox.sectors()[1].floorz == -2048 && reopenedBox.sectors()[1].floorTexture == 899,
             "Deletion preserves raised box properties");
    QVERIFY2(saveBuildMap(reopenedBox, directory.filePath("box-deleted.map"), error), qPrintable(error));
    QVERIFY2(reopenedBox.openMap(directory.filePath("box-deleted.map"), error), qPrintable(error));
    QVERIFY2(reopenedBox.supportsTopologyEditing(), "Edited box remains editable after another reload");
}

void MapSaveTest::testSplitLegacySector()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    auto legacy = createLegacyOverlap(directory);
    auto editable = legacy;
    editable.setSectorCeilingZ(1, -16384);
    editable.setSectorFloorZ(1, -12288);
    const auto before = editable;
    QVERIFY2(editable.addPolyline({{-256, 0}, {256, 0}}, false, &error, std::set<MapDocument::SectorId>{1}),
             qPrintable(error));
    QVERIFY2(editable.sectors().size() == 3 && editable.sectors()[0] == before.sectors()[0],
             "Split overlapping upper sector without touching lower sector");
    for (auto w : before.sectors()[0].walls) {
        QVERIFY2(editable.walls()[w] == before.walls()[w], "Lower walls survive upper edit");
    }
    const auto editedPath = directory.filePath("edited-overlap.map");
    QVERIFY2(saveBuildMap(editable, editedPath, error), qPrintable(error));
    MapDocument reopened;
    QVERIFY2(reopened.openMap(editedPath, error), qPrintable(error));
    QCOMPARE(reopened.sectors().size(), 3);
    const auto saved = read(editedPath);
    QVERIFY2(saveBuildMap(reopened, editedPath, error) && read(editedPath) == saved,
             "Edited overlapping topology roundtrips exactly");
}

void MapSaveTest::testScopedEditsAroundStackedRooms()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    auto legacy = createLegacyOverlap(directory);
    MapDocument scoped = legacy;
    scoped.setSectorCeilingZ(1, -16384);
    scoped.setSectorFloorZ(1, -12288);
    const auto spriteId = scoped.addSprite({0, 0});
    auto sprite = scoped.sprites()[spriteId];
    sprite.sectorId = 1;
    sprite.z = -14000;
    sprite.texture = 1;
    scoped.setSprite(spriteId, sprite);
    const auto protectedMap = scoped;
    const auto checkProtected = [&]() {
        for (std::size_t s = 0; s < protectedMap.sectors().size(); ++s) {
            QVERIFY2(scoped.sectors()[s] == protectedMap.sectors()[s], "Stacked sector is unchanged");
        }
        for (std::size_t w = 0; w < protectedMap.walls().size(); ++w) {
            QVERIFY2(scoped.walls()[w] == protectedMap.walls()[w], "Stacked wall and portals are unchanged");
        }
        for (std::size_t v = 0; v < protectedMap.vertices().size(); ++v) {
            QVERIFY2(scoped.vertices()[v] == protectedMap.vertices()[v], "Stacked vertex is unchanged");
        }
        QVERIFY2(scoped.sprites()[spriteId] == protectedMap.sprites()[spriteId],
                 "Stacked sprite membership is unchanged");
        QVERIFY2(scoped.playerStart() == protectedMap.playerStart(), "Unrelated player membership is unchanged");
    };
    QVERIFY2(scoped.addPolyline({{2048, 0}, {4096, 0}, {4096, 2048}, {2048, 2048}}, true, &error), qPrintable(error));
    checkProtected();
    const auto scopedPath = directory.filePath("stacked-scoped.map");
    QVERIFY2(saveBuildMap(scoped, scopedPath, error), qPrintable(error));
    QVERIFY2(scoped.openMap(scopedPath, error), qPrintable(error));
    checkProtected();
    // With no filter, attachments inside existing walls still insert vertices
    // automatically, even when unrelated stacked rooms make the map complex.
    QVERIFY2(scoped.addPolyline({{4096, 256}, {4608, 256}, {4608, 768}, {4096, 768}}, false, &error),
             qPrintable(error));
    QVERIFY2(scoped.sectors().size() == 4 && scoped.sectors()[2].walls.size() == 6,
             "Unfiltered attachment splits the existing wall at both endpoints");
    bool attachedPortal = false;
    for (const auto &wall : scoped.walls()) {
        attachedPortal = attachedPortal
                         || (wall.forwardSector && wall.reverseSector
                             && ((*wall.forwardSector == 2 && *wall.reverseSector == 3)
                                 || (*wall.forwardSector == 3 && *wall.reverseSector == 2)));
    }
    QVERIFY2(attachedPortal, "Unfiltered mid-wall attachment creates a portal");
    checkProtected();
    QVERIFY2(scoped.openMap(scopedPath, error), qPrintable(error));
    QVERIFY2(scoped.addPolyline({{3000, -512}, {3500, -512}, {3500, 512}, {3000, 512}}, true, &error),
             qPrintable(error));
    QVERIFY2(scoped.sectors().size() > 3, "Unfiltered wall crossings insert intersection vertices");
    checkProtected();
    QVERIFY2(scoped.openMap(scopedPath, error), qPrintable(error));
    // Extend an ordinary room after reloading a map containing stacked rooms.
    scoped.setSectorFloorZ(2, 1024);
    scoped.setSectorCeilingZ(2, -12288);
    scoped.setSectorFloorTexture(2, 234);
    scoped.setSectorCeilingTexture(2, 567);
    QVERIFY2(scoped.addPolyline({{4096, 0}, {6144, 0}, {6144, 2048}, {4096, 2048}}, true, &error), qPrintable(error));
    QVERIFY2(scoped.sectors()[3].floorz == 1024 && scoped.sectors()[3].ceilingz == -12288,
             "Scoped attached room inherits floor and ceiling heights");
    QVERIFY2(scoped.sectors()[3].floorTexture == 234 && scoped.sectors()[3].ceilingTexture == 567,
             "Scoped attached room inherits floor and ceiling textures");
    checkProtected();
    QCOMPARE(scoped.sectors().size(), 4);
    bool portal = false;
    for (const auto &wall : scoped.walls()) {
        if (wall.forwardSector && wall.reverseSector) {
            portal = portal
                     || ((*wall.forwardSector == 2 && *wall.reverseSector == 3)
                         || (*wall.forwardSector == 3 && *wall.reverseSector == 2));
        }
    }
    QVERIFY2(portal, "Extension has a reciprocal portal to the ordinary room");
    const auto neighbor = scoped.sectors()[3];
    const auto neighborWalls = scoped.walls();
    QVERIFY2(scoped.addPolyline({{2304, 256}, {2816, 256}, {2816, 768}, {2304, 768}}, true, &error), qPrintable(error));
    checkProtected();
    QVERIFY2(scoped.sectors()[3] == neighbor, "An untouched portal neighbor keeps its sector record");
    for (const auto w : neighbor.walls) {
        QVERIFY2(scoped.walls()[w] == neighborWalls[w], "External portal sides remain unchanged");
    }
    // A second inner room must preserve the first inner room, whose walls
    // are present in the local outer boundary but whose interior is excluded.
    const auto inner = scoped.sectors()[4];
    QVERIFY2(scoped.addPolyline({{3072, 256}, {3584, 256}, {3584, 768}, {3072, 768}}, true, &error), qPrintable(error));
    QVERIFY2(scoped.sectors()[4] == inner, "Excluded inner sector and its portal loop are preserved");
    QCOMPARE(scoped.sectors()[2].loopStarts.size(), 3);
    // Reload the base fixture so the diagonal split below tests an
    // ordinary single-loop room.
    QVERIFY2(scoped.openMap(scopedPath, error), qPrintable(error));
    QVERIFY2(scoped.addPolyline({{4096, 0}, {6144, 0}, {6144, 2048}, {4096, 2048}}, true, &error), qPrintable(error));
    scoped.setSectorFloorTexture(2, 123);
    scoped.setSectorFloorZ(2, 2048);
    const auto normalSpriteId = scoped.addSprite({2304, 1792});
    auto normalSprite = scoped.sprites()[normalSpriteId];
    normalSprite.texture = 1;
    normalSprite.sectorId = 2;
    scoped.setSprite(normalSpriteId, normalSprite);
    // The shared edge brings the adjacent room into scope as well.
    QVERIFY2(scoped.addPolyline({{2048, 0}, {4096, 2048}}, false, &error), qPrintable(error));
    checkProtected();
    QCOMPARE(scoped.sectors().size(), 5);
    QVERIFY2(scoped.sprites()[normalSpriteId].sectorId.has_value(), "Split remaps sprite membership");
    QCOMPARE(scoped.sectors()[*scoped.sprites()[normalSpriteId].sectorId].floorTexture, 123);
    int splitChildren = 0;
    for (const auto &sector : scoped.sectors()) {
        if (sector.floorTexture == 123 && sector.floorz == 2048) {
            ++splitChildren;
        }
    }
    QCOMPARE(splitChildren, 2);
    const auto beforeRejected = scoped;
    for (const auto &drawing : std::vector<std::vector<QPointF>>{
             {{-900, -900}, {900, -900}, {900, 900}, {-900, 900}},         // inside overlapping outer room
             {{-2048, -2048}, {1536, -2048}, {1536, 1536}, {-2048, 1536}}, // encloses stacked rooms
             {{-256, -256}, {-512, -256}, {-512, -512}, {-256, -512}},     // touches stacked boundary
             {{-1024, 0}, {-1536, 0}, {-1536, 512}, {-1024, 512}},         // mid-wall attachment to overlapping room
             {{8000, 0}, {9000, 1024}, {8000, 1024}, {9000, 0}}}) {        // self intersection
        QVERIFY2(!scoped.addPolyline(drawing, true, &error) && !error.isEmpty(),
                 "Unsafe drawing returns an explanation");
        QVERIFY2(scoped == beforeRejected, "Rejected drawing is transactional");
    }
    QVERIFY2(saveBuildMap(scoped, scopedPath, error), qPrintable(error));
    QVERIFY2(scoped.openMap(scopedPath, error), qPrintable(error));
    checkProtected();
    const auto copyPath = directory.filePath("stacked-scoped-copy.map");
    QVERIFY2(saveBuildMap(scoped, copyPath, error), qPrintable(error));
    QVERIFY2(read(scopedPath) == read(copyPath), "Scoped edits survive another byte-stable round trip");
    QVERIFY2(scoped.addPolyline({{8192, 0}, {9216, 0}, {9216, 1024}, {8192, 1024}}, true, &error), qPrintable(error));
    checkProtected();
}

void MapSaveTest::testIndependentCoincidentVertices()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    auto legacy = createLegacyOverlap(directory);
    const auto scopedPath = directory.filePath("stacked-scoped.map");
    // Independent vertices at identical XY coordinates elsewhere must not
    // be welded by local drawing, including across a save/load cycle.
    auto coincident = legacy;
    std::vector<std::pair<MapDocument::VertexId, QPointF>> positions;
    for (std::size_t i = 0; i < 4; ++i) {
        positions.push_back(
            {coincident.sectors()[1].vertices[i], coincident.vertices()[coincident.sectors()[0].vertices[i]].position});
    }
    coincident.setVertexPositions(positions);
    QVERIFY2(saveBuildMap(coincident, scopedPath, error), qPrintable(error));
    QVERIFY2(coincident.openMap(scopedPath, error), qPrintable(error));
    const auto coincidentBefore = coincident;
    QVERIFY2(coincident.addPolyline({{2048, 0}, {4096, 0}, {4096, 2048}, {2048, 2048}}, true, &error),
             qPrintable(error));
    for (std::size_t s = 0; s < 2; ++s) {
        QVERIFY2(coincident.sectors()[s] == coincidentBefore.sectors()[s], "Coincident sectors remain independent");
    }
    for (std::size_t w = 0; w < coincidentBefore.walls().size(); ++w) {
        QVERIFY2(coincident.walls()[w] == coincidentBefore.walls()[w], "Coincident walls remain independent");
    }
}

void MapSaveTest::testDeleteLegacyWall()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    auto legacy = createLegacyOverlap(directory);
    legacy.removeWalls({legacy.sectors()[1].walls.front()});
    QVERIFY2(legacy.sectors().size() == 2 && legacy.sectors()[1].walls.size() == 3,
             "Delete a line from a disconnected legacy box");
    QVERIFY2(legacy.sectors()[0].walls.size() == 4 && legacy.sectors()[1].floorz == -2048,
             "Local deletion preserves independent outer room and box height");
    QVERIFY2(saveBuildMap(legacy, directory.filePath("legacy-deleted.map"), error), qPrintable(error));
}

void MapSaveTest::testExportVersionSevenFields()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    const QString path = directory.filePath("roundtrip.map");
    QString error;
    const auto document = roomWithProperties();
    QVERIFY2(saveBuildMap(document, path, error), qPrintable(error));
    const QByteArray bytes = read(path);
    QCOMPARE(bytes.size(), 26 + 2 * 40 + 8 * 32 + 44);
    QCOMPARE(bytes.left(4), QByteArray::fromHex("07000000"));
    std::unique_ptr<DukeMapFile, decltype(&duke_map_file_free)> map(duke_map_file_new(), duke_map_file_free);
    QVERIFY(map != nullptr);
    const auto nativePath = QFile::encodeName(path);
    QVERIFY(duke_map_file_read_from_filename(map.get(), nativePath.constData()));
    QVERIFY(duke_map_file_validate(map.get()));

    // Player start coordinates, angle and sector
    QCOMPARE(map->posx, 32);
    QCOMPARE(map->posy, -65);
    QCOMPARE(map->posz, -4096);
    QCOMPARE(map->ang, 512);
    QCOMPARE(map->cursectnum, 0);
    QCOMPARE(map->numsectors, 2);
    QCOMPARE(map->numwalls, 8);
    QCOMPARE(map->numsprites, 1);
    const auto &s = *map->sectors[0];

    // Preserve first wall and sector ordering
    QCOMPARE(s.wallptr, 0);
    QCOMPARE(s.wallnum, 4);
    QCOMPARE(map->walls[0]->x, 1024);
    QCOMPARE(map->walls[0]->y, -1024);

    // Sector properties roundtrip
    QCOMPARE(s.floorpicnum, 80);
    QCOMPARE(s.ceilingpicnum, 81);
    QCOMPARE(s.floorstat, 66);
    QCOMPARE(s.ceilingstat, 64);
    QCOMPARE(s.floorheinum, 16);
    QCOMPARE(s.ceilingheinum, -17);
    QCOMPARE(s.floorshade, -128);
    QCOMPARE(s.ceilingshade, 127);
    QCOMPARE(s.floorpal, 12);
    QCOMPARE(s.ceilingpal, 13);
    QCOMPARE(s.floorxpanning, 255);
    QCOMPARE(s.floorypanning, 23);
    QCOMPARE(s.ceilingxpanning, 24);
    QCOMPARE(s.ceilingypanning, 25);
    QCOMPARE(s.visibility, 192);
    QCOMPARE(s.lotag, -1);
    QCOMPARE(s.hitag, -32768);
    QCOMPARE(s.extra, 9);
    QCOMPARE(s.filler, 0);
    const auto &w = *map->walls[0];

    // Reciprocal portal with independent side textures
    QVERIFY(w.nextwall >= 4 && w.nextwall < map->numwalls);
    QCOMPARE(w.nextsector, 1);
    QCOMPARE(map->walls[w.nextwall]->nextwall, 0);
    QCOMPARE(map->walls[w.nextwall]->nextsector, 0);
    QCOMPARE(w.picnum, 123);
    QCOMPARE(map->walls[w.nextwall]->picnum, 321);

    // Wall properties roundtrip
    QCOMPARE(w.overpicnum, 124);
    QCOMPARE(static_cast<uint16_t>(w.cstat), 32769);
    QCOMPARE(w.shade, -32);
    QCOMPARE(w.pal, 255);
    QCOMPARE(w.xrepeat, 11);
    QCOMPARE(w.yrepeat, 12);
    QCOMPARE(w.xpanning, 13);
    QCOMPARE(w.ypanning, 14);
    QCOMPARE(w.lotag, -1);
    QCOMPARE(w.hitag, 234);
    QCOMPARE(w.extra, 56);
    const auto &p = *map->sprites[0];

    // Sprite properties roundtrip
    QCOMPARE(p.x, 2000);
    QCOMPARE(p.y, 100);
    QCOMPARE(p.z, -512);
    QCOMPARE(p.sectnum, 1);
    QCOMPARE(p.ang, 1536);
    QCOMPARE(p.picnum, 1405);
    QCOMPARE(static_cast<uint16_t>(p.cstat), 32784);
    QCOMPARE(p.shade, -127);
    QCOMPARE(p.pal, 15);
    QCOMPARE(p.clipdist, 17);
    QCOMPARE(p.xrepeat, 18);
    QCOMPARE(p.yrepeat, 19);
    QCOMPARE(p.xoffset, -128);
    QCOMPARE(p.yoffset, 127);
    QCOMPARE(p.statnum, 3);
    QCOMPARE(p.owner, -1);
    QCOMPARE(p.xvel, -20);
    QCOMPARE(p.yvel, 21);
    QCOMPARE(p.zvel, -22);
    QCOMPARE(p.lotag, -32768);
    QCOMPARE(p.hitag, 32767);
    QCOMPARE(p.extra, -123);
    QCOMPARE(p.filler, 0);
}

void MapSaveTest::testMissingOverlay()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    MapDocument withoutOverlay = room();
    auto plainSide = withoutOverlay.walls()[0].forwardSide;
    plainSide.overlayTexture = -1;
    plainSide.cstat &= ~16;
    withoutOverlay.setWallSide(0, false, plainSide);
    const QString noOverlayPath = directory.filePath("no-overlay.map");
    QVERIFY2(saveBuildMap(withoutOverlay, noOverlayPath, error), qPrintable(error));
    MapDocument reloadedWithoutOverlay;
    QVERIFY2(reloadedWithoutOverlay.openMap(noOverlayPath, error), qPrintable(error));
    QVERIFY2(reloadedWithoutOverlay.walls()[0].forwardSide.overlayTexture == -1
                 && !(reloadedWithoutOverlay.walls()[0].forwardSide.cstat & 16),
             "No masked texture survives save and reload");
}

void MapSaveTest::testSaveFailuresPreserveDestination_data()
{
    QTest::addColumn<MapDocument>("invalid");
    QTest::addColumn<QString>("diagnostic");
    QTest::newRow("empty") << MapDocument{} << QString("no closed sectors");

    auto invalid = room();
    invalid.setPlayerStartPosition({5000, 5000});
    QTest::newRow("player outside room") << invalid << QString("Player start");
    invalid = room();
    invalid.setPlayerStartZ(100);
    QTest::newRow("player below floor") << invalid << QString("Starting Z");
    invalid = room();
    invalid.addSprite({0, 0});
    QTest::newRow("missing sprite texture") << invalid << QString("texture");
    invalid.setSpriteTexture(0, 1405);
    invalid.setSpritePositions({{0, {5000, 5000}}});
    QTest::newRow("sprite outside room") << invalid << QString("Sprite 0");
    invalid = room();
    invalid.setSectorCeilingZ(0, 100);
    QTest::newRow("inverted room") << invalid << QString("ceiling");
    invalid = room();
    invalid.setPlayerStartZ(std::numeric_limits<double>::infinity());
    QTest::newRow("nonfinite player height") << invalid << QString("Player start Z");
    invalid = room();
    invalid.setSectorFloorTexture(0, 6144);
    QTest::newRow("invalid floor texture") << invalid << QString("texture");
    invalid = room();
    invalid.setVertexPositions({{1, {-1023.8, -1024}}});
    QTest::newRow("zero length after rounding") << invalid << QString("zero length");
    invalid = room();
    for (int i = 0; i <= MAPV8_MAXSPRITES; ++i) {
        invalid.addSprite({0, 0});
    }
    QTest::newRow("too many sprites") << invalid << QString("16384 sprites");
}

void MapSaveTest::testSaveFailuresPreserveDestination()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    const QString path = directory.filePath("roundtrip.map");
    QString error;
    const auto document = roomWithProperties();
    QVERIFY2(saveBuildMap(document, path, error), qPrintable(error));
    const QByteArray bytes = read(path);

    QFETCH(MapDocument, invalid);
    QFETCH(QString, diagnostic);
    QVERIFY(!saveBuildMap(invalid, path, error));
    QVERIFY2(error.contains(diagnostic, Qt::CaseInsensitive),
             qPrintable("Expected diagnostic " + diagnostic + ", got: " + error));
    QCOMPARE(read(path), bytes);
}

void MapSaveTest::testRetryAfterIoFailure()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    const QString path = directory.filePath("roundtrip.map");
    QString error;
    const auto document = roomWithProperties();
    QVERIFY2(saveBuildMap(document, path, error), qPrintable(error));
    const QByteArray bytes = read(path);
    QVERIFY2(!saveBuildMap(document, directory.filePath("missing/map.map"), error) && !error.isEmpty(),
             "Report I/O failure");
    QVERIFY2(saveBuildMap(document, path, error) && error.isEmpty() && read(path) == bytes,
             "Repeated saves are deterministic");
}

void MapSaveTest::testReverseWindingAndWrapAngle()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    std::unique_ptr<DukeMapFile, decltype(&duke_map_file_free)> map(duke_map_file_new(), duke_map_file_free);
    QVERIFY2(map != nullptr, "Allocate reader");
    MapDocument reversed;
    QVERIFY2(reversed.addPolyline({{-1024, -1024}, {-1024, 1024}, {1024, 1024}, {1024, -1024}}, true),
             "Draw a room in the opposite direction");
    reversed.setPlayerStartAngle(360);
    const QString reversedPath = directory.filePath("reverse.map");
    QVERIFY2(saveBuildMap(reversed, reversedPath, error), qPrintable(error));
    QVERIFY2(read(reversedPath).size() == 26 + 40 + 4 * 32, "Player start must not create an ordinary sprite");
    QVERIFY2(duke_map_file_read_from_filename(map.get(), QFile::encodeName(reversedPath).constData()),
             "Read reversed room");
    QVERIFY2(duke_map_file_validate(map.get()) && map->ang == 0 && map->numsprites == 0,
             "Opposite drawing direction produces valid winding and 360 degrees wraps to zero");
}

void MapSaveTest::testOpenAndRejectMalformedMaps()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    const QString path = directory.filePath("roundtrip.map");
    QString error;
    const auto document = roomWithProperties();
    QVERIFY2(saveBuildMap(document, path, error), qPrintable(error));
    const QByteArray bytes = read(path);
    MapDocument opened;
    QVERIFY2(opened.openMap(path, error), qPrintable(error));
    QVERIFY2(opened.sectors().size() == 2 && opened.walls().size() == 7 && opened.vertices().size() == 6,
             "Import must weld portal endpoints and combine both wall sides");
    QVERIFY2(opened.playerStart().sectorId == 0 && opened.sprites()[0].sectorId == 1,
             "Import preserves explicit sector membership");
    const QString copiedPath = directory.filePath("opened.map");
    QVERIFY2(saveBuildMap(opened, copiedPath, error), qPrintable(error));
    QCOMPARE(read(copiedPath), bytes);
    const QString brokenPath = directory.filePath("broken.map");
    QFile broken(brokenPath);
    QVERIFY2(broken.open(QIODevice::WriteOnly) && broken.write(bytes.left(25)) == 25, "Create truncated fixture");
    broken.close();
    QVERIFY2(!opened.openMap(brokenPath, error) && !error.isEmpty(), "Reject truncated map");
    QVERIFY2(saveBuildMap(opened, copiedPath, error) && read(copiedPath) == bytes,
             "Failed open leaves the current document intact");
    QVERIFY2(!opened.openMap(directory.filePath("missing.map"), error), "Report missing map");
    const auto rejectModifiedMap = [&](QByteArray modified, const QString &message) {
        QVERIFY2(broken.open(QIODevice::WriteOnly | QIODevice::Truncate) && broken.write(modified) == modified.size(),
                 "Write invalid fixture");
        broken.close();
        QVERIFY2(!opened.openMap(brokenPath, error) && !error.isEmpty(), qPrintable(message));
        QVERIFY2(saveBuildMap(opened, copiedPath, error) && read(copiedPath) == bytes,
                 "Invalid map must not replace the current document");
    };
    auto modified = bytes;
    modified[0] = 6;
    rejectModifiedMap(modified, "Reject unsupported map version");
    // The v7 header is 22 bytes, followed by 40-byte sectors and a wall count.
    const int firstWall = 22 + 40 * 2 + 2;
    modified = bytes;
    modified[firstWall + 8] = char(0xff);
    modified[firstWall + 9] = char(0x7f);
    rejectModifiedMap(modified, "Reject out-of-range next-point link");
    modified = bytes;
    modified[firstWall + 10] = 0;
    modified[firstWall + 11] = 0;
    rejectModifiedMap(modified, "Reject inconsistent portal reference");
}

void MapSaveTest::testImportedHole()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    MapDocument opened;
    const QString copiedPath = directory.filePath("opened.map");
    // A sector with an inner loop must remain a single sector with a hole.
    DukeMapSector ring{};
    ring.wallnum = 8;
    ring.ceilingz = -8192;
    ring.extra = -1;
    ring.filler = 17;
    std::vector<DukeMapWall> ringWalls(8);
    const QPoint points[] = {{-1024, -1024}, {1024, -1024}, {1024, 1024}, {-1024, 1024},
                             {-256, -256},   {-256, 256},   {256, 256},   {256, -256}};
    std::vector<DukeMapWall *> ringPointers;
    for (int i = 0; i < 8; ++i) {
        auto &wall = ringWalls[i];
        wall.x = points[i].x();
        wall.y = points[i].y();
        wall.point2 = i < 4 ? (i + 1) % 4 : 4 + (i - 3) % 4;
        wall.nextwall = wall.nextsector = wall.extra = -1;
        wall.xrepeat = wall.yrepeat = 8;
        ringPointers.push_back(&wall);
    }
    DukeMapSector *ringPointer = &ring;
    DukeMapFile ringMap{};
    ringMap.mapversion = 7;
    ringMap.numsectors = 1;
    ringMap.numwalls = 8;
    ringMap.sectors = &ringPointer;
    ringMap.walls = ringPointers.data();
    ringMap.posx = 512;
    ringMap.posz = -4096;
    const QString ringPath = directory.filePath("ring.map");
    QVERIFY2(duke_map_file_validate(&ringMap), "Valid ring fixture");
    QVERIFY2(duke_map_file_write_to_filename(&ringMap, QFile::encodeName(ringPath).constData()), "Write ring fixture");
    QVERIFY2(opened.openMap(ringPath, error), qPrintable(error));
    QVERIFY2(opened.sectors().size() == 1 && opened.sectors()[0].loopStarts == std::vector<std::size_t>({0, 4}),
             "Keep outer and inner loops");
    QVERIFY2(opened.supportsTopologyEditing(), "Imported void loops remain editable");
    QVERIFY2(saveBuildMap(opened, copiedPath, error) && read(copiedPath) == read(ringPath),
             "Hole and reserved bytes survive open/save unchanged");
    opened.setVertexPositions({{0, {-1100, -1024}}});
    opened.setSectorFloorTexture(0, 80);
    QVERIFY2(opened.sectors()[0].loopStarts.size() == 2 && saveBuildMap(opened, copiedPath, error),
             "Vertex and property edits preserve imported holes");

    QVERIFY2(opened.addPolyline({{1024, -1024}, {2048, -1024}, {2048, 1024}, {1024, 1024}}, true),
             "Draw neighbor after loading a map with a void");
    QVERIFY2(opened.sectors().size() == 2 && opened.sectors()[0].loopStarts.size() == 2,
             "Imported void remains a hole after drawing");
    QVERIFY2(saveBuildMap(opened, copiedPath, error), qPrintable(error));
    MapDocument reopenedHole;
    QVERIFY2(reopenedHole.openMap(copiedPath, error), qPrintable(error));
    QVERIFY2(reopenedHole.supportsTopologyEditing() && reopenedHole.sectors().size() == 2
                 && reopenedHole.sectors()[0].loopStarts.size() == 2,
             "Edited void survives save and reload and remains editable");
    QVERIFY2(reopenedHole.addPolyline({{3000, 0}, {4000, 0}, {4000, 1000}, {3000, 1000}}, true),
             "Continue drawing after another reload");
    QVERIFY2(saveBuildMap(reopenedHole, copiedPath, error), qPrintable(error));
}

void MapSaveTest::testCheckMapDiagnostics()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    auto checked = room();
    const auto before = checked;
    auto result = checkMap(checked);
    QVERIFY2(result.valid && checked == before, "Check Map accepts valid document without mutation");
    checked.setPlayerStartZ(1000);
    result = checkMap(checked);
    QVERIFY2(!result.valid && result.target == MapCheckResult::Target::PlayerStart,
             "Check Map locates player Z error from libduke");
    checked = before;
    checked.setSectorFloorZ(0, -16384);
    result = checkMap(checked);
    QVERIFY2(!result.valid && result.target == MapCheckResult::Target::Sector && result.id == 0,
             "Check Map locates inverted sector");
    checked = before;
    const auto sprite = checked.addSprite({0, 0});
    result = checkMap(checked);
    QVERIFY2(!result.valid && result.target == MapCheckResult::Target::Sprite && result.id == sprite,
             "Check Map locates untextured sprite");
    QString saveError;
    QVERIFY2(!saveBuildMap(checked, directory.filePath("check-invalid.map"), saveError) && saveError == result.message,
             "Check Map and save report the same error");
    checked = before;
    QVERIFY2(checked.addPolyline({{1024, -1024}, {2048, -1024}, {2048, 1024}, {1024, 1024}}, true),
             "Check Map adjacent fixture");
    std::size_t shared = 0;
    while (shared < checked.walls().size() && !checked.walls()[shared].isTwoSided()) {
        ++shared;
    }
    QVERIFY2(shared < checked.walls().size(), "Shared line exists");
    auto side = checked.walls()[shared].reverseSide;
    side.texture = -1;
    checked.setWallSide(shared, true, side);
    result = checkMap(checked);
    QVERIFY2(!result.valid && result.target == MapCheckResult::Target::Wall && result.id == shared && result.reversed,
             "Check Map identifies correct portal side");
    checked.setWallSide(shared, true, before.walls()[shared].reverseSide);
    const auto wall = checked.walls()[shared];
    checked.setVertexPositions({{wall.end, checked.vertices()[wall.start].position}});
    result = checkMap(checked);
    QVERIFY2(!result.valid, "Check Map rejects collapsed geometry");
    checked = before;
    auto rotated = checked.sectors()[0];
    std::rotate(rotated.walls.begin(), rotated.walls.begin() + 2, rotated.walls.end());
    std::rotate(rotated.vertices.begin(), rotated.vertices.begin() + 2, rotated.vertices.end());
    checked.setSector(0, rotated);
    checked.setVertexPositions({{1, checked.vertices()[0].position + QPointF(0.4, 0)}});
    result = checkMap(checked);
    QVERIFY2(
        !result.valid && result.target == MapCheckResult::Target::Wall && result.id == 0,
        qPrintable(
            QString(
                "Map library wall index is translated to editor line after first-wall rotation: %1 (target %2, id %3)")
                .arg(result.message)
                .arg(int(result.target))
                .arg(result.id)));
    result = checkMap(MapDocument{});
    QVERIFY2(!result.valid && result.target == MapCheckResult::Target::Map, "Empty map has map-wide diagnostic");
}

void MapSaveTest::testPreviewCrossingWalls()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    const auto source = room();
    const QString crossingPath = directory.filePath("crossing.map");
    QVERIFY2(withBuildMap(source, error,
                          [&](DukeMapFile &map, QString &) {
                              std::swap(map.walls[1]->x, map.walls[2]->x);
                              std::swap(map.walls[1]->y, map.walls[2]->y);
                              return duke_map_file_write_to_filename(&map, QFile::encodeName(crossingPath).constData());
                          }),
             qPrintable(error));
    MapDocument crossing;
    QVERIFY2(crossing.openMap(crossingPath, error), qPrintable(error));
    const auto before = crossing;
    QVERIFY2(!checkMap(crossing).valid, "Strict checks reject crossing walls");
    bool consumed = false;
    const auto consume = [&](DukeMapFile &map, QString &) {
        consumed = true;
        return duke_map_file_validate_references(&map);
    };
    QVERIFY2(withBuildMap(crossing, error, consume, BuildMapValidation::Preview) && consumed, qPrintable(error));
    QVERIFY2(crossing == before, "Preview conversion does not mutate geometry");
    QVERIFY2(!saveBuildMap(crossing, directory.filePath("invalid-export.map"), error),
             "Saving remains strict after preview conversion");
    auto badSector = crossing.sectors()[0];
    badSector.walls[0] = crossing.walls().size();
    crossing.setSector(0, badSector);
    consumed = false;
    QVERIFY2(!withBuildMap(crossing, error, consume, BuildMapValidation::Preview) && !consumed,
             "Preview rejects invalid references before calling the renderer");
}

void MapSaveTest::testPreviewCollinearWalls()
{
    QString error;
    MapDocument source;
    QVERIFY2(source.addPolyline({{0, 0}, {1024, 0}, {1536, 512}, {1024, 1024}, {0, 1024}}, true),
             "Create a sector for the legacy collinear-wall fixture");
    bool accepted = false;
    QVERIFY2(withBuildMap(
                 source, error,
                 [&](DukeMapFile &map, QString &) {
                     const int32_t x[] = {0, 1024, 800, 1024, 1024};
                     const int32_t y[] = {0, 0, 0, 0, 1024};
                     for (int wall = 0; wall < 5; ++wall) {
                         map.walls[wall]->x = x[wall];
                         map.walls[wall]->y = y[wall];
                     }
                     accepted = duke_map_file_validate_geometry(&map);
                     return true;
                 },
                 BuildMapValidation::Preview),
             qPrintable(error));
    QVERIFY2(accepted, "Geometry validation accepts Build-compatible collinear backtracking walls");
}

void MapSaveTest::testSmallMapsUseVersionSeven()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    // Version selection depends on exported counts, not the loaded header.
    const auto versionPath = directory.filePath("version.map");
    QVERIFY2(withBuildMap(room(), error,
                          [&](DukeMapFile &map, QString &) {
                              map.mapversion = 8;
                              return duke_map_file_write_to_filename(&map, QFile::encodeName(versionPath).constData());
                          }),
             qPrintable(error));
    MapDocument smallV8;
    QVERIFY2(smallV8.openMap(versionPath, error), qPrintable("Open small version-8 map: " + error));
    assertVersion(smallV8, 7, versionPath);
    QVERIFY2(withBuildMap(room(), error,
                          [&](DukeMapFile &map, QString &) {
                              map.mapversion = 9;
                              return duke_map_file_write_to_filename(&map, QFile::encodeName(versionPath).constData());
                          }),
             qPrintable(error));
    QVERIFY2(smallV8.openMap(versionPath, error), "Version 9 maps without TROR can be opened");
    assertVersion(smallV8, 7, versionPath);
}

void MapSaveTest::testSpriteVersionLimits()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    // Version selection depends on exported counts, not the loaded header.
    const auto versionPath = directory.filePath("version.map");
    auto sprites = room();
    for (int count = 1; count <= MAPV8_MAXSPRITES; ++count) {
        const auto id = sprites.addSprite({0, 0});
        sprites.setSpriteTexture(id, 1405);
        if (count == MAPV7_MAXSPRITES || count == MAPV7_MAXSPRITES + 1 || count == MAPV8_MAXSPRITES) {
            assertVersion(sprites, count <= MAPV7_MAXSPRITES ? 7 : 8, versionPath);
        }
    }
}

void MapSaveTest::testGeometryVersionLimits()
{
    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Temporary directory");
    QString error;
    // Version selection depends on exported counts, not the loaded header.
    const auto versionPath = directory.filePath("version.map");
    // Build disconnected rectangles directly to avoid thousands of editor
    // topology rebuilds. Collinear top-edge splits vary the wall-side count.
    const auto grid = [&](int sectorCount, int wallsPerSector, bool extraWall) {
        const int wallCount = sectorCount * wallsPerSector + int(extraWall);
        std::vector<DukeMapSector> sectors(sectorCount);
        std::vector<DukeMapWall> walls(wallCount);
        std::vector<DukeMapSector *> sectorPointers;
        std::vector<DukeMapWall *> wallPointers;
        for (auto &sector : sectors) {
            sectorPointers.push_back(&sector);
        }
        for (auto &wall : walls) {
            wallPointers.push_back(&wall);
        }
        int offset = 0;
        for (int s = 0; s < sectorCount; ++s) {
            const int count = wallsPerSector + int(extraWall && s == 0);
            auto &sector = sectors[s];
            sector.wallptr = offset;
            sector.wallnum = count;
            sector.ceilingz = -8192;
            sector.extra = -1;
            const int x = (s % 64) * 2048, y = (s / 64) * 2048;
            for (int j = 0; j < count; ++j) {
                auto &wall = walls[offset + j];
                wall.x = x + (j < count - 3 ? j * 1024 / (count - 3) : j == count - 1 ? 0 : 1024);
                wall.y = y + (j >= count - 2 ? 1024 : 0);
                wall.point2 = offset + (j + 1) % count;
                wall.nextwall = wall.nextsector = -1;
                wall.xrepeat = wall.yrepeat = 8;
                wall.extra = -1;
            }
            offset += count;
        }
        DukeMapFile map{};
        map.mapversion = 8;
        map.posx = map.posy = 512;
        map.posz = -4096;
        map.numsectors = sectorCount;
        map.numwalls = wallCount;
        map.sectors = sectorPointers.data();
        map.walls = wallPointers.data();
        QVERIFY2(duke_map_file_write_to_filename(&map, QFile::encodeName(versionPath).constData()),
                 qPrintable(QString("Write grid fixture: ") + map.last_error));
        MapDocument loaded;
        QVERIFY2(loaded.openMap(versionPath, error), qPrintable(error));
        return loaded;
    };
    assertVersion(grid(MAPV7_MAXSECTORS, 4, false), 7, versionPath);
    assertVersion(grid(MAPV7_MAXSECTORS + 1, 4, false), 8, versionPath);
    assertVersion(grid(MAPV7_MAXSECTORS, 8, false), 7, versionPath); // Exactly 8192 wall sides.
    assertVersion(grid(MAPV7_MAXSECTORS, 8, true), 8, versionPath);  // Walls alone require v8.
    auto maximum = grid(MAPV8_MAXSECTORS, 4, false);
    assertVersion(maximum, 8, versionPath); // Both v8 geometry limits.
    const auto maximumBytes = read(versionPath);
    QVERIFY2(maximum.splitWall(0, {512, 0}).has_value(), "Split at version-8 wall limit");
    QVERIFY2(!saveBuildMap(maximum, versionPath, error) && error.contains("16384 wall sides")
                 && read(versionPath) == maximumBytes,
             "Exceeding version-8 wall limit preserves destination");
}

void MapSaveTest::testImportMap_data()
{
    QTest::addColumn<QString>("filename");
    QTest::newRow("generated") << QString();
    for (const auto &file : mapFiles) {
        QTest::newRow(qPrintable(file)) << file;
    }
}

void MapSaveTest::testImportMap()
{
    QFETCH(QString, filename);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString error;
    if (filename.isEmpty()) {
        filename = directory.filePath("input.map");
        auto source = room();

        QVERIFY2(saveBuildMap(source, filename, error), qPrintable(error));
    }
    MapDocument imported;
    QVERIFY2(imported.openMap(filename, error), qPrintable(error));
    QVERIFY2(withBuildMap(
                 imported, error,
                 [](DukeMapFile &map, QString &) {
                     return duke_map_file_validate_references(&map);
                 },
                 BuildMapValidation::Preview),
             qPrintable(error));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    MapSaveTest tests;
    // Accept the original positional map fixtures before any Qt Test options or test names.
    auto arguments = app.arguments();
    while (arguments.size() > 1 && !arguments[1].startsWith('-')
           && (arguments[1].endsWith(".map", Qt::CaseInsensitive) || QFileInfo(arguments[1]).isFile())) {
        tests.mapFiles.append(arguments.takeAt(1));
    }
    return QTest::qExec(&tests, arguments);
}

#include "mapsave_test.moc"
