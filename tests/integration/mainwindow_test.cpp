#include <QStatusBar>
#include <QScreen>
#include <QWindow>
#include "effectchannels.h"
#include <QTreeWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGraphicsItem>
#include <cmath>
#include <QCheckBox>
#include <QTableWidget>
#include <QStackedWidget>
#include "gui_test_focus.h"
#include "gui_test_logging.h"
#include "mainwindow_test.h"
#include "mapsave.h"
#include "recovery.h"

#include <QAbstractButton>
#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QLineEdit>
#include <QTreeWidget>
#include <QToolButton>
#include <QToolBar>
#include <QComboBox>
#include <QLabel>
#include <QDataStream>
#include <QtPlugin>
#include <QMenu>
#include <QMenuBar>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#ifdef DUKE_BUILDER_STATIC_MINIMAL_PLUGIN
Q_IMPORT_PLUGIN(QMinimalIntegrationPlugin)
#endif

void MainWindowTest::initTestCase()
{
    configureGuiTestPlatform();
    QVERIFY(settings.isValid());
    QStandardPaths::setTestModeEnabled(true);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QApplication::setOrganizationName("DukeBuilderTests");
}

void MainWindowTest::init()
{
    // Use a unique application name so startup never sees another session's recovery files.
    QApplication::setApplicationName(QDir(settings.path()).dirName() + "-" + QTest::currentTestFunction()
                                     + QTest::currentDataTag());
    startWindow();
    if (QTest::currentTestFailed()) {
        return;
    }
    editor->setGridSize(256);
    editor->setZoomPercent(200);
    editor->centerOn(768, 512);
    editor->setDrawTool(MapEditor::DrawTool::Rectangle);
    editor->setFocus();

    // Draw through the viewport to establish real undo history and unsaved state.
    for (const QPointF point : {QPointF(0, 0), QPointF(1024, 1024)}) {
        QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(point));
    }
    QCOMPARE(editor->document().sectors().size(), 1u);
    QVERIFY(editor->hasUnsavedChanges());
}

void MainWindowTest::startWindow()
{
    editor = nullptr;
    window = std::make_unique<MainWindow>();
    window->show();
    QVERIFY(QTest::qWaitForWindowExposed(window.get()));
    for (auto *view : window->findChildren<QGraphicsView *>()) {
        if (auto *map = dynamic_cast<MapEditor *>(view)) {
            editor = map;
            break;
        }
    }
    QVERIFY(editor);
}

void MainWindowTest::cleanup()
{
    editor = nullptr;
    window.reset();
    const auto directory = RecoveryFile::directory();
    for (const auto &path : RecoveryFile::candidates(directory)) {
        QVERIFY(QFile::remove(path));
    }
    QDir().rmpath(directory);
}

void MainWindowTest::testFullScreenResolutionChange()
{
    auto *handle = window->windowHandle();
    QVERIFY(handle);
    auto *monitor = handle->screen();
    const auto desktop = monitor->geometry();
    window->showMaximized();
    window->setWindowState(window->windowState() | Qt::WindowFullScreen);
    QCoreApplication::processEvents();

    // Exercise the popup at full desktop size, before simulating a resolution change.
#ifdef Q_OS_WIN
    if (QGuiApplication::platformName() == "windows") {
        QCOMPARE(handle->surfaceType(), QSurface::RasterSurface);
    }
#endif
    auto *bar = window->menuBar();
    auto *file = bar->actions().first();
    QVERIFY(file->menu());
    QTest::mouseClick(handle, Qt::LeftButton, Qt::NoModifier,
                      bar->mapTo(window.get(), bar->actionGeometry(file).center()));
    QTRY_COMPARE(QApplication::activePopupWidget(), file->menu());
    QVERIFY(QTest::qWaitForWindowExposed(file->menu()));
    file->menu()->close();

    // Simulate the stale window size after a game restores the desktop mode.
    handle->resize(desktop.size() / 2);
    QVERIFY(handle->geometry() != desktop);
    emit monitor->geometryChanged(desktop);
    QTRY_COMPARE(handle->geometry(), desktop);
    QVERIFY(window->isFullScreen());

    // In-app focus changes should not resize the window.
    handle->resize(desktop.size() / 2);
    const auto stale = handle->geometry();
    emit qApp->focusWindowChanged(handle);
    QCoreApplication::processEvents();
    QCOMPARE(handle->geometry(), stale);

    // A late resize can also be corrected when the detached game gives focus back.
    emit qApp->applicationStateChanged(Qt::ApplicationActive);
    QTRY_COMPARE(handle->geometry(), desktop);
    QVERIFY(window->isFullScreen());

    // Leaving fullscreen before a queued notification must still restore maximized mode.
    emit monitor->geometryChanged(desktop);
    window->setWindowState(window->windowState() & ~Qt::WindowFullScreen);
    QCoreApplication::processEvents();
    QVERIFY(window->isMaximized());
    QVERIFY(!window->isFullScreen());

    window->showNormal();
    QCoreApplication::processEvents();
    const auto normal = handle->geometry();
    emit monitor->geometryChanged(desktop);
    QCoreApplication::processEvents();
    QCOMPARE(handle->geometry(), normal);
}

void MainWindowTest::testUnsignedTags()
{
    auto map = editor->document();
    const auto sprite = map.addSprite({512, 512});
    map.setSpriteTexture(sprite, 142);
    editor->recoverDocument(map, {});
    auto *tree = window->findChild<QTreeWidget *>("PropertiesControl");
    QVERIFY(tree);
    const auto editTags = [&](MapEditor::Mode mode, QPointF point, QString input, QString expected,
                              QString hitag, QString expectedHitag) {
        editor->setMode(mode);
        QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(point));
        const auto rows = tree->findItems("Lotag", Qt::MatchExactly | Qt::MatchRecursive);
        QCOMPARE(rows.size(), 1);
        auto *combo = qobject_cast<QComboBox *>(tree->itemWidget(rows.first(), 1));
        QVERIFY(combo);
        combo->setEditText(input);
        combo->lineEdit()->editingFinished();
        // The property commit queues a second update to rebuild the sprite panel.
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        const auto updated = tree->findItems("Lotag", Qt::MatchExactly | Qt::MatchRecursive);
        QCOMPARE(updated.size(), 1);
        QCOMPARE(updated.first()->text(1), expected);
        auto *display = qobject_cast<QComboBox *>(tree->itemWidget(updated.first(), 1));
        QVERIFY(display);
        QCOMPARE(display->currentText().section(" - ", 0, 0), expected);

        // Hitags use a plain text editor instead of the lotag preset combo.
        const auto highRows = tree->findItems("Hitag", Qt::MatchExactly | Qt::MatchRecursive);
        QCOMPARE(highRows.size(), 1);
        tree->openPersistentEditor(highRows.first(), 1);
        auto *line = qobject_cast<QLineEdit *>(tree->itemWidget(highRows.first(), 1));
        QVERIFY(line);
        const auto index = tree->indexFromItem(highRows.first(), 1);
        line->setText("65536");
        tree->itemDelegate()->setModelData(line, tree->model(), index);
        QCOMPARE(line->text(), "0");
        line->setText(hitag);
        tree->itemDelegate()->setModelData(line, tree->model(), index);
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        const auto updatedHigh = tree->findItems("Hitag", Qt::MatchExactly | Qt::MatchRecursive);
        QCOMPARE(updatedHigh.size(), 1);
        QCOMPARE(updatedHigh.first()->text(1), expectedHitag);
    };

    editTags(MapEditor::Mode::Sprites, {512, 512}, "65535", "65535", "65535", "65535");
    editTags(MapEditor::Mode::Lines, {512, 0}, "32768", "32768", "-1", "65535");
    editTags(MapEditor::Mode::Sectors, {256, 256}, "-1", "65535", "32768", "32768");

    // Signed fields must retain the same bits on disk.
    const auto path = settings.filePath("unsigned-tags.map");
    QString error;
    QVERIFY2(saveBuildMap(editor->document(), path, error), qPrintable(error));
    MapDocument loaded;
    QVERIFY2(loaded.openMap(path, error), qPrintable(error));
    QCOMPARE(loaded.sprites().at(sprite).lotag, -1);
    QCOMPARE(loaded.sprites().at(sprite).hitag, -1);
    QCOMPARE(loaded.sectors().front().hitag, -32768);
    QCOMPARE(loaded.sectors().front().lotag, 65535);
    QVERIFY(std::any_of(loaded.walls().begin(), loaded.walls().end(), [](const auto &wall) {
        return (wall.forwardSide.lotag == -32768 && wall.forwardSide.hitag == -1)
            || (wall.reverseSide.lotag == -32768 && wall.reverseSide.hitag == -1);
    }));
}

