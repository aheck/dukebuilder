#include "spritelotags.h"
#include <string>

#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

class SpriteLotagsTest : public QObject {
    Q_OBJECT

private slots:
    void testEffectorsAndSpecialTiles();
    void testDifficulty_data();
    void testDifficulty();
    void testNoPresets_data();
    void testNoPresets();
    void testSwitchExit_data();
    void testSwitchExit();
    void testSoundPresets();
};

void SpriteLotagsTest::testEffectorsAndSpecialTiles()
{
    const auto effector = spriteLotags(1);
    QVERIFY2(effector.presets.size() > 30 && effector.presets[0].tag == 0, "SE uses effect presets");
    QVERIFY2(std::string(spriteLotags(9).description).find("channel") != std::string::npos,
             "Respawn lotag is a channel, not difficulty or spawned tile");
    QCOMPARE(spriteLotags(1405).presets.size(), 2);
    const auto locator = spriteLotags(6);
    QVERIFY(!locator.presets.empty());
    QCOMPARE(locator.presets.front().tag, 0);
    QVERIFY2(std::string(spriteLotags(10).description).find("speed") != std::string::npos, "GPSpeed explains speed");
}

void SpriteLotagsTest::testDifficulty_data()
{
    QTest::addColumn<int>("tile");
    for (int tile : {1680, 1682, 2000, 2045, 2360, 4610, 4740, 21, 100}) {
        QTest::addRow("tile %d", tile) << tile;
    }
}

void SpriteLotagsTest::testDifficulty()
{
    QFETCH(int, tile);
    const auto tags = spriteLotags(tile);
    QVERIFY2(tags.presets.size() == 5 && tags.presets.back().tag == 4,
             "Live actors and supported pickups offer minimum difficulty");
}

void SpriteLotagsTest::testNoPresets_data()
{
    QTest::addColumn<int>("tile");
    for (int tile : {1734, 2060, 2005, 26, 60, 6000, -1}) {
        QTest::addRow("tile %d", tile) << tile;
    }
}

void SpriteLotagsTest::testNoPresets()
{
    QFETCH(int, tile);
    QVERIFY2(spriteLotags(tile).presets.empty(),
             "Corpses, artwork frames, unfiltered pickups and unknown tiles have no guessed presets");
}

void SpriteLotagsTest::testSwitchExit_data()
{
    QTest::addColumn<int>("tile");
    for (int tile : {130, 131, 146, 149, 1155, 1156}) {
        QTest::addRow("tile %d", tile) << tile;
    }
}

void SpriteLotagsTest::testSwitchExit()
{
    QFETCH(int, tile);
    QVERIFY(!spriteLotags(tile).presets.empty());
    QCOMPARE(spriteLotags(tile).presets.back().tag, -1);
}

void SpriteLotagsTest::testSoundPresets()
{
    const auto musicAndSfx = spriteLotags(5);
    QVERIFY2(std::string(musicAndSfx.description).find("sound ID") != std::string::npos,
             "MusicAndSFX explains sound IDs");
    QVERIFY2(musicAndSfx.presets.size() >= 20 && musicAndSfx.presets.front().tag == 0,
             "MusicAndSFX offers standard sound suggestions");
    QCOMPARE(musicAndSfx.presets.back().tag, 1255);
    bool hasSpaceDoorSound = false;
    for (const auto &preset : musicAndSfx.presets) {
        if (preset.tag == 256) {
            hasSpaceDoorSound = std::string(preset.meaning).find("Space door") != std::string::npos;
        }
    }
    QVERIFY2(hasSpaceDoorSound, "MusicAndSFX includes the space door sound");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    SpriteLotagsTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "spritelotags_test.moc"
