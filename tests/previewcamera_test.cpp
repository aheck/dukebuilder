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
    void testPlacement_data();
    void testPlacement();
    void testSlopedFloor();
    void testEmptyMap();
};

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
    QVERIFY2(snapshot.playerStart().z < 0 && snapshot.playerStart().z > -8192, "vertical placement");
    bool valid = withBuildMap(snapshot, error, [&](DukeMapFile &map, QString &) {
        return duke_map_sector_classify_point(&map, 0, map.posx, map.posy) == DUKE_MAP_POINT_INSIDE;
    });
    QVERIFY2(valid, qPrintable(error));
    if (point == QPointF(1024, 1024)) {
        QCOMPARE(snapshot.playerStart().position, point);
    }
    QVERIFY2(document == original, "do not modify editor data");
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
    QVERIFY2(std::abs(document.playerStart().z - (-3584)) < 1, "slope height");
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
