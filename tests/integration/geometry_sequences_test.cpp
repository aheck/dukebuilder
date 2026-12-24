#include "editor_fixture.h"
#include "gui_test_logging.h"
#include "mapsave.h"

#include <QTemporaryDir>
#include <QInputDialog>
#include <QTimer>
#include <QtPlugin>
#include <random>

#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

#ifdef DUKE_BUILDER_STATIC_MINIMAL_PLUGIN
Q_IMPORT_PLUGIN(QMinimalIntegrationPlugin)
#endif

namespace {
void verifyGeometry(const MapDocument &map)
{
    const auto result = checkMap(map);
    QVERIFY2(result.valid, qPrintable(result.message));
    std::vector<int> uses(map.walls().size());
    for (std::size_t s = 0; s < map.sectors().size(); ++s) {
        const auto &sector = map.sectors()[s];
        QCOMPARE(sector.vertices.size(), sector.walls.size());
        for (std::size_t i = 0; i < sector.walls.size(); ++i) {
            const auto w = sector.walls[i];
            QVERIFY(w < uses.size());
            ++uses[w];
            const auto &wall = map.walls()[w];
            const auto a = sector.vertices[i];
            const auto b = sector.vertices.at(sector.nextWallIndex(i));
            QVERIFY(a != b && a < map.vertices().size() && b < map.vertices().size());
            if (wall.forwardSector == s) {
                QVERIFY(wall.start == a && wall.end == b);
            } else {
                QVERIFY(wall.reverseSector == s && wall.end == a && wall.start == b);
            }
        }
    }
    for (std::size_t w = 0; w < uses.size(); ++w) {
        QCOMPARE(uses[w], map.walls()[w].isTwoSided() ? 2 : 1);
    }
    for (const auto &sprite : map.sprites()) {
        const auto owners = map.sectorsAt(sprite.position);
        QCOMPARE(owners.size(), 1u);
        QVERIFY(!sprite.sectorId || sprite.sectorId == owners.front());
    }
}

// Exercise the editor's undo commands, including restoration of topology after renumbering.
template<class Operation>
void editAndReplay(MapEditor &editor, Operation operation)
{
    const auto before = editor.document();
    operation();
    const auto after = editor.document();
    QVERIFY(!(before == after));
    verifyGeometry(after);
    editor.undo();
    QVERIFY(editor.document() == before);
    editor.redo();
    QVERIFY(editor.document() == after);
}
}

class GeometrySequencesTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        configureGuiTestPlatform();
    }

    void testCorridorWithHole()
    {
        EditorFixture ui(128);
        auto &editor = ui.editor;
        MapDocument source;
        QVERIFY(source.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true));
        source.setPlayerStartPosition({128, 128});
        source.setSpriteTexture(source.addSprite({128, 896}), 42);
        ui.loadRoom(source, MapEditor::Mode::Vertices);
        const auto split = [&](int y) {
            QTest::mouseDClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, editor.mapFromScene(1024, y));
        };
        editAndReplay(editor, [&] { split(512); });
        editor.setMode(MapEditor::Mode::Lines);
        ui.click({1024, 256});
        editAndReplay(editor, [&] {
            ui.key(Qt::Key_E);
            ui.click({1536, 256});
        });
        editor.setMode(MapEditor::Mode::Vertices);
        // The shared boundary offers both adjacent sectors as drawing targets.
        QTimer::singleShot(0, &editor, [] {
            if (auto *chooser = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
                chooser->accept();
            }
        });
        editAndReplay(editor, [&] { split(256); });
        editor.clearEditingScope();
        QCOMPARE(editor.document().sectorsAt({1024, 128}).size(), 2u);
        ui.click({1024, 256});
        editAndReplay(editor, [&] { ui.drag({1024, 256}, {1152, 256}); });

        editor.setMode(MapEditor::Mode::Draw);
        editor.setDrawTool(MapEditor::DrawTool::Rectangle);
        editAndReplay(editor, [&] {
            ui.click({384, 384});
            ui.click({640, 640});
        });
        QCOMPARE(editor.document().sectors().size(), 3u);
        editor.setMode(MapEditor::Mode::Sectors);
        ui.click({512, 512});
        editAndReplay(editor, [&] { ui.key(Qt::Key_Delete); });
        QVERIFY(editor.document().sectorsAt({512, 512}).empty());
        ui.click({256, 256});
        ui.click({1408, 256}, Qt::ShiftModifier);
        editAndReplay(editor, [&] { editor.joinSelectedSectors(); });

        QTemporaryDir directory;
        QString error;
        const auto path = directory.filePath("corridor.map");
        QVERIFY(directory.isValid());
        QVERIFY2(editor.saveMap(path, error), qPrintable(error));
        QVERIFY2(editor.openMap(path, error), qPrintable(error));
        const auto &result = editor.document();
        verifyGeometry(result);
        QCOMPARE(result.sectors().size(), 1u);
        QVERIFY(result.sectorsAt({512, 512}).empty());
        QCOMPARE(result.sectorsAt({1408, 256}).size(), 1u);
        QCOMPARE(result.sprites().size(), 1u);
        QCOMPARE(result.sprites()[0].texture, 42);
        QCOMPARE(result.sprites()[0].position, QPointF(128, 896));
    }

    void testSeededEdits()
    {
        EditorFixture ui(128);
        auto &editor = ui.editor;
        MapDocument room;
        QVERIFY(room.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true));
        room.setPlayerStartPosition({512, 512});
        ui.loadRoom(room, MapEditor::Mode::Draw);
        editor.setDrawTool(MapEditor::DrawTool::Rectangle);
        std::mt19937 random(0xD00C);
        // Toggle cells along a strip. Neighbours create and remove shared portals.
        bool occupied[12]{};
        for (int step = 0; step < 200; ++step) {
            const auto cell = random() % 12;
            const double x = 1024 + cell * 256;
            editor.centerOn(x + 128, 512);
            if (occupied[cell]) {
                editor.setMode(MapEditor::Mode::Sectors);
                ui.click({x + 128, 512});
                editAndReplay(editor, [&] { ui.key(Qt::Key_Delete); });
            } else {
                editor.setMode(MapEditor::Mode::Draw);
                editAndReplay(editor, [&] {
                    ui.click({x, 0});
                    ui.click({x + 256, 1024});
                });
            }
            occupied[cell] = !occupied[cell];
            QCOMPARE(editor.document().sectorsAt({512, 512}).size(), 1u);
            for (int i = 0; i < 12; ++i) {
                QCOMPARE(editor.document().sectorsAt({1152.0 + i * 256, 512}).size(), occupied[i] ? 1u : 0u);
            }
        }
    }
};

QTEST_MAIN(GeometrySequencesTest)
#include "geometry_sequences_test.moc"
