#include "gui_test_logging.h"
#include "propertiespanel.h"
#include "playerclearance.h"
#include <QPainter>
#include <QLineEdit>
#include <QGraphicsItem>
#include "dukescale.h"
#include "texturebrowserwindow.h"

#include <QApplication>
#include <QComboBox>
#include <QGroupBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QtPlugin>

#ifdef DUKE_BUILDER_STATIC_MINIMAL_PLUGIN
Q_IMPORT_PLUGIN(QMinimalIntegrationPlugin)
#endif

#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

namespace {
struct PanelFixture {
    MapEditor editor;
    TextureBrowserWindow textures;
    std::unique_ptr<PropertiesPanel> panel;
    QTreeWidget *tree = nullptr;
    MapDocument map;
    MapDocument::SpriteId sprite = 0;

    PanelFixture()
    {
        panel = std::make_unique<PropertiesPanel>(&editor, &textures);
        editor.setPropertiesCallback([guard = QPointer<PropertiesPanel>(panel.get())](auto properties) {
            if (guard) {
                guard->setProperties(std::move(properties));
            }
        });
        tree = panel->findChild<QTreeWidget *>("PropertiesControl");
        QVERIFY2(tree && tree->topLevelItemCount() == 0, "Empty selection has no property rows");
        editor.resize(1000, 800);
        editor.show();
        editor.setZoomPercent(200);
        QVERIFY2(map.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Room fixture");
        map.setSectorFloorTexture(0, 42);
        sprite = map.addSprite({256, 256});
        map.setSpriteTexture(sprite, 1680);
        editor.recoverDocument(map, {});
        editor.centerOn(512, 512);
    }
    QTreeWidgetItem *row(const QString &name) const
    {
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            if (tree->topLevelItem(i)->text(0) == name) {
                return tree->topLevelItem(i);
            }
        }
        QFAIL(qPrintable("Missing property: " + name));
    }
    void click(QPointF point)
    {
        const QPoint local = editor.mapFromScene(point);
        const QPoint global = editor.viewport()->mapToGlobal(local);
        QMouseEvent press(QEvent::MouseButtonPress, local, global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &press);
        QMouseEvent release(QEvent::MouseButtonRelease, local, global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &release);
        QApplication::processEvents();
    }
};
}

class PropertiesPanelTest : public QObject {
    Q_OBJECT
    QTemporaryDir settings;

private slots:
    void initTestCase();
    void testSectorProperties();
    void testPlayerClearance();
    void testDukeScale();
    void testWallProperties();
    void testSpriteProperties();
    void testTrorLayers();
};

void PropertiesPanelTest::initTestCase()
{
    configureGuiTestPlatform();
    QVERIFY2(settings.isValid(), "Temporary settings directory");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());

    QCoreApplication::setOrganizationName("DukeBuilderTests");
    QCoreApplication::setApplicationName("PropertiesPanel");
}

