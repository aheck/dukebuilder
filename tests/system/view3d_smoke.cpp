#include "mainwindow.h"
#include <QDialog>
#include <QDockWidget>
#include <QStackedWidget>
#include <QDir>
#include <QTextBrowser>
#include "recovery.h"
#include <QMessageBox>
#include <QAbstractButton>
#include <QFileInfo>
#include <QFile>
#include "mapeditor.h"
#include "mapview3d.h"
#include "mapsave.h"
#include "texturebrowserwindow.h"
#include "texturebrowserwidget.h"
#include <QApplication>
#include <QGraphicsItem>
#include <QSurfaceFormat>
#include <QTemporaryDir>
#include <QSettings>
#include <QTest>
#include <QSignalSpy>
#include <QAction>
#include <QCursor>
#include <QWheelEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QTreeWidget>
#include <QComboBox>
#include <QLineEdit>
#include <QtPlugin>
#include <iostream>
#include <cmath>
#ifdef DUKE_BUILDER_STATIC_JPEG_PLUGIN
Q_IMPORT_PLUGIN(QJpegPlugin)
#endif

#ifdef DUKE_BUILDER_STATIC_XCB_PLUGIN
Q_IMPORT_PLUGIN(QXcbIntegrationPlugin)
Q_IMPORT_PLUGIN(QXcbGlxIntegrationPlugin)
#endif
static void require(bool ok, const char *message)
{
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
struct MapView3DTest {
    static void setPlaytestCamera(MapView3D &view)
    {
        view.m_camera.position[0] = 0.5f;
        view.m_camera.position[1] = 0.25f;
        view.m_camera.position[2] = -1.0f;
        view.m_camera.yaw = 1.57079633f;
    }
    static std::vector<std::pair<int, std::size_t>> connectedGroup(
        MapView3D &view, const MapDocument &document, DukeSurfaceKind kind,
        std::size_t id, bool reversed = false) {
        const auto previous = view.m_snapshot;
        view.m_snapshot = document;
        const auto group = view.connectedSurfaceGroup({kind, id, reversed});
        view.m_snapshot = previous;
        std::vector<std::pair<int, std::size_t>> result;
        for (const auto &entry : group) result.emplace_back(int(entry.kind), entry.id);
        return result;
    }
    static void selectRoomWalls(MapView3D &view) {
        view.m_selection.clear();
        const auto &sector = view.m_snapshot.sectors()[0];
        for (std::size_t i = 0; i < sector.walls.size(); ++i) {
            const auto wall = sector.walls[i];
            view.m_selection.push_back({DUKE_SURFACE_WALL, wall,
                view.m_snapshot.walls()[wall].start != sector.vertices[i]});
        }
        ++view.m_selectionRevision;
        view.syncSelection();
    }
    static bool strafingLeft(const MapView3D &view) { return view.m_keys.contains(Qt::Key_A); }
    static void raiseTrorPair(MapView3D &view) {
        view.m_selection = {{DUKE_SURFACE_FLOOR, 0, false}, {DUKE_SURFACE_CEILING, 1, false}};
        ++view.m_selectionRevision;
        view.syncSelection();
        view.editSelectedHeights(1, false, false);
    }
    static void selectSlopeTargets(MapView3D &view) {
        view.m_selection = {{DUKE_SURFACE_SPRITE, 0, false}, {DUKE_SURFACE_SPRITE, 1, false},
                            {DUKE_SURFACE_SPRITE, 2, false}, {DUKE_SURFACE_FLOOR, 0, false}};
        ++view.m_selectionRevision;
        view.syncSelection();
    }
    static void selectOneSprite(MapView3D &view, std::size_t id) {
        view.m_selection = {{DUKE_SURFACE_SPRITE, id, false}};
        ++view.m_selectionRevision;
        view.syncSelection();
    }
    static std::size_t selected(const MapView3D &view) { return view.m_selection.size(); }
    static std::size_t selectionRevision(const MapView3D &view) { return view.m_selectionRevision; }
    static DukeCamera camera(const MapView3D &view) { return view.m_camera; }
    static void setCamera(MapView3D &view, const DukeCamera &camera) { view.m_camera = camera; }
};
int main(int argc, char **argv)
{
    // Stand in for the configured engine and copy the exported map before exit.
    if (argc > 3 && qEnvironmentVariableIsSet("DUKEBUILDER_TEST_CAPTURE")) {
        QCoreApplication engine(argc, argv);
        const auto args = engine.arguments();
        const auto capture = qEnvironmentVariable("DUKEBUILDER_TEST_CAPTURE");
        const auto path = QDir(args.value(args.indexOf("-j") + 1)).filePath(args.value(args.indexOf("-map") + 1));
        require(QFile::copy(path, capture), "Read temporary test map");
        QFile receipt(capture + ".path");
        require(receipt.open(QIODevice::WriteOnly), "Write test receipt");
        receipt.write(path.toUtf8());
        return 0;
    }
    if (argc != 2 && argc != 3) { return 2; }
    QSurfaceFormat format;
    format.setVersion(4,1); format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24); format.setStencilBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);
    QApplication app(argc, argv);
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    qputenv("XDG_DATA_HOME", settings.path().toUtf8());
    app.setOrganizationName("DukeBuilderSmoke"); app.setApplicationName("Preview");
    QSettings().setValue("gameData/grpFiles", QStringList{QString::fromLocal8Bit(argv[1])});
    MainWindow window;
    window.show();
    require(QTest::qWaitForWindowExposed(&window), "window exposed");
    MapEditor *editor = nullptr; MapView3D *view = nullptr;
    for (auto *widget : window.findChildren<QWidget *>()) {
        if (auto *e = dynamic_cast<MapEditor *>(widget)) { editor = e; }
        if (auto *v = dynamic_cast<MapView3D *>(widget)) { view = v; }
    }
    require(editor && view, "view widgets");
    if (argc == 3 && QString::fromLocal8Bit(argv[2]) == "--fullscreen") {
        QAction *fullScreen = nullptr;
        QAction *reorient = nullptr;
        for (auto *action : window.findChildren<QAction *>()) {
            if (action->text() == "&Full Screen") {
                fullScreen = action;
            }
            if (action->text() == "Reorient Grid to Line") {
                reorient = action;
            }
        }
        require(reorient, "Grid orientation action exists");
        require(fullScreen && !fullScreen->isChecked(), "Full screen starts unchecked");
        window.activateWindow();
        editor->setFocus();
        require(QTest::qWaitForWindowActive(&window), "Main window active");
        // Exercise shortcut dispatch without needing a selected wall.
        QSignalSpy triggered(reorient, &QAction::triggered);
        reorient->setEnabled(true);
        QTest::keyClick(editor, Qt::Key_F10);
        require(triggered.count() == 1, "F10 triggers grid orientation");
        QTest::keyClick(editor, Qt::Key_F11);
        require(window.isFullScreen() && fullScreen->isChecked(), "F11 enters full screen");
        QTest::keyClick(editor, Qt::Key_F11);
        require(!window.isFullScreen() && !fullScreen->isChecked(), "F11 exits full screen");
        window.showMaximized();
        fullScreen->trigger();
        require(window.isFullScreen(), "Menu enters full screen");
        fullScreen->trigger();
        require(window.isMaximized() && !window.isFullScreen(), "Menu restores maximized window");
        window.showFullScreen();
        require(fullScreen->isChecked(), "Menu tracks external window state changes");
        return 0;
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[2]) == "--geometry-tools") {
        auto *connections = window.findChild<QComboBox *>("GeometryMode");
        require(connections && connections->currentText() == "Connect"
                && editor->geometryMode() == MapEditor::GeometryMode::Connect,
                "Connection toolbar defaults to Connect");
        connections->setCurrentIndex(1);
        QMetaObject::invokeMethod(connections, "activated", Q_ARG(int, 1));
        require(editor->geometryMode() == MapEditor::GeometryMode::Independent
                && QSettings().value("editor/independentGeometry").toBool(),
                "Connection toolbar updates editor and preferences");
        {
            MainWindow reopened;
            auto *restored = reopened.findChild<QComboBox *>("GeometryMode");
            require(restored && restored->currentText() == "Independent",
                    "Connection preference survives reopening");
        }
        editor->setGeometryMode(MapEditor::GeometryMode::Connect);
        require(connections->currentText() == "Connect"
                && !QSettings().value("editor/independentGeometry").toBool(),
                "Editor changes synchronize toolbar and preference");
        for (const auto &label : {"Focus selected height range", "Hide selected sectors", "Show hidden sectors"}) {
            bool found = false;
            for (auto *action : window.findChildren<QAction *>()) {
                if (action->text() == label && action->isEnabled()) found = true;
            }
            require(found, "Sector filtering action is available");
        }
        std::cout << "Geometry toolbar, persistence, and filtering actions passed\n";
        return 0;
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[2]) == "--reference-image") {
        QImage image(400,200,QImage::Format_RGB32);
        image.fill(QColor(240,40,20));
        const auto path = settings.filePath("reference.jpg");
        require(image.save(path), "JPEG plugin writes fixture");
        const auto before = editor->viewport()->grab().toImage();
        QString error;
        require(editor->loadReferenceImage(path,error), error.toUtf8().constData());
        require(!editor->referenceImage()->image.isNull(), "JPEG reference decodes");
        auto *action = window.findChild<QAction *>("referenceImageAction");
        require(action && action->isEnabled(), "Reference image menu action is available in 2D");
        auto *select = window.findChild<QAction *>("selectReferenceImageAction");
        require(select, "Reference image selection available in Edit menu");
        select->trigger();
        QTest::qWait(50);
        const auto after = editor->viewport()->grab().toImage();
        require(!after.isNull() && before != after, "Reference image renders in 2D viewport");
        std::cout << "JPEG reference loading, selection and rendering passed\n";
        return 0;
    }

    {
        MapDocument adjacent;
        require(adjacent.addPolyline({{0,0},{1024,0},{1024,1024},{0,1024}}, true),
                "Mass-selection source sector");
        require(adjacent.addPolyline({{1024,256},{1536,256},{1536,768},{1024,768}}, true),
                "Mass-selection adjacent sector");
        auto higher = adjacent.sectors()[1];
        higher.floorz = -1024;
        adjacent.setSector(1, higher);
        require(MapView3DTest::connectedGroup(*view, adjacent, DUKE_SURFACE_FLOOR, 0).size() == 1,
                "Floor mass selection stops at a height step");
        require(MapView3DTest::connectedGroup(*view, adjacent, DUKE_SURFACE_CEILING, 0).size() == 2,
                "Ceiling mass selection floods connected ceilings at the same height");

        MapDocument wallRoom;
        require(wallRoom.addPolyline({{0,0},{1024,0},{1024,1024},{0,1024}}, true),
                "Mass-selection wall room");
        const auto &wallSector = wallRoom.sectors()[0];
        const int wallTiles[] = {5, 5, 8, 5};
        for (std::size_t local = 0; local < wallSector.walls.size(); ++local) {
            const auto id = wallSector.walls[local];
            const bool reversed = wallRoom.walls()[id].start != wallSector.vertices[local];
            auto side = reversed ? wallRoom.walls()[id].reverseSide : wallRoom.walls()[id].forwardSide;
            side.texture = wallTiles[local];
            wallRoom.setWallSide(id, reversed, side);
        }
        const auto seedWall = wallSector.walls[0];
        const bool seedReversed = wallRoom.walls()[seedWall].start != wallSector.vertices[0];
        require(MapView3DTest::connectedGroup(*view, wallRoom, DUKE_SURFACE_WALL,
                                              seedWall, seedReversed).size() == 3,
                "Wall mass selection follows connected sides with matching textures");
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[2]) == "--sprite-sizes") {
        MapDocument fixture;
        require(fixture.addPolyline({{-2048,-2048},{2048,-2048},{2048,2048},{-2048,2048}}, true), "room");
        fixture.setSectorCeilingZ(0, -16384);
        const auto id = fixture.addSprite({1024, 0});
        fixture.setSpriteTexture(id, 28);
        fixture.setSpriteZ(id, -4096);
        editor->recoverDocument(fixture, {});
        auto *sizes = window.findChild<QAction *>("gameSpriteSizes3D");
        require(sizes && sizes->isChecked(), "In-game sizes default to on");
        auto *views = qobject_cast<QStackedWidget *>(window.centralWidget());
        views->setCurrentWidget(view);
        QTest::qWait(100);
        QString error;
        require(view->start(fixture, {-1024, 0}, error), error.toUtf8().constData());
        view->releaseMouseLook();
        view->setPlayerStartVisible(false);
        const auto scaled = view->grabFramebuffer();
        sizes->setChecked(false);
        const auto raw = view->grabFramebuffer();
        require(!scaled.isNull() && scaled != raw, "Shotgun pickup shrinks in game-size mode");
        auto reference = fixture;
        auto sprite = reference.sprites()[id];
        sprite.xrepeat = sprite.yrepeat = 32;
        reference.setSprite(id, sprite);
        require(view->refreshDocument(reference), "Load explicit 32 x 32 shotgun");
        require(view->grabFramebuffer() == scaled, "Game preview matches explicit 32 x 32 repeats");
        require(view->refreshDocument(fixture), "Restore stored 64 x 64 repeats");
        require(view->grabFramebuffer() == raw, "Stored scale survives preview rebuild");
        sizes->setChecked(true);
        require(view->grabFramebuffer() == scaled, "Game scale reapplied on toggle");
        require(editor->document() == fixture, "Preview sizes leave editor properties unchanged");
        view->stop();
        std::cout << "In-game sprite scaling passed\n";
        return 0;
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[2]) == "--ruler") {
        MapDocument fixture;
        require(fixture.addPolyline({{-2048,-2048},{2048,-2048},{2048,2048},{-2048,2048}}, true), "room");
        editor->recoverDocument(fixture, {});
        auto *views = qobject_cast<QStackedWidget *>(window.centralWidget());
        views->setCurrentWidget(view);
        QTest::qWait(100);
        QString error;
        require(view->start(fixture, {0, 0}, error), error.toUtf8().constData());
        view->releaseMouseLook();
        view->setFocus();
        QCursor::setPos(view->mapToGlobal(view->rect().center()));
        QTest::qWait(100);
        const auto plain = view->grabFramebuffer();
        auto *action = window.findChild<QAction *>("dukeHeightRuler");
        auto *status = window.findChild<QLabel *>("clearanceStatusLabel");
        require(action && !action->isChecked(), "Ruler off by default");
        QTest::keyClick(view, Qt::Key_U);
        QTest::qWait(100);
        require(action->isChecked() && status && status->text().contains("64 units (1.33 Dukes)"),
                "U shows wall height in both units");
        const auto overlay = view->grabFramebuffer();
        require(overlay != plain, "Wall ruler draws ticks");

        // Only the label text adds white pixels. Ticks are gold and the
        // background boxes alone would also change the framebuffer.
        int whitePixels = 0;
        for (int y = 0; y < overlay.height(); ++y) {
            for (int x = 0; x < overlay.width(); ++x) {
                const auto pixel = overlay.pixel(x, y);
                if (qBlue(pixel) > 200 && qRed(pixel) > 200 && qGreen(pixel) > 200
                    && pixel != plain.pixel(x, y)) {
                    ++whitePixels;
                }
            }
        }
        require(whitePixels > 10, "Wall ruler draws visible label text");
        QTest::keyClick(view, Qt::Key_U);
        QTest::qWait(100);
        require(view->grabFramebuffer() == plain && status->text().isEmpty(), "Ruler toggles off cleanly");
        view->stop();
        return 0;
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[2]) == "--restore") {
        MapDocument fixture;
        require(fixture.addPolyline({{-2048,-2048},{2048,-2048},{2048,2048},{-2048,2048}}, true), "room");
        editor->recoverDocument(fixture, {});
        auto *dock = window.findChild<QDockWidget *>("PropertiesDock");
        require(dock && dock->isVisible(), "Properties initially visible");
        editor->centerOn(0, 0);
        editor->setFocus();
        QCursor::setPos(editor->viewport()->mapToGlobal(editor->viewport()->rect().center()));
        QTest::keyClick(editor, Qt::Key_Q);
        QTest::qWait(200);
        require(view->isVisible(), "Enter 3D");
        QTest::keyClick(view, Qt::Key_Escape);
        QTest::keyClick(view, Qt::Key_Escape);
        const auto camera = MapView3DTest::camera(*view);
        for (bool visible : {true, false}) {
            dock->setVisible(visible);
            QTest::qWait(100);
            const auto before = view->grabFramebuffer();
            require(!before.isNull(), "Rendered frame before minimizing");
            window.showMinimized();
            QTest::qWait(200);
            QSignalSpy frames(view, &QOpenGLWidget::frameSwapped);
            window.showNormal();
            require(QTest::qWaitForWindowExposed(&window), "Restore window");
            QTest::qWait(300);
            require(dock->isVisible() == visible, "Restore user's dock visibility");
            require(view->isVisible() && frames.count() > 1, "3D rendering resumes");
            require(QWidget::mouseGrabber() != view, "Restoring leaves mouse released");
            require(view->grabFramebuffer() == before, "Restored scene matches the original frame");
            const auto restored = MapView3DTest::camera(*view);
            require(restored.position[0] == camera.position[0] && restored.position[1] == camera.position[1]
                    && restored.position[2] == camera.position[2], "Restore camera position");
        }
        QTest::keyClick(view, Qt::Key_Q);
        require(editor->isVisible() && dock->isHidden(), "Return to 2D with dock still hidden");
        std::cout << "3D minimize and restore passed\n";
        return 0;
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[2]) == "--gravity") {
        MapDocument fixture;
        require(fixture.addPolyline({{-2048,-2048},{2048,-2048},{2048,2048},{-2048,2048}}, true), "room");
        fixture.setSectorCeilingZ(0, -16384);
        editor->recoverDocument(fixture, {});
        editor->setFocus();
        QTest::qWait(100);
        const bool grid = editor->isGridVisible();
        QTest::keyClick(editor, Qt::Key_G);
        require(editor->isGridVisible() != grid, "G still toggles grid in 2D");
        QTest::keyClick(editor, Qt::Key_G);
        auto *views = qobject_cast<QStackedWidget *>(window.centralWidget());
        views->setCurrentWidget(view);
        QTest::qWait(100);
        QString error;
        require(view->start(fixture, {-1024, 0}, error), error.toUtf8().constData());
        view->releaseMouseLook();
        auto camera = MapView3DTest::camera(*view);
        camera.position[1] = 0.875f;
        MapView3DTest::setCamera(*view, camera);
        QTest::qWait(150);
        require(MapView3DTest::camera(*view).position[1] == 0.875f, "Free flight by default");
        QTest::keyClick(view, Qt::Key_G);
        QTest::qWait(700);
        require(MapView3DTest::camera(*view).position[1] == 0.625f, "Gravity settles at eye height");
        QTest::keyClick(view, Qt::Key_G);
        MapView3DTest::setCamera(*view, camera);
        QTest::qWait(200);
        require(MapView3DTest::camera(*view).position[1] == 0.875f, "Free flight restored");
        require(editor->isGridVisible() == grid, "Gravity leaves grid unchanged");
        view->stop();
        return 0;
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[2]) == "--player-start") {
        MapDocument fixture;
        require(fixture.addPolyline({{-2048,-2048},{2048,-2048},{2048,2048},{-2048,2048}}, true), "room");
        fixture.setSectorCeilingZ(0, -16384);
        fixture.setPlayerStartPosition({1024, 0});
        fixture.setPlayerStartAngle(180);
        editor->recoverDocument(fixture, {});
        auto *showStart = window.findChild<QAction *>("showPlayerStart3D");
        require(showStart && showStart->isChecked(), "Player start marker defaults to visible");
        auto *views = qobject_cast<QStackedWidget *>(window.centralWidget());
        views->setCurrentWidget(view);
        QTest::qWait(100);
        QString error;
        require(view->start(fixture, {-1024, 0}, error), error.toUtf8().constData());
        view->releaseMouseLook();
        auto camera = MapView3DTest::camera(*view);
        camera.yaw = camera.pitch = 0;
        MapView3DTest::setCamera(*view, camera);
        auto visible = view->grabFramebuffer();
        showStart->setChecked(false);
        auto hidden = view->grabFramebuffer();
        require(!visible.isNull() && visible != hidden, "Marker renders away from the free camera");
        showStart->setChecked(true);
        require(view->grabFramebuffer() == visible, "Re-enabling marker restores the same pixels");
        auto turned = fixture;
        turned.setPlayerStartAngle(90);
        require(view->refreshDocument(turned), "Refresh marker orientation");
        const auto side = view->grabFramebuffer();
        require(side != visible && side != hidden, "Player angle changes the standing frame");

        // A camera at the start must not be inside a billboard.
        camera.position[0] = 0.875f;
        MapView3DTest::setCamera(*view, camera);
        const auto nearStart = view->grabFramebuffer();
        showStart->setChecked(false);
        require(view->grabFramebuffer() == nearStart, "Marker hides near camera");
        camera.position[0] = -1;
        MapView3DTest::setCamera(*view, camera);
        auto behindWall = fixture;
        require(behindWall.addPolyline({{3072,-1024},{5120,-1024},{5120,1024},{3072,1024}}, true), "second room");
        behindWall.setPlayerStartPosition({4096, 0});
        behindWall.setPlayerStartSector(1);
        require(view->refreshDocument(behindWall), "Refresh start behind wall");
        const auto blocked = view->grabFramebuffer();
        showStart->setChecked(true);
        require(view->grabFramebuffer() == blocked, "Wall occludes marker");
        require(editor->document() == fixture, "Marker leaves real start and sprites unchanged");
        view->stop();
        std::cout << "3D player start rendering passed\n";
        return 0;
    }
    // Optional original-game fixture: exercise entry and subsequent mesh rebuilds.
    if (argc == 3 && QString::fromLocal8Bit(argv[2]) != "--tror-edit"
        && QString::fromLocal8Bit(argv[2]) != "--playtest"
        && QString::fromLocal8Bit(argv[2]) != "--sprite-slopes") {
        MapDocument imported;
        QString error;
        require(imported.openMap(QString::fromLocal8Bit(argv[2]), error), error.toUtf8().constData());
        view->show();
        QTest::qWait(100);
        require(view->start(imported, imported.playerStart().position, error), error.toUtf8().constData());
        QTest::qWait(100);
        require(!view->grabFramebuffer().isNull(), "original map renders a frame");
        if (imported.hasTror()) {
            auto *toggle = window.findChild<QAction *>("showTrorPlanesAction");
            require(toggle, "TROR plane action exists");
            toggle->setChecked(true);
            require(view->trorPlanesVisible(), "TROR plane action updates renderer mode");
            require(!view->grabFramebuffer().isNull(), "solid TROR planes render");
            toggle->setChecked(false);
            require(!view->trorPlanesVisible(), "TROR plane mode can be disabled");
        }
        imported.setSectorFloorTexture(0, 1);
        require(view->refreshDocument(imported), "original map supports 3D snapshot refresh");
        view->stop();
        std::cout << "Original map 3D entry and refresh passed\n";
        return 0;
    }
    MapDocument room;
    require(room.addPolyline({{-4096,-4096},{4096,-4096},{4096,4096},{-4096,4096}}, true), "room");
    room.setSectorCeilingZ(0,-32768);
    QString error;
    if (argc == 3 && QString::fromLocal8Bit(argv[2]) == "--playtest") {
        QSettings().setValue("eduke32/binaryPath", QCoreApplication::applicationFilePath());
        room.setPlayerStartAngle(180);
        editor->recoverDocument(room, {});
        editor->setSectorHeight(0, true, 1024);
        const auto before = editor->document();
        const auto history = editor->undoStack()->index();
        window.activateWindow();
        editor->setFocus();
        require(QTest::qWaitForWindowActive(&window), "Main window active");
        editor->centerOn(0, 0);
        const auto cursor = editor->mapFromScene(750, 520);
        QCursor::setPos(editor->viewport()->mapToGlobal(cursor));
        QTest::qWait(50);
        const auto expected = editor->mapToScene(cursor).toPoint();

        for (bool camera : {false, true}) {
            if (camera) {
                window.findChild<QStackedWidget *>()->setCurrentWidget(view);
                MapView3DTest::setPlaytestCamera(*view);
                view->setFocus();
            }
            const auto capture = settings.filePath(camera ? "camera.map" : "cursor.map");
            qputenv("DUKEBUILDER_TEST_CAPTURE", capture.toUtf8());
            const auto modifiers = camera ? Qt::ControlModifier : Qt::ControlModifier | Qt::ShiftModifier;
            QTest::keyClick(camera ? static_cast<QWidget *>(view) : editor, Qt::Key_F9, modifiers);
            QFile receipt(capture + ".path");
            require(QTest::qWaitFor([&] { return receipt.size() > 0; }), "Test engine received map");
            require(receipt.open(QIODevice::ReadOnly), "Read test receipt");
            const auto path = QString::fromUtf8(receipt.readAll());
            require(QTest::qWaitFor([&] { return !QFile::exists(path); }), "Temporary map removed");
            MapDocument played;
            require(played.openMap(capture, error), qPrintable(error));
            require(played.playerStart().position == (camera ? QPoint(512, -1024) : expected), "Playtest XY");
            require(played.playerStart().angle == (camera ? 90 : 180), "Playtest direction");
            require(played.playerStart().z == (camera ? -4096 : -5120), "Playtest height");
            require(played.sectors()[0].floorz == 1024, "Included unsaved edit");
            require(editor->document() == before && editor->hasUnsavedChanges()
                    && editor->undoStack()->index() == history, "Playtest preserves document and history");
        }
        return 0;
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[2]) == "--sprite-slopes") {
        auto fixture = room;
        for (int i = 0; i < 3; ++i) {
            auto id = fixture.addSprite({i * 256.0, 0});
            auto sprite = fixture.sprites()[id];
            sprite.texture = 1;
            sprite.cstat = i == 2 ? 16 : 32;
            fixture.setSprite(id, sprite);
        }
        editor->recoverDocument(fixture, {});
        view->show();
        QTest::qWait(100);
        require(view->start(fixture, {0,0}, error), error.toUtf8().constData());
        MapView3DTest::selectSlopeTargets(*view);
        const auto wheel = [&](Qt::KeyboardModifiers modifiers) {
            QWheelEvent event(QPointF(10,10), QPointF(10,10), {}, QPoint(0,120),
                              Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
            QApplication::sendEvent(view, &event);
        };
        wheel(Qt::AltModifier | Qt::ShiftModifier);
        require(editor->document().sprites()[0].slope() == 16
                && editor->document().sprites()[1].slope() == 16
                && editor->document().sprites()[2] == fixture.sprites()[2]
                && editor->document().sectors()[0].floorheinum == 16,
                "Fine wheel slopes eligible sprites and surfaces, skipping wall sprites");
        require(editor->undoStack()->count() == 1, "Mixed slope edit creates one undo command");
        editor->undo();
        require(editor->document() == fixture, "Undo restores mixed slope edit");
        editor->redo();
        MapView3DTest::selectOneSprite(*view, 0);
        wheel(Qt::AltModifier);
        require(editor->document().sprites()[0].slope() == 272, "Single sprite coarse slope wheel");
        const auto beforeAlign = editor->document();
        QTest::keyClick(view, Qt::Key_PageDown, Qt::ControlModifier);
        require(editor->document().sprites()[0].slope() == 16
                && editor->document().sprites()[0].z == 256,
                "Ctrl PageDown aligns slope and height to selected sprite sector");
        editor->undo();
        require(editor->document() == beforeAlign, "Undo 3D sprite alignment");
        const auto beforeReset = editor->document().sprites()[0];
        view->resetTextureScale();
        require(editor->document().sprites()[0].slope() == beforeReset.slope(), "Texture reset preserves slope");
        MapView3DTest::selectOneSprite(*view, 2);
        const auto wallBefore = editor->document();
        wheel(Qt::AltModifier);
        require(editor->document() == wallBefore, "Alt wheel never moves a wall sprite");
        view->stop();
        std::cout << "Sprite slope wheel, alignment, reset and undo passed\n";
        return 0;
    }
    if (argc == 3) {
        auto linked = room;
        require(linked.extendTror(0,true,32768,error).has_value(), "3D linked fixture");
        editor->recoverDocument(linked,{});
        view->show();
        QTest::qWait(100);
        require(view->start(linked,{0,0},error), error.toUtf8().constData());
        view->setTrorPlanesVisible(true);
        MapView3DTest::raiseTrorPair(*view);
        require(editor->document().sectors()[0].floorz == -1024
            && editor->document().sectors()[1].ceilingz == -1024,
            "Selecting both connected planes raises the bunch exactly once");
        require(editor->undoStack()->count() == 1, "Linked 3D edit is one undo command");
        editor->undo();
        require(editor->document() == linked, "3D linked plane undo restores both sides");
        view->setTrorPlanesVisible(false);
        view->stop();
        std::cout << "TROR linked multi-selection height edit and undo passed\n";
        return 0;
    }
    QString path = settings.filePath("preview.map");
    require(saveBuildMap(room,path,error), "save fixture");
    require(editor->openMap(path,error,true) && editor->hasUnsavedChanges(), "Archive copy is unsaved");
    require(editor->openMap(path,error), "load fixture");
    require(!editor->hasUnsavedChanges(), "Normal map opening is clean");
    auto original = editor->document();
    auto *help2D = window.findChild<QDialog *>("shortcuts2D");
    auto *help3D = window.findChild<QDialog *>("shortcuts3D");
    require(help2D && help3D, "mode shortcut windows exist");
    editor->setFocus();
    QTest::keyClick(editor, Qt::Key_F1);
    QTest::qWait(50);
    require(help2D->isVisible() && !help2D->isModal() && !help3D->isVisible(), "F1 opens modeless 2D help");
    require(help2D->findChild<QTextBrowser *>()->toPlainText().contains("F10"), "2D shortcut reference contains grid controls");
    for (auto *action : window.findChildren<QAction *>())
        if (action->text() == "2D Mode Shortcuts") action->trigger();
    require(window.findChildren<QDialog *>("shortcuts2D").size() == 1, "help window reused");
    help2D->close();
    window.activateWindow();
    editor->setFocus();
    QTest::qWait(50);

    require(!editor->undoStack()->canUndo(), "opening clears history");
    editor->setSectorHeight(0, true, 128);
    const auto edited = editor->document();
    require(editor->undoStack()->count() == 1 && editor->hasUnsavedChanges(), "height edit recorded");
    editor->setSectorHeight(0, true, 128);
    require(editor->undoStack()->count() == 1, "no-op does not enter history");
    editor->undo();
    require(editor->document() == original && !editor->hasUnsavedChanges(), "undo restores saved state");
    editor->redo();
    require(editor->document() == edited, "redo restores full snapshot");
    require(editor->saveMap(settings.filePath("undo.map"), error), "save edited snapshot");
    editor->undo();
    require(editor->hasUnsavedChanges(), "undo away from save is dirty");
    editor->redo();
    require(!editor->hasUnsavedChanges() && editor->undoStack()->isClean(), "redo to save is clean");
    editor->undo();
    editor->setSectorHeight(0, true, 256);
    require(!editor->undoStack()->canRedo(), "new edit discards redo branch");
    require(editor->openMap(path,error), "reload original after history tests");
    editor->continuousEditKey = "test:floor:height";
    editor->setSectorHeight(0, true, 128);
    editor->setSectorHeight(0, true, 256);
    require(editor->undoStack()->count() == 1, "continuous edits merge");
    editor->continuousEditKey.clear();
    editor->undo();
    require(editor->document() == original, "merged undo restores initial state");
    require(editor->openMap(path,error), "reset history for preview tests");
    editor->setMode(MapEditor::Mode::Vertices);
    for (auto *item : editor->scene()->items()) {
        if (item->data(Qt::UserRole).isValid() && item->data(Qt::UserRole).toULongLong() == 0)
            item->setSelected(true);
    }
    QTest::keyClick(editor, Qt::Key_Delete);
    require(editor->document().vertices().size() == 3, "delete vertex recorded");
    editor->undo();
    require(editor->document() == original && editor->scene()->selectedItems().size() == 1,
            "undo restores topology and selection");
    editor->redo();
    require(editor->document().vertices().size() == 3, "redo topology deletion");
    require(editor->openMap(path,error), "restore room after topology history test");
    editor->setZoomPercent(50);
    QPoint dragStart;
    for (auto *item : editor->scene()->items()) {
        if (item->data(Qt::UserRole).isValid() && item->data(Qt::UserRole).toULongLong() == 0) {
            item->setSelected(true);
            dragStart = editor->mapFromScene(item->pos());
        }
    }
    QTest::mousePress(editor->viewport(), Qt::RightButton, Qt::NoModifier, dragStart);
    QTest::mouseMove(editor->viewport(), dragStart + QPoint(20,20));
    QTest::mouseMove(editor->viewport(), dragStart + QPoint(40,20));
    QTest::mouseRelease(editor->viewport(), Qt::RightButton, Qt::NoModifier, dragStart + QPoint(40,20));
    require(!(editor->document() == original) && editor->undoStack()->count() == 1,
            "whole vertex drag is one operation");
    editor->undo();
    require(editor->document() == original, "drag undo restores original coordinates and repeats");
    require(editor->openMap(path,error), "reset after drag test");
    editor->setZoomPercent(100);
    editor->setMode(MapEditor::Mode::Draw);
    for (int i=0;i<3;i++) {
        editor->setFocus();
        QCursor::setPos(editor->viewport()->mapToGlobal(editor->viewport()->rect().center()));
        QTest::keyClick(editor, Qt::Key_Q);
        QTest::qWait(300);
        require(view->isVisible() && !editor->isVisible(), "Q enters 3D");
        if (i == 0) {
            QTest::keyClick(view, Qt::Key_F1);
            QTest::qWait(50);
            require(help3D->isVisible() && !help3D->isModal() && QWidget::mouseGrabber() != view,
                    "3D F1 opens modeless help and releases mouse");
            require(help3D->findChild<QTextBrowser *>()->toPlainText().contains("Shift + Alt + wheel"),
                    "3D help includes fine slope modifier");
            help3D->close();
            window.activateWindow();
            QTest::qWait(50);
            require(QWidget::mouseGrabber() != view, "closing help does not recapture mouse");
            QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,view->rect().center());
            require(QWidget::mouseGrabber() == view && editor->document() == original
                    && MapView3DTest::selected(*view) == 0,
                    "viewport click resumes 3D after help without selecting anything");
            bool checked3D = false;
            QTimer responder;
            QObject::connect(&responder, &QTimer::timeout, &window, [&] {
                auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (dialog && dialog->windowTitle() == "Check Map") {
                    checked3D = true; dialog->button(QMessageBox::Close)->click();
                }
            });
            responder.start(10);
            QTest::keyClick(view,Qt::Key_F4);
            responder.stop();
            require(checked3D && view->isVisible() && editor->document() == original,
                    "Check Map works in 3D without leaving preview or changing document");
        }
        auto pixels = view->grabFramebuffer();
        require(!pixels.isNull(), "3D framebuffer");
        bool varied = false;
        const auto first = pixels.pixel(0,0);
        for (int y=0;y<pixels.height();y+=16) {
            for (int x=0;x<pixels.width();x+=16) { varied |= pixels.pixel(x,y)!=first; }
        }
        require(varied, "rendered textured map rather than blank frame");
        QTest::keyPress(view, Qt::Key_S); QTest::qWait(80); QTest::keyRelease(view, Qt::Key_S);
        QTest::keyClick(view, Qt::Key_H);
        window.resize(1100+i*50,700); QTest::qWait(80);
        QTest::keyClick(view, Qt::Key_Q); QTest::qWait(80);
        require(editor->isVisible() && !view->isVisible(), "Q returns to 2D");
        require(editor->document() == original && !editor->hasUnsavedChanges(), "preview preserves map");
    }
    editor->setFocus();
    QCursor::setPos(editor->viewport()->mapToGlobal(editor->viewport()->rect().center()));
    QTest::keyClick(editor, Qt::Key_Q);
    QTest::qWait(150);
    MapView3DTest::selectRoomWalls(*view);
    require(MapView3DTest::selected(*view) > 0 && QWidget::mouseGrabber() == view
            && view->hasFocus(), "Selection starts with active 3D controls");
    QTest::keyClick(view, Qt::Key_Escape);
    require(MapView3DTest::selected(*view) == 0 && QWidget::mouseGrabber() == view
            && view->hasFocus(), "First Escape clears selection and keeps 3D controls active");
    QKeyEvent repeatEscape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier, {}, true);
    QApplication::sendEvent(view, &repeatEscape);
    require(QWidget::mouseGrabber() == view, "Holding Escape does not release mouse look after clearing selection");
    QTest::keyClick(view, Qt::Key_Escape);
    require(QWidget::mouseGrabber() != view, "Second Escape releases mouse look with no selection");
    require(view->cursor().shape() == Qt::CrossCursor, "released cross cursor");
    for (auto modifiers : {Qt::NoModifier, Qt::ShiftModifier}) {
        auto revision = MapView3DTest::selectionRevision(*view);
        QTest::mouseClick(view, Qt::LeftButton, modifiers, view->rect().center());
        require(QWidget::mouseGrabber() == view && MapView3DTest::selected(*view) == 0
                && MapView3DTest::selectionRevision(*view) == revision,
                "First click after Escape restores mouse look without selecting");
        QTest::mouseClick(view, Qt::LeftButton, modifiers, view->rect().center());
        require(MapView3DTest::selected(*view) == 1, "Subsequent captured click selects the surface");
        view->releaseMouseLook();
        revision = MapView3DTest::selectionRevision(*view);
        QTest::mouseClick(view, Qt::LeftButton, modifiers, view->rect().center());
        require(QWidget::mouseGrabber() == view && MapView3DTest::selected(*view) == 1
                && MapView3DTest::selectionRevision(*view) == revision,
                "Recapturing mouse look preserves an existing selection");
        QTest::keyClick(view, Qt::Key_Escape);
        QTest::keyClick(view, Qt::Key_Escape);
    }
    const auto wheel = [&](double y, int delta, Qt::KeyboardModifiers modifiers = Qt::NoModifier,
                           bool horizontal = false) {
        QPoint point(view->width()/2, int(view->height()*y));
        QCursor::setPos(view->mapToGlobal(point));
        QTest::qWait(50);
        QWheelEvent event(QPointF(point), QPointF(view->mapToGlobal(point)), {},
                          horizontal ? QPoint(delta,0) : QPoint(0,delta),
                          Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
        QApplication::sendEvent(view, &event);
        QTest::qWait(100);
    };
    const auto selectAt = [&](double y, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        // Aim the captured crosshair along the ray previously picked with the
        // released pointer, then restore the camera for the remaining checks.
        view->releaseMouseLook();
        window.activateWindow();
        view->setFocus();
        QTest::qWait(50);
        const auto camera = MapView3DTest::camera(*view);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, view->rect().center());
        QTest::qWait(50);
        auto aimed = camera;
        aimed.pitch += std::atan((1.0 - 2.0 * int(view->height() * y) / view->height())
                                 * std::tan(camera.vertical_fov / 2.0));
        MapView3DTest::setCamera(*view, aimed);
        QTest::qWait(50);
        require(QWidget::mouseGrabber() == view, "Selection helper has active mouse look before selecting");
        QTest::mouseClick(view, Qt::LeftButton, modifiers, view->rect().center());
        view->releaseMouseLook();
        MapView3DTest::setCamera(*view, camera);
    };
    {
        auto fixture = editor->document();
        const auto &sector = fixture.sectors()[0];
        for (std::size_t i = 0; i < sector.walls.size(); ++i) {
            const auto id = sector.walls[i];
            const bool reversed = fixture.walls()[id].start != sector.vertices[i];
            auto side = reversed ? fixture.walls()[id].reverseSide : fixture.walls()[id].forwardSide;
            side.xpanning = 13 + int(i) * 7;
            side.ypanning = 17 + int(i) * 13;
            fixture.setWallSide(id, reversed, side);
        }
        editor->setSurfaceValues(fixture, "Alignment fixture");
        require(view->refreshDocument(editor->document()), "Refresh alignment fixture");
        MapView3DTest::selectRoomWalls(*view);
        QCursor::setPos(view->mapToGlobal(QPoint(view->width()/2, view->height()/2)));
        QTest::qWait(50);
        const int historyIndex = editor->undoStack()->index();
        QTest::keyPress(view, Qt::Key_A);
        require(!MapView3DTest::strafingLeft(*view), "A aligns instead of moving during wall multi-selection");
        QTest::keyRelease(view, Qt::Key_A);
        const auto aligned = editor->document();
        require(!(aligned == fixture) && editor->undoStack()->index() == historyIndex + 1,
            "A aligns wall multi-selection as one edit");
        QTest::keyClick(view, Qt::Key_A);
        require(editor->document() == aligned && editor->undoStack()->index() == historyIndex + 1,
            "Repeating alignment adds no empty undo command");
        editor->undo();
        require(editor->document() == fixture && MapView3DTest::selected(*view) == 4, "Alignment undo preserves selection");
        editor->redo();
        require(editor->document() == aligned && MapView3DTest::selected(*view) == 4, "Alignment redo preserves selection");
        QCursor::setPos(view->mapToGlobal(QPoint(view->width()/2, int(view->height()*0.9))));
        QTest::qWait(50);
        QTest::keyClick(view, Qt::Key_A);
        require(editor->document() == aligned, "Non-wall reference cannot change alignment");
        editor->undo();
        editor->undo();
        require(editor->document() == original, "Undo alignment fixture");
        QTest::keyClick(view, Qt::Key_Escape);
        QTest::keyPress(view, Qt::Key_A);
        require(MapView3DTest::strafingLeft(*view), "A retains navigation without wall multi-selection");
        QTest::keyRelease(view, Qt::Key_A);
    }
    {
        // Different starting shades must retain their relative difference.
        wheel(0.9,120,Qt::ControlModifier);
        const auto beforeBatch = editor->document();
        selectAt(0.9);
        selectAt(0.1,Qt::ShiftModifier);
        const auto *status = window.findChild<QLabel *>("surfaceStatusLabel");
        require(status && status->text() == "2 selected · Shade: mixed", "Shift click adds a second surface");
        const auto historyCount = editor->undoStack()->count();
        wheel(0.5,120,Qt::ControlModifier);
        require(editor->document().sectors()[0].floorshade == 2
                && editor->document().sectors()[0].ceilingshade == 1,
                "Batch shade changes both selected surfaces relative to their own values");
        require(editor->undoStack()->count() == historyCount + 1, "Batch shade is one undo command");
        const auto batch = editor->document();
        wheel(0.5,120);
        require(editor->document().sectors()[0].floorz == batch.sectors()[0].floorz - 1024
                && editor->document().sectors()[0].ceilingz == batch.sectors()[0].ceilingz - 1024,
                "Height wheel moves all selected surfaces preserving room clearance");
        editor->undo();
        require(editor->document() == batch, "Batch height is one undoable edit separate from shading");
        QTest::keyClick(view, Qt::Key_PageUp, Qt::ShiftModifier);
        require(editor->document().sectors()[0].floorz == batch.sectors()[0].floorz - 128
                && editor->document().sectors()[0].ceilingz == batch.sectors()[0].ceilingz - 128,
                "Shift+Page Up applies one fine height step to selected surfaces");
        editor->undo();
        require(editor->document() == batch, "Page Up height adjustment is undoable");
        wheel(0.5,120,Qt::AltModifier | Qt::ShiftModifier);
        require(editor->document().sectors()[0].floorheinum == batch.sectors()[0].floorheinum + 16
                && editor->document().sectors()[0].ceilingheinum == batch.sectors()[0].ceilingheinum + 16,
                "Batch slope edits both selected surfaces with fine steps");
        editor->undo();
        require(editor->document() == batch, "Batch slope undo restores both surfaces");
        editor->undo();
        require(editor->document() == beforeBatch && status->text().startsWith("2 selected"),
                "Undo restores all shades and preserves the selection");
        editor->redo();
        require(editor->document() == batch && status->text().startsWith("2 selected"), "Redo preserves multi-selection");
        editor->undo();
        selectAt(0.9,Qt::ShiftModifier);
        require(status->text() == "Selected Ceiling shade: 0", "Shift click removes only the clicked surface");
        selectAt(0.1,Qt::ShiftModifier);
        require(!status->text().contains("Selected"), "Shift click removes final selection");
        wheel(0.9,-120,Qt::ControlModifier);
        require(editor->document() == original, "Batch test preserves unrelated geometry and player start");
        selectAt(0.9);
        selectAt(0.1,Qt::ShiftModifier);
        selectAt(0.5);
        require(status->text().startsWith("Selected Wall"), "Plain click replaces a multi-selection");
        selectAt(0.9,Qt::ShiftModifier);
        const auto beforeWallHeight = editor->document();
        wheel(0.1,120,Qt::ShiftModifier);
        require(editor->document().sectors()[0].floorz == beforeWallHeight.sectors()[0].floorz - 128
                && editor->document().walls() == beforeWallHeight.walls(),
                "Wall-first selection applies fine height to floor and skips wall");
        editor->undo();
        require(editor->document() == beforeWallHeight, "Mixed wall/floor height undo preserves player start");
        const auto beforeInvalidIndex = editor->undoStack()->index();
        wheel(0.1,12000);
        require(editor->document() == beforeWallHeight && editor->undoStack()->index() == beforeInvalidIndex,
                "Invalid batch height is rejected atomically without history changes");
        QTest::keyClick(view, Qt::Key_Escape);
        require(!status->text().contains("Selected") && !status->text().contains("selected"),
                "Escape clears the whole selection");
        selectAt(0.9);
        selectAt(0.1,Qt::ShiftModifier);
        QTest::keyClick(view, Qt::Key_Q);
        QTest::qWait(100);
        QCursor::setPos(editor->viewport()->mapToGlobal(editor->viewport()->rect().center()));
        QTest::keyClick(editor, Qt::Key_Q);
        QTest::qWait(150);
        view->releaseMouseLook();
        require(view->isVisible() && !status->text().contains("Selected") && !status->text().contains("selected"),
                "Returning to 2D and back clears multi-selection");
    }
    wheel(0.9,60,Qt::ControlModifier);
    const auto *clearance = window.findChild<QLabel *>("clearanceStatusLabel");
    require(clearance && clearance->isVisible() && clearance->text().contains("128 units (2.67 Dukes)")
            && clearance->text().contains("Standing"), "Floor hover reports standing clearance");
    require(editor->document() == original, "Partial shade notch does not change geometry");
    const auto *helpStatus = window.findChild<QLabel *>("help3DStatusLabel");
    const auto *surfaceStatus = window.findChild<QLabel *>("surfaceStatusLabel");
    require(helpStatus && helpStatus->isVisible() && helpStatus->text().contains("Ctrl+wheel shade"),
            "3D help has a permanent visible status field");
    require(!helpStatus->wordWrap() && !helpStatus->text().contains('\n'), "3D help stays on one line");
    require(surfaceStatus && surfaceStatus->isVisible() && surfaceStatus->text().contains("Floor shade: 0"),
            "Hover shows floor shade before any edit");
    wheel(0.9,60,Qt::ControlModifier);
    require(editor->document().sectors()[0].floorshade == 1
            && editor->document().sectors()[0].floorz == original.sectors()[0].floorz,
            "Ctrl wheel darkens hovered floor without moving it");
    require(helpStatus->isVisible() && surfaceStatus->text().contains("Floor shade: 1"),
            "Shade updates without replacing permanent help");
    editor->undo();
    require(editor->document() == original, "Undo restores floor shade");
    editor->redo();
    require(editor->document().sectors()[0].floorshade == 1, "Redo restores floor shade");
    wheel(0.9,-120,Qt::ControlModifier);
    require(editor->document() == original, "Ctrl wheel brightens hovered floor");
    selectAt(0.9);
    wheel(0.1,120,Qt::ControlModifier);
    require(editor->document().sectors()[0].floorshade == 1
            && editor->document().sectors()[0].ceilingshade == original.sectors()[0].ceilingshade,
            "Selected floor shade takes precedence over hovered ceiling");
    require(clearance->text().contains("128 units"), "Ceiling hover reports clearance with a selected floor");
    require(surfaceStatus->text() == "Selected Floor shade: 1",
            "Status shows shade only once, preferring the selected edit target");
    wheel(0.1,120*256,Qt::ControlModifier);
    require(editor->document().sectors()[0].floorshade == 127, "Shade clamps at dark limit");
    wheel(0.1,-120*512,Qt::ControlModifier);
    require(editor->document().sectors()[0].floorshade == -128, "Shade clamps at bright limit");
    wheel(0.1,120*128,Qt::ControlModifier);
    require(editor->document() == original, "Shade edits preserve all other map fields");
    wheel(0.1,120);
    wheel(0.1,120);
    require(editor->document().sectors()[0].floorz == -2048
            && editor->document().sectors()[0].ceilingz == -32768,
            "selected floor survives rebuilds and wheel over ceiling");
    wheel(0.1,-240);
    require(editor->document() == original, "selected floor restores original height");
    selectAt(0.9); // Clicking the selected floor restores hover-based wheel edits.
    wheel(0.1,-120,Qt::ControlModifier);
    require(editor->document().sectors()[0].ceilingshade == -1, "Ctrl wheel brightens hovered ceiling");
    wheel(0.1,120,Qt::ControlModifier);
    require(editor->document() == original, "Ceiling shade restores independently");
    wheel(0.1,120);
    require(editor->document().sectors()[0].ceilingz == -33792, "wheel raises ceiling");
    require(editor->document().sectors()[0].floorz == 0, "ceiling edit leaves floor alone");
    require(editor->hasUnsavedChanges(), "3D edit marks document dirty");
    const auto previewEdited = editor->document();
    QTest::keyClick(view, Qt::Key_Z, Qt::ControlModifier);
    require(editor->document() == original && view->isVisible(), "Ctrl Z restores map in active 3D");
    QTest::keyClick(view, Qt::Key_Y, Qt::ControlModifier);
    require(editor->document() == previewEdited && view->isVisible(), "Ctrl Y restores edited 3D snapshot");
    require(editor->document().playerStart().position == original.playerStart().position
            && editor->document().playerStart().z == original.playerStart().z,
            "3D history never stores preview player position");
    wheel(0.9,60);
    require(editor->document().sectors()[0].floorz == 0, "partial wheel notch accumulates");
    require(clearance->text().contains("132 units"), "Clearance follows ceiling height edits");
    wheel(0.9,60);
    require(editor->document().sectors()[0].floorz == -1024, "wheel raises floor");
    require(clearance->text().contains("128 units"), "Clearance follows floor height edits");
    require(helpStatus->text().contains("128 units (2.67 Dukes)"), "Height feedback includes Dukes");
    wheel(0.9,12000);
    require(editor->document().sectors()[0].floorz == -1024, "reject floor above ceiling");
    QTest::keyClick(view, Qt::Key_H);
    wheel(0.9,120);
    require(editor->document().sectors()[0].floorz == -1024, "disabled highlighting prevents edits");
    QTest::keyClick(view, Qt::Key_H);
    wheel(0.9,-120);
    require(editor->document().sectors()[0].floorz == 0, "wheel lowers floor");
    wheel(0.9,120,Qt::ShiftModifier);
    require(editor->document().sectors()[0].floorz == -128
            && editor->document().sectors()[0].floorheinum == 0, "Shift finely raises floor without slope");
    wheel(0.9,-120,Qt::ShiftModifier);
    const auto ceilingBeforeFine = editor->document().sectors()[0].ceilingz;
    wheel(0.1,120,Qt::ShiftModifier);
    require(editor->document().sectors()[0].ceilingz == ceilingBeforeFine - 128,
            "Shift finely raises ceiling");
    wheel(0.1,-120,Qt::ShiftModifier);
    const auto beforeSlope = editor->document().sectors()[0];
    wheel(0.9,120,Qt::AltModifier,true);
    require(editor->document().sectors()[0].floorheinum == 256,
            "Alt horizontal wheel delta raises slope on X11");
    wheel(0.9,-120,Qt::AltModifier,true);
    require(editor->document().sectors()[0] == beforeSlope,
            "Alt horizontal wheel restores flat floor");
    wheel(0.1,-120,Qt::AltModifier | Qt::ShiftModifier,true);
    require(editor->document().sectors()[0].ceilingheinum == -16,
            "Shift Alt horizontal wheel uses fine slope");
    wheel(0.1,120,Qt::AltModifier | Qt::ShiftModifier,true);
    wheel(0.9,120,Qt::AltModifier);
    require(editor->document().sectors()[0].floorheinum == 256
            && (editor->document().sectors()[0].floorstat & 2), "coarse floor slope enables flag");
    wheel(0.9,-120,Qt::AltModifier);
    require(editor->document().sectors()[0].floorheinum == 0
            && !(editor->document().sectors()[0].floorstat & 2), "zero floor slope clears flag");
    wheel(0.1,-120,Qt::AltModifier | Qt::ShiftModifier);
    require(editor->document().sectors()[0].ceilingheinum == -16
            && (editor->document().sectors()[0].ceilingstat & 2), "fine negative ceiling slope");
    wheel(0.1,120,Qt::AltModifier | Qt::ShiftModifier);
    require(editor->document().sectors()[0].ceilingheinum == 0
            && !(editor->document().sectors()[0].ceilingstat & 2), "fine Alt slope clears ceiling flag");
    wheel(0.9,60,Qt::AltModifier);
    wheel(0.9,60,Qt::AltModifier | Qt::ShiftModifier);
    require(editor->document().sectors()[0].floorheinum == 0, "modifier change resets partial notch");
    wheel(0.9,60,Qt::AltModifier | Qt::ShiftModifier);
    require(editor->document().sectors()[0].floorheinum == 16, "fine slope accumulation");
    require(editor->document().sectors()[0].walls == beforeSlope.walls
            && editor->document().sectors()[0].vertices == beforeSlope.vertices
            && editor->document().sectors()[0].floorz == beforeSlope.floorz,
            "slope preserves first wall and base height");
    const auto aim = [&](double y) {
        QCursor::setPos(view->mapToGlobal(QPoint(view->width()/2, int(view->height()*y))));
        QTest::qWait(50);
    };
    aim(0.1);
    QTest::keyClick(view, Qt::Key_Left);
    require(editor->document().sectors()[0].ceilingxpanning == 1, "left increases ceiling offset");
    QTest::keyClick(view, Qt::Key_Down);
    require(editor->document().sectors()[0].ceilingypanning == 1, "ceiling vertical panning");
    QTest::keyClick(view, Qt::Key_Left, Qt::ShiftModifier);
    require((editor->document().sectors()[0].ceilingstat & 8) != 0, "ceiling smaller size");
    QTest::keyClick(view, Qt::Key_Right, Qt::ShiftModifier);
    require((editor->document().sectors()[0].ceilingstat & 8) == 0, "ceiling larger size");
    aim(0.9);
    QTest::keyClick(view, Qt::Key_Right);
    require(editor->document().sectors()[0].floorxpanning == 255, "floor panning");
    QTest::keyClick(view, Qt::Key_Down, Qt::ShiftModifier);
    require((editor->document().sectors()[0].floorstat & 8) != 0, "floor smaller size");
    aim(0.5);
    QTest::keyClick(view, Qt::Key_Right);
    QTest::keyClick(view, Qt::Key_Up, Qt::ShiftModifier);
    int changedSides = 0;
    for (const auto &wall : editor->document().walls()) {
        for (const auto &side : {wall.forwardSide, wall.reverseSide}) {
            if (side.xpanning == 255 && side.yrepeat == 7 && side.xrepeat == 64) { ++changedSides; }
        }
    }
    require(changedSides == 1, "wall panning and vertical scaling affect one side only");
    const auto beforeWallShade = editor->document();
    wheel(0.5,120,Qt::ControlModifier);
    int shadedSides = 0;
    for (std::size_t w = 0; w < editor->document().walls().size(); ++w) {
        const auto &after = editor->document().walls()[w];
        const auto &before = beforeWallShade.walls()[w];
        shadedSides += after.forwardSide.shade != before.forwardSide.shade;
        shadedSides += after.reverseSide.shade != before.reverseSide.shade;
    }
    require(shadedSides == 1 && editor->document().sectors() == beforeWallShade.sectors(),
            "Ctrl wheel shades exactly the hovered wall side");
    wheel(0.5,-120,Qt::ControlModifier);
    require(editor->document() == beforeWallShade, "Wall shade preserves textures and geometry");
    selectAt(0.5);
    wheel(0.1,120,Qt::ControlModifier);
    require(editor->document().walls() != beforeWallShade.walls()
            && editor->document().sectors() == beforeWallShade.sectors(),
            "Selected wall shades while pointing at ceiling");
    wheel(0.1,-120,Qt::ControlModifier);
    require(editor->document() == beforeWallShade, "Selected wall shade restores independently");
    QTest::keyClick(view, Qt::Key_Escape);
    const auto choose = [&](double y, int tile, bool captured = false) {
        aim(y);
        if (captured) {
            QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, view->rect().center());
            require(QWidget::mouseGrabber() == view, "3D mouse look captures input");
        }
        QTimer closer;
        closer.setInterval(50);
        bool opened = false;
        QObject::connect(&closer, &QTimer::timeout, &window, [&] {
            for (auto *widget : window.findChildren<QWidget *>()) {
                auto *dialog = dynamic_cast<TextureBrowserWindow *>(widget);
                if (!dialog || !dialog->isVisible()) { continue; }
                opened = true;
                require(QWidget::mouseGrabber() != view, "texture browser releases 3D mouse capture");
                if (tile < 0) { dialog->reject(); return; }
                for (auto *child : dialog->findChildren<QWidget *>()) {
                    if (auto *browser = dynamic_cast<TextureBrowserWidget *>(child)) {
                        browser->selectTile(tile);
                        require(browser->selectedTile() == tile, "texture selectable");
                    }
                }
                dialog->accept();
                return;
            }
        });
        closer.start();
        QTest::mouseClick(view, Qt::RightButton, Qt::ControlModifier, view->mapFromGlobal(QCursor::pos()));
        closer.stop();
        require(opened, "right click opens existing chooser");
        if (captured) {
            require(QWidget::mouseGrabber() == view, "closing chooser restores mouse look");
            if (MapView3DTest::selected(*view) > 0) {
                QTest::keyClick(view, Qt::Key_Escape);
                require(MapView3DTest::selected(*view) == 0 && QWidget::mouseGrabber() == view,
                        "Escape clears the texture selection while preserving mouse look");
            }
            QTest::keyClick(view, Qt::Key_Escape);
            require(QWidget::mouseGrabber() == nullptr, "Escape without a selection releases mouse for menu access");
        }
    };
    aim(0.1);
    const auto beforeEmptyPaste = editor->document();
    QTest::keyClick(view, Qt::Key_V, Qt::ControlModifier);
    require(editor->document() == beforeEmptyPaste, "empty texture clipboard does nothing");
    auto beforeCancel = editor->document();
    choose(0.1, -1);
    require(editor->document() == beforeCancel, "cancel texture selection preserves document");
    choose(0.1, 0);
    require(editor->document().sectors()[0].ceilingTexture == 0, "ceiling texture changed");
    choose(0.9, 0);
    require(editor->document().sectors()[0].floorTexture == 0, "floor texture changed");
    int copyTile = -1;
    for (auto *widget : window.findChildren<QWidget *>()) {
        auto *browser = dynamic_cast<TextureBrowserWindow *>(widget);
        if (!browser) { continue; }
        for (int tile = 100; tile < 200 && copyTile < 0; ++tile) {
            const auto image = browser->textureImage(tile);
            bool opaque = !image.isNull();
            for (int y = 0; y < image.height() && opaque; ++y) {
                for (int x = 0; x < image.width(); ++x) {
                    if (qAlpha(image.pixel(x,y)) != 255) { opaque = false; break; }
                }
            }
            if (opaque) { copyTile = tile; }
        }
    }
    require(copyTile >= 0, "opaque texture fixture");
    choose(0.5, copyTile);
    int changedTextures = 0;
    for (const auto &wall : editor->document().walls()) {
        for (const auto &side : {wall.forwardSide, wall.reverseSide}) {
            if (side.texture == copyTile) { ++changedTextures; }
        }
    }
    require(changedTextures == 1, "wall texture changed on one side");
    aim(0.5);
    const auto beforeCopy = editor->document();
    QTest::keyClick(view, Qt::Key_C, Qt::ControlModifier);
    require(editor->document() == beforeCopy, "copy does not edit map");
    aim(0.1);
    QTest::keyClick(view, Qt::Key_V, Qt::ControlModifier);
    require(editor->document().sectors()[0].ceilingTexture == copyTile, "wall texture pasted onto ceiling");
    aim(0.9);
    QTest::keyClick(view, Qt::Key_C, Qt::ControlModifier);
    aim(0.5);
    QTest::keyClick(view, Qt::Key_V, Qt::ControlModifier);
    int pastedSides = 0;
    for (const auto &wall : editor->document().walls()) {
        for (const auto &side : {wall.forwardSide, wall.reverseSide}) {
            if (side.texture == 0 && side.xpanning == 255 && side.yrepeat == 7) { ++pastedSides; }
        }
    }
    require(pastedSides == 1, "paste changes one wall side and preserves mapping");
    const auto beforeReset = editor->document();
    QTest::keyClick(view, Qt::Key_R);
    int resetSides = 0;
    for (std::size_t i = 0; i < editor->document().walls().size(); ++i) {
        for (bool reversed : {false,true}) {
            const auto &wall = editor->document().walls()[i];
            const auto &side = reversed ? wall.reverseSide : wall.forwardSide;
            const auto &oldWall = beforeReset.walls()[i];
            auto expected = reversed ? oldWall.reverseSide : oldWall.forwardSide;
            if (expected.texture == 0 && expected.xpanning == 255 && expected.yrepeat == 7) {
                expected.xpanning = expected.ypanning = 0;
                expected.xrepeat = beforeReset.defaultWallXRepeat(i);
                expected.yrepeat = 8;
                ++resetSides;
            }
            require(side == expected, "Reset changes only the targeted wall mapping");
        }
    }
    require(resetSides == 1, "reset restores wall scale and clears panning");
    {
        const auto beforeTextures = editor->document();
        selectAt(0.9);
        selectAt(0.1,Qt::ShiftModifier);
        const auto count = editor->undoStack()->count();
        choose(0.5, -1);
        require(editor->document() == beforeTextures && editor->undoStack()->count() == count,
                "Cancelled batch texture picker changes nothing");
        choose(0.5, copyTile);
        require(editor->document().sectors()[0].floorTexture == copyTile
                && editor->document().sectors()[0].ceilingTexture == copyTile,
                "One texture choice applies to selected floor and ceiling instead of hovered wall");
        require(editor->undoStack()->count() == count + 1, "Texture batch creates one undo command");
        editor->undo();
        require(editor->document() == beforeTextures, "Texture batch undo preserves other properties");
        editor->redo();
        require(editor->document().sectors()[0].floorTexture == copyTile, "Texture batch redo works");
        editor->undo();
        QTest::keyClick(view, Qt::Key_Left);
        require(editor->document().sectors()[0].floorxpanning == (beforeTextures.sectors()[0].floorxpanning + 1) % 256
                && editor->document().sectors()[0].ceilingxpanning == (beforeTextures.sectors()[0].ceilingxpanning + 1) % 256,
                "Batch panning preserves relative offsets and wraps independently");
        editor->undo();
        QTest::keyClick(view, Qt::Key_Right, Qt::ShiftModifier);
        require(!(editor->document().sectors()[0].floorstat & 8)
                && !(editor->document().sectors()[0].ceilingstat & 8), "Batch surface scaling affects both surfaces");
        editor->undo();
        require(editor->document() == beforeTextures, "Batch UV edits undo atomically");
        selectAt(0.5);
        selectAt(0.9,Qt::ShiftModifier);
        choose(0.1,copyTile);
        int changed = 0;
        for (std::size_t w = 0; w < editor->document().walls().size(); ++w) {
            const auto &a = editor->document().walls()[w];
            const auto &b = beforeTextures.walls()[w];
            changed += a.forwardSide.texture != b.forwardSide.texture;
            changed += a.reverseSide.texture != b.reverseSide.texture;
        }
        require(changed == 1 && editor->document().sectors()[0].floorTexture == copyTile,
                "Mixed wall/floor texture choice updates only the selected wall side");
        QTest::keyClick(view, Qt::Key_V, Qt::ControlModifier);
        require(editor->document().sectors()[0].floorTexture == 0, "Paste applies copied tile to multi-selection");
        editor->undo();
        editor->undo();
        require(editor->document() == beforeTextures, "Mixed texture batch restores exactly");
        QTest::keyClick(view, Qt::Key_Escape);
    }
    QTest::keyClick(view, Qt::Key_Q);
    require(editor->isVisible(), "return to 2D after edits");
    require(editor->document().sectors()[0].ceilingz == -33792, "3D edit persists into 2D");
    require(editor->saveMap(path,error), "save edited map");
    MapDocument saved;
    require(saved.openMap(path,error), "reload edited map");
    require(saved.sectors()[0].ceilingz == -33792, "saved ceiling height");
    require(saved.sectors()[0].floorheinum == 16 && (saved.sectors()[0].floorstat & 2),
            "saved slope and flag");
    require(saved.sectors()[0].ceilingxpanning == 1 && saved.sectors()[0].ceilingypanning == 1,
            "saved ceiling texture offsets");
    require(saved.sectors()[0].floorxpanning == 255 && (saved.sectors()[0].floorstat & 8),
            "saved floor offsets and scale");
    require(saved.sectors()[0].ceilingTexture == copyTile && saved.sectors()[0].floorTexture == 0,
            "chosen textures persist in saved map");
    editor->setMode(MapEditor::Mode::Sectors);
    QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier,
                      editor->mapFromScene(QPointF(0,0)));
    auto *properties = window.findChild<QTreeWidget *>("PropertiesControl");
    require(properties, "properties tree");
    QTreeWidgetItem *lotag = nullptr;
    for (int i=0; i<properties->topLevelItemCount(); ++i) {
        if (properties->topLevelItem(i)->text(0) == "Lotag") { lotag = properties->topLevelItem(i); }
    }
    require(lotag, "sector lotag row");
    properties->scrollToItem(lotag);
    auto *combo = qobject_cast<QComboBox *>(properties->itemWidget(lotag,1));
    require(combo, "lotag editor");
    combo->lineEdit()->setFocus();
    combo->lineEdit()->selectAll();
    QTest::keyClicks(combo->lineEdit(), "12345");
    editor->setFocus();
    QTest::qWait(100);
    require(editor->document().sectors()[0].lotag == 12345, "custom lotag committed");
    for (int i=0; i<properties->topLevelItemCount(); ++i) {
        auto *row = properties->topLevelItem(i);
        if (row->text(0) != "Lotag") { continue; }
        combo = qobject_cast<QComboBox *>(properties->itemWidget(row,1));
        require(combo, "refreshed lotag editor");
        combo->lineEdit()->setFocus();
        combo->lineEdit()->selectAll();
        QTest::keyClicks(combo->lineEdit(), "23456");
        QTest::keyClick(combo->lineEdit(), Qt::Key_Return);
        break;
    }
    QTest::qWait(100);
    require(editor->document().sectors()[0].lotag == 23456, "custom lotag committed with Enter");
    auto spriteMap = editor->document();
    const auto spriteId = spriteMap.addSprite({512,512});
    spriteMap.setSpriteTexture(spriteId, 1);
    spriteMap.setSpriteZ(spriteId, -4096);
    require(saveBuildMap(spriteMap, path, error) && editor->openMap(path, error), "sprite lotag fixture");
    editor->setMode(MapEditor::Mode::Sprites);
    QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier,
                      editor->mapFromScene(QPointF(512,512)));
    for (const bool enter : {false, true}) {
        QComboBox *tagEditor = nullptr;
        for (int i=0; i<properties->topLevelItemCount(); ++i) {
            auto *row = properties->topLevelItem(i);
            if (row->text(0) == "Lotag") {
                tagEditor = qobject_cast<QComboBox *>(properties->itemWidget(row,1));
                properties->scrollToItem(row);
            }
        }
        require(tagEditor, "sprite lotag editor");
        tagEditor->lineEdit()->setFocus();
        tagEditor->lineEdit()->selectAll();
        QTest::keyClicks(tagEditor->lineEdit(), enter ? "65535" : "-12345", Qt::NoModifier, 20);
        if (enter) { QTest::keyClick(tagEditor->lineEdit(), Qt::Key_Return); }
        else { editor->setFocus(); }
        QTest::qWait(100);
        require(editor->document().sprites()[spriteId].lotag == (enter ? -1 : -12345),
                "sprite custom lotag commits on Enter and focus loss");
    }
    // Changing the selected sprite's tile rebuilds the lotag suggestions without
    // changing its custom value. Unknown tiles still accept arbitrary numbers.
    for (int tile : {2000, 21, 2, 5, 6, 10, 1405, 6000, 1}) {
        editor->setSelectedProperty(MapEditor::Property::Texture, tile);
        QComboBox *tagEditor = nullptr;
        for (auto *row : properties->findItems("Lotag", Qt::MatchExactly | Qt::MatchRecursive)) {
            tagEditor = qobject_cast<QComboBox *>(properties->itemWidget(row, 1));
        }
        require(tagEditor && tagEditor->isEditable(), "sprite lotag editor refreshes with texture");
        require(tagEditor->currentText() == "-1"
                && editor->document().sprites()[spriteId].lotag == -1,
                "changing tag family preserves custom lotag");
        if (tile == 2000 || tile == 21) {
            require(tagEditor->count() == 5 && tagEditor->itemText(2).contains("Let's Rock"),
                    "enemy and pickup properties show difficulty choices");
        } else if (tile == 1) {
            require(tagEditor->itemText(0).contains("Sector rotation"), "SE retains effect presets");
        } else if (tile == 5) {
            require(tagEditor->count() > 0 && tagEditor->toolTip().contains("MusicAndSFX")
                && !tagEditor->itemText(0).contains("Sector rotation"), "MusicAndSFX shows sound presets, not SE effects");
        } else if (tile == 6 || tile == 1405) {
            require(tagEditor->count() == (tile == 6 ? 1 : 2), "special sprite choices");
        } else {
            require(tagEditor->count() == 0, "numeric sprite tags do not show SE choices");
        }
    }
    editor->setFocus();
    QTest::keyClick(editor, Qt::Key_O);
    require(editor->document().sprites()[spriteId].position == QPointF(4095,512)
            && (editor->document().sprites()[spriteId].cstat & 48) == 16
            && editor->document().sprites()[spriteId].z == -4096,
            "O ornaments the selected sprite in 2D and preserves height");
    require(editor->saveMap(path, error), "save custom sprite lotag");
    MapDocument spriteReload;
    require(spriteReload.openMap(path, error) && spriteReload.sprites()[spriteId].lotag == -1,
            "sprite lotag 65535 alias persists as -1 in saved map");
    MapDocument sprite3D;
    require(sprite3D.addPolyline({{-4096,-4096},{4096,-4096},{4096,4096},{-4096,4096}}, true),
            "3D sprite room");
    sprite3D.setSectorCeilingZ(0,-32768);
    const auto targetId = sprite3D.addSprite({3072,0});
    auto target = sprite3D.sprites()[targetId];
    target.texture = copyTile;
    target.z = -6144;
    target.cstat = 128;
    target.lotag = 123;
    sprite3D.setSprite(targetId,target);
    require(saveBuildMap(sprite3D,path,error) && editor->openMap(path,error), "3D sprite fixture");
    editor->setFocus();
    QCursor::setPos(editor->viewport()->mapToGlobal(editor->mapFromScene(QPointF(0,0))));
    QTest::keyClick(editor, Qt::Key_Q);
    QTest::qWait(200);
    require(view->isVisible(), "enter 3D to select sprite");
    QTest::keyClick(view, Qt::Key_Escape);
    const auto beforeSpriteTexture = editor->document();
    const auto spriteHistoryCount = editor->undoStack()->count();
    choose(0.5, -1, true);
    choose(0.5, -1);
    choose(0.5, copyTile);
    require(editor->document() == beforeSpriteTexture
            && editor->undoStack()->count() == spriteHistoryCount,
            "cancel and unchanged sprite texture preserve map and history");
    choose(0.5, 0);
    auto expectedSpriteTexture = beforeSpriteTexture;
    expectedSpriteTexture.setSpriteTexture(targetId, 0);
    require(editor->document() == expectedSpriteTexture,
            "right click changes only the highlighted sprite texture");
    editor->undo();
    require(editor->document() == beforeSpriteTexture, "undo sprite texture in 3D");
    editor->redo();
    require(editor->document() == expectedSpriteTexture, "redo sprite texture in 3D");
    require(editor->saveMap(path,error), "save sprite texture");
    MapDocument textureReload;
    require(textureReload.openMap(path,error) && textureReload.sprites()[targetId].texture == 0,
            "chosen sprite texture survives save and reload");
    // Restore the opaque tile used by the height and wall-placement fixture.
    editor->undo();
    const auto beforeWheel = editor->document().sprites()[targetId];
    QTest::keyClick(view, Qt::Key_Escape);
    const auto beforeSelectedSprite = editor->document();
    selectAt(0.5);
    wheel(0.1,120,Qt::ControlModifier);
    require(editor->document().sprites()[targetId].shade == beforeWheel.shade + 1
            && editor->document().sprites()[targetId].z == beforeWheel.z
            && editor->document().sectors() == beforeSelectedSprite.sectors(),
            "Ctrl wheel shades selected sprite instead of hovered ceiling");
    wheel(0.1,-120,Qt::ControlModifier);
    require(editor->document() == beforeSelectedSprite, "Sprite shade restores independently");
    selectAt(0.9,Qt::ShiftModifier);
    wheel(0.1,120,Qt::ControlModifier);
    require(editor->document().sprites()[targetId].shade == beforeWheel.shade + 1
            && editor->document().sectors()[0].floorshade == beforeSelectedSprite.sectors()[0].floorshade + 1,
            "Mixed sprite and floor selection shades both objects");
    editor->undo();
    require(editor->document() == beforeSelectedSprite, "One undo restores mixed-type batch");
    wheel(0.1,120);
    require(editor->document().sprites()[targetId].z == beforeWheel.z - 1024
            && editor->document().sectors()[0].floorz == beforeSelectedSprite.sectors()[0].floorz - 1024,
            "Mixed sprite/floor height edit moves both objects");
    editor->undo();
    require(editor->document() == beforeSelectedSprite, "One undo restores mixed height batch");
    choose(0.1,0);
    require(editor->document().sprites()[targetId].texture == 0
            && editor->document().sectors()[0].floorTexture == 0, "Texture choice supports mixed sprite/floor selection");
    editor->undo();
    require(editor->document() == beforeSelectedSprite, "One undo restores mixed texture batch");
    selectAt(0.9,Qt::ShiftModifier);
    wheel(0.1,240);
    require(editor->document().sprites()[targetId].z == -8192
            && editor->document().sectors() == beforeSelectedSprite.sectors(),
            "selected sprite moves while pointer targets ceiling");
    wheel(0.1,-240);
    QTest::keyClick(view, Qt::Key_Escape);
    wheel(0.5,60);
    require(editor->document().sprites()[targetId].z == -6144, "sprite partial wheel notch");
    wheel(0.5,60);
    require(editor->document().sprites()[targetId].z == -7168, "wheel raises highlighted sprite");
    wheel(0.5,-120);
    require(editor->document().sprites()[targetId] == beforeWheel, "wheel lowers sprite and preserves other properties");
    wheel(0.5,120,Qt::ShiftModifier);
    require(editor->document().sprites()[targetId].z == -6272, "Shift finely raises sprite");
    wheel(0.5,-120,Qt::ShiftModifier);
    QTest::keyClick(view, Qt::Key_O);
    const auto placed3D = editor->document().sprites()[targetId];
    require(placed3D.position == QPointF(4095,0) && placed3D.angle == 180
            && placed3D.z == -6144 && placed3D.lotag == 123 && placed3D.cstat == (128|16),
            "O picks and sticks the sprite under the 3D crosshair to nearest wall");
    wheel(0.5,120);
    require(editor->document().sprites()[targetId].z == -7168, "wheel raises wall-aligned sprite");
    QTest::keyClick(view, Qt::Key_Q);
    require(editor->isVisible() && editor->hasUnsavedChanges(), "3D sprite placement persists into 2D");
    require(editor->saveMap(path,error), "save 3D sprite edit");
    MapDocument placedReload;
    require(placedReload.openMap(path,error)
            && placedReload.sprites()[targetId].position == placed3D.position
            && placedReload.sprites()[targetId].z == -7168,
            "saved 3D sprite placement");
    MapDocument nested;
    require(nested.addPolyline({{-8192,-8192},{8192,-8192},{8192,8192},{-8192,8192}}, true), "nested outer room");
    nested.setSectorCeilingZ(0,-32768);
    require(nested.addPolyline({{-4096,-4096},{4096,-4096},{4096,4096},{-4096,4096}}, true), "nested inner room");
    nested.setPlayerStartPosition({-6144,0});
    nested.setPlayerStartZ(-6144);
    require(saveBuildMap(nested,path,error) && editor->openMap(path,error), "load nested fixture");
    const auto actualStart = editor->document().playerStart();
    editor->centerOn(QPointF(0,0));
    editor->setFocus();
    QCursor::setPos(editor->viewport()->mapToGlobal(editor->mapFromScene(QPointF(0,0))));
    QTest::keyClick(editor, Qt::Key_Q);
    QTest::qWait(200);
    QTest::keyClick(view, Qt::Key_Escape);
    // Cross the preview-only starting Z (-6144) in one edit while the floor
    // is still under the pointer. The old snapshot validation rejected this.
    wheel(0.9,8*120);
    require(editor->document().sectors()[1].floorz == -8192,
            "nested floor can rise past temporary preview start Z");
    require(editor->document().sectors()[0].floorz == 0,
            "raising nested floor preserves parent height");
    QTest::keyClick(view, Qt::Key_Q);
    require(editor->document().playerStart() == actualStart, "preview rebuild preserves actual player start");
    require(editor->saveMap(path,error), "save raised nested floor");
    MapDocument joinRoom;
    require(joinRoom.addPolyline({{0,0},{1024,0},{1024,1024},{0,1024}},true), "join UI room 0");
    require(joinRoom.addPolyline({{1024,0},{2048,0},{2048,1024},{1024,1024}},true), "join UI room 1");
    auto sourceProperties = joinRoom.sectors()[1];
    sourceProperties.floorTexture = 42;
    sourceProperties.lotag = 15;
    joinRoom.setSector(1,sourceProperties);
    joinRoom.setPlayerStartPosition({512,512});
    require(saveBuildMap(joinRoom,path,error) && editor->openMap(path,error), "load join UI fixture");
    editor->setMode(MapEditor::Mode::Sectors);
    editor->centerOn(QPointF(1024,512));
    QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(QPointF(1536,512)));
    QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::ShiftModifier, editor->mapFromScene(QPointF(512,512)));
    require(editor->canJoinSelectedSectors(), "join enabled for multiple sectors");
    QTest::keyClick(editor,Qt::Key_J);
    require(editor->document().sectors().size() == 1
            && editor->document().sectors()[0].floorTexture == 42
            && editor->document().sectors()[0].lotag == 15, "J uses chronological selection, not sector number");
    require(!editor->canJoinSelectedSectors() && editor->hasUnsavedChanges(), "joined sector remains selected and dirty");
    require(editor->saveMap(path,error), "save joined map");
    MapDocument joinReload;
    require(joinReload.openMap(path,error) && joinReload.sectors().size() == 1
            && joinReload.sectors()[0].floorTexture == 42, "joined map reload preserves source properties");
    MapDocument holeRoom;
    require(holeRoom.addPolyline({{0,0},{4096,0},{4096,4096},{0,4096}},true), "hole deletion outer");
    require(holeRoom.addPolyline({{1024,1024},{3072,1024},{3072,3072},{1024,3072}},true), "hole deletion inner");
    holeRoom.setPlayerStartPosition({512,512});
    require(saveBuildMap(holeRoom,path,error) && editor->openMap(path,error), "load hole deletion fixture");
    editor->setMode(MapEditor::Mode::Sectors);
    editor->centerOn(QPointF(2048,2048));
    QTest::mouseClick(editor->viewport(),Qt::LeftButton,Qt::NoModifier,editor->mapFromScene(QPointF(2048,2048)));
    QTest::keyClick(editor,Qt::Key_Delete);
    require(editor->document().sectors().size() == 1 && editor->hasUnsavedChanges(), "Delete removes selected inner sector");
    require(editor->saveMap(path,error), "save sector with void hole");
    const auto emptyHole = editor->document();
    editor->setMode(MapEditor::Mode::Draw);
    editor->setZoomPercent(25);
    editor->centerOn(2048,2048);
    for (QPointF point : {QPointF(4096,0), QPointF(5120,0), QPointF(5120,4096),
                         QPointF(4096,4096)}) {
        QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(point));
    }
    require(editor->document().sectors().size() == 2
            && editor->document().sectors()[0].loopStarts.size() == 2,
            "Draw room after deleting inner sector through editor");
    editor->undo();
    require(editor->document() == emptyHole, "Undo drawing preserves deleted interior");
    editor->redo();
    require(editor->document().sectors().size() == 2, "Redo drawing beside void");
    editor->undo();
    MapDocument holeReload;
    require(holeReload.openMap(path,error) && holeReload.sectors().size() == 1
            && holeReload.sectors()[0].loopStarts.size() == 2, "Void hole persists after reload");
    MapDocument vertexRoom;
    require(vertexRoom.addPolyline({{0,0},{2048,0},{4096,0},{4096,4096},{0,4096}},true), "vertex deletion UI fixture");
    vertexRoom.setPlayerStartPosition({1024,1024});
    require(saveBuildMap(vertexRoom,path,error) && editor->openMap(path,error), "load vertex deletion fixture");
    editor->setMode(MapEditor::Mode::Vertices);
    editor->centerOn(QPointF(2048,0));
    QTest::mouseClick(editor->viewport(),Qt::LeftButton,Qt::NoModifier,editor->mapFromScene(QPointF(2048,0)));
    QTest::keyClick(editor,Qt::Key_Delete);
    require(editor->document().vertices().size() == 4 && editor->hasUnsavedChanges(), "Delete removes selected vertex");
    require(editor->saveMap(path,error), "save deleted vertex");
    MapDocument vertexReload;
    require(vertexReload.openMap(path,error) && vertexReload.walls().size() == 4, "Vertex deletion survives reload");
    auto checkFixture = editor->document();
    const auto invalidSprite = checkFixture.addSprite({1024,1024});
    editor->recoverDocument(checkFixture,{});
    const auto historyCount = editor->undoStack()->count();
    bool checkPromptSeen = false;
    bool showIssue = true;
    QTimer checkResponder;
    QObject::connect(&checkResponder, &QTimer::timeout, &window, [&] {
        auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!dialog || dialog->windowTitle() != "Check Map") return;
        checkPromptSeen = true;
        if (showIssue) {
            for (auto *button : dialog->buttons()) {
                if (button->text() == "Show in Map") { button->click(); return; }
            }
        }
        dialog->button(QMessageBox::Close)->click();
    });
    checkResponder.start(10);
    editor->setFocus();
    QTest::keyClick(editor,Qt::Key_F4);
    require(checkPromptSeen && editor->scene()->selectedItems().size() == 1
            && editor->scene()->selectedItems().front()->data(Qt::UserRole+3).toULongLong() == invalidSprite,
            "F4 Check Map selects invalid sprite");
    require(editor->document() == checkFixture && editor->undoStack()->count() == historyCount,
            "Check Map leaves map and history unchanged");
    auto repaired = editor->document().sprites()[invalidSprite];
    repaired.texture = 0;
    editor->setSpriteValues(invalidSprite,repaired);
    showIssue = false;
    checkPromptSeen = false;
    QTest::keyClick(editor,Qt::Key_F4);
    require(checkPromptSeen && checkMap(editor->document()).valid, "Check Map succeeds after repair");
    checkResponder.stop();

    // Exercise timer writes and startup recovery without terminating this test process.
    // Destroying a window without closeEvent models an interrupted session.
    auto session = std::make_unique<MainWindow>();
    session->show();
    QTest::qWait(50);
    const auto findEditor = [](MainWindow *window) {
        for (auto *widget : window->findChildren<QWidget *>())
            if (auto *candidate = dynamic_cast<MapEditor *>(widget)) return candidate;
        return static_cast<MapEditor *>(nullptr);
    };
    auto *sessionEditor = findEditor(session.get());
    require(sessionEditor && sessionEditor->openMap(path,error), "load autosave fixture");
    sessionEditor->setSectorHeight(0,true,128);
    const auto unsaved = sessionEditor->document();
    auto *timer = session->findChild<QTimer *>("autosaveTimer");
    require(timer && timer->interval() == 60000, "autosave every minute");
    require(QMetaObject::invokeMethod(timer,"timeout",Qt::DirectConnection), "trigger autosave timer");
    QString abandonedPath;
    for (const auto &candidate : RecoveryFile::candidates(RecoveryFile::directory())) {
        QFile file(candidate);
        if (!file.open(QIODevice::ReadOnly)) continue;
        RecoverySnapshot snapshot;
        if (RecoveryCodec::decode(file.readAll(),snapshot,error) && snapshot.document == unsaved)
            abandonedPath = candidate;
    }
    require(!abandonedPath.isEmpty(), "timer persists unsaved document");
    session.reset();
    require(QFile::exists(abandonedPath), "interrupted session leaves recovery file");
    QTimer answerPrompt;
    QString expectedTitle = "Recover interrupted work";
    QMessageBox::StandardButton answer = QMessageBox::Yes;
    bool deferRecovery = true;
    bool recoveryPromptSeen = false;
    QObject::connect(&answerPrompt, &QTimer::timeout, &window, [&] {
        auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!prompt || prompt->windowTitle() != expectedTitle) return;
        if (expectedTitle == "Recover interrupted work") {
            recoveryPromptSeen = true;
            require(session->isVisible() && prompt->isVisible(), "recovery prompt shown over visible editor");
            if (deferRecovery) { QTest::keyClick(prompt, Qt::Key_Escape); return; }
        }
        prompt->button(answer)->click();
    });
    answerPrompt.start(10);
    session = std::make_unique<MainWindow>();
    QTest::qWait(100);
    require(QFile::exists(abandonedPath)
            && !findEditor(session.get())->hasUnsavedChanges()
            && QApplication::activeModalWidget() == nullptr,
            "startup recovery waits until the editor window is displayed");
    session->show();
    QTest::qWait(150);
    require(recoveryPromptSeen && QApplication::activeModalWidget() == nullptr
            && QFile::exists(abandonedPath) && !findEditor(session.get())->hasUnsavedChanges(),
            "Escape defers recovery without blocking editor or deleting snapshot");
    session.reset();
    deferRecovery = false;
    session = std::make_unique<MainWindow>();
    session->show();
    QTest::qWait(150);
    sessionEditor = findEditor(session.get());
    require(sessionEditor && sessionEditor->document() == unsaved && sessionEditor->hasUnsavedChanges(),
            "startup recovers work as unsaved");
    require(session->windowFilePath().isEmpty(), "recovered map requires Save As");
    require(!QFile::exists(abandonedPath), "recovery transfers snapshot to current session");
    expectedTitle = "Unsaved changes";
    answer = QMessageBox::Cancel;
    require(!session->close(), "cancel close retains recovered work");
    require(!RecoveryFile::candidates(RecoveryFile::directory()).empty(), "cancel close retains recovery snapshot");
    answer = QMessageBox::Discard;
    require(session->close(), "discard recovered work closes session");
    answerPrompt.stop();
    session.reset();
    std::cout << "3D toggle, rendering, height and texture edits, validation and save persistence passed\n";
    return 0;
}