void MainWindowTest::testStartingPoints()
{
    auto *button = window->findChild<QToolButton *>("addStartingPointButton");
    auto *counts = window->findChild<QLabel *>("startingPointCounts");
    auto *tree = window->findChild<QTreeWidget *>("PropertiesControl");
    QVERIFY(button && counts && tree);
    for (auto *menu : window->findChildren<QMenu *>()) {
        if (menu->title() == "DukeMatch") {
            menu->actions().at(1)->trigger();
        }
    }

    // One drag sets both position and facing. A click places the next start.
    const auto history = editor->undoStack()->count();
    button->click();
    QVERIFY(counts->isVisible());
    auto *view = editor->viewport();
    const auto first = editor->mapFromScene(QPointF(512, 256));
    const auto second = editor->mapFromScene(QPointF(512, 768));
    QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, first);
    QTest::mouseMove(view, second);
    QVERIFY(editor->document().sprites().empty());
    QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, second);
    QCOMPARE(editor->document().sprites().size(), 1u);
    const auto sprite = editor->document().sprites().front();
    QCOMPARE(sprite.texture, 1405);
    QCOMPARE(sprite.lotag, 0);
    QCOMPARE(sprite.position, QPointF(512, 256));
    QCOMPARE(sprite.angle, 90.0);
    QCOMPARE(sprite.z, editor->document().sectors().front().floorz);
    QVERIFY(counts->text().contains("2/2"));
    QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, second);
    QCOMPARE(editor->undoStack()->count(), history + 2);
    QTest::keyClick(editor, Qt::Key_Escape);
    QVERIFY(counts->isHidden());

    // Advanced data remains available and changing type edits the raw tag.
    const auto rows = tree->findItems("Type", Qt::MatchExactly);
    QCOMPARE(rows.size(), 1);
    auto *type = qobject_cast<QComboBox *>(tree->itemWidget(rows.first(), 1));
    QVERIFY(type);
    const auto tags = tree->findItems("Lotag", Qt::MatchExactly | Qt::MatchRecursive);
    QCOMPARE(tags.size(), 1);
    QVERIFY(tags.first()->parent());
    QCOMPARE(tags.first()->parent()->text(0), "Advanced");
    QTest::keyClick(type, Qt::Key_Down);
    QTRY_COMPARE(editor->document().sprites().back().lotag, 1);
    editor->undo();
    QCOMPARE(editor->document().sprites().back().lotag, 0);
    editor->undo();
    QCOMPARE(editor->document().sprites().size(), 1u);

    button->menu()->actions().last()->trigger();
    QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, second);
    QCOMPARE(editor->document().sprites().size(), 2u);
    QCOMPARE(editor->document().sprites().back().lotag, 1);
    QVERIFY(counts->text().contains("Co-op 2"));
    QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, first);
    QTest::keyClick(editor, Qt::Key_Escape);
    QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, first);
    QCOMPARE(editor->document().sprites().size(), 2u);

    // Shift-right-click uses the clicked location, even after moving into the menu.
    QTimer::singleShot(0, window.get(), [] {
        if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
            menu->setActiveAction(menu->actions().last());
            QTest::keyClick(menu, Qt::Key_Return);
        }
    });
    QTest::mouseClick(view, Qt::RightButton, Qt::ShiftModifier, editor->mapFromScene(QPointF(256, 512)));
    QCOMPARE(editor->document().playerStart().position, QPointF(256, 512));
    const auto path = settings.filePath("starts.map");
    QString error;
    QVERIFY2(saveBuildMap(editor->document(), path, error), qPrintable(error));
    MapDocument loaded;
    QVERIFY2(loaded.openMap(path, error), qPrintable(error));
    QCOMPARE(loaded.sprites().size(), 2u);
    QCOMPARE(loaded.sprites()[0].angle, 90.0);
    QCOMPARE(loaded.sprites()[1].lotag, 1);
}

void MainWindowTest::testMultiplayerValidation()
{
    MapDocument document;
    QVERIFY(document.addPolyline({{0, 0}, {2048, 0}, {2048, 2048}, {0, 2048}}, true));
    document.setPlayerStartPosition({512, 512});
    document.setSectorCeilingZ(0, -16384);
    const auto id = document.addSprite({2000, 500});
    document.setSpriteTexture(id, 1405);
    editor->recoverDocument(document, {});

    auto *check = window->findChild<QAction *>("checkMapAction");
    QVERIFY(check);
    bool enabled = false;
    for (auto *menu : window->findChildren<QMenu *>()) {
        if (menu->title() == "DukeMatch") {
            QVERIFY(menu->actions().first()->isChecked());
            menu->actions().last()->trigger();
            enabled = true;
        }
    }
    QVERIFY(enabled);
    check->trigger();
    auto *dialog = window->findChild<QDialog *>("MapProblemsWindow");
    QVERIFY(dialog && dialog->isVisible() && !dialog->isModal());
    auto *list = dialog->findChild<QTreeWidget *>();
    QVERIFY(list);
    QCOMPARE(list->topLevelItemCount(), 2);
    QCOMPARE(list->topLevelItem(0)->text(2), "Map");
    QCOMPARE(list->topLevelItem(1)->text(1), "Multiplayer");
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier,
                      list->visualItemRect(list->topLevelItem(1)).center());
    QCOMPARE(editor->scene()->selectedItems().size(), 1);
    QVERIFY(dialog->isVisible());
}

