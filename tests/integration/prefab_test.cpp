#include "effectchannels.h"
#include "prefab.h"
#include "mapsave.h"
#include "prefabzip.h"
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

class PrefabTest : public QObject
{
    Q_OBJECT
    MapDocument source;
    Prefab asset;

private slots:
    void init()
    {
        source.clear();
        QVERIFY(source.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true));
        source.setSectorLotag(0, 20);
        auto add = [&](int tile, int low, int high) {
            auto id = source.addSprite({128, 128});
            source.setSpriteTexture(id, tile);
            source.setSpriteLotag(id, low);
            source.setSpriteHitag(id, high);
        };
        add(130, 12, 0);
        add(2, 12, 0);
        add(1, 11, 12);
        add(7, 12, 12);
        add(5, 12, 12);
        add(146, 21, 0);
        add(9, 24, 12);
        add(130, -1, 0);
        add(1680, 12, 0);
        add(1, 10, 12);
        const bool reversed = !source.walls()[0].forwardSector;
        MapDocument::WallSide side;
        side.lotag = 12;
        side.overlayTexture = 663;
        side.shade = -9;
        source.setWallSide(0, reversed, side);
        QString error;
        MapDocument fragment;
        QVERIFY2(source.copySectors({0}, fragment, error), qPrintable(error));
        add(2, 12, 0);
        asset.name = "Sliding door";
        asset.category = "Doors";
        asset.description = "Two leaves";
        asset.keywords = "switch";
        asset.capture(std::move(fragment), source);
    }

    void bundledPrefabs()
    {
        const QDir dir(":/prefabs");
        const auto files = dir.entryList({"*.dukeprefab"}, QDir::Files);
        QCOMPARE(files.size(), 7);
        QSet<QUuid> ids;
        for (const auto &file : files) {
            QString error;
            const auto example = Prefab::load(dir.filePath(file), error);
            QVERIFY2(example, qPrintable(file + " " + error));
            QVERIFY(!ids.contains(example->id));
            ids.insert(example->id);
            QVERIFY(!example->category.isEmpty());
            const auto &doc = example->fragment;
            for (const auto &sector : doc.sectors()) {
                // In the stock GRP, 336–338 animate water and 200–202 animate slime.
                QVERIFY(sector.ceilingTexture < 336 || sector.ceilingTexture > 338);
                QVERIFY(sector.floorTexture < 200 || sector.floorTexture > 202);
                QCOMPARE(sector.floorTexture == 336, sector.lotag == 1);
            }
            if (file.endsWith("-door.dukeprefab")) {
                int faces = 0;
                for (const auto &wall : doc.walls()) {
                    for (bool reverse : {false, true}) {
                        const auto &side = reverse ? wall.reverseSide : wall.forwardSide;
                        if (side.texture != 150) {
                            continue;
                        }
                        // A closed door should show one complete 128 × 128 panel on each side.
                        QVERIFY(wall.isTwoSided());
                        const auto &room = doc.sectors()[*(reverse ? wall.reverseSector : wall.forwardSector)];
                        QCOMPARE(side.xrepeat * 8, 128);
                        QCOMPARE((room.floorz - room.ceilingz) * side.yrepeat / 2048, 128.);
                        ++faces;
                    }
                }
                QCOMPARE(faces, 2);
            }
            const auto channels = EffectChannels::analyze(example->fragment);
            if (file == "switch-door.dukeprefab" || file == "teleport.dukeprefab") {
                QCOMPARE(channels.uses.size(), 1u);
                QCOMPARE(channels.uses.begin()->second.size(), file.startsWith("switch") ? 3 : 2);
            }
            MapDocument placed;
            for (int i = 0; i < 2; ++i) {
                auto copy = example->fragment;
                const auto mapping = EffectChannels::fresh(channels, placed);
                QVERIFY(mapping);
                EffectChannels::remap(copy, *mapping);
                QVERIFY2(placed.pasteSectors(copy, QPointF(i * 8192, 0), error, true), qPrintable(error));
            }
            QCOMPARE(EffectChannels::analyze(placed).uses.size(), channels.uses.size() * 2);
            // Give the test map a start in the first copy, away from moving geometry.
            placed.setPlayerStartPosition(file == "hub.dukeprefab" ? QPointF(1280, 1280) : QPointF(128, 128));
            const auto validation = checkMap(placed);
            QVERIFY2(validation.valid, qPrintable(file + " " + validation.message));
        }
    }

    void roundTrip()
    {
        QTemporaryDir directory;
        auto path = directory.filePath("door.dukeprefab");
        QString error;
        QVERIFY2(asset.save(path, error), qPrintable(error));
        auto loaded = Prefab::load(path, error);
        QVERIFY2(loaded, qPrintable(error));
        QCOMPARE(loaded->id, asset.id);
        QCOMPARE(loaded->category, asset.category);
        QCOMPARE(loaded->description, asset.description);
        QCOMPARE(loaded->keywords, asset.keywords);
        QCOMPARE(loaded->externalChannels, std::set<int>{12});
        QCOMPARE(loaded->thumbnail.size(), QSize(256, 256));
        QVERIFY(loaded->fragment == asset.fragment);
        auto entries = PrefabZip::read(path);
        QCOMPARE(entries.size(), 3);
        QVERIFY(entries["thumbnail.png"].startsWith("\x89PNG"));
        auto geometry = QJsonDocument::fromJson(entries["geometry.json"]).object();
        auto walls = geometry["walls"].toArray();
        auto wall = walls.at(0).toObject();
        wall["start"] = 5000;
        walls[0] = wall;
        geometry["walls"] = walls;
        entries["geometry.json"] = QJsonDocument(geometry).toJson();
        PrefabZip::write(path, entries);
        QVERIFY(!Prefab::load(path, error));
        entries["manifest.json"] = "{\"version\":2}";
        PrefabZip::write(path, entries);
        QVERIFY(!Prefab::load(path, error));
        QVERIFY(error.contains("version"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("PK");
        file.close();
        QVERIFY(!Prefab::load(path, error));
    }

    void portableArchive()
    {
        QTemporaryDir directory;
        const auto path = directory.filePath("door.dukeprefab");
        QString error;
        QVERIFY2(asset.save(path, error), qPrintable(error));
        // Use the standard library as an independent ZIP reader and writer.
        QProcess python;
        python.start(qEnvironmentVariable("PREFAB_PYTHON", "python3"), {"-c", R"PY(
import json, sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as archive:
    assert archive.testzip() is None
    files = {name: archive.read(name) for name in archive.namelist()}
assert set(files) == {"manifest.json", "geometry.json", "thumbnail.png"}
assert json.loads(files["geometry.json"])["sprites"][0]["lotag"] == 12
manifest = json.loads(files["manifest.json"])
manifest["name"] = "Edited door"
files["manifest.json"] = json.dumps(manifest)
with zipfile.ZipFile(sys.argv[1], "w") as archive:
    for name, data in files.items():
        archive.writestr(name, data)
)PY",
                                                                        path});
        QVERIFY2(python.waitForFinished(), qPrintable(python.errorString()));
        QVERIFY2(python.exitCode() == 0, python.readAllStandardError().constData());
        auto preview = Prefab::load(path, error, true);
        QVERIFY2(preview, qPrintable(error));
        QCOMPARE(preview->name, "Edited door");
        QVERIFY(preview->fragment.vertices().empty());
        auto loaded = Prefab::load(path, error);
        QVERIFY2(loaded, qPrintable(error));
        QVERIFY(loaded->fragment == asset.fragment);
    }

    void connectedGeometry()
    {
        QString error;
        QVERIFY(source.addPolyline({{1024, 0}, {2048, 0}, {2048, 1024}, {1024, 1024}}, true));
        MapDocument selection;
        QVERIFY2(source.copySectors({1, 0}, selection, error), qPrintable(error));
        asset.capture(selection, source);
        QTemporaryDir dir;
        auto path = dir.filePath("connected.dukeprefab");
        QVERIFY2(asset.save(path, error), qPrintable(error));
        auto loaded = Prefab::load(path, error);
        QVERIFY2(loaded, qPrintable(error));
        QVERIFY(loaded->fragment == selection);
    }

    void freshChannels()
    {
        const auto analysis = EffectChannels::analyze(asset.fragment);
        QCOMPARE(analysis.uses.size(), 5u);
        std::set<int> assigned;
        for (int i = 0; i < 10; ++i) {
            auto patch = EffectChannels::fresh(analysis, source);
            QVERIFY(patch);
            QVERIFY(EffectChannels::available(*patch, source));
            for (auto [oldTag, newTag] : *patch) {
                QVERIFY(oldTag != newTag);
                QVERIFY(assigned.insert(newTag).second);
            }
            QCOMPARE(patch->at(24), patch->at(21) + 3);
            MapDocument copy = asset.fragment;
            EffectChannels::remap(copy, *patch);
            int tag = patch->at(12);
            const auto &sprites = copy.sprites();
            QCOMPARE(sprites[0].lotag, tag);
            QCOMPARE(sprites[1].lotag, tag);
            QCOMPARE(sprites[2].hitag, tag);
            QCOMPARE(sprites[2].lotag, 11);
            QCOMPARE(sprites[3].hitag, tag);
            QCOMPARE(sprites[3].lotag, 12);
            QCOMPARE(sprites[4].lotag, 12);
            QCOMPARE(sprites[5].lotag, patch->at(21));
            QCOMPARE(sprites[6].lotag, patch->at(24));
            QCOMPARE(sprites[6].hitag, 12);
            QCOMPARE(sprites[7].lotag, -1);
            QCOMPARE(sprites[8].lotag, 12);
            QCOMPARE(sprites[9].hitag, 12);
            QCOMPARE(copy.sectors()[0].lotag, 20);
            const auto &wall = copy.walls()[0];
            QCOMPARE((wall.forwardSector ? wall.forwardSide : wall.reverseSide).lotag, tag);
            QString error;
            QVERIFY2(source.pasteSectors(copy, {double((i + 1) * 2048), 0}, error), qPrintable(error));
            QVERIFY(!EffectChannels::available(*patch, source));
        }
        QCOMPARE(asset.fragment.sprites()[0].lotag, 12);
    }

    void exhausted()
    {
        EffectChannels::Analysis all;
        for (int i = 1; i <= 32767; ++i) {
            all.uses[i].append("Switch");
        }
        QVERIFY(!EffectChannels::fresh(all, source));
    }
};

QTEST_GUILESS_MAIN(PrefabTest)
#include "prefab_test.moc"
