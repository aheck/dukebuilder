#include "mainwindow_test.h"
#include "recovery.h"

#include <QAction>
#include <QFile>
#include <QTimer>

namespace {
QStringList snapshots()
{
    return RecoveryFile::candidates(RecoveryFile::directory());
}
}

void MainWindowTest::testAutosaveBoundaries()
{
    auto *timer = window->findChild<QTimer *>("autosaveTimer");
    QVERIFY(timer && timer->isActive());
    QCOMPARE(timer->interval(), 60000);
    const auto tick = [timer] { return QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection); };
    QVERIFY(tick());
    const auto paths = snapshots();
    QCOMPARE(paths.size(), 1);
    QFile file(paths.front());
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto initial = file.readAll();
    file.close();

    // A drag is an open transaction. Even an earlier committed change should
    // wait for the drag to finish before replacing the last recoverable copy.
    editor->setSectorHeight(0, true, 512);
    editor->setMode(MapEditor::Mode::Vertices);
    auto *viewport = editor->viewport();
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(0, 0));
    editor->moveSelection();
    QVERIFY(!editor->canAutosave());
    QVERIFY(tick());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), initial);
    file.close();
    QTest::keyClick(editor, Qt::Key_Escape);
    QVERIFY(editor->canAutosave());

    // A freeform outline can be resumed, but an unfinished shape cannot.
    editor->setDrawTool(MapEditor::DrawTool::Rectangle);
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(1536, 0));
    QVERIFY(!editor->canAutosave());
    QVERIFY(tick());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), initial);
    file.close();
    editor->setDrawTool(MapEditor::DrawTool::Freeform);
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, editor->mapFromScene(1536, 0));
    QVERIFY(!editor->drawingPoints().empty());
    QVERIFY(tick());
    QVERIFY(file.open(QIODevice::ReadOnly));
    RecoverySnapshot snapshot;
    QString error;
    QVERIFY2(RecoveryCodec::decode(file.readAll(), snapshot, error), qPrintable(error));
    QVERIFY(snapshot.document == editor->document());
    QVERIFY(snapshot.drawingPoints == editor->drawingPoints());
    file.close();

    QTest::keyClick(editor, Qt::Key_Escape);
    editor->undo();
    editor->undo();
    QVERIFY(!editor->hasUnsavedChanges());
    QVERIFY(tick());
    QVERIFY(snapshots().empty());
}

void MainWindowTest::testStartupRecovery()
{
    const auto source = settings.filePath("original.map");
    saveInitialRoom(source);
    if (QTest::currentTestFailed()) {
        return;
    }
    editor->setSectorHeight(0, true, 512);
    const auto original = editor->document();
    auto *timer = window->findChild<QTimer *>("autosaveTimer");
    QVERIFY(timer && QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    const auto paths = snapshots();
    QCOMPARE(paths.size(), 1);
    window.reset();
    QCOMPARE(snapshots(), paths);

    // Recreate the application window in the same profile. Wait for the
    // one-shot startup timer instead of sleeping for a fixed number of frames.
    for (auto answer : {QMessageBox::Cancel, QMessageBox::Yes}) {
        const auto error = runWithDialogs({{"Recover interrupted work", answer, {}}}, [&] {
            startWindow();
            QTRY_VERIFY(!window->findChild<QTimer *>("recoveryTimer"));
        });
        QVERIFY2(error.isEmpty(), qPrintable(error));
        if (answer == QMessageBox::Cancel) {
            QVERIFY(!editor->hasUnsavedChanges());
            QCOMPARE(snapshots(), paths);
            window.reset();
        }
    }
    QVERIFY(editor->document() == original);
    QVERIFY(editor->hasUnsavedChanges());
    QVERIFY(window->windowFilePath().isEmpty());
    QCOMPARE(snapshots().size(), 1);
    QVERIFY(!QFile::exists(paths.front()));

    const auto copy = settings.filePath("recovered.map");
    auto *save = window->findChild<QAction *>("saveAction");
    QVERIFY(save);
    QString error = runWithDialogs({{"Save Build Map", QMessageBox::NoButton, copy}}, [save] { save->trigger(); });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(snapshots().empty());
    QCOMPARE(window->windowFilePath(), copy);
    QVERIFY(!editor->hasUnsavedChanges());
    MapDocument disk;
    QVERIFY2(disk.openMap(source, error), qPrintable(error));
    QCOMPARE(disk.sectors().at(0).floorz, 0);
    QVERIFY2(disk.openMap(copy, error), qPrintable(error));
    QCOMPARE(disk.sectors().at(0).floorz, 512);
}

void MainWindowTest::testDiscardRecovery()
{
    auto *timer = window->findChild<QTimer *>("autosaveTimer");
    QVERIFY(timer && QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    window.reset();
    QCOMPARE(snapshots().size(), 1);
    const auto error = runWithDialogs({{"Recover interrupted work", QMessageBox::Discard, {}}}, [&] {
        startWindow();
        QTRY_VERIFY(!window->findChild<QTimer *>("recoveryTimer"));
    });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(snapshots().empty());
    QVERIFY(editor->document().sectors().empty());
    QVERIFY(!editor->hasUnsavedChanges());
}
