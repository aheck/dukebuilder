#include "effectlinks.h"
#include "gui_test_focus.h"
#include "gui_test_logging.h"
#include "editor_fixture.h"
#include "mapsave.h"

#include <QApplication>
#include <QCursor>
#include <QKeyEvent>
#include <QMainWindow>
#include <QMenuBar>
#include <QFocusEvent>
#include <QScrollBar>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QTemporaryDir>
#include <QInputDialog>
#include <QComboBox>
#include <QTimer>
#include <QGraphicsItem>
#include <QGraphicsSceneHoverEvent>
#include <QPainter>
#include <QStyleOptionGraphicsItem>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QJsonDocument>
#include <QFile>
#include <QPushButton>
#include <QMessageBox>
#include <QAbstractButton>
#include <QtPlugin>
#include <algorithm>

// A failed assertion in a helper must stop the current test, including helpers that return a value.
#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

#ifdef DUKE_BUILDER_STATIC_MINIMAL_PLUGIN
Q_IMPORT_PLUGIN(QMinimalIntegrationPlugin)
#endif

namespace {
MapDocument createSourceRoom()
{
    MapDocument source;
    QVERIFY2(source.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Create source room");
    source.setPlayerStartPosition({512, 512});
    source.setSectorFloorZ(0, -2048);
    source.setSectorCeilingZ(0, -16384);
    return source;
}
}

class MapEditorDrawingTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Install the minimal platform filter after Qt Test sets up its message handler.
        configureGuiTestPlatform();
    }

    void testEffectConnections()
    {
        auto doc = createSourceRoom();
        auto add = [&](int tile, int low, int high) {
            MapDocument::Sprite sprite;
            sprite.position = {128.0 + 80 * doc.sprites().size(), 256};
            sprite.texture = tile;
            sprite.lotag = low;
            sprite.hitag = high;
            sprite.sectorId = 0;
            const auto id = doc.addSprite(sprite.position);
            doc.setSprite(id, sprite);
            return id;
        };
        const auto trigger = add(146, 39, 0);
        const auto target = add(2, 42, 0);
        const auto entrance = add(1, 7, 42);
        add(1, 7, 42);
        const auto exit = add(1, 23, 42);
        add(1, 0, 42);
        add(1, 1, 42);
        add(1, 6, 42);
        add(1, 14, 42);
        const auto delay = add(1, 10, 42);

        EffectLinks::Selection selected;
        selected.sprites = {target};
        const auto links = EffectLinks::resolve(doc, selected);
        QCOMPARE(links.size(), 1u);
        QCOMPARE(links.front().from.position, doc.sprites()[trigger].position);
        QCOMPARE(links.front().to.sector, std::optional<size_t>(0));
        QVERIFY(links.front().directed);
        selected.sprites = {delay};
        QVERIFY(EffectLinks::resolve(doc, selected).empty());
        selected.sprites = {entrance, exit};
        const auto teleports = EffectLinks::resolve(doc, selected);
        QCOMPARE(teleports.size(), 3u);
        QCOMPARE(std::count_if(teleports.begin(), teleports.end(), [](const auto &link) {
            return !link.directed;
        }), 1);
        selected.sprites.clear();
        selected.sectors = {0};
        // The train needs a shared track sector in addition to the matching hitag.
        QCOMPARE(EffectLinks::resolve(doc, selected).size(), 5u);
        QVERIFY(doc.addPolyline({{1024, 0}, {2048, 0}, {2048, 1024}, {1024, 1024}}, true));
        QCOMPARE(EffectLinks::resolve(doc, selected).size(), 6u);
        QVERIFY(EffectLinks::resolve(doc, selected, {0}).empty());

        auto side = doc.walls()[0].forwardSide;
        side.texture = 663;
        side.lotag = 40;
        doc.setWallSide(0, false, side);
        selected.sectors.clear();
        selected.walls = {0};
        QCOMPARE(EffectLinks::resolve(doc, selected).size(), 1u);

        EditorFixture ui(256);
        ui.loadRoom(doc, MapEditor::Mode::Sectors);
        ui.click({512, 768});
        const auto items = ui.editor.scene()->selectedItems();
        QCOMPARE(items.size(), 1);
        auto render = [&]() {
            QImage image(ui.editor.viewport()->size(), QImage::Format_ARGB32);
            image.fill(Qt::black);
            QPainter painter(&image);
            ui.editor.render(&painter);
            return image;
        };
        const auto overlay = render();
        ui.editor.setEffectConnectionsVisible(false);
        QVERIFY(overlay != render());
        QCOMPARE(ui.editor.scene()->selectedItems(), items);
        ui.editor.scene()->clearSelection();
        const auto cleared = render();
        ui.editor.setEffectConnectionsVisible(true);
        QCOMPARE(render(), cleared);
    }

    void testWallExtrusion();
    void testExtrusionAltTap();
    void testShapeDrawingAndAdjacentRectangles();
    void testGeometryModesAndPasteConnections();
    void testSceneIndexAndZoom();
    void testSpriteThumbnailCache();
    void testVertexRendering();
    void testPanningAndFreeformWallAttachment();
    void testCopyAndPasteSprites();
    void testSpritePlacementOnRaisedAndSlopedFloors();
    void testEditOverlappingSectors();
    void testConnectSelectedTror_data();
    void testConnectSelectedTror();
    void testEditLinkedTrorLayers();
    void testAxisConstraints();
    void testSelectionAndFloatingPasteTransforms();
    void testKeyboardMovement();
    void testMoveSelectedVertices();
    void testSpriteInsertionAndEditing();
    void testFloatingSectorPaste();
    void testReferenceImageEditingAndPersistence();
};

void MapEditorDrawingTest::testExtrusionAltTap()
{
    // A standalone editor cannot reproduce the menu bar taking focus on Alt release.
    QMainWindow window;
    EditorFixture ui(256);
    auto *extrude = window.menuBar()->addMenu("&Edit")->addAction("Extrude Wall");
    QObject::connect(extrude, &QAction::triggered, &ui.editor, &MapEditor::startExtrusion);
    window.setCentralWidget(&ui.editor);
    window.resize(1000, 800);
    window.show();
    ui.editor.setFocus();
    QApplication::processEvents();
    ui.loadRoom(createSourceRoom(), MapEditor::Mode::Lines);
    QVERIFY(!ui.editor.canExtrudeSelection());
    ui.click({1024, 512});
    QVERIFY(ui.editor.canExtrudeSelection());
    ui.editor.setGeometryMode(MapEditor::GeometryMode::Independent);
    QVERIFY(!ui.editor.canExtrudeSelection());
    ui.editor.setGeometryMode(MapEditor::GeometryMode::Connect);
    extrude->trigger();
    ui.hover({1500, 512});
    QTest::keyClick(&ui.editor, Qt::Key_Alt);
    QApplication::processEvents();
    QVERIFY(ui.editor.hasFocus());
    ui.key(Qt::Key_Return);
    QCOMPARE(ui.editor.document().sectors().size(), 2u);
    QVERIFY(!ui.editor.document().sectorsAt({1520, 512}).empty());
}

void MapEditorDrawingTest::testWallExtrusion()
{
    EditorFixture ui(256);
    auto &editor = ui.editor;
    auto room = createSourceRoom();
    room.setSectorFloorTexture(0, 42);
    room.setSectorLotag(0, 9);
    QVERIFY(room.splitWall(1, {1024, 512}));
    ui.loadRoom(room, MapEditor::Mode::Lines);
    ui.click({1024, 256});
    ui.key(Qt::Key_E);
    for (const auto x : {512, 1024, 1088}) {
        ui.hover({qreal(x), 256});
        ui.key(Qt::Key_Return);
        QVERIFY(editor.document() == room);
    }

    ui.hover({1792, 384});
    ui.key(Qt::Key_Escape);
    ui.key(Qt::Key_Return);
    QVERIFY(editor.document() == room);

    QTest::keyClick(editor.viewport(), Qt::Key_E);
    ui.hover({1500, 384});
    QVERIFY(editor.document() == room);
    ui.click({1500, 384});
    const auto first = editor.document();
    QCOMPARE(first.sectors().size(), 2u);
    const auto rooms = first.sectorsAt({1500, 256});
    QCOMPARE(rooms.size(), 1u);
    const auto added = rooms.front();
    QCOMPARE(first.sectors()[added].floorTexture, 42);
    QCOMPARE(first.sectors()[added].floorz, -2048);
    QCOMPARE(first.sectors()[added].lotag, 0);
    QVERIFY(first.sectorsAt({1540, 256}).empty());
    QVERIFY(first.sectorsAt({1400, 768}).empty());
    QCOMPARE(first.sectorsAt({1024, 256}).size(), 2u);

    // Reuse the automatically selected end wall, then undo both steps.
    ui.key(Qt::Key_E);
    ui.hover({1976, 256}, Qt::AltModifier);
    QVERIFY(editor.document() == first);
    ui.click({1976, 256}, Qt::AltModifier);
    QVERIFY(!editor.document().sectorsAt({1950, 256}).empty());
    QVERIFY(editor.document().sectorsAt({2010, 256}).empty());
    QCOMPARE(editor.document().sectors().size(), 3u);
    editor.undo();
    QVERIFY(editor.document() == first);
    editor.undo();
    QVERIFY(editor.document() == room);

    // Crossing another room fails, but stopping on its boundary connects both ends.
    auto pair = createSourceRoom();
    QVERIFY(pair.addPolyline({{2048, 0}, {3072, 0}, {3072, 1024}, {2048, 1024}}, true));
    ui.loadRoom(pair, MapEditor::Mode::Lines);
    ui.click({1024, 512});
    ui.key(Qt::Key_E);
    ui.hover({2304, 512});
    ui.key(Qt::Key_Return);
    QVERIFY(editor.document() == pair);
    ui.hover({2048, 512});
    ui.key(Qt::Key_Return);
    QCOMPARE(editor.document().sectors().size(), 3u);
    QCOMPARE(std::count_if(editor.document().walls().begin(), editor.document().walls().end(),
                           [](const auto &wall) { return wall.isTwoSided(); }), 2);

    // A diagonal wall moves by the same rounded normal at both endpoints.
    MapDocument triangle;
    QVERIFY(triangle.addPolyline({{0, 0}, {1024, 0}, {0, 1024}}, true));
    ui.loadRoom(triangle, MapEditor::Mode::Lines);
    ui.click({512, 512});
    ui.key(Qt::Key_E);
    ui.hover({768, 640});
    ui.key(Qt::Key_Return);
    QCOMPARE(editor.document().sectors().size(), 2u);
    QVERIFY(!editor.document().sectorsAt({1205, 181}).empty());
    QVERIFY(!editor.document().sectorsAt({181, 1205}).empty());
}

