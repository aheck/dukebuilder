#include "mapdocument.h"
#include "mapsave.h"

#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <QtTest/QTest>

class MapRoundTripTest : public QObject {
    Q_OBJECT

public:
    QStringList corpus;

private slots:
    void testRoundTrip_data();
    void testRoundTrip();
};

void MapRoundTripTest::testRoundTrip_data()
{
    QTest::addColumn<QString>("fixture");
    for (const auto name : {"effects", "holes", "stacked", "tror", "large"}) {
        QTest::newRow(name) << QString::fromLatin1(name);
    }
    for (const auto &path : corpus) {
        QTest::newRow(qPrintable(QFileInfo(path).fileName())) << path;
    }
}

void MapRoundTripTest::testRoundTrip()
{
    QFETCH(QString, fixture);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString error;
    QString input = fixture;
    if (!corpus.contains(fixture)) {
        MapDocument source;
        const std::vector<QPointF> room{{0, 0}, {4096, 0}, {4096, 4096}, {0, 4096}};
        QVERIFY(source.addPolyline(room, true));
        source.setPlayerStartPosition({256, 256});
        source.setPlayerStartSector(0);
        if (fixture == "holes") {
            QVERIFY(source.addPolyline({{1024, 1024}, {3072, 1024}, {3072, 3072}, {1024, 3072}}, true));
            QVERIFY2(source.removeSectors({1}, error), qPrintable(error));
        } else if (fixture == "tror") {
            QVERIFY2(source.extendTror(0, true, 8192, error), qPrintable(error));
        } else if (fixture == "stacked") {
            QVERIFY2(source.addPolyline(room, true, &error, std::set<MapDocument::SectorId>{}), qPrintable(error));
            source.setSectorFloorZ(1, 12288);
            source.setSectorCeilingZ(1, 4096);
        } else if (fixture == "large") {
            // Exceed the version 7 sprite limit without needing a large fixture on disk.
            for (int i = 0; i < 4097; ++i) {
                const auto sprite = source.addSprite({double(32 + i % 64 * 32), double(32 + i / 64 * 32)});
                source.setSpriteTexture(sprite, i % 128);
            }
        } else {
            QVERIFY(source.addPolyline({{4096, 0}, {6144, 0}, {6144, 4096}, {4096, 4096}}, true));
            auto sector = source.sectors()[0];
            sector.floorstat = 2;
            sector.floorheinum = 64;
            sector.lotag = 23;
            sector.hitag = 412;
            source.setSector(0, sector);
            const auto id = source.addSprite({512, 512});
            auto sprite = source.sprites()[id];
            sprite.texture = 1;
            sprite.lotag = 7;
            sprite.hitag = 412;
            sprite.setSlope(-320);
            source.setSprite(id, sprite);
            for (std::size_t w = 0; w < source.walls().size(); ++w) {
                if (source.walls()[w].isTwoSided()) {
                    auto side = source.walls()[w].reverseSide;
                    side.xpanning = 239;
                    side.ypanning = 127;
                    side.xrepeat = 57;
                    side.texture = 321;
                    side.hitag = 412;
                    source.setWallSide(w, true, side);
                }
            }
        }
        input = directory.filePath("input.map");
        QVERIFY2(saveBuildMap(source, input, error), qPrintable(error));
    }

    // Always write to temporary files. Even an externally supplied map stays read-only.
    MapDocument imported;
    QVERIFY2(imported.openMap(input, error), qPrintable(error));
    QVERIFY(!imported.sectors().empty());
    for (const bool edit : {false, true}) {
        auto expected = imported;
        if (edit) {
            expected.setSectorFloorTexture(0, imported.sectors()[0].floorTexture == 42 ? 43 : 42);
        }
        const auto output = directory.filePath(edit ? "edited.map" : "copy.map");
        QVERIFY2(saveBuildMap(expected, output, error), qPrintable(error));
        MapDocument loaded;
        QVERIFY2(loaded.openMap(output, error), qPrintable(error));
        QVERIFY(loaded.playerStart() == expected.playerStart());
        QVERIFY(loaded.sectors() == expected.sectors());
        QVERIFY(loaded.vertices() == expected.vertices());
        QVERIFY(loaded.walls() == expected.walls());
        QCOMPARE(loaded.sprites().size(), expected.sprites().size());
        for (std::size_t i = 0; i < loaded.sprites().size(); ++i) {
            const auto &a = expected.sprites()[i];
            const auto &b = loaded.sprites()[i];
            QVERIFY2(a == b, qPrintable(QString("Sprite %1 changed (sector %2 to %3, angle %4 to %5)")
                .arg(i).arg(a.sectorId.value_or(-1)).arg(b.sectorId.value_or(-1)).arg(a.angle).arg(b.angle)));
        }
    }
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    MapRoundTripTest tests;
    auto args = app.arguments();
    while (args.size() > 1 && args[1].endsWith(".map", Qt::CaseInsensitive)) {
        tests.corpus.append(QFileInfo(args.takeAt(1)).absoluteFilePath());
    }
    return QTest::qExec(&tests, args);
}

#include "map_roundtrip_test.moc"
