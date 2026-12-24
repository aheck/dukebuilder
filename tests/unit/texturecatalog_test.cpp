#include "texturecatalog.h"
#include "mapdocument.h"

#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

class TextureCatalogTest : public QObject {
    Q_OBJECT

private slots:
    void testCategories();
    void testSearch_data();
    void testSearch();
    void testUsedTextures();
};

void TextureCatalogTest::testCategories()
{
    QVERIFY2(textureMetadata(21).categories.contains("Weapons & Ammo"), "Pistol pickup category");
    QVERIFY2(textureMetadata(2005).categories.contains("Enemies"), "Enemy rotation frames stay together");
    QVERIFY(textureCategories().contains("Multiplayer Starting Point"));
    QCOMPARE(textureMetadata(1405).categories, QStringList{"Multiplayer Starting Point"});
    QCOMPARE(textureMetadata(1400).categories, QStringList{"Characters"});
    QVERIFY2(textureMetadata(6000).categories == QStringList{"Others"}, "Unknown tiles remain in Others");
}

void TextureCatalogTest::testSearch_data()
{
    QTest::addColumn<int>("tile");
    QTest::addColumn<QString>("query");
    QTest::addColumn<bool>("matches");
    QTest::newRow("friendly alias") << 21 << QString("PISTOL") << true;
    QTest::newRow("symbolic name") << 21 << QString("FIRSTGUNSPRITE") << true;
    QTest::newRow("multiple words") << 2000 << QString("pig cop") << true;
    QTest::newRow("number and name") << 2000 << QString("2000 pig") << true;
    QTest::newRow("missing word") << 2000 << QString("pig door") << false;
    QTest::newRow("unknown tile") << 6000 << QString("6000") << true;
    QTest::newRow("blank") << 6000 << QString("  ") << true;
}

void TextureCatalogTest::testSearch()
{
    QFETCH(int, tile);
    QFETCH(QString, query);
    QFETCH(bool, matches);
    QCOMPARE(textureMatchesSearch(tile, textureMetadata(tile), query), matches);
}

void TextureCatalogTest::testUsedTextures()
{
    MapDocument map;
    QVERIFY2(map.usedTextureTiles().empty(), "Empty map has no textures");
    QVERIFY2(map.addPolyline({{0, 0}, {100, 0}, {100, 100}, {0, 100}}, true), "Create room");
    map.setSectorFloorTexture(0, 80);
    map.setSectorCeilingTexture(0, 81);
    auto side = map.walls()[0].forwardSide;
    side.texture = 150;
    side.overlayTexture = 663;
    side.cstat = 16;
    map.setWallSide(0, false, side);
    auto unusedSide = side;
    unusedSide.texture = 999;
    map.setWallSide(0, true, unusedSide);
    const auto sprite = map.addSprite({50, 50});
    map.setSpriteTexture(sprite, 2000);
    const auto used = map.usedTextureTiles();
    for (int tile : {80, 81, 150, 663, 2000}) {
        QVERIFY2(used.count(tile), "Collect every active surface and sprite");
    }
    QVERIFY2(!used.count(999), "Ignore wall sides without a sector");
    side.cstat = 0;
    map.setWallSide(0, false, side);
    map.removeSprites({sprite});
    QVERIFY2(!map.usedTextureTiles().count(663) && !map.usedTextureTiles().count(2000),
             "Usage reflects edits and inactive overlays");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    TextureCatalogTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "texturecatalog_test.moc"