void MapEditorDrawingTest::testShapeDrawingAndAdjacentRectangles()
{
    EditorFixture ui;
    auto &editor = ui.editor;

    // Shape tools preview without changing the map, then commit one undo step.
    editor.centerOn(0, 0);
    QApplication::processEvents();
    for (const auto tool :
         {MapEditor::DrawTool::Rectangle, MapEditor::DrawTool::Circle, MapEditor::DrawTool::Polygon}) {
        editor.newMap();
        editor.setDrawTool(tool);
        editor.setShapeSides(tool == MapEditor::DrawTool::Circle ? 16 : 5);
        ui.click({0, 0});
        QVERIFY2(editor.document().sectors().empty() && !editor.drawingPoints().empty(),
                 "Shape anchor only starts a preview");
        QVERIFY2(!editor.canAutosave(), "Do not recover a shape anchor as a freeform drawing");
        ui.click({0, 0});
        QVERIFY2(editor.document().sectors().empty() && !editor.drawingPoints().empty(),
                 "Degenerate shape remains adjustable");
        ui.click({1024, 1024});
        QVERIFY2(editor.document().sectors().size() == 1 && editor.drawingPoints().empty(),
                 "Second shape click creates a sector");
        const auto count = tool == MapEditor::DrawTool::Rectangle ? 4u : tool == MapEditor::DrawTool::Circle ? 16u : 5u;
        // Shape has requested wall count
        QCOMPARE(editor.document().walls().size(), count);
        // Shape creates one undo entry
        QCOMPARE(editor.undoStack()->count(), 1);
        editor.undo();
        QVERIFY2(editor.document().sectors().empty(), "Undo removes the complete shape");
        editor.redo();
        // Redo restores the complete shape
        QCOMPARE(editor.document().walls().size(), count);
        ui.click({-2048, -2048});
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(&editor, &escape);
        QVERIFY2(editor.drawingPoints().empty() && editor.document().walls().size() == count,
                 "Escape cancels only the shape preview");
    }
    editor.newMap();
    editor.setDrawTool(MapEditor::DrawTool::Freeform);

    editor.setDrawTool(MapEditor::DrawTool::Rectangle);
    auto *gridScene = static_cast<MapScene *>(editor.scene());
    gridScene->setGridAngle(0.4);
    ui.click({0, 0});
    ui.click(gridScene->fromGrid({1024, 512}), Qt::ShiftModifier);
    // Rotated square is created
    QCOMPARE(editor.document().walls().size(), 4);
    const auto &square = editor.document().vertices();
    const auto edgeA = square[1].position - square[0].position;
    const auto edgeB = square[2].position - square[1].position;
    QVERIFY2(std::abs(QPointF::dotProduct(edgeA, edgeB)) < 0.01
                 && std::abs(QLineF({}, edgeA).length() - QLineF({}, edgeB).length()) < 0.01,
             "Shift rectangle keeps equal perpendicular sides on rotated grid");
    gridScene->setGridAngle(0);
    editor.newMap();
    ui.click({0, 0});
    ui.click({1024, 1024});
    ui.click({1024, 0});
    ui.click({2048, 1024});
    // Rectangle attaches to neighboring sector
    QCOMPARE(editor.document().sectors().size(), 2);
    QVERIFY2(std::count_if(editor.document().walls().begin(), editor.document().walls().end(),
                           [](const auto &wall) {
                               return wall.forwardSector && wall.reverseSector;
                           })
                 == 1,
             "Adjacent rectangles share a portal wall");
    editor.newMap();
    editor.setDrawTool(MapEditor::DrawTool::Freeform);
}

void MapEditorDrawingTest::testGeometryModesAndPasteConnections()
{
    const auto source = createSourceRoom();

    EditorFixture ui;
    auto &modes = ui.editor;
    // Connect is the default
    QCOMPARE(modes.geometryMode(), MapEditor::GeometryMode::Connect);
    for (auto tool : {MapEditor::DrawTool::Freeform, MapEditor::DrawTool::Rectangle, MapEditor::DrawTool::Circle,
                      MapEditor::DrawTool::Polygon}) {
        modes.recoverDocument(source, {});
        modes.setMode(MapEditor::Mode::Draw);
        modes.setGeometryMode(MapEditor::GeometryMode::Independent);
        modes.setDrawTool(tool);
        modes.setZoomPercent(400);
        modes.centerOn(512, 512);
        QApplication::processEvents();
        if (tool == MapEditor::DrawTool::Freeform) {
            ui.click({0, 0});
            ui.click({1024, 0});
            ui.click({1024, 1024});
            ui.click({0, 1024});
            ui.click({0, 0});
        } else {
            ui.click({512, 512});
            ui.click({768, 768});
        }
        QVERIFY2(modes.document().sectors().size() == 2 && modes.document().sectors()[0] == source.sectors()[0],
                 "Every drawing tool leaves existing sectors intact in Independent mode");
        QVERIFY2(modes.document().vertices().size() > source.vertices().size(),
                 "Independent drawing creates fresh vertices");
        modes.undo();
        QVERIFY2(modes.document() == source, "Independent drawing is one undo step");
    }
    modes.setDrawTool(MapEditor::DrawTool::Rectangle);
    modes.setGeometryMode(MapEditor::GeometryMode::Connect);
    ui.click({1024, 0});
    ui.click({2048, 1024});
    QVERIFY2(std::count_if(modes.document().walls().begin(), modes.document().walls().end(),
                           [](const auto &w) {
                               return w.isTwoSided();
                           })
                 == 1,
             "Connect drawing joins the existing room");

    auto stacked = source;
    QString error;
    QVERIFY2(stacked.pasteSectors(source, {}, error), "Height overlap fixture");
    stacked.setSectorCeilingZ(1, -32768);
    stacked.setSectorFloorZ(1, -24576);
    QVERIFY2(stacked.pasteSectors(source, {}, error), "Same-height overlap fixture");
    modes.recoverDocument(stacked, {});
    modes.setMode(MapEditor::Mode::Sectors);
    const auto sectorItem = [&](int id) -> QGraphicsItem * {
        for (auto *item : modes.scene()->items()) {
            if (item->data(Qt::UserRole + 2).isValid() && item->data(Qt::UserRole + 2).toInt() == id) {
                return item;
            }
        }
        QFAIL("Sector item missing");
    };
    sectorItem(0)->setSelected(true);
    modes.focusSelectedHeightRange();
    QVERIFY2(sectorItem(1)->isVisible() && !sectorItem(1)->isEnabled() && sectorItem(1)->opacity() < 1,
             "Height focus dims and disables other heights");
    QVERIFY2(sectorItem(0)->isEnabled() && sectorItem(2)->isEnabled(),
             "Height focus keeps same-height overlaps editable");
    sectorItem(2)->setSelected(true);
    modes.hideSelectedSectors();
    QVERIFY2(!sectorItem(2)->isVisible() && !modes.editingScope()->count(2),
             "Explicitly hidden sectors disappear and leave editing scope");
    modes.showHiddenSectors();
    QVERIFY2(sectorItem(2)->isVisible() && sectorItem(2)->isEnabled() && !sectorItem(1)->isEnabled(),
             "Show hidden restores sectors without clearing height focus");
    modes.toggleSectorIsolation();
    QVERIFY2(!modes.editingScope(), "Isolation toggle restores the previous view");
    QVERIFY2(modes.document() == stacked && modes.undoStack()->count() == 0, "Visibility controls never edit map data");

    // The overlap dialog previews a candidate without changing selection,
    // and can hide precisely that sector even at identical heights.
    bool previewed = false;
    bool actionAvailable = false;
    QTimer chooserTimer;
    QObject::connect(&chooserTimer, &QTimer::timeout, [&] {
        auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
        if (!dialog || dialog->windowTitle() != "Choose edit target") {
            return;
        }
        const auto choices = dialog->comboBoxItems();
        for (const auto &choice : choices) {
            if (choice.startsWith("Sector 2 ")) {
                dialog->setTextValue(choice);
            }
        }
        for (auto *item : modes.scene()->items()) {
            if (item->zValue() == 25 && !item->boundingRect().isEmpty()) {
                previewed = true;
            }
        }
        auto *action = dialog->findChild<QComboBox *>("OverlapAction");
        if (!action) {
            dialog->reject();
            return;
        }
        actionAvailable = true;
        action->setCurrentIndex(1);
        dialog->accept();
    });
    modes.centerOn(512, 512);
    QApplication::processEvents();
    chooserTimer.start(1);
    ui.click({512, 512});
    chooserTimer.stop();
    QVERIFY2(actionAvailable, "Overlap chooser offers sector actions");
    QVERIFY2(previewed && !sectorItem(2)->isVisible() && sectorItem(0)->isVisible(),
             "Overlap chooser previews and hides only the chosen sector");
    QVERIFY2(modes.document() == stacked, "Overlap preview and hide leave geometry unchanged");
    modes.showHiddenSectors();

    for (bool independent : {true, false}) {
        modes.recoverDocument(source, {});
        modes.setMode(MapEditor::Mode::Sectors);
        modes.setGeometryMode(MapEditor::GeometryMode::Connect);
        sectorItem(0)->setSelected(true);
        modes.copySelectedSectors();
        modes.centerOn(1024, 512);
        QApplication::processEvents();
        QCursor::setPos(modes.viewport()->mapToGlobal(modes.mapFromScene({1024, 0})));
        modes.pasteCopiedSectors();
        QVERIFY2(modes.hasFloatingPaste(), "Paste preview is pending");
        modes.setGeometryMode(independent ? MapEditor::GeometryMode::Independent : MapEditor::GeometryMode::Connect);
        QVERIFY2(modes.hasFloatingPaste(), "Connection choice can change during paste preview");
        modes.setMode(MapEditor::Mode::Draw);
        QVERIFY2(!modes.hasFloatingPaste()
                     && std::count_if(modes.document().walls().begin(), modes.document().walls().end(),
                                      [](const auto &w) {
                                          return w.isTwoSided();
                                      })
                            == (independent ? 0 : 1),
                 "Paste honors the connection choice at placement");
        modes.undo();
        QVERIFY2(modes.document() == source, "Connected and independent paste both undo atomically");
    }
}

