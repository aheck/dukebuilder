#include "mainwindow_test.h"
#include "recovery.h"

#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QSettings>
#include <QTimer>
#include <QToolBar>

void MainWindowTest::testPartialSaveAndRetry()
{
    const auto source = settings.filePath("before.map");
    saveInitialRoom(source);
    if (QTest::currentTestFailed()) {
        return;
    }
    const auto image = settings.filePath("guide.png");
    QImage guide(32, 32, QImage::Format_RGB32);
    guide.fill(Qt::cyan);
    QVERIFY(guide.save(image));
    QString error;
    QVERIFY2(editor->loadReferenceImage(image, error), qPrintable(error));
    editor->setSectorHeight(0, true, 512);
    const auto before = editor->document();
    const auto metadata = editor->referenceImageMetadata();
    const auto history = editor->undoStack()->index();
    auto *timer = window->findChild<QTimer *>("autosaveTimer");
    QVERIFY(timer && QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    const auto snapshots = RecoveryFile::candidates(RecoveryFile::directory());
    QCOMPARE(snapshots.size(), 1);

    // Block only the sidecar with a directory. This also fails when the test
    // process has permission to write read-only files.
    const auto target = settings.filePath("after.map");
    const auto sidecar = target + ".dukebuilder.json";
    QVERIFY(QDir().mkdir(sidecar));
    auto *saveAs = window->findChild<QAction *>("saveAsAction");
    QVERIFY(saveAs);
    error = runWithDialogs({{"Save Build Map", QMessageBox::NoButton, target},
                            {"Unable to save map", QMessageBox::Ok, {}}}, [saveAs] { saveAs->trigger(); });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    MapDocument disk;
    QVERIFY2(disk.openMap(target, error), qPrintable(error));
    QCOMPARE(disk.sectors().at(0).floorz, 512);
    QCOMPARE(window->windowFilePath(), source);
    QVERIFY(editor->hasUnsavedChanges());
    QVERIFY(!editor->undoStack()->isClean());
    QCOMPARE(editor->undoStack()->index(), history);
    QVERIFY(editor->document() == before);
    QVERIFY(editor->referenceImageMetadata() == metadata);
    QCOMPARE(RecoveryFile::candidates(RecoveryFile::directory()), snapshots);

    editor->undo();
    QCOMPARE(editor->document().sectors().at(0).floorz, 0);
    QVERIFY(editor->hasUnsavedChanges());
    editor->redo();
    QVERIFY(editor->document() == before);
    error = runWithDialogs({{"Unsaved changes", QMessageBox::Cancel, {}}}, [&] { window->close(); });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(window->isVisible());
    QCOMPARE(RecoveryFile::candidates(RecoveryFile::directory()), snapshots);

    // Retry with the same destination after clearing the failed export.
    QVERIFY(QDir().rmdir(sidecar));
    QVERIFY(QFile::remove(target));
    error = runWithDialogs({{"Save Build Map", QMessageBox::NoButton, target}}, [saveAs] { saveAs->trigger(); });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(window->windowFilePath(), target);
    QVERIFY(editor->undoStack()->isClean());
    QVERIFY(!editor->hasUnsavedChanges());
    QVERIFY(RecoveryFile::candidates(RecoveryFile::directory()).empty());
    QVERIFY2(editor->openMap(target, error), qPrintable(error));
    QVERIFY(editor->referenceImageMetadata() == metadata);
    QVERIFY2(disk.openMap(source, error), qPrintable(error));
    QCOMPARE(disk.sectors().at(0).floorz, 0);
}

void MainWindowTest::testShortcutFocusAndHistory()
{
    auto *move = window->findChild<QAction *>("moveAction");
    auto *toolbar = window->findChild<QToolBar *>("EditorToolBar");
    auto *undo = window->findChild<QAction *>("undoAction");
    auto *redo = window->findChild<QAction *>("redoAction");
    QVERIFY(move && toolbar && toolbar->actions().contains(move) && undo && redo);
    QVERIFY(!move->isEnabled());
    saveInitialRoom(settings.filePath("focus.map"));
    if (QTest::currentTestFailed()) {
        return;
    }
    editFloorHeight();
    if (QTest::currentTestFailed()) {
        return;
    }

    // Mode shortcuts should be ordinary text while a cell has focus.
    auto *field = qobject_cast<QLineEdit *>(QApplication::focusWidget());
    QVERIFY(field);
    QTest::keyClick(field, Qt::Key_L);
    QVERIFY(field->hasFocus());
    QCOMPARE(field->text(), QString("512l"));
    QTest::keyClick(field, Qt::Key_Escape);
    QVERIFY(!editor->hasUnsavedChanges());
    QVERIFY(move->isEnabled());
    editor->setFocus();
    QTest::keyClick(editor, Qt::Key_M);
    QVERIFY(!editor->canAutosave());
    QTest::keyClick(editor, Qt::Key_Escape);
    QVERIFY(editor->canAutosave());
    QVERIFY(move->isEnabled());
    QVERIFY(!editor->hasUnsavedChanges());
    QVERIFY(undo->isEnabled() && !redo->isEnabled());
    undo->trigger();
    QVERIFY(editor->document().sectors().empty());
    QVERIFY(!move->isEnabled());
    QVERIFY(!undo->isEnabled() && redo->isEnabled());
    redo->trigger();
    QCOMPARE(editor->document().sectors().size(), 1u);
    QVERIFY(undo->isEnabled() && !redo->isEnabled());
    QVERIFY(!editor->hasUnsavedChanges());
}

void MainWindowTest::testPlaytestFailures()
{
    auto *run = window->findChild<QAction *>("runMapAction");
    QVERIFY(run);
    const auto original = editor->document();
    QSettings().setValue("eduke32/binaryPath", settings.filePath("missing-engine"));
    auto error = runWithDialogs({{"Save Build Map", QMessageBox::NoButton, {}}}, [run] { run->trigger(); });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(editor->hasUnsavedChanges());
    QVERIFY(window->windowFilePath().isEmpty());

    const auto path = settings.filePath("playtest.map");
    error = runWithDialogs({{"Save Build Map", QMessageBox::NoButton, path},
                            {"Unable to run eDuke32", QMessageBox::Ok, {}}}, [run] { run->trigger(); });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(editor->document() == original);
    QVERIFY(!editor->hasUnsavedChanges());
    QCOMPARE(window->windowFilePath(), path);
    QVERIFY(QFile::exists(path));
}

void MainWindowTest::testGeometrySettings()
{
    auto *connections = window->findChild<QComboBox *>("GeometryMode");
    QVERIFY(connections);
    QCOMPARE(connections->currentIndex(), 0);
    connections->setCurrentIndex(1);
    connections->activated(1);
    QCOMPARE(editor->geometryMode(), MapEditor::GeometryMode::Independent);
    QVERIFY(QSettings().value("editor/independentGeometry").toBool());

    // Reopen in the same profile to exercise both directions of the binding.
    window.reset();
    startWindow();
    if (QTest::currentTestFailed()) {
        return;
    }
    connections = window->findChild<QComboBox *>("GeometryMode");
    QVERIFY(connections);
    QCOMPARE(connections->currentIndex(), 1);
    QCOMPARE(editor->geometryMode(), MapEditor::GeometryMode::Independent);
    editor->setGeometryMode(MapEditor::GeometryMode::Connect);
    QCOMPARE(connections->currentIndex(), 0);
    QVERIFY(!QSettings().value("editor/independentGeometry").toBool());
}

void MainWindowTest::testClipboardAcrossMaps()
{
    auto original = editor->document();
    original.setSpriteTexture(original.addSprite({256, 256}), 57);
    original.setSectorFloorTexture(0, 123);
    editor->recoverDocument(original, {});
    editor->setMode(MapEditor::Mode::Sectors);
    QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(512, 512));
    editor->copySelectedSectors();

    auto *create = window->findChild<QAction *>("newMapAction");
    QVERIFY(create);
    const auto error = runWithDialogs({{"Unsaved changes", QMessageBox::Discard, {}}}, [create] {
        create->trigger();
    });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto empty = editor->document();
    QVERIFY(empty.sectors().empty());
    editor->pasteCopiedSectors();
    QVERIFY(editor->hasFloatingPaste());
    // Leaving sector mode commits the floating group as one operation.
    editor->setMode(MapEditor::Mode::Lines);
    QVERIFY(!editor->hasFloatingPaste());
    const auto pasted = editor->document();
    QCOMPARE(pasted.sectors().size(), 1u);
    QCOMPARE(pasted.sectors()[0].floorTexture, 123);
    QCOMPARE(pasted.sprites().size(), 1u);
    QCOMPARE(pasted.sprites()[0].texture, 57);
    QCOMPARE(pasted.sectorsAt(pasted.sprites()[0].position).size(), 1u);
    QCOMPARE(editor->undoStack()->count(), 1);
    editor->undo();
    QVERIFY(editor->document() == empty);
    QVERIFY(!editor->hasUnsavedChanges());
    editor->redo();
    QVERIFY(editor->document() == pasted);
}