void MainWindowTest::testMapProblems()
{
    MapDocument doc;
    QVERIFY(doc.addPolyline({{0,0}, {2048,0}, {2048,2048}, {0,2048}}, true));
    doc.setPlayerStartPosition({256,256});
    const auto add = [&](int tile, int low, int high) {
        const auto id = doc.addSprite({512.0 + doc.sprites().size() * 128, 512});
        auto sprite = doc.sprites()[id];
        sprite.texture = tile;
        sprite.lotag = low;
        sprite.hitag = high;
        doc.setSprite(id, sprite);
    };
    add(1, 7, 42);
    add(2, 42, 0);
    QCOMPARE(EffectChannels::warnings(doc).size(), 2u);
    QVERIFY(checkMap(doc).valid);
    add(1, 23, 42);
    add(146, 40, 0);
    QVERIFY(EffectChannels::warnings(doc).empty());
    add(1, 7, 17);
    add(-1, 0, 0);
    editor->recoverDocument(doc, {});
    auto *check = window->findChild<QAction *>("checkMapAction");
    QVERIFY(check);
    check->trigger();
    auto *dialog = window->findChild<QDialog *>("MapProblemsWindow");
    QVERIFY(dialog);
    auto *list = dialog->findChild<QTreeWidget *>();
    auto *filter = dialog->findChild<QComboBox *>();
    QVERIFY(list && filter);
    QCOMPARE(list->topLevelItemCount(), 2);
    QCOMPARE(list->topLevelItem(0)->text(0), "Error");
    QCOMPARE(list->topLevelItem(1)->text(1), "Effects");
    filter->setCurrentText("Effect warnings");
    QVERIFY(list->topLevelItem(0)->isHidden());
    QVERIFY(!list->topLevelItem(1)->isHidden());
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier,
                      list->visualItemRect(list->topLevelItem(1)).center());
    QCOMPARE(editor->scene()->selectedItems().size(), 1);
    QVERIFY(editor->document() == doc);

    auto repaired = doc.sprites().back();
    repaired.texture = 0;
    editor->setSpriteValues(doc.sprites().size() - 1, repaired);
    QVERIFY(!list->isEnabled());
    dialog->activateWindow();
    QTRY_VERIFY(dialog->isActiveWindow());
    QTest::keyClick(dialog, Qt::Key_F4);
    QVERIFY(list->isEnabled());
    QCOMPARE(list->topLevelItemCount(), 1);
    QCOMPARE(list->topLevelItem(0)->text(0), "Warning");
    editor->undo();
    QVERIFY(!list->isEnabled());
    check->trigger();
    QCOMPARE(list->topLevelItemCount(), 2);
    editor->newMap();
    QVERIFY(!list->isEnabled());
}

void MainWindowTest::testLoweredCeilingGradient()
{
    // A wide left landing touches every stair. Sorting just by center spread
    // starts at the top stair instead of the landing for the floor gradient.
    MapDocument landing;
    QVERIFY(landing.addPolyline({{-1536,0}, {0,0}, {0,2048}, {-1536,2048}}, true));
    for (int i = 0; i < 9; ++i) {
        const double y = 256 * i;
        const double width = 512 + 64 * i;
        QVERIFY(landing.addPolyline({{0,y}, {width,y}, {width,y+256}, {0,y+256}}, true));
    }
    for (int i = 0; i < 10; ++i) {
        landing.setSectorCeilingZ(i, -118912);
    }
    landing.setSectorFloorZ(9, -66560);
    auto *bar = window->findChild<QToolBar *>("EditorToolBar");
    QVERIFY(bar);
    for (int startZ : {-117760, -70656, -26752}) {
        landing.setSectorCeilingZ(0, startZ);
        editor->recoverDocument(landing, {});
        editor->setMode(MapEditor::Mode::Sectors);
        for (auto *item : editor->scene()->items()) {
            if (item->data(Qt::UserRole + 2).isValid()) { item->setSelected(true); }
        }
        auto expected = landing;
        for (bool floor : {true, false}) {
            QCOMPARE(editor->scene()->selectedItems().size(), 10);
            const auto name = floor ? "floorGradientAction" : "ceilingGradientAction";
            auto *action = bar->findChild<QAction *>(name);
            QVERIFY(action && action->isEnabled());
            auto *button = qobject_cast<QToolButton *>(bar->widgetForAction(action));
            QVERIFY(button);
            button->click();
            for (int i = 1; i < 9; ++i) {
                if (floor) {
                    expected.setSectorFloorZ(i, std::round(-66560.0 * i / 9));
                } else {
                    expected.setSectorCeilingZ(i, std::round(startZ + (-118912 - startZ) * i / 9.0));
                }
            }
            QVERIFY(editor->document() == expected);
        }
        editor->undo();
        editor->undo();
        QVERIFY(editor->document() == landing);
    }

    auto *action = window->findChild<QAction *>("ceilingGradientAction");
    QVERIFY(action);
    // Seven equal ceilings and a lower leftmost room. In the bent layout
    // both ends of the wall-connected path are on the right, at equal Z.
    for (bool bent : {false, true}) {
        MapDocument map;
        std::vector<QPointF> centers;
        for (int i = 0; i < 8; ++i) {
            const double x = 256 * (bent ? (i + 1) / 2 : i);
            const double y = bent && i > 0 && i % 2 == 0 ? 512 : 0;
            const double h = bent && i == 0 ? 768 : 256;
            QVERIFY(map.addPolyline({{x,y}, {x+256,y}, {x+256,y+h}, {x,y+h}}, true));
            centers.emplace_back(x + 128, y + h / 2);
        }
        map.setSectorCeilingZ(0, -9216);
        map.setSectorFloorZ(3, -1024);
        editor->recoverDocument(map, {});
        editor->setMode(MapEditor::Mode::Sectors);
        editor->centerOn(bent ? 640 : 1024, 384);
        for (int i = 7; i >= 0; --i) {
            QTest::mouseClick(editor->viewport(), Qt::LeftButton, i == 7 ? Qt::NoModifier : Qt::ShiftModifier,
                              editor->mapFromScene(centers[i]));
        }
        QCOMPARE(editor->scene()->selectedItems().size(), 8);
        if (!bent) {
            // Identical floor endpoints must not erase the raised middle floor.
            editor->createHeightGradient(true);
            QVERIFY(editor->document() == map);
            QCOMPARE(editor->undoStack()->count(), 0);
        }
        action->trigger();
        for (int i = 0; i < 8; ++i) {
            QCOMPARE(editor->document().sectors()[i].ceilingz, -9216 - i * 1024);
        }
        editor->undo();
        QVERIFY(editor->document() == map);
    }
}

