#include "mapdocument.h"
#include "mapsave.h"
#include "previewcamera.h"
#include "recovery.h"
#include <libduke/map.h>
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

#include <QFileInfo>

#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

static QByteArray read(const QString &name)
{
    QFile file(name);
    QVERIFY2(file.open(QIODevice::ReadOnly), "Read fixture");
    return file.readAll();
}

static MapDocument room()
{
    MapDocument d;
    QVERIFY2(d.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Create room");
    d.setPlayerStartPosition({512, 512});
    return d;
}

static void roundTrip(const MapDocument &d, const QString &path, int version)
{
    QString error;
    QVERIFY2(withBuildMap(d, error,
                          [&](DukeMapFile &m, QString &) {
                              QCOMPARE(m.mapversion, version);
                              QVERIFY2(duke_map_file_validate_tror(&m), m.last_error);
                              return true;
                          }),
             qPrintable(error));
    QVERIFY2(saveBuildMap(d, path, error), qPrintable(error));
    auto bytes = read(path);
    MapDocument loaded;
    QVERIFY2(loaded.openMap(path, error), qPrintable(error));
    QVERIFY2(loaded.validateTror(error), qPrintable(error));
    QVERIFY2(saveBuildMap(loaded, path, error), qPrintable(error));
    QCOMPARE(read(path), bytes);
}

class TrorTest : public QObject {
    Q_OBJECT

public:
    QStringList mapFiles;

private slots:
    void testTransformLinkedRooms();
    void testCopyLinkedRooms();
    void testPreviewInvertedRoom();
    void testTutorialLayers();
    void testEditAndReconnectLinkedRooms();
    void testExtendCeiling();
    void testSplitReversePortal();
    void testExtendRoomWithHole();
    void testImportMap_data();
    void testImportMap();
};

void TrorTest::testTransformLinkedRooms()
{
    QTemporaryDir dir;
    QVERIFY2(dir.isValid(), "Temporary directory");
    const auto path = dir.filePath("tror.map");
    QString error;
    auto transformed = room();
    QVERIFY2(transformed.extendTror(0, true, 8192, error) == 1, qPrintable(error));
    const auto original = transformed;
    MapDocument::TransformSelection targets;
    targets.sectors = {0, 1};
    QVERIFY2(transformed.transformSelection(targets, {512, 512}, 90, false, error), qPrintable(error));
    QVERIFY2(transformed.validateTror(error), qPrintable(error));
    QVERIFY2(transformed.transformSelection(targets, {512, 512}, 0, true, error), qPrintable(error));
    roundTrip(transformed, path, 9);
    QVERIFY2(transformed.transformSelection(targets, {512, 512}, 0, true, error), qPrintable(error));
    QVERIFY2(transformed.transformSelection(targets, {512, 512}, -90, false, error), qPrintable(error));
    QVERIFY2(transformed == original, "TROR transforms restore explicit side links");
    targets.sectors = {0};
    QVERIFY2(!transformed.transformSelection(targets, {}, 45, false, error) && transformed == original,
             "Incomplete TROR transform rejects atomically");
}

void TrorTest::testCopyLinkedRooms()
{
    QTemporaryDir dir;
    QVERIFY2(dir.isValid(), "Temporary directory");
    const auto path = dir.filePath("tror.map");
    QString error;
    auto original = room();
    QVERIFY2(original.extendTror(0, true, 8192, error) == 1, qPrintable(error));
    MapDocument fragment;
    QVERIFY2(original.copySectors({0, 1}, fragment, error), qPrintable(error));
    QVERIFY2(fragment.validateTror(error), qPrintable(error));
    auto connectedMode = original;
    QVERIFY2(connectedMode.pasteSectors(fragment, {4096, 0}, error, true), qPrintable(error));
    QVERIFY2(connectedMode.sectors()[0] == original.sectors()[0] && connectedMode.sectors()[1] == original.sectors()[1],
             "Connect paste away from boundaries preserves existing TROR sector identities");
    roundTrip(connectedMode, path, 9);
    QVERIFY2(original.pasteSectors(fragment, {4096, 0}, error), qPrintable(error));
    QVERIFY2(original.sectors()[2].floorBunch == original.sectors()[3].ceilingBunch
                 && original.sectors()[2].floorBunch != original.sectors()[0].floorBunch,
             "Pasted TROR connections use a fresh bunch");
    roundTrip(original, path, 9);
    QVERIFY2(original.copySectors({0}, fragment, error), qPrintable(error));
    QVERIFY2(!fragment.hasTror(), "A partial TROR copy detaches external connections");
    QVERIFY2(original.pasteSectors(fragment, {8192, 0}, error), qPrintable(error));
    roundTrip(original, path, 9);
}

void TrorTest::testPreviewInvertedRoom()
{
    QString error;
    auto inverted = room();
    QVERIFY2(inverted.extendTror(0, true, 8192, error) == 1, qPrintable(error));
    auto sector = inverted.sectors()[0];
    sector.ceilingz = sector.floorz + 1024;
    inverted.setSector(0, sector);
    const auto original = inverted;
    QVERIFY2(!inverted.validateTror(error), "Editing rejects inverted TROR rooms");
    QVERIFY2(!withBuildMap(inverted, error,
                           [](DukeMapFile &, QString &) {
                               return true;
                           }),
             "Strict export rejects inverted TROR rooms");
    QVERIFY2(withBuildMap(
                 inverted, error,
                 [](DukeMapFile &map, QString &) {
                     return map.sectors[0]->ceilingz > map.sectors[0]->floorz;
                 },
                 BuildMapValidation::Preview),
             qPrintable(error));
    QVERIFY2(inverted == original, "Preview preserves imported room heights");
    inverted.setSectorFloorTexture(0, 1);
    QVERIFY2(inverted.validateTopologyChange(original, error),
             qPrintable("Texture edits preserve unchanged imported inverted rooms: " + error));
    sector.ceilingz += 1024;
    inverted.setSector(0, sector);
    QVERIFY2(!inverted.validateTopologyChange(original, error), "Height edits cannot retain an inverted TROR room");
    sector.floorBunch = 255;
    inverted.setSector(0, sector);
    QVERIFY2(!withBuildMap(
                 inverted, error,
                 [](DukeMapFile &, QString &) {
                     return true;
                 },
                 BuildMapValidation::Preview),
             "Preview still rejects broken TROR connections");
}

void TrorTest::testTutorialLayers()
{
    QTemporaryDir dir;
    QVERIFY2(dir.isValid(), "Temporary directory");
    const auto path = dir.filePath("tror.map");
    QString error;
    // Reproduce the beginner tutorial: two visible rooms, three sectors.
    MapDocument tutorial;
    QVERIFY2(tutorial.addPolyline({{-2048, -2048}, {2048, -2048}, {2048, 2048}, {-2048, 2048}}, true),
             "Tutorial upper room");
    tutorial.setSectorCeilingZ(0, -16384);
    QVERIFY2(tutorial.addPolyline({{-1024, -1024}, {1024, -1024}, {1024, 1024}, {-1024, 1024}}, true),
             "Tutorial opening");
    tutorial.setSectorCeilingZ(1, -16384);
    QVERIFY2(tutorial.extendTror(1, true, 16384, error) == 2, qPrintable(error));
    tutorial.setPlayerStartPosition({-1536, 0});
    tutorial.setPlayerStartZ(-6144);
    QVERIFY2(!tutorial.sectors()[0].floorBunch && tutorial.sectors()[1].floorBunch
                 && tutorial.sectors()[2].ceilingz == 0 && tutorial.sectors()[2].floorz == 16384,
             "Tutorial keeps surrounding floor solid above smaller lower room");
    QVERIFY2(tutorial.layerSectors(1) == std::set<MapDocument::SectorId>({0, 1})
                 && tutorial.layerSectors(2) == std::set<MapDocument::SectorId>({2}),
             "Tutorial layer navigation");
    roundTrip(tutorial, path, 9);
}

void TrorTest::testEditAndReconnectLinkedRooms()
{
    QTemporaryDir dir;
    QVERIFY2(dir.isValid(), "Temporary directory");
    const auto path = dir.filePath("tror.map");
    QString error;
    auto d = room();
    QVERIFY2(d.extendTror(0, true, 8192, error) == 1, qPrintable(error));
    QVERIFY2(d.hasTror() && d.sectors()[0].floorBunch == 0 && d.sectors()[1].ceilingBunch == 0,
             "Explicit bunch ownership");
    QCOMPARE(d.playerStart().sectorId, 0);
    QVERIFY2(d.layerSectors(0) == std::set<MapDocument::SectorId>{0}, "Layers do not traverse vertical connections");
    QVERIFY2(d.verticalNeighbors(0, true) == std::set<MapDocument::SectorId>{1}, "Navigate down");
    QVERIFY2(d.verticalNeighbors(1, false) == std::set<MapDocument::SectorId>{0}, "Navigate up");
    roundTrip(d, path, 9);
    auto preview = d;
    QVERIFY2(placePreviewCamera(preview, {512, 512}, error, std::set<MapDocument::SectorId>{1}), qPrintable(error));
    QVERIFY2(preview.playerStart().sectorId == 1 && preview.playerStart().z > 0, "3D starts in isolated lower layer");
    QVERIFY2(d.extendTror(1, true, 8192, error) == 2, qPrintable(error));
    auto before = d;
    d.setVertexPositions({{0, {-256, 0}}});
    for (const auto &s : d.sectors()) {
        QCOMPARE(d.vertices()[s.vertices[0]].position, QPointF(-256, 0));
    }
    QVERIFY2(d.validateTopologyChange(before, error), qPrintable(error));
    const auto count = d.walls().size();
    QVERIFY2(d.splitWall(0, {384, 0}).has_value(), "Split complete vertical wall chain");
    QVERIFY2(d.walls().size() == count + 3, "One split per level");
    for (const auto &s : d.sectors()) {
        QCOMPARE(s.walls.size(), 5);
    }
    QVERIFY2(d.validateTror(error), qPrintable(error));
    roundTrip(d, path, 9);
    d.setSectorFloorZ(0, 1024);
    QVERIFY2(d.sectors()[1].ceilingz == 1024 && d.sectors()[2].ceilingz == 8192,
             "Height change affects just its bunch");
    auto values = d.sectors()[0];
    values.floorheinum = 256;
    values.floorstat |= 2;
    d.setSector(0, values);
    QCOMPARE(d.sectors()[1].ceilingheinum, 256);
    QVERIFY2(d.validateTror(error), qPrintable(error));
    values = d.sectors()[0];
    values.floorTexture = 123;
    values.floorshade = 17;
    d.setSector(0, values);
    QVERIFY2(d.sectors()[1].ceilingTexture == 0 && d.sectors()[1].ceilingshade == 0, "Materials do not propagate");
    roundTrip(d, path, 9);
    RecoverySnapshot snapshot;
    snapshot.document = d;
    RecoverySnapshot decoded;
    QVERIFY2(RecoveryCodec::decode(RecoveryCodec::encode(snapshot), decoded, error), qPrintable(error));
    QVERIFY2(decoded.document == d, "Recovery preserves all TROR data");
    before = d;
    QVERIFY2(!d.addPolyline({{384, 0}, {384, 1024}}, false, &error, std::set<MapDocument::SectorId>{0}),
             "Unsupported topology drawing is rejected");
    QVERIFY2(!d.removeSectors({0}, error) && !d.removeVertices({0}, error), "Unsupported deletion is rejected");
    QVERIFY2(!d.joinSectors({0, 1}, error) && !d.supportsLineDeletion(), "Unsafe planar merges are blocked");
    QVERIFY2(!d.extendTror(0, true, 8192, error) && d == before, "Failed operations leave map unchanged");
    auto unrelated = d;
    QVERIFY2(unrelated.addPolyline({{2048, 0}, {3072, 0}, {3072, 1024}, {2048, 1024}}, true, &error),
             qPrintable(error));
    QVERIFY2(unrelated.addPolyline({{3072, 256}, {3584, 256}, {3584, 768}, {3072, 768}}, false, &error),
             qPrintable(error));
    for (std::size_t i = 0; i < d.sectors().size(); ++i) {
        QVERIFY2(unrelated.sectors()[i] == d.sectors()[i], "Unrelated drawing preserves TROR sectors");
    }
    for (std::size_t i = 0; i < d.walls().size(); ++i) {
        QVERIFY2(unrelated.walls()[i] == d.walls()[i], "Unrelated drawing preserves TROR wall links");
    }
    roundTrip(unrelated, path, 9);
    auto invalid = d;
    values = invalid.sectors()[0];
    values.floorxpanning = 4;
    invalid.setSector(0, values);
    QVERIFY2(!invalid.validateTror(error), "Bunch storage cannot be edited as texture panning");
    invalid = d;
    auto side = invalid.walls()[0].forwardSide;
    side.extra = 12;
    invalid.setWallSide(0, false, side);
    QVERIFY2(!invalid.validateTror(error), "Vertical links cannot be overwritten by game tags");
    invalid = d;
    invalid.setSectorFloorZ(0, 20000);
    QVERIFY2(!invalid.validateTopologyChange(d, error), "Inverted linked room rejected");
    QVERIFY2(d.disconnectTror(0, true, error), qPrintable(error));
    QVERIFY2(!d.sectors()[0].floorBunch && !d.sectors()[1].ceilingBunch && d.hasTror(), "Disconnect one whole bunch");
    QVERIFY2(d.disconnectTror(1, true, error) && !d.hasTror(), qPrintable(error));
    roundTrip(d, path, 7);

    // Existing compatible sectors can be reconnected without changing geometry.
    QVERIFY2(d.connectTror(0, 1, error), qPrintable(error));
    QVERIFY2(d.validateTror(error), qPrintable(error));
    roundTrip(d, path, 9);
}

void TrorTest::testExtendCeiling()
{
    QTemporaryDir dir;
    QVERIFY2(dir.isValid(), "Temporary directory");
    const auto path = dir.filePath("tror.map");
    QString error;
    auto above = room();
    QVERIFY2(above.extendTror(0, false, 16384, error) == 1, qPrintable(error));
    QVERIFY2(above.sectors()[1].floorz == -8192 && above.sectors()[1].ceilingz == -24576, "Extend ceiling upward");
    roundTrip(above, path, 9);
}

void TrorTest::testSplitReversePortal()
{
    QTemporaryDir dir;
    QVERIFY2(dir.isValid(), "Temporary directory");
    const auto path = dir.filePath("tror.map");
    QString error;
    // A reverse side on an ordinary red wall connects to a forward TROR side.
    auto portal = room();
    QVERIFY2(portal.addPolyline({{1024, 0}, {2048, 0}, {2048, 1024}, {1024, 1024}}, true), "Adjacent room");
    QVERIFY2(portal.extendTror(1, true, 8192, error) == 2, qPrintable(error));
    bool reversedSplit = false;
    for (std::size_t w = 0; w < portal.walls().size(); ++w) {
        const auto wall = portal.walls()[w];
        if (wall.reverseSide.downLink && !wall.reverseSide.downLink->reversed) {
            const auto p = (portal.vertices()[wall.start].position + portal.vertices()[wall.end].position) / 2;
            QVERIFY2(portal.splitWall(w, p).has_value(), "Split reverse-side TROR link and ordinary portal together");
            reversedSplit = true;
            break;
        }
    }
    QVERIFY2(reversedSplit, "Reverse-side fixture exercised");
    QVERIFY2(portal.validateTror(error), qPrintable(error));
    QCOMPARE(portal.sectors()[0].walls.size(), 5);
    roundTrip(portal, path, 9);
}

void TrorTest::testExtendRoomWithHole()
{
    QTemporaryDir dir;
    QVERIFY2(dir.isValid(), "Temporary directory");
    const auto path = dir.filePath("tror.map");
    QString error;
    auto hole = room();
    QVERIFY2(hole.addPolyline({{256, 256}, {768, 256}, {768, 768}, {256, 768}}, true), "Inner room");
    hole.setPlayerStartPosition({128, 128});
    QVERIFY2(hole.extendTror(0, true, 8192, error).has_value(), qPrintable(error));
    QCOMPARE(hole.sectors().back().loopStarts.size(), 2);
    roundTrip(hole, path, 9);
}

void TrorTest::testImportMap_data()
{
    QTest::addColumn<QString>("filename");
    QTest::newRow("generated") << QString();
    for (const auto &file : mapFiles) {
        QTest::newRow(qPrintable(file)) << file;
    }
}

void TrorTest::testImportMap()
{
    QFETCH(QString, filename);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString error;
    if (filename.isEmpty()) {
        filename = directory.filePath("input.map");
        auto source = room();
        QVERIFY2(source.extendTror(0, true, 8192, error).has_value(), qPrintable(error));

        QVERIFY2(saveBuildMap(source, filename, error), qPrintable(error));
    }
    MapDocument imported;
    QVERIFY2(imported.openMap(filename, error), qPrintable(error));
    QVERIFY2(imported.hasTror(), "External TROR sample");
    QVERIFY2(imported.validateTror(error), qPrintable(error));
    QVERIFY2(withBuildMap(
                 imported, error,
                 [](DukeMapFile &, QString &) {
                     return true;
                 },
                 BuildMapValidation::Preview),
             qPrintable(error));
    roundTrip(imported, directory.filePath("copy.map"), 9);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    TrorTest tests;
    // Accept the original positional map fixtures before any Qt Test options or test names.
    auto arguments = app.arguments();
    while (arguments.size() > 1 && !arguments[1].startsWith('-')
           && (arguments[1].endsWith(".map", Qt::CaseInsensitive) || QFileInfo(arguments[1]).isFile())) {
        tests.mapFiles.append(arguments.takeAt(1));
    }
    return QTest::qExec(&tests, arguments);
}

#include "tror_test.moc"
