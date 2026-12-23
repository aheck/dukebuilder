#include "gui_test_logging.h"
#include "mainwindow.h"
#include "mapeditor.h"
#include "recovery.h"

#include <QAbstractButton>
#include <QAction>
#include <QDir>
#include <QFile>
#include <QtPlugin>
#include <QMenu>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest/QTest>

#ifdef DUKE_BUILDER_STATIC_MINIMAL_PLUGIN
Q_IMPORT_PLUGIN(QMinimalIntegrationPlugin)
#endif

class MainWindowTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();
    void testExtrudeWallFromMenu();
    void testCancelNewMap();
    void testDestroyDuringPreview();

private:
    QTemporaryDir settings;
    std::unique_ptr<MainWindow> window;
    MapEditor *editor = nullptr;
};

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
    QApplication::setApplicationName(QDir(settings.path()).dirName() + "-" + QTest::currentTestFunction());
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

void MainWindowTest::testCancelNewMap()
{
    auto *action = window->findChild<QAction *>("newMapAction");
    auto *timer = window->findChild<QTimer *>("autosaveTimer");
    QVERIFY(action && timer);
    const auto original = editor->document();
    const int history = editor->undoStack()->index();
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    const auto snapshots = RecoveryFile::candidates(RecoveryFile::directory());
    QCOMPARE(snapshots.size(), 1);

    // Answer the real modal prompt inside its nested event loop.
    bool cancelled = false;
    QTimer responder;
    responder.setSingleShot(true);
    connect(&responder, &QTimer::timeout, [&cancelled] {
        auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (dialog && dialog->button(QMessageBox::Cancel)) {
            cancelled = true;
            dialog->button(QMessageBox::Cancel)->click();
        } else if (dialog) {
            dialog->reject();
        }
    });
    responder.start(0);
    action->trigger();
    QVERIFY(cancelled);
    QVERIFY(editor->document() == original);
    QVERIFY(editor->hasUnsavedChanges());
    QCOMPARE(editor->undoStack()->index(), history);
    QVERIFY(QFile::exists(snapshots.front()));
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    MainWindowTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "mainwindow_test.moc"