void MainWindowTest::testHeightGradients()
{
    auto *bar = window->findChild<QToolBar *>("EditorToolBar");
    QVERIFY(bar);
    auto *floor = bar->findChild<QAction *>("floorGradientAction");
    auto *ceiling = bar->findChild<QAction *>("ceilingGradientAction");
    QVERIFY(floor && ceiling && !floor->isEnabled() && !ceiling->isEnabled());
    const auto actions = bar->actions();
    const auto index = actions.indexOf(floor);
    QVERIFY(index > 0 && index + 2 < actions.size());
    QVERIFY(actions[index - 1]->isSeparator() && actions[index + 2]->isSeparator());
    QCOMPARE(actions[index + 1], ceiling);
    QVERIFY(!floor->icon().isNull() && !ceiling->icon().isNull());

    // A bent staircase, with two extra rooms for testing branches and cycles.
    MapDocument map;
    const std::vector<QPointF> origins{{0,0}, {512,0}, {1024,0}, {1024,512}, {512,-512}, {512,512}};
    for (const auto p : origins) {
        QVERIFY(map.addPolyline({p, p + QPointF(512,0), p + QPointF(512,512), p + QPointF(0,512)}, true));
    }
    map.setSectorFloorZ(3, -4096);
    map.setSectorCeilingZ(0, -22528);
    map.setSectorFloorTexture(2, 42);
    const auto select = [&](int id, bool first = false) {
        QTest::mouseClick(editor->viewport(), Qt::LeftButton, first ? Qt::NoModifier : Qt::ShiftModifier,
                          editor->mapFromScene(origins[id] + QPointF(256,256)));
    };
    // Equal-height neighbors may also be independent sectors without portal links.
    for (bool independent : {false, true}) {
        MapDocument row;
        std::optional<std::set<MapDocument::SectorId>> scope;
        if (independent) { scope.emplace(); }
        for (int i = 0; i < 4; ++i) {
            const double x = 512 * i;
            QVERIFY(row.addPolyline({{x,0}, {x+512,0}, {x+512,512}, {x,512}}, true, nullptr, scope));
        }
        row.setSectorFloorZ(3, -3072);
        row.setSectorCeilingZ(3, -22528);
        editor->recoverDocument(row, {});
        editor->setMode(MapEditor::Mode::Sectors);
        editor->centerOn(1024, 256);
        select(2, true);
        select(0);
        select(1);
        QCOMPARE(editor->scene()->selectedItems().size(), 3);
        QVERIFY2(floor->isEnabled() && ceiling->isEnabled(), independent ? "Independent row" : "Connected row");
        floor->trigger();
        QCOMPARE(editor->undoStack()->count(), 0);
        QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::ShiftModifier, editor->mapFromScene(1792,256));
        QVERIFY(floor->isEnabled() && ceiling->isEnabled());
        floor->trigger();
        ceiling->trigger();
        row.setSectorFloorZ(1, -1024);
        row.setSectorFloorZ(2, -2048);
        row.setSectorCeilingZ(1, -18432);
        row.setSectorCeilingZ(2, -20480);
        QVERIFY(editor->document() == row);
    }
    editor->recoverDocument(map, {});
    editor->setMode(MapEditor::Mode::Sectors);
    editor->centerOn(768, 256);
    select(2, true);
    select(0);
    QVERIFY(!floor->isEnabled());
    select(3);
    QVERIFY(floor->isEnabled() && ceiling->isEnabled()); // Disconnected
    select(1);
    QVERIFY(floor->isEnabled() && ceiling->isEnabled());
    floor->trigger();
    auto stepped = map;
    stepped.setSectorFloorZ(1, -1365);
    stepped.setSectorFloorZ(2, -2731);
    QVERIFY(editor->document() == stepped);
    QCOMPARE(editor->undoStack()->count(), 1);
    QCOMPARE(editor->scene()->selectedItems().size(), 4);
    floor->trigger();
    QCOMPARE(editor->undoStack()->count(), 1);
    ceiling->trigger();
    auto both = stepped;
    both.setSectorCeilingZ(1, -20480);
    both.setSectorCeilingZ(2, -18432);
    QVERIFY(editor->document() == both);
    QCOMPARE(editor->undoStack()->count(), 2);
    editor->undo();
    QVERIFY(editor->document() == stepped && ceiling->isEnabled());
    editor->undo();
    QVERIFY(editor->document() == map && floor->isEnabled());
    editor->redo();
    QVERIFY(editor->document() == stepped);

    select(4);
    QVERIFY(floor->isEnabled() && ceiling->isEnabled()); // Branch
    select(1, true);
    select(5);
    select(3);
    QVERIFY(floor->isEnabled()); // Three rooms, including a bend
    floor->trigger();
    stepped.setSectorFloorZ(5, -2731);
    QVERIFY(editor->document() == stepped);
    select(2);
    QVERIFY(floor->isEnabled() && ceiling->isEnabled()); // Loop
}

void MainWindowTest::testExtrudeWallFromMenu()
{
    auto *menu = window->findChild<QMenu *>("editMenu");
    QVERIFY(menu);
    auto *extrude = menu->findChild<QAction *>("extrudeWallAction");
    QVERIFY(extrude && menu->actions().contains(extrude));
    QCOMPARE(extrude->shortcut(), QKeySequence(Qt::Key_E));
    QVERIFY(!extrude->isEnabled());

    QTest::keyClick(editor, Qt::Key_L);
    QVERIFY(!extrude->isEnabled());
    auto *viewport = editor->viewport();
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(1024, 512));
    QVERIFY(extrude->isEnabled());
    const auto original = editor->document();
    const int history = editor->undoStack()->index();
    extrude->trigger();
    // The minimal platform has no system cursor for QTest::mouseMove to reposition.
    const auto position = editor->mapFromScene(1536, 512);
    QMouseEvent move(QEvent::MouseMove, position, viewport->mapToGlobal(position),
                     Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &move);
    QVERIFY(editor->document() == original);
    QCOMPARE(editor->undoStack()->index(), history);

    QTest::keyClick(editor, Qt::Key_Return);
    QCOMPARE(editor->document().sectors().size(), 2u);
    QCOMPARE(editor->document().sectorsAt({1024, 512}).size(), 2u);
    QCOMPARE(editor->undoStack()->index(), history + 1);
    QTest::keySequence(editor, QKeySequence::Undo);
    QVERIFY(editor->document() == original);
    QCOMPARE(editor->undoStack()->index(), history);
}

void MainWindowTest::testDestroyDuringPreview()
{
    QTest::keyClick(editor, Qt::Key_L);
    QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(1024, 512));
    QVERIFY(editor->canExtrudeSelection());
    QTest::keyClick(editor, Qt::Key_E);
    // Destroy the visible window without first closing it, as in an interrupted session.
    window.reset();
}

// Run an action synchronously while its nested dialog loops consume the expected replies.
// Close unexpected dialogs too, so a changed prompt produces a failure instead of a hang.
QString runWithDialogs(QList<Reply> replies, const std::function<void()> &action)
{
    QString error;
    QTimer responder;
    QObject::connect(&responder, &QTimer::timeout, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog) {
            return;
        }
        if (!replies.empty() && replies.front().title == dialog->windowTitle()) {
            const auto reply = replies.takeFirst();
            if (auto *message = qobject_cast<QMessageBox *>(dialog)) {
                if (auto *button = message->button(reply.button)) {
                    button->click();
                    return;
                }
            } else if (auto *file = qobject_cast<QFileDialog *>(dialog)) {
                if (reply.path.isEmpty()) {
                    file->reject();
                } else {
                    auto *name = file->findChild<QLineEdit *>("fileNameEdit");
                    if (!name) {
                        error = "Missing filename field";
                        file->reject();
                        return;
                    }
                    name->setText(reply.path);
                    dialog->accept();
                }
                return;
            }
        }
        if (error.isEmpty()) {
            error = "Unexpected dialog or buttons in " + dialog->windowTitle();
        }
        dialog->reject();
    });
    responder.start(5);
    action();
    if (error.isEmpty() && !replies.empty()) {
        error = "Missing dialog " + replies.front().title;
    }
    return error;
}

