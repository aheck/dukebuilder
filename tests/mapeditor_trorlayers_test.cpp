#include "gui_test_logging.h"
#include "mapeditor.h"

#include <QApplication>
#include <QMouseEvent>
#include <QtPlugin>

// A failed assertion in a helper must stop the current test, including helpers that return a value.
#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

#ifdef DUKE_BUILDER_STATIC_MINIMAL_PLUGIN
Q_IMPORT_PLUGIN(QMinimalIntegrationPlugin)
#endif

class MapEditorTrorLayersTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Install the minimal platform filter after Qt Test sets up its message handler.
        configureGuiTestPlatform();
    }

    void testTrorLayerSelectionAndActivation();
    void testBranchedTrorLayerGrouping();
};

void MapEditorTrorLayersTest::testTrorLayerSelectionAndActivation()
{
    MapEditor editor;
    editor.resize(1000, 800);
    editor.show();
    editor.setZoomPercent(200);
    const auto click = [&](QPointF point) {
        const QPoint local = editor.mapFromScene(point);
        const QPoint global = editor.viewport()->mapToGlobal(local);
        QMouseEvent press(QEvent::MouseButtonPress, local, global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &press);
        QMouseEvent release(QEvent::MouseButtonRelease, local, global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &release);
    };

    MapDocument layersMap;
    QString error;
    QVERIFY2(layersMap.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "TROR upper room");
    layersMap.setPlayerStartPosition({512, 512});
    QVERIFY2(layersMap.extendTror(0, true, 8192, error).has_value(), "TROR lower room");
    QVERIFY2(layersMap.addPolyline({{4096, 0}, {5120, 0}, {5120, 1024}, {4096, 1024}}, true, &error,
                                   std::set<MapDocument::SectorId>{}),
             "Layer panel unrelated room");
    auto lower = layersMap.sectors()[1];
    lower.floorstat |= 2;
    lower.floorheinum = 256;
    layersMap.setSector(1, lower);
    editor.recoverDocument(layersMap, {});
    QVERIFY2(editor.trorLayers().empty(), "Layer list starts hidden without a TROR selection");
    editor.setMode(MapEditor::Mode::Sectors);
    QVERIFY2(editor.setEditingScope(std::set<MapDocument::SectorId>{0}), "Layer panel upper scope");
    editor.centerOn(512, 512);
    click({512, 512});
    auto layers = editor.trorLayers();
    // Rows follow the TROR connection from the upper room to the lower room.
    QCOMPARE(layers.size(), 2u);
    QCOMPARE(layers[0].sectors, std::set<MapDocument::SectorId>{0});
    QCOMPARE(layers[1].sectors, std::set<MapDocument::SectorId>{1});
    QVERIFY(layers[0].active);
    QCOMPARE(layers[1].floorZ, lower.floorz + 1024);
    const auto camera = editor.mapToScene(editor.viewport()->rect().center());
    QVERIFY2(editor.activateTrorLayer(1), "Layer row activates lower layer");
    layers = editor.trorLayers();
    QCOMPARE(layers.size(), 2u);
    QVERIFY(layers[1].active);
    QVERIFY(editor.document() == layersMap);
    QCOMPARE(editor.undoStack()->count(), 0);
    QCOMPARE(editor.mapToScene(editor.viewport()->rect().center()), camera);
    editor.setMode(MapEditor::Mode::Vertices);
    click({0, 0});
    // Layer list persists when selecting a vertex
    QCOMPARE(editor.trorLayers().size(), 2);
    editor.clearEditingScope();
    layers = editor.trorLayers();
    QVERIFY2(layers.size() == 2 && !layers[0].active && !layers[1].active,
             "Show all preserves stack context and clears isolated layer");
    editor.setMode(MapEditor::Mode::Sectors);
    editor.centerOn(4608, 512);
    click({4608, 512});
    QVERIFY2(editor.trorLayers().empty(), "Selecting unrelated geometry hides layer list");
    editor.newMap();
    QVERIFY2(editor.trorLayers().empty(), "New map resets layer context");
}

void MapEditorTrorLayersTest::testBranchedTrorLayerGrouping()
{
    MapEditor editor;
    editor.resize(1000, 800);
    editor.show();
    editor.setZoomPercent(200);

    QString error;
    MapDocument branched;
    QVERIFY2(branched.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Branch first room");
    QVERIFY2(branched.addPolyline({{1024, 0}, {2048, 0}, {2048, 1024}, {1024, 1024}}, true), "Branch adjoining room");
    QVERIFY2(branched.extendTror(0, true, 8192, error).has_value(), "Branch first lower room");
    QVERIFY2(branched.extendTror(1, true, 8192, error).has_value(), "Branch second lower room");
    editor.recoverDocument(branched, {});
    editor.setMode(MapEditor::Mode::Sectors);
    QVERIFY2(editor.setEditingScope(std::set<MapDocument::SectorId>{0, 1}), "Branch active layer");
    const auto layers = editor.trorLayers();
    // Horizontally joined rooms share a row, with both lower connections retained.
    QCOMPARE(layers.size(), 3u);
    QCOMPARE(layers[0].sectors, std::set<MapDocument::SectorId>({0, 1}));
    QCOMPARE(layers[0].below, std::set<MapDocument::SectorId>({2, 3}));
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    MapEditorTrorLayersTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "mapeditor_trorlayers_test.moc"
