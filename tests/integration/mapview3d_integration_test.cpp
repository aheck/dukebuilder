#include "mainwindow_test.h"
#include "mapview3d.h"
#include "previewcamera.h"

#include <QAction>
#include <QDockWidget>
#include <QToolBar>

void MainWindowTest::testPreviewEdits()
{
    // Use the real view's callbacks at the boundary where a renderer-approved
    // change enters the document. No texture archive or GL context is required.
    MapView3D *view = nullptr;
    for (auto *widget : window->findChildren<QOpenGLWidget *>()) {
        if (auto *candidate = dynamic_cast<MapView3D *>(widget)) {
            view = candidate;
            break;
        }
    }
    QVERIFY(view);
    QVERIFY(view->continuousEditChanged && view->surfaceHeightChanged && view->sectorChanged);
    QVERIFY(view->spriteChanged && view->wallSideChanged && view->shadesChanged && view->surfacesChanged);
    auto room = editor->document();
    room.setPlayerStartPosition({256, 256});
    room.setSpriteTexture(room.addSprite({768, 256}), 42);
    editor->recoverDocument(room, {});
    const auto path = settings.filePath("preview.map");
    QString error;
    QVERIFY2(editor->saveMap(path, error), qPrintable(error));

    // Repeated input in one gesture must undo as one edit.
    view->continuousEditChanged("floor:0");
    view->surfaceHeightChanged(0, true, 128);
    view->surfaceHeightChanged(0, true, 256);
    view->continuousEditChanged({});
    QCOMPARE(editor->undoStack()->count(), 1);
    QVERIFY(editor->hasUnsavedChanges());
    editor->undo();
    QVERIFY(editor->document() == room);
    QVERIFY(!editor->hasUnsavedChanges());
    editor->redo();
    QCOMPARE(editor->document().sectors()[0].floorz, 256);

    auto sector = editor->document().sectors()[0];
    sector.ceilingTexture = 83;
    view->sectorChanged(0, sector);
    auto side = room.walls()[0].forwardSide;
    side.texture = 71;
    side.xpanning = 46;
    view->wallSideChanged(0, false, side);
    auto sprite = room.sprites()[0];
    sprite.texture = 91;
    view->spriteChanged(0, sprite);
    const auto beforeShade = editor->document();
    auto preview = beforeShade;
    QVERIFY2(placePreviewCamera(preview, {768, 768}, error), qPrintable(error));
    QVERIFY(!(preview.playerStart() == room.playerStart()));
    sector.floorshade = 9;
    sector.hitag = 77;
    preview.setSector(0, sector);
    view->shadesChanged(preview);
    QCOMPARE(editor->document().sectors()[0].floorshade, 9);
    QCOMPARE(editor->document().sectors()[0].hitag, 0);
    QVERIFY(editor->document().playerStart() == room.playerStart());
    editor->undo();
    QVERIFY(editor->document() == beforeShade);
    editor->redo();

    // A multi-surface transaction must preserve the real spawn and reject stale topology.
    const auto beforeBatch = editor->document();
    preview.setSectorFloorTexture(0, 68);
    view->surfacesChanged(preview, "Change surfaces");
    const auto edited = editor->document();
    QCOMPARE(edited.sectors()[0].floorTexture, 68);
    QVERIFY(edited.playerStart() == room.playerStart());
    const int history = editor->undoStack()->count();
    QVERIFY(preview.splitWall(0, {512, 0}));
    view->surfacesChanged(preview, "Stale edit");
    QCOMPARE(editor->undoStack()->count(), history);
    QVERIFY(editor->document() == edited);
    editor->undo();
    QVERIFY(editor->document() == beforeBatch);
    editor->redo();
    QVERIFY(editor->document() == edited);

    QVERIFY2(editor->saveMap(path, error), qPrintable(error));
    editor->undo();
    QVERIFY(editor->hasUnsavedChanges());
    editor->redo();
    QVERIFY(!editor->hasUnsavedChanges());
    QVERIFY2(editor->openMap(path, error), qPrintable(error));
    const auto &loaded = editor->document();
    QCOMPARE(loaded.playerStart().position, room.playerStart().position);
    QCOMPARE(loaded.sectors()[0].floorz, 256);
    QCOMPARE(loaded.sectors()[0].floorshade, 9);
    QCOMPARE(loaded.sectors()[0].ceilingTexture, 83);
    QCOMPARE(loaded.sectors()[0].floorTexture, 68);
    QCOMPARE(loaded.walls()[0].forwardSide.texture, 71);
    QCOMPARE(loaded.walls()[0].forwardSide.xpanning, 46);
    QCOMPARE(loaded.sprites().at(0).texture, 91);
}

void MainWindowTest::testPreviewFailure()
{
    // No GRP is configured. A failed transition must restore 2D actions and focus.
    auto *toggle = window->findChild<QAction *>("toggle3D");
    auto *panel = window->findChild<QDockWidget *>("PropertiesDock");
    auto *toolbar = window->findChild<QToolBar *>("EditorToolBar");
    QVERIFY(toggle && panel && toolbar);
    const auto before = editor->document();
    const int history = editor->undoStack()->index();
    const auto error = runWithDialogs({{"Unable to enter 3D mode", QMessageBox::Ok, {}}}, [toggle] {
        toggle->trigger();
    });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(editor->isVisible() && !toggle->isChecked());
    QVERIFY(panel->isEnabled() && toolbar->isEnabled());
    // The minimal platform may leave the top-level window inactive after a modal.
    QCOMPARE(window->focusWidget(), editor);
    QVERIFY(editor->document() == before);
    QCOMPARE(editor->undoStack()->index(), history);
    QVERIFY(editor->hasUnsavedChanges());
}