namespace {
enum Operation { New, Open, Recent, Archive, Close };
enum Scenario { Save, Discard, Cancel, CancelSaveAs, SaveFailure, InvalidMap, CancelOpen, EditProperty };
}

void MainWindowTest::saveInitialRoom(const QString &source)
{
    QSettings().setValue("files/lastMapDirectory", QFileInfo(source).absolutePath());
    auto *save = window->findChild<QAction *>("saveAction");
    QVERIFY(save);
    const auto error = runWithDialogs({{"Save Build Map", QMessageBox::NoButton, source}}, [save] { save->trigger(); });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(window->windowFilePath(), source);
    QVERIFY(!editor->hasUnsavedChanges());
}

void MainWindowTest::editFloorHeight()
{
    activateGuiTestWindow(window.get());
    QCOMPARE(QApplication::activeWindow(), window.get());
    auto *sectors = window->findChild<QAction *>("modeSectorsAction");
    QVERIFY(sectors);
    sectors->trigger();
    editor->centerOn(512, 512);
    QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(512, 512));
    auto *tree = window->findChild<QTreeWidget *>("PropertiesControl");
    QVERIFY(tree);
    QVERIFY(!tree->findItems("Floor Z", Qt::MatchExactly).isEmpty());
    tree->setFocus();
    tree->editItem(tree->findItems("Floor Z", Qt::MatchExactly).front(), 1);
    auto *edit = qobject_cast<QLineEdit *>(QApplication::focusWidget());
    QVERIFY2(edit && tree->isAncestorOf(edit), "Floor Z must have keyboard focus before typing");
    edit->selectAll();
    QTest::keyClicks(edit, "512");
    QVERIFY(!editor->hasUnsavedChanges());
}

void MainWindowTest::testSavePendingProperty()
{
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto source = files.filePath("room.map");
    saveInitialRoom(source);
    if (QTest::currentTestFailed()) {
        return;
    }
    editFloorHeight();
    if (QTest::currentTestFailed()) {
        return;
    }

    auto *save = window->findChild<QAction *>("saveAction");
    QVERIFY(save);
    QString error = runWithDialogs({}, [save] { save->trigger(); });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    MapDocument disk;
    QVERIFY2(disk.openMap(source, error), qPrintable(error));
    QCOMPARE(disk.sectors().size(), 1u);
    QCOMPARE(disk.sectors().front().floorz, 512);
    QVERIFY(!editor->hasUnsavedChanges());
    QVERIFY(editor->undoStack()->isClean());
    editor->undo();
    QCOMPARE(editor->document().sectors().front().floorz, 0);
    QVERIFY(editor->hasUnsavedChanges());
}

void MainWindowTest::testDocumentReplacement_data()
{
    QTest::addColumn<int>("operation");
    QTest::addColumn<int>("scenario");
    const QStringList operations{"new", "open", "recent", "archive", "close"};
    const QStringList scenarios{"save", "discard", "cancel", "cancelSaveAs", "saveFailure",
                                "invalidMap", "cancelOpen", "editProperty"};
    for (int op = New; op <= Close; ++op) {
        for (int test = Save; test <= EditProperty; ++test) {
            if ((test == InvalidMap && (op == New || op == Close)) || (test == CancelOpen && op != Open)) {
                continue;
            }
            QTest::newRow(qPrintable(operations[op] + "-" + scenarios[test])) << op << test;
        }
    }
}