void PropertiesPanelTest::testDukeScale()
{
    QCOMPARE(DukeScale::describe(48), "48 units (1 Duke)");
    QVERIFY(!DukeScale::parseZ("nan"));
    QVERIFY(!DukeScale::parseZ("999999999d"));
    QVERIFY(!DukeScale::parseZ("-1d", true));
    PanelFixture fixture;
    auto &editor = fixture.editor;
    editor.setMode(MapEditor::Mode::Sectors);
    fixture.click({512, 512});
    auto change = [&](QString name, QString text) {
        fixture.row(name)->setText(1, text);
        QApplication::processEvents();
    };
    change("Floor Z", "0.5D");
    QCOMPARE(editor.document().sectors()[0].floorz, 6144.0);
    auto *tree = fixture.tree;
    tree->resize(900, 600);
    auto *height = fixture.row("Height");
    tree->editItem(height, 1);
    QLineEdit *input = nullptr;
    for (auto *edit : tree->findChildren<QLineEdit *>()) {
        if (edit->text() == "88") { input = edit; }
    }
    QVERIFY(input);
    QCOMPARE(input->text(), "88");
    input->selectAll();
    QTest::keyClicks(input, "1.5d");
    QTest::keyClick(input, Qt::Key_Return);
    QTRY_COMPARE(editor.document().sectors()[0].ceilingz, -12288.0);
    QCOMPARE(editor.document().sectors()[0].floorz, 6144.0);
    QCOMPARE(editor.document().sectors()[0].ceilingz, -12288.0);
    QCOMPARE(fixture.row("Height")->text(1), "72 units\n(1.5 Dukes)");
    change("Height", "0d");
    QCOMPARE(editor.document().sectors()[0].ceilingz, -12288.0);
    change("Ceiling Z", "-2d");
    QCOMPARE(editor.document().sectors()[0].ceilingz, -24576.0);
    change("Height", "64");
    QCOMPARE(editor.document().sectors()[0].ceilingz, -10240.0);
    editor.undo();
    QCOMPARE(editor.document().sectors()[0].ceilingz, -24576.0);

    QVERIFY(fixture.map.addPolyline({{1024,0},{2048,0},{2048,1024},{1024,1024}}, true));
    fixture.map.setSectorFloorZ(1, -12288);
    editor.recoverDocument(fixture.map, {});
    editor.setMode(MapEditor::Mode::Lines);
    editor.centerOn(1024, 512);
    const auto point = editor.mapFromScene(QPointF(1024, 512));
    QTest::mouseMove(editor.viewport(), point);
    auto *wall = editor.itemAt(point);
    QVERIFY(wall);
    QVERIFY2(wall->toolTip().contains("48 units (1 Duke)"), qPrintable(wall->toolTip()));
    QVERIFY(wall->toolTip().contains("Too high"));
}

void PropertiesPanelTest::testPlayerClearance()
{
    using namespace PlayerClearance;
    QCOMPARE(classify(44), Fit::Standing);
    QCOMPARE(classify(44 - 1.0 / 256), Fit::Crouching);
    QCOMPARE(classify(22), Fit::Crouching);
    QCOMPARE(classify(22 - 1.0 / 256), Fit::TooLow);

    PanelFixture fixture;
    auto &editor = fixture.editor;
    editor.setSectorFill(MapEditor::SectorFill::Clearance);
    editor.setMode(MapEditor::Mode::Sectors);
    fixture.click({512, 512});
    QCOMPARE(fixture.row("Height")->text(1), "64 units\n(1.33 Dukes)");
    QCOMPARE(fixture.row("Clearance")->text(1), "Standing");
    QVERIFY(fixture.row("Height")->flags() & Qt::ItemIsEditable);
    QVERIFY(!(fixture.row("Clearance")->flags() & Qt::ItemIsEditable));
    editor.setSelectedProperty(MapEditor::Property::CeilingZ, -32 * 256);
    QCOMPARE(fixture.row("Clearance")->text(1), "Crouching");

    // Opposing slopes produce a 16–48 unit gap across the room.
    auto sector = fixture.map.sectors()[0];
    sector.ceilingz = -16 * 256;
    sector.floorstat = sector.ceilingstat = 2;
    sector.floorheinum = 1024;
    sector.ceilingheinum = -1024;
    fixture.map.setSector(0, sector);
    editor.recoverDocument(fixture.map, {});
    editor.setMode(MapEditor::Mode::Sectors);
    editor.centerOn(512, 512);
    fixture.click({512, 512});
    QCOMPARE(fixture.row("Height")->text(1), "16–48 units\n(0.33–1 Dukes)");
    QVERIFY(!(fixture.row("Height")->flags() & Qt::ItemIsEditable));
    QCOMPARE(fixture.row("Clearance")->text(1), "Too low (min)");
    editor.setMode(MapEditor::Mode::Lines);
    QImage image(1024, 1024, QImage::Format_RGB32);
    QPainter painter(&image);
    editor.scene()->render(&painter, QRectF(0, 0, 1024, 1024), QRectF(0, 0, 1024, 1024));
    painter.end();
    QCOMPARE(image.pixelColor(701, 99), color(Fit::TooLow));
    QCOMPARE(image.pixelColor(701, 501), color(Fit::Crouching));
    QCOMPARE(image.pixelColor(701, 955), color(Fit::Standing));
}