void MapEditorDrawingTest::testSceneIndexAndZoom()
{
    const auto source = createSourceRoom();

    MapEditor indexed;
    indexed.resize(1000, 800);
    indexed.show();
    auto fixture = source;
    fixture.addSprite({256, 256});
    indexed.recoverDocument(fixture, {});
    QApplication::processEvents();
    std::vector<std::pair<QGraphicsItem *, QSizeF>> fixedSizes;
    for (auto *item : indexed.scene()->items()) {
        QVERIFY2(!item->flags().testFlag(QGraphicsItem::ItemIgnoresTransformations),
                 "Map items participate in the scene spatial index");
        if (item->scale() != 1.0) {
            fixedSizes.push_back(
                {item, item->deviceTransform(indexed.viewportTransform()).mapRect(item->boundingRect()).size()});
        }
    }
    // Wall markers, vertices, sprite and player start compensate for zoom
    QCOMPARE(fixedSizes.size(), fixture.walls().size() + fixture.vertices().size() + 2);
    const auto checkSizesAndPicking = [&] {
        QApplication::processEvents();
        for (const auto &[item, size] : fixedSizes) {
            const auto actual = item->deviceTransform(indexed.viewportTransform()).mapRect(item->boundingRect()).size();
            QVERIFY2(std::abs(actual.width() - size.width()) < 0.001
                         && std::abs(actual.height() - size.height()) < 0.001,
                     "Screen-sized item bounds stay constant across zoom changes");
            if (item->isVisible()) {
                const auto hits = indexed.scene()->items(item->sceneBoundingRect(), Qt::IntersectsItemBoundingRect,
                                                         Qt::DescendingOrder, indexed.viewportTransform());
                QVERIFY2(hits.contains(item), "Spatial index finds resized screen-sized items");
            }
        }
    };
    for (qreal zoom : {25.0, 100.0, 400.0}) {
        indexed.setZoomPercent(zoom);
        checkSizesAndPicking();
    }
    const auto center = indexed.viewport()->rect().center();
    QWheelEvent wheel(QPointF(center), QPointF(indexed.viewport()->mapToGlobal(center)), {}, {0, 120}, Qt::NoButton,
                      Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(indexed.viewport(), &wheel);
    checkSizesAndPicking();
    // Rebuilding after an edit replaces the cached item list at the current zoom.
    indexed.recoverDocument(fixture, {});
    for (auto *item : indexed.scene()->items()) {
        if (item->scale() != 1.0) {
            QVERIFY2(std::abs(item->scale() * indexed.transform().m11() - 1.0) < 0.00001,
                     "Rebuilt items inherit the current inverse zoom");
        }
    }
}

void MapEditorDrawingTest::testSpriteThumbnailCache()
{
    const auto source = createSourceRoom();

    MapEditor thumbnails;
    thumbnails.setTextureResolver([](int tile, int) {
        QImage image(32, 32, QImage::Format_RGB32);
        image.fill(tile == 1 ? Qt::green : Qt::red);
        return image;
    });
    auto fixture = source;
    const auto spriteId = fixture.addSprite({256, 256});
    fixture.setSpriteTexture(spriteId, 0);
    thumbnails.recoverDocument(fixture, {});
    const auto spriteItem = [&]() -> QGraphicsItem * {
        for (auto *item : thumbnails.scene()->items()) {
            if (item->data(Qt::UserRole + 3).isValid()) {
                return item;
            }
        }
        return nullptr;
    };
    const auto render = [&](int dpr) {
        QImage image(100 * dpr, 100 * dpr, QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(dpr);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.translate(50, 50);
        QStyleOptionGraphicsItem option;
        QVERIFY2(spriteItem(), "Sprite preview item exists");
        spriteItem()->paint(&painter, &option, nullptr);
        painter.end();
        return image;
    };
    for (int dpr : {1, 2}) {
        thumbnails.setMode(MapEditor::Mode::Draw);
        const auto inactive = render(dpr);
        const auto gray = inactive.pixelColor(50 * dpr, 50 * dpr);
        QVERIFY2(gray.red() == gray.green() && gray.green() == gray.blue(),
                 "Inactive cached sprite preview is grayscale");
        thumbnails.setMode(MapEditor::Mode::Sprites);
        const auto normal = render(dpr);
        // Active cached sprite preview is colored at each display density
        QCOMPARE(normal.pixelColor(50 * dpr, 50 * dpr), QColor(Qt::red));
        // Repeated cached sprite painting is stable
        QCOMPARE(render(dpr), normal);
        QGraphicsSceneHoverEvent enter(QEvent::GraphicsSceneHoverEnter);
        thumbnails.scene()->sendEvent(spriteItem(), &enter);
        QVERIFY2(render(dpr) != normal, "Cached sprite hover appearance updates");
        QGraphicsSceneHoverEvent leave(QEvent::GraphicsSceneHoverLeave);
        thumbnails.scene()->sendEvent(spriteItem(), &leave);
        spriteItem()->setSelected(true);
        QVERIFY2(render(dpr) != normal, "Cached sprite selection appearance updates");
        spriteItem()->setSelected(false);
        // Leaving hover and selection restores cached appearance
        QCOMPARE(render(dpr), normal);
    }
    spriteItem()->setSelected(true);
    thumbnails.setSelectedProperty(MapEditor::Property::Texture, 1);
    // Texture changes use fresh cached artwork
    QCOMPARE(render(1).pixelColor(50, 50), QColor(Qt::green));
    const auto facingRight = render(1);
    thumbnails.setSelectedProperty(MapEditor::Property::Angle, 90);
    QVERIFY2(render(1) != facingRight, "Angle changes use the correct cached direction arrow");
}

void MapEditorDrawingTest::testVertexRendering()
{
    const auto source = createSourceRoom();

    MapEditor vertices;
    vertices.recoverDocument(source, {});
    vertices.setMode(MapEditor::Mode::Vertices);
    QGraphicsItem *vertex = nullptr;
    for (auto *item : vertices.scene()->items()) {
        if (item->data(Qt::UserRole).isValid()) {
            vertex = item;
            break;
        }
    }
    QVERIFY2(vertex, "Vertex preview item exists");
    const auto render = [&](int dpr) {
        QImage image(20 * dpr, 20 * dpr, QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(dpr);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.translate(10, 10);
        QStyleOptionGraphicsItem option;
        vertex->paint(&painter, &option, nullptr);
        painter.end();
        return image;
    };
    for (int dpr : {1, 2}) {
        const auto normal = render(dpr);
        // Cached vertex retains its normal color at each display density
        QCOMPARE(normal.pixelColor(10 * dpr, 10 * dpr), QColor(255, 190, 72));
        QGraphicsSceneHoverEvent enter(QEvent::GraphicsSceneHoverEnter);
        vertices.scene()->sendEvent(vertex, &enter);
        const auto hovered = render(dpr);
        // Cached vertex hover color updates
        QCOMPARE(hovered.pixelColor(10 * dpr, 10 * dpr), QColor(80, 210, 255));
        QVERIFY2(hovered.pixelColor(14 * dpr, 10 * dpr).alpha() > normal.pixelColor(14 * dpr, 10 * dpr).alpha(),
                 "Hovered vertex has a larger visible radius");
        vertex->setSelected(true);
        // Cached vertex selection overrides hover
        QCOMPARE(render(dpr).pixelColor(10 * dpr, 10 * dpr), QColor(255, 110, 92));
        vertex->setSelected(false);
        QGraphicsSceneHoverEvent leave(QEvent::GraphicsSceneHoverLeave);
        vertices.scene()->sendEvent(vertex, &leave);
        // Vertex returns to its normal cached appearance
        QCOMPARE(render(dpr), normal);
    }
}

void MapEditorDrawingTest::testPanningAndFreeformWallAttachment()
{
    EditorFixture ui;
    auto &editor = ui.editor;
    const auto source = createSourceRoom();

    ui.loadRoom(source, MapEditor::Mode::Draw, {768, 512});
    QApplication::processEvents();

    // Panning must not place drawing points or change map history.
    const auto pan = [&](Qt::MouseButton button, bool space) {
        const QPoint start(400, 300), end(440, 330);
        const int horizontal = editor.horizontalScrollBar()->value();
        const int vertical = editor.verticalScrollBar()->value();
        if (space) {
            QKeyEvent key(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
            QApplication::sendEvent(&editor, &key);
        }
        QMouseEvent press(QEvent::MouseButtonPress, start, editor.viewport()->mapToGlobal(start), button, button,
                          Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &press);
        if (space) {
            QKeyEvent key(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
            QApplication::sendEvent(&editor, &key);
        }
        QMouseEvent move(QEvent::MouseMove, end, editor.viewport()->mapToGlobal(end), Qt::NoButton, button,
                         Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &move);
        QVERIFY2(editor.horizontalScrollBar()->value() == horizontal - 40
                     && editor.verticalScrollBar()->value() == vertical - 30,
                 "Both pan bindings move the viewport, even if Space is released first");
        QMouseEvent release(QEvent::MouseButtonRelease, end, editor.viewport()->mapToGlobal(end), button, Qt::NoButton,
                            Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &release);
        // Mouse release ends panning
        QCOMPARE(editor.cursor().shape(), Qt::CrossCursor);
        QVERIFY2(editor.document() == source && editor.drawingPoints().empty() && editor.undoStack()->count() == 0,
                 "Panning leaves geometry and history unchanged");
    };
    pan(Qt::LeftButton, true);
    pan(Qt::MiddleButton, false);
    QKeyEvent heldSpace(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
    QApplication::sendEvent(&editor, &heldSpace);
    QFocusEvent focusOut(QEvent::FocusOut);
    QApplication::sendEvent(&editor, &focusOut);
    editor.centerOn(768, 512);

    ui.click({1024, 256});
    ui.click({1536, 256});
    ui.click({1536, 768});
    QVERIFY2(editor.document() == source && editor.drawingPoints().size() == 3,
             "Drawing preview does not change the existing wall");
    ui.click({1024, 768});
    QVERIFY2(editor.drawingPoints().empty() && editor.document().sectors().size() == 2,
             "Clicking back on the wall completes the room without retracing or Enter");
    // No overlapping closing wall
    QCOMPARE(editor.document().walls().size(), 9);
    QVERIFY2(std::count_if(editor.document().walls().begin(), editor.document().walls().end(),
                           [](const auto &wall) {
                               return wall.isTwoSided();
                           })
                 == 1,
             "The shared segment becomes a portal");
    QVERIFY2(editor.document().sectors()[1].floorz == -2048 && editor.document().sectors()[1].ceilingz == -16384,
             "Attachment shares the source room's vertical opening");
    // Attachment is one undo operation
    QCOMPARE(editor.undoStack()->count(), 1);
    const auto attached = editor.document();
    editor.undo();
    QVERIFY2(editor.document() == source, "Undo removes the room and both wall splits");
    editor.redo();
    QVERIFY2(editor.document() == attached, "Redo restores portal and room");

    QTemporaryDir directory;
    QVERIFY2(directory.isValid(), "Create temporary directory");
    QString error;
    const auto path = directory.filePath("attached.map");
    QVERIFY2(editor.saveMap(path, error), qPrintable(error));
    MapDocument reopened;
    QVERIFY2(reopened.openMap(path, error), qPrintable(error));
    QVERIFY2(reopened.sectors().size() == 2 && reopened.walls().size() == 9
                 && std::count_if(reopened.walls().begin(), reopened.walls().end(),
                                  [](const auto &wall) {
                                      return wall.isTwoSided();
                                  })
                        == 1,
             "Saved map retains one shared portal rather than two solid walls");

    editor.undo();
    ui.click({1024, 256});
    ui.click({1536, 256});
    QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(&editor, &cancel);
    QVERIFY2(editor.drawingPoints().empty() && editor.document() == source,
             "Cancelling an attachment leaves the source wall unchanged");
}

void MapEditorDrawingTest::testCopyAndPasteSprites()
{
    EditorFixture ui;
    auto &editor = ui.editor;

    MapDocument spriteMap;
    QVERIFY2(spriteMap.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Create sprite-copy test room");
    auto firstSprite = MapDocument::Sprite{};
    firstSprite.position = {128, 128};
    firstSprite.z = -2048;
    firstSprite.texture = 1680;
    firstSprite.hitag = 17;
    firstSprite.lotag = 2;
    firstSprite.palette = 3;
    firstSprite.sectorId = 0;
    auto secondSprite = firstSprite;
    secondSprite.position = {384, 384};
    secondSprite.texture = 2000;
    secondSprite.lotag = 3;
    const auto firstId = spriteMap.addSprite(firstSprite.position);
    spriteMap.setSprite(firstId, firstSprite);
    const auto secondId = spriteMap.addSprite(secondSprite.position);
    spriteMap.setSprite(secondId, secondSprite);
    editor.recoverDocument(spriteMap, {});
    editor.setMode(MapEditor::Mode::Sprites);
    ui.click(firstSprite.position);
    ui.click(secondSprite.position, Qt::ShiftModifier);
    QKeyEvent copy(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier);
    QApplication::sendEvent(&editor, &copy);
    QKeyEvent paste(QEvent::KeyPress, Qt::Key_V, Qt::ControlModifier);
    QApplication::sendEvent(&editor, &paste);
    // Pasting duplicates all selected sprites
    QCOMPARE(editor.document().sprites().size(), 4);
    const auto &pastedFirst = editor.document().sprites()[2];
    const auto &pastedSecond = editor.document().sprites()[3];
    auto expectedFirst = firstSprite;
    auto expectedSecond = secondSprite;
    expectedFirst.position += QPointF(256, 256);
    expectedSecond.position += QPointF(256, 256);
    QVERIFY2(pastedFirst == expectedFirst && pastedSecond == expectedSecond,
             "Pasted sprites preserve their spacing and offset by one grid cell");
    editor.undo();
    // Undo removes the pasted sprites together
    QCOMPARE(editor.document().sprites().size(), 2);
    editor.redo();
    // Redo restores the pasted sprites
    QCOMPARE(editor.document().sprites().size(), 4);
}

void MapEditorDrawingTest::testSpritePlacementOnRaisedAndSlopedFloors()
{
    EditorFixture ui;
    auto &editor = ui.editor;

    MapDocument raisedFloorMap;
    QVERIFY2(raisedFloorMap.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true),
             "Create raised-floor sprite test room");
    auto raisedFloor = raisedFloorMap.sectors()[0];
    raisedFloor.floorz = -2048;
    raisedFloorMap.setSector(0, raisedFloor);
    editor.recoverDocument(raisedFloorMap, {});
    editor.setMode(MapEditor::Mode::Sprites);
    ui.rightClick({512, 512});
    QVERIFY2(editor.document().sprites().size() == 1 && editor.document().sprites()[0].z == -2048
                 && editor.document().sprites()[0].sectorId == 0,
             "New sprites inherit the flat floor height and sector at their placement point");

    raisedFloor.floorstat |= 2;
    raisedFloor.floorheinum = 256;
    raisedFloorMap.setSector(0, raisedFloor);
    editor.recoverDocument(raisedFloorMap, {});
    editor.setMode(MapEditor::Mode::Sprites);
    ui.rightClick({512, 512});
    QVERIFY2(editor.document().sprites().size() == 1 && editor.document().sprites()[0].z == -1536,
             "New sprites follow the local height of a sloped floor");
}

void MapEditorDrawingTest::testEditOverlappingSectors()
{
    EditorFixture ui;
    auto &editor = ui.editor;
    QString error;
    const auto source = createSourceRoom();

    MapDocument stacked = source;
    QVERIFY2(stacked.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true, &error,
                                 std::set<MapDocument::SectorId>{}),
             "Create independent overlapping fixture");
    stacked.setSectorCeilingZ(1, -32768);
    stacked.setSectorFloorZ(1, -24576);
    editor.recoverDocument(stacked, {});
    editor.setMode(MapEditor::Mode::Draw);
    QString scopeStatus;
    editor.editingScopeChanged = [&](const QString &text) {
        scopeStatus = text;
    };
    editor.centerOn(512, 512);
    QApplication::processEvents();
    const auto choose = [&](int index, const std::function<void()> &operation) {
        bool prompted = false;
        bool choiceAvailable = false;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, [&] {
            auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
            if (!dialog) {
                return;
            }
            prompted = true;
            if (index < 0) {
                dialog->reject();
            } else if (index >= dialog->comboBoxItems().size()) {
                dialog->reject();
            } else {
                choiceAvailable = true;
                dialog->setTextValue(dialog->comboBoxItems()[index]);
                dialog->accept();
            }
        });
        timer.start(1);
        operation();
        timer.stop();
        QVERIFY2(prompted, "Ambiguous target prompts instead of guessing");
        QVERIFY2(index < 0 || choiceAvailable, "Target choice exists");
    };
    choose(-1, [&] {
        ui.click({512, 0});
    });
    QVERIFY2(editor.document() == stacked && editor.drawingPoints().empty(),
             "Cancelled target chooser changes nothing");
    choose(0, [&] {
        ui.click({512, 0});
    });
    ui.click({512, 1024});
    QVERIFY2(editor.document().sectors().size() == 3 && editor.document().sectors()[1] == stacked.sectors()[1],
             "Scoped UI drawing splits lower room only");
    for (auto w : stacked.sectors()[1].walls) {
        QVERIFY2(editor.document().walls()[w] == stacked.walls()[w], "UI drawing preserves upper wall");
    }
    // Scoped drawing and boundary splits form one undo command
    QCOMPARE(editor.undoStack()->count(), 1);
    const auto split = editor.document();
    editor.undo();
    QVERIFY2(editor.document() == stacked && scopeStatus == "1 editable sector(s)",
             "Undo restores independent overlapping topology and scope");
    editor.redo();
    QVERIFY2(editor.document() == split && scopeStatus == "2 editable sector(s)",
             "Redo restores only intended edit and both child sectors in scope");

    editor.recoverDocument(stacked, {});
    editor.setMode(MapEditor::Mode::Vertices);
    bool heightPrompted = false;
    qsizetype fieldCount = 0;
    QTimer heightTimer;
    QObject::connect(&heightTimer, &QTimer::timeout, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog || !dialog->windowTitle().startsWith("Editable height")) {
            return;
        }
        auto fields = dialog->findChildren<QSpinBox *>();
        fieldCount = fields.size();
        if (fieldCount != 2) {
            dialog->reject();
            return;
        }
        fields[0]->setValue(-32768);
        fields[1]->setValue(-24576);
        heightPrompted = true;
        dialog->accept();
    });
    heightTimer.start(1);
    editor.filterEditingHeight();
    heightTimer.stop();
    QCOMPARE(fieldCount, 2);
    QVERIFY2(heightPrompted && editor.document() == stacked && editor.undoStack()->count() == 0,
             "Height filtering is view state, not a map edit");
    ui.click({0, 0});
    // Scope makes coincident vertex selection unambiguous
    QCOMPARE(editor.scene()->selectedItems().size(), 1);
    ui.drag({0, 0}, {-256, 0});
    QVERIFY2(editor.document().sectors()[0] == stacked.sectors()[0], "Dragging upper geometry keeps lower boundary");
    for (auto v : stacked.sectors()[0].vertices) {
        QVERIFY2(editor.document().vertices()[v] == stacked.vertices()[v],
                 "Dragging upper vertex leaves coincident lower vertex unchanged");
    }
    QVERIFY2(!(editor.document() == stacked), "Intended upper vertex moved");
    editor.undo();
    QVERIFY2(editor.document() == stacked, "Vertex move undo restores map");
    QVERIFY2(editor.setEditingScope(std::set<MapDocument::SectorId>{1}), "Restore upper editing scope");
    ui.click({0, 0});
    ui.drag({0, 0}, {1024, 1024});
    QVERIFY2(editor.document() == stacked, "Invalid collapsing drag is rolled back instead of deleting geometry");
    editor.recoverDocument(stacked, {});
    editor.setMode(MapEditor::Mode::Sprites);
    choose(1, [&] {
        ui.rightClick({768, 768});
    });
    QVERIFY2(editor.document().sprites().size() == 1 && editor.document().sprites()[0].sectorId == 1
                 && editor.document().sprites()[0].z == -24576,
             "Sprite placement resolves overlapping sector and inherits its floor");
    editor.editingScopeChanged = {};
}

void MapEditorDrawingTest::testConnectSelectedTror_data()
{
    QTest::addColumn<int>("first");
    QTest::addColumn<bool>("confirm");
    QTest::newRow("upper first") << 0 << true;
    QTest::newRow("lower first") << 1 << true;
    QTest::newRow("cancel") << 0 << false;
}

void MapEditorDrawingTest::testConnectSelectedTror()
{
    QFETCH(int, first);
    QFETCH(bool, confirm);
    EditorFixture ui;
    auto &editor = ui.editor;
    QString error;
    auto rooms = createSourceRoom();
    QVERIFY2(rooms.extendTror(0, true, 8192, error) == 1, qPrintable(error));
    const auto linked = rooms;
    QVERIFY2(rooms.disconnectTror(0, true, error), qPrintable(error));
    if (!confirm) {
        // Joining would repurpose these fields for bunch IDs and wall links.
        auto upper = rooms.sectors()[0];
        upper.floorxpanning = 42;
        rooms.setSector(0, upper);
        const auto wall = upper.walls.front();
        auto side = rooms.walls()[wall].forwardSide;
        side.extra = 17;
        rooms.setWallSide(wall, false, side);
    }
    editor.recoverDocument(rooms, {});
    editor.setMode(MapEditor::Mode::Sectors);

    // The rooms overlap exactly, so select their scene items in a known order.
    for (int id : {first, 1 - first}) {
        for (auto *item : editor.scene()->items()) {
            const auto sector = item->data(Qt::UserRole + 2);
            if (sector.isValid() && sector.toInt() == id) {
                item->setSelected(true);
                break;
            }
        }
    }
    QVERIFY(editor.canJoinSelectedSectors());

    bool prompted = false;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &editor, [&] {
        if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            prompted = true;
            dialog->button(confirm ? QMessageBox::Yes : QMessageBox::No)->click();
        }
    });
    timer.start(0);
    editor.connectSelectedTror();
    QVERIFY(prompted);
    if (!confirm) {
        QVERIFY(editor.document() == rooms);
        QCOMPARE(editor.undoStack()->count(), 0);
        return;
    }
    QCOMPARE(editor.undoStack()->index(), 1);
    QVERIFY(editor.document() == linked);
    editor.undo();
    QVERIFY(editor.document() == rooms);
    editor.redo();
    QVERIFY(editor.document() == linked);
}

