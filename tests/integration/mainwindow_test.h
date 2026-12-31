#pragma once

#include "mainwindow.h"
#include "mapeditor.h"
#include <QMessageBox>
#include <QTemporaryDir>
#include <QtTest/QTest>

struct Reply {
    QString title;
    QMessageBox::StandardButton button = QMessageBox::NoButton;
    QString path;
};

QString runWithDialogs(QList<Reply> replies, const std::function<void()> &action);

class MainWindowTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();
    void testFullScreenResolutionChange();
    void testUnsignedTags();
    void testStartingPoints();
    void testEffectCreation();
    void testEffectPlans();
    void testMultiplayerValidation();
    void testMapProblems();
    void testExtrudeWallFromMenu();
    void testHeightGradients();
    void testCreateStairs();
    void testLoweredCeilingGradient();
    void testSavePendingProperty();
    void testDocumentReplacement_data();
    void testDocumentReplacement();
    void testDestroyDuringPreview();
    void testPartialSaveAndRetry();
    void testAutosaveBoundaries();
    void testStartupRecovery();
    void testDiscardRecovery();
    void testPreviewEdits();
    void testPreviewFailure();
    void testShortcutFocusAndHistory();
    void testPlaytestFailures();
    void testGeometrySettings();
    void testClipboardAcrossMaps();
    void testPrefabLibrary();

private:
    void startWindow();
    void saveInitialRoom(const QString &source);
    void editFloorHeight();

    QTemporaryDir settings;
    std::unique_ptr<MainWindow> window;
    MapEditor *editor = nullptr;
};