void PropertiesPanelTest::testSectorProperties()
{
    PanelFixture fixture;
    fixture.editor.setMode(MapEditor::Mode::Sectors);
    fixture.editor.centerOn(512, 512);
    fixture.click({512, 512});
    QCOMPARE(fixture.row("Floor texture")->text(1), QStringLiteral("42"));
    auto *floor = fixture.panel->findChild<QPushButton *>("FloorTexturePreview");
    QVERIFY2(floor && floor->property("tile").toInt() == 42 && floor->text().contains("Unavailable"),
             "Missing texture keeps its tile and fallback preview");
    fixture.row("Advanced")->setExpanded(true);
    fixture.row("Floor shade")->setText(1, "12");
    QApplication::processEvents();
    QVERIFY2(fixture.editor.document().sectors()[0].floorshade == 12 && fixture.editor.undoStack()->count() == 1,
             "Property edit updates document through undo history");
    QVERIFY2(fixture.row("Advanced")->isExpanded(), "Expansion survives property rebuild");
    fixture.row("Floor shade")->setText(1, "13");
    fixture.panel->setProperties(std::nullopt);
    QApplication::processEvents();
    QCOMPARE(fixture.editor.document().sectors()[0].floorshade, 12);
    fixture.editor.undo();
    QCOMPARE(fixture.editor.document().sectors()[0].floorshade, 0);
    fixture.click({512, 512});
    fixture.row("Floor flags")->child(0)->setCheckState(1, Qt::Checked);
    QApplication::processEvents();
    QVERIFY2(fixture.editor.document().sectors()[0].floorstat & 1, "Flag checkbox updates selected sector");
    fixture.row("Floor flags")->child(2)->setCheckState(1, Qt::Checked);
    fixture.row("Ceiling flags")->child(4)->setCheckState(1, Qt::Checked);
    fixture.row("Floor flags")->child(3)->setCheckState(1, Qt::Checked);
    fixture.row("Ceiling flags")->child(5)->setCheckState(1, Qt::Checked);
    fixture.row("Ceiling flags")->child(4)->setCheckState(1, Qt::Unchecked);
    QApplication::processEvents();
    QVERIFY2(fixture.editor.document().sectors()[0].floorstat == 13 && fixture.row("Floor flags")->text(1) == "13",
             "Rapid floor edits retain existing flags and both new flags");
    QVERIFY2(fixture.editor.document().sectors()[0].ceilingstat == 32 && fixture.row("Ceiling flags")->text(1) == "32",
             "Interleaved ceiling edits apply in order, including clearing a flag");
    fixture.row("Floor flags")->child(0)->setCheckState(1, Qt::Unchecked);
    fixture.panel->setProperties(std::nullopt);
    QApplication::processEvents();
    QVERIFY2(fixture.editor.document().sectors()[0].floorstat & 1,
             "Queued checkbox edit from a retired row cannot commit");
}