void MapEditorDrawingTest::testEditLinkedTrorLayers()
{
    EditorFixture ui;
    auto &editor = ui.editor;
    QString error;
    const auto source = createSourceRoom();

    // Isolation controls picking, not explicit TROR constraints.
    auto tror = source;
    QVERIFY2(tror.extendTror(0, true, 8192, error).has_value(), "Create linked fixture");
    editor.recoverDocument(tror, {});
    editor.setMode(MapEditor::Mode::Vertices);
    QVERIFY2(editor.setEditingScope(std::set<MapDocument::SectorId>{0}), "Isolate linked upper room");
    editor.centerOn(512, 512);
    ui.click({0, 0});
    ui.drag({0, 0}, {-256, 0});
    for (const auto &s : editor.document().sectors()) {
        // Drag follows link into hidden layer
        QCOMPARE(editor.document().vertices()[s.vertices[0]].position, QPointF(-256, 0));
    }
    // Linked drag is one undo action
    QCOMPARE(editor.undoStack()->index(), 1);
    editor.undo();
    QVERIFY2(editor.document() == tror && editor.editingScope() == std::optional<std::set<MapDocument::SectorId>>({0}),
             "Undo restores geometry, links and scope");
    const auto splitPoint = editor.mapFromScene(QPointF(512, 0));
    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, splitPoint, editor.viewport()->mapToGlobal(splitPoint),
                            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(editor.viewport(), &doubleClick);
    // Double click splits linked wall pair
    QCOMPARE(editor.document().walls().size(), tror.walls().size() + 2);
    QVERIFY2(editor.editingScope() == std::optional<std::set<MapDocument::SectorId>>({0}),
             "Linked split preserves isolation");
    editor.undo();
    QVERIFY2(editor.document() == tror, "Linked split undo restores all boundaries");
    editor.goTrorLayer(true);
    QVERIFY2(editor.editingScope() == std::optional<std::set<MapDocument::SectorId>>({1}), "Navigate to lower layer");
    editor.goTrorLayer(false);
    QVERIFY2(editor.editingScope() == std::optional<std::set<MapDocument::SectorId>>({0}) && editor.document() == tror
                 && editor.undoStack()->index() == 0,
             "Layer navigation changes no map history");
    bool extensionPrompted = false;
    QTimer extensionTimer;
    QObject::connect(&extensionTimer, &QTimer::timeout, &editor, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (dialog && dialog->windowTitle() == "Extend TROR sector") {
            extensionPrompted = true;
            auto *input = dialog->findChild<QSpinBox *>();
            input->selectAll();
            QTest::keyClicks(input, "1.5d");
            input->interpretText();
            dialog->accept();
        }
    });
    extensionTimer.start(1);
    editor.extendSelectedTror(false);
    extensionTimer.stop();
    QVERIFY2(extensionPrompted && editor.document().sectors().size() == 3
                 && editor.editingScope() == std::optional<std::set<MapDocument::SectorId>>({2}),
             "Extension command creates and isolates new layer");
    const auto extended = editor.document();
    QCOMPARE(extended.sectors()[2].floorz - extended.sectors()[2].ceilingz, 18432.0);
    editor.undo();
    QVERIFY2(editor.document() == tror, "Extension undo restores map");
    editor.redo();
    QVERIFY2(editor.document() == extended, "Extension redo restores bunch and scope");
    bool disconnected = false;
    QTimer disconnectTimer;
    QObject::connect(&disconnectTimer, &QTimer::timeout, &editor, [&] {
        if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            disconnected = true;
            dialog->button(QMessageBox::Yes)->click();
        }
    });
    disconnectTimer.start(1);
    editor.disconnectSelectedTror(true);
    disconnectTimer.stop();
    QVERIFY2(disconnected && !editor.document().sectors()[2].floorBunch,
             "Disconnect command clears selected whole bunch");
    editor.undo();
    QVERIFY2(editor.document() == extended, "Disconnection undo restores links");
}

