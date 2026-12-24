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
#include <QComboBox>
#include <QLabel>
#include <QDataStream>
#include <QtPlugin>
#include <QMenu>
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
    bool navigated = false;
    QTimer::singleShot(0, window.get(), [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog) {
            return;
        }
        auto *list = dialog->findChild<QListWidget *>();
        for (auto *button : dialog->findChildren<QPushButton *>()) {
            if (button->text() == "Show in Map" && list && list->count() == 2 && !button->isEnabled()) {
                list->setCurrentRow(1);
                if (button->isEnabled()) {
                    navigated = true;
                    button->click();
                    return;
                }
            }
        }
        dialog->reject();
    });
    check->trigger();
    QVERIFY(navigated);
    QCOMPARE(editor->scene()->selectedItems().size(), 1);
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