void MainWindowTest::testDocumentReplacement()
{
    QFETCH(int, operation);
    QFETCH(int, scenario);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto source = files.filePath("original.map");
    const auto target = files.filePath("replacement.map");
    QString error;

    // Save through MainWindow so the current filename and clean undo index are real.
    const bool untitled = scenario == CancelSaveAs;
    if (!untitled) {
        saveInitialRoom(source);
        if (QTest::currentTestFailed()) {
            return;
        }
    }

    // Give the replacement a distinct height so loading the wrong file is detectable.
    auto replacement = editor->document();
    replacement.setSectorFloorZ(0, 2048);
    if (scenario == InvalidMap) {
        QFile broken(target);
        QVERIFY(broken.open(QIODevice::WriteOnly));
        QCOMPARE(broken.write("invalid"), 7);
    } else {
        QVERIFY2(saveBuildMap(replacement, target, error), qPrintable(error));
    }

    QAction *action = nullptr;
    QTreeWidget *members = nullptr;
    if (operation == New || operation == Open) {
        action = window->findChild<QAction *>(operation == New ? "newMapAction" : "openMapAction");
    } else if (operation == Recent) {
        auto *menu = window->findChild<QMenu *>("recentMenu");
        QVERIFY(menu);
        QSettings().setValue("files/recentMaps", QStringList{target});
        menu->aboutToShow();
        QVERIFY(!menu->actions().isEmpty());
        action = menu->actions().front();
    } else if (operation == Archive) {
        // Load a one-member GRP through the file manager, including its validation path.
        QFile map(target);
        QVERIFY(map.open(QIODevice::ReadOnly));
        QFile grp(files.filePath("rooms.grp"));
        QVERIFY(grp.open(QIODevice::WriteOnly));
        QDataStream out(&grp);
        out.setByteOrder(QDataStream::LittleEndian);
        out.writeRawData("KenSilverman", 12);
        out << quint32(1);
        const char memberName[12] = "ROOM.MAP";
        out.writeRawData(memberName, sizeof(memberName));
        out << quint32(map.size());
        QCOMPARE(grp.write(map.readAll()), map.size());
        grp.close();
        auto *manager = window->findChild<QAction *>("grpFileManagerAction");
        QVERIFY(manager);
        manager->trigger();
        auto *open = window->findChild<QAction *>("grpOpenAction");
        QVERIFY(open);
        error = runWithDialogs({{"Open GRP file", QMessageBox::NoButton, grp.fileName()}}, [open] { open->trigger(); });
        QVERIFY2(error.isEmpty(), qPrintable(error));
        members = open->parent()->findChild<QTreeWidget *>();
        QVERIFY(members);
        QCOMPARE(members->topLevelItemCount(), 1);
        activateGuiTestWindow(window.get());
        editor->setFocus();
    }
    if (operation != Archive && operation != Close) {
        QVERIFY(action && action->isEnabled());
    }

    // A pending cell is the only change in this case. The command must commit it
    // before checking whether an unsaved-changes prompt is needed.
    if (scenario == EditProperty) {
        editFloorHeight();
        if (QTest::currentTestFailed()) {
            return;
        }
    } else {
        // Invert the room to force the normal save validator to reject the edit.
        editor->setSectorHeight(0, true, scenario == SaveFailure ? -16384 : 512);
        QVERIFY(editor->hasUnsavedChanges());
    }
    const auto original = editor->document();
    const auto history = editor->undoStack()->index();
    const auto filename = window->windowFilePath();
    const auto title = window->windowTitle();
    auto *timer = window->findChild<QTimer *>("autosaveTimer");
    QVERIFY(timer && QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    const auto snapshots = RecoveryFile::candidates(RecoveryFile::directory());
    QCOMPARE(snapshots.size(), scenario == EditProperty ? 0 : 1);

    // Archive members are validated before the prompt. Disk files are opened afterwards.
    const bool invalidArchive = operation == Archive && scenario == InvalidMap;
    const bool saving = scenario == Save || scenario == EditProperty;
    const bool proceed = saving || scenario == Discard;
    QList<Reply> replies;
    if (!invalidArchive) {
        const auto answer = scenario == Cancel ? QMessageBox::Cancel
            : saving || scenario == CancelSaveAs || scenario == SaveFailure ? QMessageBox::Save
                                                                           : QMessageBox::Discard;
        replies.append({"Unsaved changes", answer, {}});
    }
    if (scenario == CancelSaveAs) {
        replies.append({"Save Build Map", QMessageBox::NoButton, {}});
    } else if (scenario == SaveFailure) {
        replies.append({"Unable to save map", QMessageBox::Ok, {}});
    } else if (operation == Open && (proceed || scenario == InvalidMap || scenario == CancelOpen)) {
        replies.append({"Open Build Map", QMessageBox::NoButton, scenario == CancelOpen ? QString{} : target});
    }
    if (scenario == InvalidMap) {
        replies.append({invalidArchive ? "Open archive map" : "Unable to open map", QMessageBox::Ok, {}});
    }
    error = runWithDialogs(replies, [&] {
        if (operation == Close) {
            window->close();
        } else if (operation == Archive) {
            members->itemDoubleClicked(members->topLevelItem(0), 0);
        } else {
            action->trigger();
        }
    });
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // Verify both the on-disk source and the live session after every decision.
    if (!untitled) {
        MapDocument disk;
        QVERIFY2(disk.openMap(source, error), qPrintable(error));
        QCOMPARE(disk.sectors().size(), 1u);
        QCOMPARE(disk.sectors().front().floorz, saving ? 512 : 0);
    }
    QCOMPARE(window->isVisible(), !(operation == Close && proceed));
    if (!proceed) {
        QVERIFY(editor->document() == original);
        QVERIFY(editor->hasUnsavedChanges());
        QCOMPARE(window->windowFilePath(), filename);
        QCOMPARE(window->windowTitle(), title);
        QCOMPARE(editor->undoStack()->index(), history);
        QCOMPARE(RecoveryFile::candidates(RecoveryFile::directory()), snapshots);
        QVERIFY(timer->isActive());
        return;
    }
    QVERIFY(RecoveryFile::candidates(RecoveryFile::directory()).empty());
    if (operation == Close) {
        QVERIFY(!timer->isActive());
        return;
    }
    QCOMPARE(editor->undoStack()->count(), 0);
    QCOMPARE(editor->hasUnsavedChanges(), operation == Archive);
    QCOMPARE(window->windowFilePath(), operation == Open || operation == Recent ? target : QString{});
    if (operation == New) {
        QVERIFY(editor->document().sectors().empty());
    } else {
        QCOMPARE(editor->document().sectors().size(), 1u);
        QCOMPARE(editor->document().sectors().front().floorz, 2048);
    }
}

int main(int argc, char **argv)
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    MainWindowTest tests;
    return QTest::qExec(&tests, argc, argv);
}

void MainWindowTest::testPrefabLibrary()
{
    auto original = editor->document();
    for (int tile : {130, 2}) {
        auto sprite = original.addSprite({256, 256});
        original.setSpriteTexture(sprite, tile);
        original.setSpriteLotag(sprite, 42);
    }
    editor->recoverDocument(original, {});
    editor->setMode(MapEditor::Mode::Sectors);
    editor->setGeometryMode(MapEditor::GeometryMode::Independent);
    editor->centerOn(512, 512);
    QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, editor->mapFromScene({512, 512}));
    editor->copySelectedSectors();
    auto *openLibrary = window->findChild<QAction *>("prefabLibraryAction");
    QVERIFY(openLibrary);
    QCOMPARE(openLibrary->shortcut(), QKeySequence("Ctrl+Shift+P"));
    auto *library = window->findChild<QDialog *>("PrefabLibraryWindow");
    QVERIFY(library && library->isWindow() && !library->isModal() && !library->isVisible());
    auto *list = library->findChild<QListWidget *>("prefabItems");
    QVERIFY(list);
    QTimer::singleShot(0, [] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (dialog) {
            if (auto *name = dialog->findChild<QLineEdit *>()) {
                name->setText("Door");
            }
            dialog->accept();
        }
    });
    QTest::mouseClick(editor->viewport(), Qt::RightButton, Qt::NoModifier, editor->mapFromScene({512, 512}));
    auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    QVERIFY(menu);
    auto *save = menu->actions().first();
    menu->close();
    save->trigger();
    QVERIFY(library->isVisible());
    const auto defaults = list->findItems("Switch door", Qt::MatchExactly);
    QCOMPARE(defaults.size(), 1);
    QVERIFY(defaults.first()->data(Qt::UserRole).toString().startsWith(":/prefabs/"));
    const auto saved = list->findItems("Door", Qt::MatchExactly);
    QCOMPARE(saved.size(), 1);
    auto *item = saved.first();
    QCOMPARE(item->text(), "Door");
    QVERIFY(!item->icon().isNull());
    auto *categories = library->findChild<QListWidget *>("prefabCategories");
    auto *search = library->findChild<QLineEdit *>();
    auto *keepOpen = library->findChild<QCheckBox *>();
    QVERIFY(categories && search && keepOpen);
    categories->setCurrentRow(2);
    search->setText("Door");
    QVERIFY(defaults.first()->isHidden() && !item->isHidden());
    list->setCurrentItem(item);
    int assigned = 0;
    QTimer::singleShot(0, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (dialog) {
            if (auto *table = dialog->findChild<QTableWidget *>()) {
                assigned = table->item(0, 1)->text().toInt();
            }
            dialog->accept();
        }
    });
    list->itemActivated(item);
    QVERIFY(assigned > 0 && assigned != 42);
    QVERIFY(!library->isVisible());
    QCOMPARE(QSettings().value("prefabs/search").toString(), "Door");
    QCOMPARE(QSettings().value("prefabs/filter").toString(), "personal");
    QVERIFY(!QSettings().value("prefabs/geometry").toByteArray().isEmpty());
    QVERIFY(editor->hasFloatingPaste());
    editor->setMode(MapEditor::Mode::Draw);
    const auto placed = editor->document();
    QCOMPARE(placed.sprites().size(), 4u);
    QCOMPARE(placed.sprites()[2].lotag, assigned);
    QCOMPARE(placed.sprites()[3].lotag, assigned);
    editor->undo();
    QVERIFY(editor->document() == original);
    editor->redo();
    QVERIFY(editor->document() == placed);

    openLibrary->trigger();
    QVERIFY(library->isVisible());
    QCOMPARE(search->text(), "Door");
    QCOMPARE(categories->currentItem()->text(), "Personal");
    item = list->currentItem();
    QVERIFY(item && item->text() == "Door");
    keepOpen->setChecked(true);

    // Cancelling a second instance leaves both the map and channel allocation untouched.
    QTimer::singleShot(0, [] {
        if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            dialog->accept();
        }
    });
    auto *insert = library->findChild<QPushButton *>("insertPrefab");
    QVERIFY(insert && insert->isEnabled());
    insert->click();
    QVERIFY(library->isVisible());
    QVERIFY(editor->hasFloatingPaste());
    QTest::keyClick(editor, Qt::Key_Escape);
    QVERIFY(editor->document() == placed);

    for (int mode : {1, 2}) {
        QTimer::singleShot(0, [mode] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                dialog->findChild<QComboBox *>()->setCurrentIndex(mode);
                if (mode == 2) {
                    dialog->findChild<QTableWidget *>()->item(0, 1)->setText("77");
                }
                dialog->accept();
            }
        });
        list->itemActivated(item);
        editor->setMode(MapEditor::Mode::Draw);
        QCOMPARE(editor->document().sprites().back().lotag, mode == 1 ? 42 : 77);
    }
    // Prefab operations leave regular copy/paste unchanged.
    editor->pasteCopiedSectors();
    editor->setMode(MapEditor::Mode::Draw);
    QCOMPARE(editor->document().sprites().back().lotag, 42);
    // Exercise the same view change signal without requiring a GRP or an OpenGL context.
    auto *views = qobject_cast<QStackedWidget *>(window->centralWidget());
    QVERIFY(views);
    views->setCurrentIndex(1);
    QVERIFY(library->isVisible());
    QVERIFY(!insert->isEnabled());
    list->itemActivated(item);
    QVERIFY(!editor->hasFloatingPaste());
    views->setCurrentWidget(editor);
    QVERIFY(library->isVisible() && insert->isEnabled());
    library->close();
    QVERIFY(QSettings().value("prefabs/keepOpen").toBool());
    QVERIFY(QFile::remove(item->data(Qt::UserRole).toString()));
}