void PropertiesPanelTest::testWallProperties()
{
    PanelFixture fixture;
    fixture.editor.setMode(MapEditor::Mode::Lines);
    fixture.click({512, 0});
    QCOMPARE(fixture.row("Length")->text(1), QStringLiteral("1024"));
    auto *side = qobject_cast<QComboBox *>(fixture.tree->itemWidget(fixture.row("Side"), 1));
    QVERIFY2(side && side->count() == 1 && !side->isEnabled(), "One-sided wall has a fixed side");
    auto *flags = fixture.row("Flags (cstat)");
    flags->setExpanded(true);
    const QPersistentModelIndex blocking = fixture.tree->indexFromItem(flags->child(0), 1);
    flags->child(0)->setCheckState(1, Qt::Checked);
    flags->child(3)->setCheckState(1, Qt::Checked);
    QApplication::processEvents();
    QVERIFY2(blocking.isValid(), "Wall checkbox edits preserve the active row");
    QCOMPARE(flags->text(1), QStringLiteral("9"));
    fixture.panel->resize(480, 800);
    fixture.panel->show();
    QApplication::processEvents();
    fixture.tree->scrollToItem(flags->child(0));
    const QPoint indicator(fixture.tree->columnViewportPosition(1) + 8,
                           fixture.tree->visualItemRect(flags->child(0)).center().y());
    const QPoint global = fixture.tree->viewport()->mapToGlobal(indicator);
    QMouseEvent press(QEvent::MouseButtonPress, indicator, global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(fixture.tree->viewport(), &press);
    QMouseEvent release(QEvent::MouseButtonRelease, indicator, global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(fixture.tree->viewport(), &release);
    QApplication::processEvents();
    QCOMPARE(fixture.row("Flags (cstat)")->text(1), QStringLiteral("8"));
    fixture.row("Shade")->setText(1, "9");
    QApplication::processEvents();
    QCOMPARE(fixture.row("Shade")->text(1), QStringLiteral("9"));

    QCOMPARE(fixture.row("Flags (cstat)")->text(1), QStringLiteral("8"));
}

void PropertiesPanelTest::testSpriteProperties()
{
    PanelFixture fixture;
    fixture.editor.setMode(MapEditor::Mode::Sprites);
    fixture.click({256, 256});
    QCOMPARE(fixture.row("Texture")->text(1), QStringLiteral("1680"));
    QVERIFY2(fixture.panel->findChild<QWidget *>("SectorTexturePreviews")->isHidden(),
             "Sector previews hide for sprites");
    auto *alignment = qobject_cast<QComboBox *>(fixture.tree->itemWidget(fixture.row("Alignment"), 1));
    QVERIFY2(alignment, "Sprite alignment choice exists");
    alignment->setCurrentIndex(alignment->findData(1));
    alignment->activated(alignment->currentIndex());
    QApplication::processEvents();
    QCOMPARE((fixture.editor.document().sprites()[fixture.sprite].cstat & 48), 16);
    auto *spriteFlags = fixture.row("Flags (cstat)");
    spriteFlags->child(0)->setCheckState(1, Qt::Checked);
    spriteFlags->child(1)->setCheckState(1, Qt::Checked);
    spriteFlags->child(8)->setCheckState(1, Qt::Checked);
    spriteFlags->child(0)->setCheckState(1, Qt::Unchecked);
    QApplication::processEvents();
    const int expectedFlags = 16 | 2 | 32768;
    QVERIFY2(fixture.editor.document().sprites()[fixture.sprite].cstat == expectedFlags
                 && fixture.row("Flags (cstat)")->text(1) == QString::number(expectedFlags),
             "Rapid sprite toggles preserve alignment and apply checks and clears in order");
    alignment = qobject_cast<QComboBox *>(fixture.tree->itemWidget(fixture.row("Alignment"), 1));
    alignment->setCurrentIndex(alignment->findData(2));
    alignment->activated(alignment->currentIndex());
    fixture.panel->setProperties(std::nullopt);
    QApplication::processEvents();
    QCOMPARE((fixture.editor.document().sprites()[fixture.sprite].cstat & 48), 16);
}

void PropertiesPanelTest::testTrorLayers()
{
    PanelFixture fixture;
    QString error;
    QVERIFY2(fixture.map.extendTror(0, true, 8192, error).has_value(), "TROR fixture");
    fixture.editor.recoverDocument(fixture.map, {});
    fixture.editor.setMode(MapEditor::Mode::Sectors);
    QVERIFY2(fixture.editor.setEditingScope(std::set<MapDocument::SectorId>{0}), "Upper layer editing scope");
    fixture.click({512, 512});
    auto *layers = fixture.panel->findChild<QTreeWidget *>("TrorLayersList");
    auto *layersPanel = fixture.panel->findChild<QGroupBox *>("TrorLayersPanel");
    QVERIFY(layers);
    QVERIFY(layersPanel);
    QVERIFY2(layers->topLevelItemCount() == 2 && !layersPanel->isHidden(), "TROR layers render for selection");
    fixture.panel->setMapViewActive(false);
    QApplication::processEvents();
    QVERIFY2(layersPanel->isHidden(), "TROR layers hide in 3D");
    fixture.panel->setMapViewActive(true);
    QApplication::processEvents();
    QVERIFY2(!layersPanel->isHidden(), "TROR layers return in 2D");
    layers->setCurrentItem(layers->topLevelItem(1));
    QApplication::processEvents();
    QVERIFY2(fixture.editor.editingScope() == std::optional<std::set<MapDocument::SectorId>>({1}),
             "Layer selection changes editing scope");
    fixture.panel->findChild<QPushButton *>("ShowAllTrorLayers")->click();
    QApplication::processEvents();
    QVERIFY2(!fixture.editor.editingScope(), "Show all layers clears scope");
    fixture.panel.reset();
    fixture.editor.newMap();
    QApplication::processEvents();
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    PropertiesPanelTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "propertiespanel_test.moc"
