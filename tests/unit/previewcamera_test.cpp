#include "previewcamera.h"
#include "mapsave.h"
#include <QCoreApplication>
#include <cmath>

#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

static MapDocument room()
{
    MapDocument document;
    QVERIFY2(document.addPolyline({{0, 0}, {2048, 0}, {2048, 2048}, {0, 2048}}, true), "room");
    return document;
}

class PreviewCameraTest : public QObject {
    Q_OBJECT

private slots:
    void testDefaultRoomHeadroom();
    void testGravity();
    void testPlacement_data();
    void testPlacement();
    void testSlopedFloor();
    void testPlayerStartFloor();
    void testEmptyMap();
    void testPlaytestPlacement();
    void testPlaytestLayers();
};

void PreviewCameraTest::testDefaultRoomHeadroom()
{
    const auto map = room();
    auto camera = GravityCamera::locate(map, {{1024, 1024}, -6144, 0, 0});
    QVERIFY(camera);
    camera->move(map, {}, 1);
    QCOMPARE(camera->z, -40.0 * 256);
    QCOMPARE(camera->z - map.sectors()[0].ceilingz, 24.0 * 256);
}

void PreviewCameraTest::testGravity()
{
    auto map = room();
    QVERIFY(map.addPolyline({{2048,0},{4096,0},{4096,2048},{2048,2048}}, true));
    map.setSectorCeilingZ(0, -24576);
    map.setSectorCeilingZ(1, -24576);
    map.setSectorFloorZ(1, -5121);
    auto camera = GravityCamera::locate(map, {{1024,1024}, -20000, 0, 0});
    QVERIFY(camera);
    camera->move(map, {}, 1.0 / 30);
    QCOMPARE(camera->z, -19744.0);
    camera->move(map, {}, 1);
    QCOMPARE(camera->z, -10240.0);

    camera->move(map, {1500,0}, 0.1);
    QCOMPARE(camera->sector, 0u);
    QVERIFY(camera->position.x() < 2048);
    map.setSectorFloorZ(1, -5120);
    camera->move(map, {512,0}, 0.1);
    QCOMPARE(camera->sector, 1u);
    QCOMPARE(camera->z, -15360.0);
    camera->move(map, {-1024,0}, 1.0 / 30);
    QCOMPARE(camera->sector, 0u);
    QCOMPARE(camera->z, -15104.0);
    camera->move(map, {-4096,0}, 1);
    QVERIFY(camera->position.x() > 0);
    QCOMPARE(camera->z, -10240.0);

    auto slope = map.sectors()[0];
    slope.floorstat = 2;
    slope.floorheinum = 256;
    map.setSector(0, slope);
    camera->move(map, {}, 1);
    camera->move(map, {0,512}, 0.01);
    QCOMPARE(camera->z, -10240.0 + 1536);
    map.setSectorCeilingZ(0, -8192);
    camera->move(map, {}, 1);
    QCOMPARE(camera->z, -7168.0);
}

void PreviewCameraTest::testPlacement_data()
{
    QTest::addColumn<QPointF>("point");
    QTest::newRow("inside") << QPointF(1024, 1024);
    QTest::newRow("outside edge") << QPointF(-500, 1024);
    QTest::newRow("outside corner") << QPointF(-500, -500);
}

void PreviewCameraTest::testPlacement()
{
    QFETCH(QPointF, point);
    const auto document = room();
    const auto original = document;
    QString error;
    auto snapshot = original;
    QVERIFY2(placePreviewCamera(snapshot, point, error), "place camera");
    QVERIFY2(snapshot.playerStart().z < 0 && snapshot.playerStart().z > snapshot.sectors()[0].ceilingz, "vertical placement");
    bool valid = withBuildMap(snapshot, error, [&](DukeMapFile &map, QString &) {
        return duke_map_sector_classify_point(&map, 0, map.posx, map.posy) == DUKE_MAP_POINT_INSIDE;
    });
    QVERIFY2(valid, qPrintable(error));
    if (point == QPointF(1024, 1024)) {
        QCOMPARE(snapshot.playerStart().position, point);
    }
    QVERIFY2(document == original, "do not modify editor data");
}

void PreviewCameraTest::testPlayerStartFloor()
{
    auto document = room();
    auto start = document.playerStart();
    start.position = {-1, 200};
    QVERIFY(!playerStartFloor(document, start));
    start.position = {1024, 1024};
    auto sector = document.sectors()[0];
    sector.floorstat = 2;
    sector.floorheinum = 256;
    document.setSector(0, sector);
    QCOMPARE(playerStartFloor(document, start).value(), 1024.);
    QString error;
    const auto duplicate = room();
    QVERIFY(document.pasteSectors(duplicate, {}, error));
    QVERIFY(!playerStartFloor(document, start));
    start.sectorId = 1;
    QCOMPARE(playerStartFloor(document, start).value(), 0.);
    document.setSectorFloorZ(1, -512);
    QCOMPARE(playerStartFloor(document, start).value(), -512.);
}

void PreviewCameraTest::testSlopedFloor()
{
    auto document = room();
    QString error;
    auto sector = document.sectors()[0];
    sector.floorstat = 2;
    sector.floorheinum = 256;
    document.setSector(0, sector);
    QVERIFY2(placePreviewCamera(document, {1024, 1024}, error), "sloped start");
    QVERIFY2(std::abs(document.playerStart().z - (-5120)) < 1, "slope height");
}

void PreviewCameraTest::testPlaytestPlacement()
{
    auto document = room();
    document.setPlayerStartAngle(90);
    auto sector = document.sectors()[0];
    sector.floorstat = 2;
    sector.floorheinum = 256;
    document.setSector(0, sector);
    QString error;
    const auto original = document;
    QVERIFY(!placePlaytestStart(document, {-10, 500}, std::nullopt, error));
    QVERIFY(!placePlaytestStart(document, {0.1, 500}, std::nullopt, error));
    QVERIFY(!placePlaytestStart(document, {512, 512}, -17000, error));
    QVERIFY(document == original);
    QVERIFY(placePlaytestStart(document, {537.8, 1024}, std::nullopt, error));
    QCOMPARE(document.playerStart().position, QPointF(538, 1024));
    QCOMPARE(document.playerStart().z, -5120.0);
    QCOMPARE(document.playerStart().angle, 90.0);
    document.setSectorCeilingZ(0, -256);
    QVERIFY(!placePlaytestStart(document, {512, 512}, std::nullopt, error));
}

void PreviewCameraTest::testPlaytestLayers()
{
    auto document = room();
    QString error;
    const auto below = document.extendTror(0, true, 16384, error);
    QVERIFY2(below, qPrintable(error));
    const QPointF point(100, 200);
    QVERIFY(!placePlaytestStart(document, point, std::nullopt, error));
    QVERIFY(!placePlaytestStart(document, point, std::nullopt, error, std::set<MapDocument::SectorId>{}));
    QVERIFY(placePlaytestStart(document, point, std::nullopt, error, std::set<MapDocument::SectorId>{0}));
    QCOMPARE(document.playerStart().sectorId.value(), 0u);
    QVERIFY(placePlaytestStart(document, point, 5120, error));
    QCOMPARE(document.playerStart().sectorId.value(), *below);
    QCOMPARE(document.playerStart().z, 5120.0);
}

void PreviewCameraTest::testEmptyMap()
{
    QString error;
    MapDocument empty;
    QVERIFY2(!placePreviewCamera(empty, {}, error), "empty map rejected");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    PreviewCameraTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "previewcamera_test.moc"