void MainWindowTest::testEffectCreation()
{
    auto *action = window->findChild<QAction *>("createEffect");
    auto *dialog = window->findChild<QDialog *>("effectWindow");
    auto *kind = window->findChild<QComboBox *>("effectKind");
    auto *apply = window->findChild<QPushButton *>("applyEffect");
    QVERIFY(action && dialog && kind && apply);
    const auto original = editor->document();
    const auto before = editor->undoStack()->index();
    const auto viewportSize = editor->viewport()->size();
    action->trigger();
    QVERIFY(dialog->isVisible() && dialog->isWindow() && !dialog->isModal());
    QCOMPARE(editor->viewport()->size(), viewportSize);
    QVERIFY(!apply->isEnabled());
    QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(512, 512));
    QVERIFY(!apply->isEnabled()); // No adjacent ceiling for a door.
    kind->setCurrentText("Light switch");
    QVERIFY(apply->isEnabled());
    const auto preview = editor->viewport()->grab().toImage();
    kind->setCurrentText("Floor lift");
    QVERIFY(!apply->isEnabled());
    QVERIFY(preview != editor->viewport()->grab().toImage());
    kind->setCurrentText("Light switch");
    QVERIFY(original == editor->document());
    QTest::keyClick(dialog, Qt::Key_Escape);
    QVERIFY(!dialog->isVisible());
    QVERIFY(preview != editor->viewport()->grab().toImage());
    action->trigger();
    QVERIFY(apply->isEnabled());
    dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Cancel)->click();
    QVERIFY(!dialog->isVisible());
    QVERIFY(original == editor->document());
    QCOMPARE(editor->undoStack()->index(), before);

    QTest::mouseClick(editor->viewport(), Qt::RightButton, Qt::NoModifier, editor->mapFromScene(512, 512));
    auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    QVERIFY(menu && menu->actions().contains(action));
    menu->close();
    action->trigger();
    QVERIFY(apply->isEnabled());
    apply->click();
    QVERIFY(!dialog->isVisible());
    QCOMPARE(editor->undoStack()->index(), before + 1);
    const auto changed = editor->document();
    QCOMPARE(changed.sprites().size(), 2u);
    QCOMPARE(changed.sectors()[0].floorshade, 32);
    editor->undo();
    QVERIFY(original == editor->document());
    editor->redo();
    QVERIFY(changed == editor->document());
    action->trigger();
    QVERIFY(!apply->isEnabled()); // Existing controller blocks a duplicate.
}

void MainWindowTest::testEffectPlans()
{
    using Effects::Kind;
    MapDocument map;
    QVERIFY(map.addPolyline({{0,0}, {1024,0}, {1024,1024}, {0,1024}}, true));
    QVERIFY(map.addPolyline({{1024,0}, {2048,0}, {2048,1024}, {1024,1024}}, true));
    map.setPlayerStartSector(0);
    const auto door = Effects::create(map, {1}, {Kind::CeilingDoor});
    QVERIFY2(door.result, qPrintable(door.description));
    QCOMPARE(door.result->sectors()[1].lotag, 20);
    QCOMPARE(door.result->sectors()[1].ceilingz, map.sectors()[1].floorz);
    QCOMPARE(door.result->sprites().size(), 1u);
    QCOMPARE(door.result->sprites()[0].lotag, 10);
    QCOMPARE(door.result->sprites()[0].hitag, 200);
    QVERIFY(!Effects::create(map, {0}, {Kind::CeilingDoor}).result);
    QVERIFY(!Effects::create(map, {1}, {Kind::FloorLift}).result);
    map.setSectorFloorZ(1, 4096);
    QVERIFY(!Effects::create(map, {1}, {Kind::FloorLift}).result); // Missing return landing.
    MapDocument shaft = map;
    QVERIFY(shaft.addPolyline({{2048,0}, {3072,0}, {3072,1024}, {2048,1024}}, true));
    shaft.setSectorFloorZ(2, 4096);
    const auto lift = Effects::create(shaft, {1}, {Kind::FloorLift});
    QVERIFY2(lift.result, qPrintable(lift.description));
    QCOMPARE(lift.result->sectors()[1].lotag, 17);
    shaft.setSectorFloorZ(1, 0);
    const auto down = Effects::create(shaft, {1}, {Kind::FloorLift});
    QVERIFY(down.result);
    QCOMPARE(down.result->sectors()[1].lotag, 16);

    // A multiswitch reserves four consecutive channels, including implicit states.
    auto sprite = map.addSprite({128,128});
    map.setSpriteTexture(sprite, 146);
    map.setSpriteLotag(sprite, 1);
    QVERIFY(!Effects::create(map, {0}, {Kind::Teleporter}).result);
    const auto pair = Effects::create(map, {0, 1}, {Kind::Teleporter, 0, 90, 270});
    QVERIFY2(pair.result, qPrintable(pair.description));
    QCOMPARE(pair.result->sprites().size(), 3u);
    for (size_t i = 0; i < 2; ++i) {
        const auto &end = pair.result->sprites()[i + 1];
        QCOMPARE(end.texture, 1);
        QCOMPARE(end.lotag, 7);
        QCOMPARE(end.hitag, 5);
        QCOMPARE(end.z, map.sectors()[i].floorz);
        QCOMPARE(end.angle, i == 0 ? 90 : 270);
        QVERIFY(end.sectorId == i);
    }
    Effects::Options light{Kind::LightSwitch};
    for (auto id : map.sectors()[1].walls) {
        if (!map.walls()[id].isTwoSided()) {
            light.switchWall = int(id);
            break;
        }
    }
    const auto lighting = Effects::create(map, {0, 1}, light);
    QVERIFY2(lighting.result, qPrintable(lighting.description));
    const auto &control = lighting.result->sprites()[1];
    const auto &effector = lighting.result->sprites()[2];
    QCOMPARE(control.texture, 134);
    QVERIFY(control.sectorId == 1 && (control.cstat & 16));
    QCOMPARE(control.lotag, effector.hitag);
    QCOMPARE(effector.lotag, 12);
    QVERIFY(effector.sectorId == 0);
    QCOMPARE(lighting.result->sectors()[1].floorshade, 0);
    // Only the pre-existing multiswitch is unmatched, not the new helpers.
    for (const auto *plan : {&pair, &lighting}) {
        const auto warnings = EffectChannels::warnings(*plan->result);
        QCOMPARE(warnings.size(), 1u);
        QCOMPARE(warnings.front().id, sprite);
    }
    for (const auto *plan : {&door, &lift, &pair, &lighting}) {
        const auto check = checkMap(*plan->result);
        QVERIFY2(check.valid, qPrintable(check.message));
    }
}