void MapEditorDrawingTest::testAxisConstraints()
{
    EditorFixture ui(256);
    auto &editor = ui.editor;
    auto *gridScene = static_cast<MapScene *>(editor.scene());

    MapDocument fixture;
    QVERIFY2(fixture.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Axis fixture");
    fixture.setPlayerStartPosition({768, 768});
    const auto sprite = fixture.addSprite({256, 256});
    fixture.setSpriteTexture(sprite, 42);
    for (bool drag : {false, true}) {
        for (int kind = 0; kind < 5; ++kind) {
            const auto mode = kind == 0   ? MapEditor::Mode::Vertices
                              : kind == 1 ? MapEditor::Mode::Lines
                              : kind == 2 ? MapEditor::Mode::Sectors
                                          : MapEditor::Mode::Sprites;
            const QPointF grab = kind == 0   ? QPointF(0, 0)
                                 : kind == 1 ? QPointF(512, 0)
                                 : kind == 2 ? QPointF(512, 512)
                                 : kind == 3 ? QPointF(256, 256)
                                             : QPointF(768, 768);
            const auto position = [&]() {
                return kind < 3    ? editor.document().vertices()[0].position
                       : kind == 3 ? editor.document().sprites()[0].position
                                   : editor.document().playerStart().position;
            };
            editor.recoverDocument(fixture, {});
            editor.clearEditingScope();
            editor.setMode(mode);
            editor.centerOn(512, 512);
            ui.click(grab);
            const auto original = position();
            if (drag) {
                const auto local = editor.mapFromScene(grab);
                QMouseEvent press(QEvent::MouseButtonPress, local, editor.viewport()->mapToGlobal(local),
                                  Qt::RightButton, Qt::RightButton, Qt::NoModifier);
                QApplication::sendEvent(editor.viewport(), &press);
            } else {
                editor.moveSelection();
            }
            ui.hover(grab);
            ui.key(Qt::Key_X);
            ui.hover(grab + QPointF(-256, -256));
            QVERIFY2(position() == original + QPointF(-256, 0), "Axis X fixes Y for every movable object");
            ui.key(Qt::Key_Y);
            QVERIFY2(position() == original + QPointF(0, -256), "Switch axis recomputes from original without drift");
            ui.key(Qt::Key_Y);
            const auto freeDelta = drag && kind != 0
                                       ? editor.mapToScene(editor.mapFromScene(grab + QPointF(-256, -256)))
                                             - editor.mapToScene(editor.mapFromScene(grab))
                                       : QPointF(-256, -256);
            QVERIFY2(position() == original + freeDelta, "Repeat axis key restores free movement");
            ui.key(Qt::Key_X);
            if (drag) {
                const auto local = editor.mapFromScene(grab + QPointF(-256, -256));
                QMouseEvent release(QEvent::MouseButtonRelease, local, editor.viewport()->mapToGlobal(local),
                                    Qt::RightButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(editor.viewport(), &release);
            } else {
                ui.key(Qt::Key_Return);
            }
            QVERIFY2(position() == original + QPointF(-256, 0) && editor.undoStack()->count() == 1,
                     "Constrained movement commits one undo transaction");
            const auto moved = editor.document();
            editor.undo();
            QVERIFY2(editor.document() == fixture, "Undo constrained movement");
            editor.redo();
            QVERIFY2(editor.document() == moved, "Redo constrained movement");
        }
    }
    // Right-drag must reclaim keyboard focus from a property control.
    // Deliver axis keys to the actual focused widget, unlike the direct
    // editor events above, and exercise multiple selected lines/vertices.
    for (auto mode : {MapEditor::Mode::Vertices, MapEditor::Mode::Lines}) {
        editor.recoverDocument(fixture, {});
        editor.setMode(mode);
        editor.centerOn(512, 512);
        const auto grab = mode == MapEditor::Mode::Vertices ? QPointF(0, 0) : QPointF(512, 0);
        ui.click(grab);
        ui.click(mode == MapEditor::Mode::Vertices ? QPointF(1024, 0) : QPointF(512, 1024), Qt::ShiftModifier);
        // Select multiple objects for focused right drag
        QCOMPARE(editor.scene()->selectedItems().size(), 2);
        QDoubleSpinBox property(editor.viewport());
        property.move(0, 0);
        property.show();
        // The right drag itself must transfer focus back to the editor.
        activateGuiTestWindow(&editor);
        property.setFocus();
        QApplication::processEvents();
        QVERIFY2(property.hasFocus() || property.isAncestorOf(QApplication::focusWidget()),
                 "Property control initially owns focus");
        const auto local = editor.mapFromScene(grab);
        QMouseEvent press(QEvent::MouseButtonPress, local, editor.viewport()->mapToGlobal(local), Qt::RightButton,
                          Qt::RightButton, Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &press);
        QVERIFY2(editor.hasFocus(), "Right drag transfers keyboard focus to editor");
        QKeyEvent x(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier);
        QApplication::sendEvent(QApplication::focusWidget(), &x);
        ui.hover(grab + QPointF(-256, -256));
        QVERIFY2(editor.document().vertices()[0].position == QPointF(-256, 0)
                     && editor.document().vertices()[1].position == QPointF(768, 0),
                 "Focused right-drag X constrains all selected endpoints");
        QKeyEvent y(QEvent::KeyPress, Qt::Key_Y, Qt::AltModifier);
        QApplication::sendEvent(QApplication::focusWidget(), &y);
        ui.hover(grab + QPointF(-128, -128), Qt::AltModifier);
        QVERIFY2(editor.document().vertices()[0].position.x() == 0
                     && editor.document().vertices()[1].position.x() == 1024,
                 "Switching axis while Alt is held preserves fixed coordinate");
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(QApplication::focusWidget(), &escape);
        QVERIFY2(editor.document() == fixture && editor.undoStack()->count() == 0,
                 "Escape cancels constrained right-drag of multiple objects");
    }
    editor.recoverDocument(fixture, {});
    editor.setMode(MapEditor::Mode::Vertices);
    ui.click({0, 0});
    ui.click({1024, 0}, Qt::ShiftModifier);
    gridScene->setGridAngle(30);
    editor.moveSelection();
    ui.hover({512, 0});
    ui.key(Qt::Key_X);
    ui.hover({212, 173});
    const auto delta = editor.document().vertices()[0].position;
    QVERIFY2(delta.y() == 0 && editor.document().vertices()[1].position == QPointF(1024, 0) + delta,
             "Rotated-grid snapping keeps locked coordinate and selection spacing");
    const auto grid = gridScene->toGrid(delta);
    QVERIFY2(std::abs(grid.x() / 256 - std::round(grid.x() / 256)) < 0.00001,
             "Constrained point lies on rotated grid line");
    ui.hover({212, 173}, Qt::AltModifier);
    const auto free = editor.mapToScene(editor.mapFromScene({212, 173})).x() - 512;
    QVERIFY2(std::abs(editor.document().vertices()[0].position.x() - free) < 0.00001
                 && editor.document().vertices()[0].position.y() == 0,
             "Alt disables snapping without unlocking axis");
    ui.key(Qt::Key_Escape);
    QVERIFY2(editor.document() == fixture && editor.undoStack()->count() == 0,
             "Cancel constrained movement restores originals");
    gridScene->setGridAngle(0);
    editor.moveSelection();
    ui.hover({512, 0});
    ui.hover({256, -256});
    ui.key(Qt::Key_Return);
    // Next move starts unconstrained
    QCOMPARE(editor.document().vertices()[0].position, QPointF(-256, -256));

    // Pivot preview and acceptance share the same constrained coordinate.
    for (bool mirror : {false, true}) {
        editor.recoverDocument(fixture, {});
        editor.setMode(MapEditor::Mode::Sectors);
        ui.click({512, 512});
        if (mirror) {
            editor.mirrorSelection(true);
        } else {
            editor.rotateSelection();
        }
        for (auto *button : editor.findChildren<QPushButton *>()) {
            if (button->isVisible() && button->text() == "Pick pivot in map") {
                button->click();
            }
        }
        ui.hover({512, 512});
        ui.key(Qt::Key_X);
        ui.hover({256, 768});
        QDoubleSpinBox *x = nullptr, *y = nullptr;
        for (auto *box : editor.findChildren<QDoubleSpinBox *>("transformPivotX")) {
            if (box->isVisible()) {
                x = box;
            }
        }
        for (auto *box : editor.findChildren<QDoubleSpinBox *>("transformPivotY")) {
            if (box->isVisible()) {
                y = box;
            }
        }
        QVERIFY2(x && y && x->value() == 256 && y->value() == 512,
                 "Constrained pivot previews along selection-center axis");
        ui.key(Qt::Key_Y);
        QVERIFY2(x->value() == 512 && y->value() == 768, "Pivot axis switching uses original pivot");
        ui.click({256, 768});
        QVERIFY2(x->value() == 512 && y->value() == 768, "Pivot click accepts constrained preview");
        ui.key(Qt::Key_Escape);
        QVERIFY2(editor.document() == fixture, "Pivot cancellation leaves geometry unchanged");
    }
    editor.recoverDocument(fixture, {});
    editor.setMode(MapEditor::Mode::Sectors);
    ui.click({512, 512});
    for (int code : {Qt::Key_C, Qt::Key_V}) {
        QKeyEvent event(QEvent::KeyPress, code, Qt::ControlModifier);
        QApplication::sendEvent(&editor, &event);
    }
    QVERIFY2(editor.hasFloatingPaste(), "Axis floating paste exists");
    const auto pasteOrigin = editor.scene()->selectedItems().front()->pos();
    editor.moveSelection();
    ui.hover({512, 512});
    ui.key(Qt::Key_X);
    ui.hover({2048, 1024});
    QVERIFY2(editor.scene()->selectedItems().front()->pos().y() == pasteOrigin.y(), "Floating paste movement fixes Y");
    ui.key(Qt::Key_Y);
    QVERIFY2(editor.scene()->selectedItems().front()->pos().x() == pasteOrigin.x(),
             "Floating paste axis switch restores X");
    ui.key(Qt::Key_Escape);
    QVERIFY2(!editor.hasFloatingPaste() && editor.document() == fixture, "Cancel constrained paste is atomic");
    editor.newMap();
    editor.setDrawTool(MapEditor::DrawTool::Freeform);
    editor.centerOn(512, 512);
    ui.click({0, 0});
    ui.key(Qt::Key_X);
    ui.hover({512, 256});
    ui.click({512, 256});
    // Draw segment constrained to X
    QCOMPARE(editor.drawingPoints().back(), QPointF(512, 0));
    ui.key(Qt::Key_Y);
    ui.click({768, 512});
    // Next segment uses its own origin
    QCOMPARE(editor.drawingPoints().back(), QPointF(512, 512));
    ui.click({768, 768});
    // Drawing resets constraint after each point
    QCOMPARE(editor.drawingPoints().back(), QPointF(768, 768));
    ui.key(Qt::Key_Escape);
    QVERIFY2(editor.drawingPoints().empty() && editor.document().sectors().empty(), "Cancel constrained drawing");
}

void MapEditorDrawingTest::testSelectionAndFloatingPasteTransforms()
{
    EditorFixture ui(256);
    auto &editor = ui.editor;

    MapDocument original;
    QVERIFY2(original.addPolyline({{0, 0}, {1024, 0}, {1024, 512}, {0, 512}}, true), "Transform UI source");
    original.setPlayerStartPosition({256, 256});
    const auto sprite = original.addSprite({128, 128});
    original.setSpriteAngle(sprite, 30);
    editor.recoverDocument(original, {});
    editor.clearEditingScope();
    editor.setMode(MapEditor::Mode::Sectors);
    editor.centerOn(512, 256);
    ui.click({512, 256});
    const auto angleBox = [&]() -> QDoubleSpinBox * {
        for (auto *box : editor.findChildren<QDoubleSpinBox *>("transformAngle")) {
            if (box->isVisible()) {
                return box;
            }
        }
        QFAIL("Transform angle control missing");
    };
    editor.rotateSelection();
    angleBox()->setValue(90);
    QVERIFY2(editor.document() == original && editor.undoStack()->count() == 0,
             "Rotation preview leaves document and history untouched");
    ui.key(Qt::Key_Escape);
    QVERIFY2(editor.document() == original && editor.scene()->selectedItems().size() == 1,
             "Rotation cancellation preserves selection and geometry");
    editor.rotateSelection();
    angleBox()->setValue(90);
    ui.key(Qt::Key_Return);
    const auto rotated = editor.document();
    QVERIFY2(!(rotated == original) && editor.undoStack()->count() == 1, "Exact rotation commits one undo operation");
    QVERIFY2(rotated.sprites()[0].angle == 120 && rotated.playerStart().angle == 90,
             "Sector rotation includes directional objects");
    editor.undo();
    QVERIFY2(editor.document() == original, "Rotation undo restores all properties");
    editor.redo();
    QVERIFY2(editor.document() == rotated, "Rotation redo restores all properties");
    editor.undo();
    editor.mirrorSelection(true);
    ui.key(Qt::Key_Return);
    QVERIFY2(editor.document().sprites()[0].position == QPointF(896, 128)
                 && editor.document().sprites()[0].angle == 150,
             "Horizontal mirror flips X and facing");
    editor.undo();
    QVERIFY2(editor.document() == original, "Mirror is undoable");
    editor.rotateSelection();
    for (auto *button : editor.findChildren<QPushButton *>()) {
        if (button->isVisible() && button->text() == "Pick pivot in map") {
            button->click();
        }
    }
    ui.click({0, 0});
    angleBox()->setValue(90);
    ui.key(Qt::Key_Return);
    // Custom pivot rotation uses picked origin
    QCOMPARE(editor.document().vertices()[1].position, QPointF(0, 1024));
    editor.undo();
    editor.rotateSelection();
    for (auto *box : editor.findChildren<QDoubleSpinBox *>("transformPivotX")) {
        if (box->isVisible()) {
            box->setValue(131072);
        }
    }
    angleBox()->setValue(180);
    ui.key(Qt::Key_Return);
    QVERIFY2(editor.document() == original && angleBox()->isVisible(),
             "Invalid preview cannot commit and remains adjustable");
    ui.key(Qt::Key_Escape);
    editor.rotateSelection();
    ui.hover({1024, 256});
    ui.hover({512, 768});
    QVERIFY2(angleBox()->value() == 90, "Pointer rotation uses pivot-relative angle");
    ui.key(Qt::Key_Escape);
    editor.rotateSelection();
    angleBox()->setValue(90);
    editor.setMode(MapEditor::Mode::Lines);
    QVERIFY2(editor.document() == original, "Mode switch cancels preview");
    editor.setMode(MapEditor::Mode::Sectors);
    ui.click({512, 256});
    editor.copySelectedSectors();
    editor.pasteCopiedSectors();
    QVERIFY2(editor.hasFloatingPaste(), "Transform floating paste source");
    editor.rotateSelection();
    angleBox()->setValue(90);
    ui.key(Qt::Key_Return);
    QVERIFY2(editor.hasFloatingPaste() && editor.document() == original,
             "Transforming a floating paste keeps placement pending");
    ui.key(Qt::Key_Escape);
    QVERIFY2(!editor.hasFloatingPaste() && editor.document() == original,
             "Cancelling transformed paste leaves source intact");
}

void MapEditorDrawingTest::testKeyboardMovement()
{
    EditorFixture ui(256);
    auto &editor = ui.editor;
    const auto source = createSourceRoom();

    for (auto mode : {MapEditor::Mode::Vertices, MapEditor::Mode::Lines, MapEditor::Mode::Sectors}) {
        editor.recoverDocument(source, {});
        editor.clearEditingScope();
        editor.setMode(mode);
        editor.centerOn(512, 512);
        const QPointF grab = mode == MapEditor::Mode::Vertices ? QPointF(0, 0)
                             : mode == MapEditor::Mode::Lines  ? QPointF(512, 0)
                                                               : QPointF(512, 512);
        ui.click(grab);
        // Select object for keyboard move
        QCOMPARE(editor.scene()->selectedItems().size(), 1);
        editor.moveSelection();
        ui.hover(grab);
        QVERIFY2(!editor.canAutosave(), "Move preview is an open transaction");
        ui.hover(grab + QPointF(-256, 0));
        // Keyboard move snaps geometry
        QCOMPARE(editor.document().vertices()[0].position, QPointF(-256, 0));
        ui.key(Qt::Key_Escape);
        QVERIFY2(editor.document() == source && editor.undoStack()->count() == 0
                     && editor.scene()->selectedItems().size() == 1 && editor.canAutosave(),
                 "Escape restores document and selection without undo history");
        editor.moveSelection();
        ui.hover(grab);
        ui.hover(grab + QPointF(-256, 0));
        ui.click(grab + QPointF(-256, 0));
        const auto moved = editor.document();
        QVERIFY2(!(moved == source) && editor.undoStack()->count() == 1 && editor.canAutosave(),
                 "Click commits one keyboard move");
        if (mode == MapEditor::Mode::Lines) {
            QVERIFY2(moved.vertices()[1].position == QPointF(768, 0) && moved.vertices()[2] == source.vertices()[2],
                     "Line move translates both endpoints only");
        }
        if (mode == MapEditor::Mode::Sectors) {
            for (std::size_t v = 0; v < source.vertices().size(); ++v) {
                // Sector keyboard move translates all boundary vertices
                QCOMPARE(moved.vertices()[v].position, source.vertices()[v].position + QPointF(-256, 0));
            }
        }
        editor.undo();
        QVERIFY2(editor.document() == source, "Keyboard move undo");
        editor.redo();
        QVERIFY2(editor.document() == moved, "Keyboard move redo");
    }
}

void MapEditorDrawingTest::testMoveSelectedVertices()
{
    EditorFixture ui(256);
    auto &editor = ui.editor;
    const auto source = createSourceRoom();

    ui.loadRoom(source, MapEditor::Mode::Vertices);
    ui.click({0, 0});
    ui.click({1024, 0}, Qt::ShiftModifier);
    // Toolbar movement starts at the center of the selected vertices.
    const QPointF selectionCenter(512, 0);
    editor.moveSelection();
    QVERIFY2(editor.document() == source, "Starting toolbar move leaves the selection in place");
    ui.hover(selectionCenter);
    QVERIFY2(editor.document() == source, "Centered pointer leaves the selection in place");
    ui.hover(selectionCenter + QPointF(-100, 0), Qt::AltModifier);
    const auto freeDelta = editor.mapToScene(editor.mapFromScene(selectionCenter + QPointF(-100, 0))) - selectionCenter;
    QVERIFY2(editor.document().vertices()[0].position == freeDelta
                 && editor.document().vertices()[1].position == QPointF(1024, 0) + freeDelta,
             "Alt moves multiple selected vertices freely while preserving spacing");
    ui.key(Qt::Key_Escape);
    ui.click({0, 0});
    editor.moveSelection();
    ui.hover({0, 0});
    ui.hover({1024, 1024});
    ui.key(Qt::Key_Return);
    QVERIFY2(editor.document() == source && editor.undoStack()->count() == 0,
             "Invalid keyboard move rolls back without history");
    editor.moveSelection();
    ui.key(Qt::Key_Return);
    QVERIFY2(editor.document() == source && editor.undoStack()->count() == 0,
             "Confirming without moving creates no history");
}

void MapEditorDrawingTest::testSpriteInsertionAndEditing()
{
    EditorFixture ui(256);
    auto &editor = ui.editor;
    const auto source = createSourceRoom();

    ui.loadRoom(source, MapEditor::Mode::Sprites);
    // Capture the preview during event handling and assert after the picker returns.
    std::optional<MapDocument::Sprite> preview;
    bool selectedAtTarget = false;
    bool pending = false;
    const auto capturePreview = [&] {
        const auto &sprites = editor.document().sprites();
        if (sprites.size() == 1) {
            preview = sprites.front();
        }
        const auto selected = editor.scene()->selectedItems();
        selectedAtTarget =
            selected.size() == 1 && selected.front()->isVisible() && selected.front()->pos() == QPointF(256, 256);
        pending = !editor.canAutosave() && editor.undoStack()->count() == 0;
    };
    const auto checkPreview = [&] {
        QVERIFY2(preview.has_value(), "One sprite exists when the picker opens");
        QCOMPARE(preview->texture, -1);
        QCOMPARE(preview->position, QPointF(256, 256));
        QCOMPARE(preview->sectorId, 0);
        QCOMPARE(preview->z, -2048);
        QVERIFY2(selectedAtTarget, "Sprite preview is visible and selected at the placement point");
        QVERIFY2(pending, "Sprite preview remains pending until texture choice");
        preview.reset();
    };
    editor.setTextureSelector([&](std::optional<int>) -> std::optional<MapEditor::SpriteTexture> {
        capturePreview();
        return std::nullopt;
    });
    editor.addSprite();
    ui.click({256, 256});
    checkPreview();
    QVERIFY2(editor.document() == source && editor.undoStack()->count() == 0,
             "Cancel add texture picker creates no sprite or history");
    editor.setTextureSelector([&](std::optional<int>) -> std::optional<MapEditor::SpriteTexture> {
        capturePreview();
        return MapEditor::SpriteTexture{42, QImage()};
    });
    editor.addSprite();
    ui.click({256, 256});
    checkPreview();
    editor.setTextureSelector([](std::optional<int>) -> std::optional<MapEditor::SpriteTexture> {
        return MapEditor::SpriteTexture{42, QImage()};
    });
    QVERIFY2(editor.document().sprites().size() == 1 && editor.document().sprites()[0].texture == 42
                 && editor.document().sprites()[0].position == QPointF(256, 256)
                 && editor.document().sprites()[0].sectorId == 0 && editor.document().sprites()[0].z == -2048
                 && editor.undoStack()->count() == 1,
             "Add sprite sets texture, snapped position, sector and floor in one edit");
    const auto withSprite = editor.document();
    editor.moveSelection();
    ui.hover({256, 256});
    ui.hover({512, 256});
    ui.key(Qt::Key_Return);
    QVERIFY2(editor.document().sprites()[0].position == QPointF(512, 256) && editor.undoStack()->count() == 2,
             "Enter commits sprite keyboard movement");
    editor.undo();
    QVERIFY2(editor.document() == withSprite, "Undo sprite movement");
    ui.click({512, 512});
    editor.moveSelection();
    ui.hover({512, 512});
    ui.hover({768, 512});
    ui.key(Qt::Key_Return);
    // Keyboard move supports player start
    QCOMPARE(editor.document().playerStart().position, QPointF(768, 512));
    editor.undo();

    // A toolbar invocation starts outside the viewport and waits for a placement click.
    QCursor::setPos(editor.viewport()->mapToGlobal(QPoint(-30, -30)));
    editor.addSprite();
    QVERIFY2(editor.document() == withSprite, "Toolbar add waits for a position");
    ui.key(Qt::Key_Escape);
    ui.click({768, 768});
    QVERIFY2(editor.document() == withSprite, "Escape cancels pending sprite placement");
    QCursor::setPos(editor.viewport()->mapToGlobal(QPoint(-30, -30)));
    editor.addSprite();
    ui.click({768, 768});
    // Toolbar add places sprite at clicked position
    QCOMPARE(editor.document().sprites().size(), 2);
    editor.undo();
    QVERIFY2(editor.document() == withSprite, "Toolbar add undo");
    ui.click({256, 256});
    QCursor::setPos(editor.viewport()->mapToGlobal(QPoint(-30, -30)));
    editor.moveSelection();
    ui.hover({256, 256});
    QVERIFY2(editor.document() == withSprite, "Toolbar move establishes origin on entering the map");
    ui.hover({512, 256});
    QFocusEvent lostFocus(QEvent::FocusOut);
    QApplication::sendEvent(&editor, &lostFocus);
    QVERIFY2(editor.document() == withSprite && editor.canAutosave(), "Losing focus cancels movement safely");

    // Property edits and surface alignment participate in the normal undo stack.
    editor.recoverDocument(withSprite, {});
    editor.setMode(MapEditor::Mode::Sprites);
    ui.click({256, 256});
    editor.setSelectedProperty(MapEditor::Property::Alignment, 2);
    editor.setSelectedProperty(MapEditor::Property::SpriteSlope, -4096);
    // Sprite slope property edits packed representation
    QCOMPARE(editor.document().sprites()[0].slope(), -4096);
    editor.undo();
    // Undo slope property
    QCOMPARE(editor.document().sprites()[0].slope(), 0);
    editor.redo();
    // Redo slope property
    QCOMPARE(editor.document().sprites()[0].slope(), -4096);
    const auto beforeAlign = editor.document();
    editor.alignSelectedSpritesToSurface(true);
    QVERIFY2(editor.document().sprites()[0].slope() == 0
                 && editor.document().sprites()[0].z == editor.document().sectors()[0].floorz,
             "Alignment action matches flat floor");
    editor.undo();
    QVERIFY2(editor.document() == beforeAlign, "Undo alignment restores slope and height");

    // Enter edits a selected sprite, but never the player start or an empty selection.
    editor.recoverDocument(withSprite, {});
    editor.setMode(MapEditor::Mode::Sprites);
    ui.click({256, 256});
    int pickerCalls = 0;
    std::optional<int> initialTexture;
    editor.setTextureSelector([&](std::optional<int> current) -> std::optional<MapEditor::SpriteTexture> {
        ++pickerCalls;
        initialTexture = current;
        return MapEditor::SpriteTexture{43, QImage()};
    });
    ui.key(Qt::Key_Return);
    QCOMPARE(initialTexture, 42);
    auto textured = withSprite;
    textured.setSpriteTexture(0, 43);
    QVERIFY2(editor.document() == textured && pickerCalls == 1 && editor.undoStack()->count() == 1
                 && editor.scene()->selectedItems().size() == 1,
             "Enter changes only sprite texture in one undoable edit and retains selection");
    editor.undo();
    QVERIFY2(editor.document() == withSprite, "Undo Enter texture change");
    editor.redo();
    QVERIFY2(editor.document() == textured, "Redo Enter texture change");
    editor.setTextureSelector([&](std::optional<int>) -> std::optional<MapEditor::SpriteTexture> {
        ++pickerCalls;
        return std::nullopt;
    });
    ui.key(Qt::Key_Enter);
    QVERIFY2(pickerCalls == 2 && editor.document() == textured && editor.undoStack()->count() == 1,
             "Keypad Enter opens picker; cancellation changes neither map nor history");
    QKeyEvent repeatedEnter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, QString(), true);
    QApplication::sendEvent(&editor, &repeatedEnter);
    // Held Enter does not reopen picker
    QCOMPARE(pickerCalls, 2);
    ui.click({512, 512});
    ui.key(Qt::Key_Return);
    editor.scene()->clearSelection();
    ui.key(Qt::Key_Return);
    QVERIFY2(pickerCalls == 2 && editor.document() == textured, "Enter ignores player start and empty selection");
    ui.click({256, 256});
    editor.moveSelection();
    ui.hover({256, 256});
    ui.hover({512, 256});
    ui.key(Qt::Key_Return);
    QVERIFY2(pickerCalls == 2 && editor.document().sprites()[0].position == QPointF(512, 256),
             "Enter confirms active move without opening texture picker");
}

void MapEditorDrawingTest::testFloatingSectorPaste()
{
    EditorFixture ui(256);
    auto &editor = ui.editor;
    const auto source = createSourceRoom();

    // Sector paste remains outside the document until the floating group is deselected.
    ui.loadRoom(source, MapEditor::Mode::Sectors, {1024, 512});
    QApplication::processEvents();
    ui.click({512, 512});
    const auto shortcut = [&](int code) {
        QKeyEvent event(QEvent::KeyPress, code, Qt::ControlModifier);
        QApplication::sendEvent(&editor, &event);
    };
    shortcut(Qt::Key_C);
    QCursor::setPos(editor.viewport()->mapToGlobal(editor.mapFromScene({2048, 0})));
    shortcut(Qt::Key_V);
    QVERIFY2(editor.hasFloatingPaste() && editor.document() == source && editor.undoStack()->count() == 0,
             "Paste creates a floating group without changing geometry or history");
    QVERIFY2(!editor.canAutosave() && editor.hasUnsavedChanges(),
             "Pending paste participates in dirty and autosave state");
    const auto dragFloating = [&](QPointF from, QPointF to) {
        const QPoint a = editor.mapFromScene(from), b = editor.mapFromScene(to);
        QMouseEvent press(QEvent::MouseButtonPress, a, editor.viewport()->mapToGlobal(a), Qt::RightButton,
                          Qt::RightButton, Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &press);
        QMouseEvent move(QEvent::MouseMove, b, editor.viewport()->mapToGlobal(b), Qt::NoButton, Qt::RightButton,
                         Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &move);
        QMouseEvent release(QEvent::MouseButtonRelease, b, editor.viewport()->mapToGlobal(b), Qt::RightButton,
                            Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &release);
    };
    // Floating sectors are selected as one group
    QCOMPARE(editor.scene()->selectedItems().size(), 1);
    const auto floatingItem = editor.scene()->selectedItems().front();
    const auto floatingOffset = floatingItem->pos();
    const auto floatingCenter = floatingItem->sceneBoundingRect().center();
    dragFloating(floatingCenter, floatingCenter + QPointF(512, 0));
    QVERIFY2(editor.hasFloatingPaste() && editor.document() == source && editor.undoStack()->count() == 0,
             "Releasing a floating-sector drag does not settle it");
    ui.click({-512, -512});
    QVERIFY2(!editor.hasFloatingPaste() && editor.document().sectors().size() == 2 && editor.undoStack()->count() == 1
                 && editor.undoStack()->undoText() == "Paste sectors",
             "Deselect settles the entire paste as one undo step");
    QVERIFY2(editor.document().vertices()[4].position
                 == source.vertices()[0].position + floatingOffset + QPointF(512, 0),
             "Floating movement snaps the group without moving its source");
    const auto pastedSectors = editor.document();
    editor.undo();
    QVERIFY2(editor.document() == source, "Undo removes the entire sector paste");
    editor.redo();
    QVERIFY2(editor.document() == pastedSectors, "Redo restores final placement");
    shortcut(Qt::Key_V);
    ui.key(Qt::Key_Escape);
    QVERIFY2(!editor.hasFloatingPaste() && editor.document() == pastedSectors && editor.undoStack()->count() == 1,
             "Escape cancels a paste without creating history");
    shortcut(Qt::Key_V);
    editor.undo();
    QVERIFY2(!editor.hasFloatingPaste() && editor.document() == pastedSectors && editor.undoStack()->index() == 1,
             "Undo during floating paste cancels only the pending copy");
    shortcut(Qt::Key_V);
    editor.scene()->clearSelection();
    QApplication::processEvents();
    QVERIFY2(!editor.hasFloatingPaste() && editor.document().sectors().size() == 3,
             "Explicit selection clearing also settles the paste");
    editor.undo();
    shortcut(Qt::Key_V);
    editor.setMode(MapEditor::Mode::Lines);
    QVERIFY2(!editor.hasFloatingPaste() && editor.document().sectors().size() == 3,
             "Mode switch settles a floating paste");
    editor.undo();
    editor.setMode(MapEditor::Mode::Sectors);
    shortcut(Qt::Key_V);
    QTemporaryDir pasteDirectory;
    QString pasteError;
    QVERIFY2(editor.saveMap(pasteDirectory.filePath("paste.map"), pasteError),
             "Save settles and saves floating sectors");
    QVERIFY2(!editor.hasFloatingPaste() && !editor.hasUnsavedChanges(), "Saved paste is clean");
    MapDocument savedPaste;
    QVERIFY2(savedPaste.openMap(pasteDirectory.filePath("paste.map"), pasteError) && savedPaste.sectors().size() == 3,
             "Saved map contains settled paste");
    shortcut(Qt::Key_V);
    editor.newMap();
    QVERIFY2(!editor.hasFloatingPaste() && editor.document().sectors().empty(), "New map discards pending paste");

    MapDocument adjacent = source;
    QVERIFY2(adjacent.addPolyline({{1024, 0}, {2048, 0}, {2048, 1024}, {1024, 1024}}, true),
             "Create multiselection fixture");
    const auto sectorSprite = adjacent.addSprite({256, 256});
    adjacent.setSpriteTexture(sectorSprite, 123);
    editor.recoverDocument(adjacent, {});
    editor.setMode(MapEditor::Mode::Sectors);
    editor.centerOn(1024, 512);
    ui.click({512, 512});
    ui.click({1536, 512}, Qt::ShiftModifier);
    // Select two sectors to copy
    QCOMPARE(editor.scene()->selectedItems().size(), 2);
    shortcut(Qt::Key_C);
    shortcut(Qt::Key_V);
    const auto beforeKeyboardMove = editor.scene()->selectedItems().front()->pos();
    editor.moveSelection();
    ui.hover({2048, 2048});
    ui.hover({2560, 2048});
    ui.key(Qt::Key_Return);
    QVERIFY2(editor.hasFloatingPaste() && editor.document() == adjacent
                 && editor.scene()->selectedItems().front()->pos() != beforeKeyboardMove,
             "Keyboard positioning leaves the copied group floating");
    const auto groupCenter = editor.scene()->selectedItems().front()->sceneBoundingRect().center();
    ui.click(groupCenter, Qt::ShiftModifier);
    QVERIFY2(!editor.hasFloatingPaste() && editor.document().sectors().size() == 4
                 && editor.document().sprites().size() == 2 && editor.undoStack()->count() == 1,
             "Shift-deselect settles all copied sectors and their sprites together");
    editor.undo();
    QVERIFY2(editor.document() == adjacent, "Undo multisection paste restores source");
    editor.redo();
    // Redo restores multisection paste
    QCOMPARE(editor.document().sectors().size(), 4);

    // A rejected commit must leave the pending fragment available for cancellation.
    MapDocument invalidSource = source;
    invalidSource.setVertexPositions({{1, invalidSource.vertices()[0].position}});
    editor.recoverDocument(invalidSource, {});
    editor.setMode(MapEditor::Mode::Sectors);
    ui.click({256, 768});
    shortcut(Qt::Key_C);
    shortcut(Qt::Key_V);
    QVERIFY2(editor.hasFloatingPaste(), "Invalid fixture can be previewed before placement validation");
    editor.scene()->clearSelection();
    QApplication::processEvents();
    QVERIFY2(editor.hasFloatingPaste() && editor.document() == invalidSource && editor.undoStack()->count() == 0,
             "Rejected placement stays floating and creates no undo entry");
    QVERIFY2(!editor.saveMap(pasteDirectory.filePath("invalid.map"), pasteError) && !pasteError.isEmpty()
                 && editor.hasFloatingPaste(),
             "Save reports an invalid paste without discarding it");
    ui.key(Qt::Key_Escape);
}

void MapEditorDrawingTest::testReferenceImageEditingAndPersistence()
{
    EditorFixture ui(256);
    auto &editor = ui.editor;
    const auto source = createSourceRoom();

    QTemporaryDir directory;
    const auto imagePath = directory.filePath("guide.png");
    QImage image(400, 200, QImage::Format_ARGB32);
    image.fill(QColor(180, 80, 40));
    QVERIFY2(image.save(imagePath), "Write reference PNG fixture");
    ui.loadRoom(source, MapEditor::Mode::Vertices);
    QString error;
    QVERIFY2(editor.loadReferenceImage(imagePath, error), "Load reference PNG");
    QVERIFY2(editor.referenceImage() && editor.referenceImage()->locked && editor.document() == source
                 && editor.hasUnsavedChanges(),
             "Image loads locked without changing map geometry");
    editor.undo();
    QVERIFY2(!editor.referenceImage(), "Undo reference load");
    editor.redo();
    QVERIFY2(editor.referenceImage().has_value(), "Redo reference load");
    editor.showReferenceImageControls();
    auto *dialog = editor.findChild<QDialog *>("referenceImageDialog");
    QVERIFY2(dialog, "Reference controls available");
    const auto number = [&](const char *name) {
        auto *box = dialog->findChild<QDoubleSpinBox *>(name);
        QVERIFY2(box, "Reference numeric control");
        return box;
    };
    auto *lock = dialog->findChild<QCheckBox *>("referenceLocked");
    auto *visible = dialog->findChild<QCheckBox *>("referenceVisible");
    QVERIFY(lock);
    QVERIFY(visible);
    number("referenceX")->setValue(0);
    number("referenceY")->setValue(0);
    number("referenceWidth")->setValue(1024);
    // Numeric resize preserves image aspect ratio
    QCOMPARE(editor.referenceImage()->size, QSizeF(1024, 512));
    number("referenceRotation")->setValue(30);
    // Reference rotation control
    QCOMPARE(editor.referenceImage()->rotation, 30);
    number("referenceRotation")->setValue(0);
    number("referenceOpacity")->setValue(35);
    QVERIFY2(std::abs(editor.referenceImage()->opacity - 0.35) < 0.00001, "Reference opacity control");
    visible->setChecked(false);
    QVERIFY2(!editor.referenceImage()->visible, "Reference hide control");
    visible->setChecked(true);
    ui.click({0, 0});
    QVERIFY2(editor.scene()->selectedItems().size() == 1 && editor.document() == source,
             "Locked image permits selecting map geometry beneath it");
    lock->setChecked(false);
    dialog->hide();
    const auto before = *editor.referenceImage();
    const auto dragImage = [&](QPointF from, QPointF to, bool cancel) {
        auto local = editor.mapFromScene(from);
        QMouseEvent press(QEvent::MouseButtonPress, local, editor.viewport()->mapToGlobal(local), Qt::LeftButton,
                          Qt::LeftButton, Qt::AltModifier);
        QApplication::sendEvent(editor.viewport(), &press);
        ui.hover(to, Qt::AltModifier);
        if (cancel) {
            ui.key(Qt::Key_Escape);
        } else {
            local = editor.mapFromScene(to);
            QMouseEvent release(QEvent::MouseButtonRelease, local, editor.viewport()->mapToGlobal(local),
                                Qt::LeftButton, Qt::NoButton, Qt::AltModifier);
            QApplication::sendEvent(editor.viewport(), &release);
        }
    };
    const auto count = editor.undoStack()->count();
    dragImage({512, 256}, {768, 512}, false);
    QVERIFY2(editor.referenceImage()->position != before.position && editor.document() == source
                 && editor.undoStack()->count() == count + 1,
             "Image drag is one undoable edit independent of geometry");
    editor.undo();
    QVERIFY2(*editor.referenceImage() == before, "Undo image drag restores transform");
    dragImage({512, 256}, {768, 512}, true);
    QVERIFY2(*editor.referenceImage() == before, "Escape cancels image drag");
    dragImage({1024, 512}, {1536, 768}, false);
    QVERIFY2(editor.referenceImage()->size.width() > 1024 && editor.referenceImage()->position == QPointF(0, 0)
                 && std::abs(editor.referenceImage()->size.width() / editor.referenceImage()->size.height() - 2)
                        < 0.00001,
             "Corner resizing preserves aspect and opposite anchor");
    editor.undo();
    auto *calibrate = dialog->findChild<QPushButton *>("calibrateReferenceImage");
    calibrate->click();
    ui.click({256, 256});
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &editor, [&] {
        if (auto *input = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
            input->setDoubleValue(1024);
            input->accept();
        }
    });
    timer.start(1);
    ui.click({768, 256});
    timer.stop();
    QVERIFY2(std::abs(editor.referenceImage()->size.width() - 2048) < 4 && editor.document() == source,
             "Two-point calibration sets map scale without editing map geometry");
    editor.undo();
    QVERIFY2(*editor.referenceImage() == before, "Undo calibration restores reference transform");
    lock->setChecked(true);
    const auto metadata = editor.referenceImageMetadata();
    const auto mapPath = directory.filePath("reference.map");
    QVERIFY2(editor.saveMap(mapPath, error), "Save map and reference sidecar");
    QVERIFY2(!editor.hasUnsavedChanges(), "Saved reference marks editor clean");
    QFile sidecar(mapPath + ".dukebuilder.json");
    QVERIFY2(sidecar.open(QIODevice::ReadOnly), "Reference sidecar exists");
    const auto json = QJsonDocument::fromJson(sidecar.readAll()).object();
    sidecar.close();
    // Sidecar uses relative image paths
    QCOMPARE(json["referenceImage"].toObject()["file"].toString(), QStringLiteral("guide.png"));
    MapDocument plain;
    QVERIFY2(plain.openMap(mapPath, error) && plain.sprites().size() == source.sprites().size(),
             "Build map contains no reference sprite");
    editor.newMap();
    QVERIFY2(!editor.referenceImage(), "New map clears reference image");
    QVERIFY2(editor.openMap(mapPath, error) && editor.referenceImageMetadata() == metadata
                 && !editor.referenceImage()->image.isNull() && !editor.hasUnsavedChanges(),
             "Reopen restores image, transform and clean state");
    QVERIFY2(!editor.loadReferenceImage(directory.filePath("missing.png"), error)
                 && editor.referenceImageMetadata() == metadata,
             "Failed image replacement preserves reference");
    // Missing external images retain placement and emit a useful warning.
    QVERIFY2(QFile::rename(imagePath, directory.filePath("moved.png")), "Move image fixture");
    QString warning;
    editor.referenceImageWarning = [&](const QString &message) {
        warning = message;
    };
    QVERIFY2(editor.openMap(mapPath, error) && !warning.isEmpty() && editor.referenceImage()->image.isNull()
                 && editor.referenceImageMetadata() == metadata,
             "Missing image preserves metadata and reports warning");
    QVERIFY2(editor.loadReferenceImage(directory.filePath("moved.png"), error)
                 && editor.referenceImage()->size == before.size,
             "Relinking image preserves placement");
    editor.referenceImageWarning = {};
    dialog->findChild<QPushButton *>("removeReferenceImage")->click();
    QVERIFY2(!editor.referenceImage(), "Remove reference image");
    QVERIFY2(editor.saveMap(mapPath, error) && editor.openMap(mapPath, error) && !editor.referenceImage(),
             "Removed reference stays removed after reopen");
    dialog->close();
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    MapEditorDrawingTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "mapeditor_drawing_test.moc"