void MainWindowTest::testCreateStairs()
{
    auto *action = window->findChild<QAction *>("createStairsAction");
    QVERIFY(action && !action->isEnabled());
    auto *view = editor->viewport();
    editor->setMode(MapEditor::Mode::Lines);
    QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(1024, 512));
    QVERIFY(action->isEnabled());
    const auto original = editor->document();
    action->trigger();
    QTest::keyClick(editor, Qt::Key_Escape);
    QVERIFY(editor->document() == original);
    action->trigger();
    QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(1536, 512));
    QVERIFY2(editor->document().sectors().size() == 9, qPrintable(window->statusBar()->currentMessage()));
    QCOMPARE(editor->scene()->selectedItems().size(), 8);
    editor->undoStack()->undo();
    QVERIFY(editor->document() == original);

    // Extending inward must not subdivide the original room.
    editor->setMode(MapEditor::Mode::Lines);
    if (!action->isEnabled()) {
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(1024, 512));
    }
    action->trigger();
    QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(512, 512));
    QVERIFY(editor->document() == original);
    const auto position = editor->mapFromScene(2048, 512);
    QMouseEvent move(QEvent::MouseMove, position, view->mapToGlobal(position),
                     Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view, &move);
    QTest::keyClick(editor, Qt::Key_Space);
    // Drag the midpoint handle sideways to bend the locked run.
    QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(1536,512));
    QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(1536,560));
    QTest::keyClick(editor, Qt::Key_W);
    QTest::keyClick(editor, Qt::Key_C);
    QTest::keyClick(editor, Qt::Key_Return);
    QVERIFY2(editor->document().sectors().size() == 9, qPrintable(window->statusBar()->currentMessage()));
    for (const auto &sector : editor->document().sectors()) {
        QCOMPARE(sector.floorz - sector.ceilingz, 16384);
    }
    editor->undoStack()->undo();
    QVERIFY(editor->document() == original);

    MapDocument map;
    for (double x : {0, 512, 1024}) {
        QVERIFY(map.addPolyline({{x,0},{x+512,0},{x+512,512},{x,512}}, true));
    }
    map.setSectorFloorZ(2, -4097);
    editor->recoverDocument(map, {});
    editor->setMode(MapEditor::Mode::Sectors);
    editor->centerOn(768, 256);
    QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(768,256));
    QVERIFY(action->isEnabled());
    action->trigger();
    const auto center = editor->mapFromScene(768,256);
    const auto zoom = editor->transform();
    QWheelEvent wheel(QPointF(center), QPointF(view->mapToGlobal(center)), {}, {0, 120}, Qt::NoButton,
                      Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(view, &wheel);
    QCOMPARE(editor->transform(), zoom);
    QVERIFY(editor->document() == map);
    QTest::keyClick(editor, Qt::Key_Return);
    const auto &result = editor->document();
    QVERIFY2(result.sectors().size() == 6, qPrintable(window->statusBar()->currentMessage()));
    QCOMPARE(editor->scene()->selectedItems().size(), 4);
    QCOMPARE(result.sectors()[0].floorz, 0);
    QCOMPARE(result.sectors()[2].floorz, -4097);
    for (int i = 0; i < 4; ++i) {
        const auto ids = result.sectorsAt({576.0 + 128*i, 256});
        QCOMPARE(ids.size(), 1u);
        QCOMPARE(result.sectors()[ids.front()].floorz, std::round(-4097.0*(i+1)/5));
    }
    editor->undoStack()->undo();
    QVERIFY(editor->document() == map);

    // Bridge two independent landing walls and interpolate both planes.
    MapDocument landings;
    for (double x : {0, 1024}) {
        QVERIFY(landings.addPolyline({{x,0},{x+512,0},{x+512,512},{x,512}}, true));
    }
    landings.setSectorFloorZ(1, -4096);
    landings.setSectorCeilingZ(1, -20480);
    editor->recoverDocument(landings, {});
    editor->setMode(MapEditor::Mode::Lines);
    editor->centerOn(768, 256);
    QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(512,256));
    QTest::mouseClick(view, Qt::LeftButton, Qt::ShiftModifier, editor->mapFromScene(1024,256));
    QVERIFY(action->isEnabled());
    action->trigger();
    QTest::keyClick(editor, Qt::Key_C);
    QTest::keyClick(editor, Qt::Key_C);
    QTest::keyClick(editor, Qt::Key_Return);
    QVERIFY2(result.sectors().size() == 5, qPrintable(window->statusBar()->currentMessage()));
    QCOMPARE(result.sectorsAt({512,256}).size(), 2u);
    QCOMPARE(result.sectorsAt({1024,256}).size(), 2u);
    const auto middle = result.sectorsAt({768,256});
    QCOMPARE(middle.size(), 1u);
    QCOMPARE(result.sectors()[middle.front()].floorz, -2048);
    QCOMPARE(result.sectors()[middle.front()].ceilingz, -18432);
    editor->undoStack()->undo();
    QVERIFY(editor->document() == landings);
    editor->setMode(MapEditor::Mode::Lines);
    QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(512,256));
    QTest::mouseClick(view, Qt::LeftButton, Qt::ShiftModifier, editor->mapFromScene(1024,256));
    QVERIFY(action->isEnabled());
    action->trigger();
    QTest::keyClick(editor, Qt::Key_G);
    QTest::keyClick(editor, Qt::Key_Return);
    QCOMPARE(result.sectors().size(), 6u);
    for (std::size_t id = 2; id < 6; ++id) {
        QCOMPARE(result.sectors()[id].floorz, 0);
    }
}
