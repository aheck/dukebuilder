#include "walltexturealignment.h"
#include <cmath>

#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

static WallTextureTarget target(const MapDocument &map, std::size_t sector, std::size_t local)
{
    const auto &s = map.sectors()[sector];
    return {s.walls[local], map.walls()[s.walls[local]].start != s.vertices[local]};
}

static MapDocument::WallSide side(const MapDocument &map, WallTextureTarget t)
{
    return t.reversed ? map.walls()[t.wall].reverseSide : map.walls()[t.wall].forwardSide;
}

namespace {
struct WallAlignmentFixture {
    MapDocument map;
    std::vector<WallTextureTarget> walls;

    WallAlignmentFixture()
    {
        QVERIFY2(map.addPolyline({{0, 0}, {1024, 0}, {1024, 1024}, {0, 1024}}, true), "Create room");
        QCOMPARE(map.sectors().size(), 1u);
        map.setSectorCeilingZ(0, -8192); // Fixed origin for the expected vertical texture offsets.
        QCOMPARE(map.sectors()[0].walls.size(), 4u);
        for (std::size_t i = 0; i < map.sectors()[0].walls.size(); ++i) {
            const auto wall = target(map, 0, i);
            walls.push_back(wall);
            auto values = side(map, wall);
            values.texture = 1;
            values.xrepeat = 8;
            values.yrepeat = 8;
            values.xpanning = 13;
            values.ypanning = 17;
            map.setWallSide(wall.wall, wall.reversed, values);
        }
    }
};
}

static double u(const MapDocument &map, WallTextureTarget t, bool end)
{
    const auto s = side(map, t);
    return s.xpanning + (end != bool(s.cstat & 8) ? s.xrepeat * 8 : 0);
}

static bool congruent(double a, double b, double period)
{
    return std::abs(std::remainder(a - b, period)) < 1e-7;
}

class WallTextureAlignmentTest : public QObject {
    Q_OBJECT

private slots:
    void testConnectedWalls();
    void testFlippedWalls();
    void testIncompatibleWalls();
    void testClosingSeam();
    void testWideTexture();
    void testNonPowerOfTwoTextures();
    void testPortalSides();
};

void WallTextureAlignmentTest::testConnectedWalls()
{
    auto [map, walls] = WallAlignmentFixture{};
    const auto a = walls[0], b = walls[1], c = walls[2];
    const auto before = map;
    auto result = alignWallTextures(map, {c, b, a, b}, a, {128, 128});
    QVERIFY2(result.error.isEmpty() && result.aligned == 2 && result.changed == 1 && !result.skipped,
             "Align connected chain, deduplicating targets");
    QVERIFY2(side(map, a) == side(before, a), "Reference unchanged");
    QVERIFY2(congruent(u(map, a, true), u(map, b, false), 128) && congruent(u(map, b, true), u(map, c, false), 128),
             "Horizontal seams match");
    QVERIFY2(side(map, walls[3]) == side(before, walls[3]), "Unselected wall unchanged");
    result = alignWallTextures(map, {c, b, a}, a, {128, 128});
    QCOMPARE(result.changed, 0);
}

void WallTextureAlignmentTest::testFlippedWalls()
{
    auto [map, walls] = WallAlignmentFixture{};
    const auto a = walls[0], b = walls[1];
    auto s = side(map, b);
    s.cstat = 8 | 4; // X flip and floor-relative origin.
    s.xrepeat = 11;
    s.shade = -12;
    map.setWallSide(b.wall, b.reversed, s);
    const auto result = alignWallTextures(map, {a, b}, a, {128, 128});
    const auto aligned = side(map, b);
    QVERIFY2(result.changed == 1 && !result.approximate, "Align flipped, bottom-anchored wall");
    QVERIFY2(congruent(u(map, a, true), u(map, b, false), 128), "Horizontal flip accounted for");
    QCOMPARE(aligned.ypanning, 81);
    QVERIFY2(aligned.cstat == s.cstat && aligned.xrepeat == s.xrepeat && aligned.yrepeat == s.yrepeat
                 && aligned.shade == s.shade,
             "Preserve scale, flags and shade");
    s = side(map, a);
    s.cstat |= 256;
    map.setWallSide(a.wall, a.reversed, s);
    auto before = map;
    QVERIFY2(alignWallTextures(map, {a, b}, a, {128, 128}).skipped == 1 && map == before,
             "Opposite vertical flips skipped");
    s = side(map, b);
    s.cstat |= 256;
    map.setWallSide(b.wall, b.reversed, s);
    const auto flippedResult = alignWallTextures(map, {a, b}, a, {128, 128});
    QVERIFY2(flippedResult.aligned == 1 && side(map, b).ypanning == 81, "Matching vertical flips align");
}

void WallTextureAlignmentTest::testIncompatibleWalls()
{
    auto [map, walls] = WallAlignmentFixture{};
    const auto a = walls[0], b = walls[1], c = walls[2];
    auto s = side(map, b);
    s.texture = 2;
    map.setWallSide(b.wall, b.reversed, s);
    const auto before = map;
    auto result = alignWallTextures(map, {a, b, c}, a, {128, 128});
    QVERIFY2(result.skipped == 2 && result.aligned == 0 && map == before,
             "Texture mismatch stops traversal; disconnected target unchanged");
    result = alignWallTextures(map, {b}, a, {128, 128});
    QVERIFY2(!result.error.isEmpty() && map == before, "Reference must be selected");
    QVERIFY2(!alignWallTextures(map, {a, b}, a, {}).error.isEmpty(), "Missing texture is an error");
    s.texture = 1;
    s.yrepeat = 9;
    map.setWallSide(b.wall, b.reversed, s);
    QCOMPARE(alignWallTextures(map, {a, b}, a, {128, 128}).skipped, 1);
}

void WallTextureAlignmentTest::testClosingSeam()
{
    auto [map, walls] = WallAlignmentFixture{};
    QVERIFY2(!alignWallTextures(map, walls, walls[0], {128, 128}).closingSeam, "Integral wrap has no seam");
    auto s = side(map, walls[0]);
    ++s.xrepeat;
    map.setWallSide(walls[0].wall, walls[0].reversed, s);
    QVERIFY2(alignWallTextures(map, walls, walls[0], {128, 128}).closingSeam,
             "Nonintegral wrap reports seam without stretching");
}

void WallTextureAlignmentTest::testWideTexture()
{
    auto [map, walls] = WallAlignmentFixture{};
    const auto a = walls[0], b = walls[1];
    auto s = side(map, a);
    s.xrepeat = 64;
    s.xpanning = 200;
    map.setWallSide(a.wall, a.reversed, s);
    auto result = alignWallTextures(map, {a, b}, a, {1024, 128});
    QVERIFY2(result.approximate && !result.closingSeam && side(map, b).xpanning >= 0 && side(map, b).xpanning <= 255,
             "Wide texture uses nearest byte pan, without a spurious cycle seam");
}

void WallTextureAlignmentTest::testNonPowerOfTwoTextures()
{
    auto [map, walls] = WallAlignmentFixture{};
    const auto a = walls[0], b = walls[1];
    auto s = side(map, b);
    s.cstat = 4;
    map.setWallSide(b.wall, b.reversed, s);
    QVERIFY2(alignWallTextures(map, {a, b}, a, {100, 100}).approximate, "Non-power-of-two height rounds vertical pan");
}

void WallTextureAlignmentTest::testPortalSides()
{
    auto [map, walls] = WallAlignmentFixture{};
    QVERIFY2(map.addPolyline({{1024, 0}, {2048, 0}, {2048, 1024}, {1024, 1024}}, true), "Attach room");
    map.setSectorCeilingZ(1, -4096);
    const auto a = walls[0], portal = walls[1];
    QVERIFY2(map.walls()[portal.wall].isTwoSided(), "Shared portal fixture");
    auto result = alignWallTextures(map, {a, portal}, a, {128, 128});
    QVERIFY2(result.aligned == 1 && side(map, portal).ypanning == 49, "Upper portal uses neighboring ceiling origin");
    map.setSectorCeilingZ(1, -8192);
    map.setSectorFloorZ(1, -4096);
    result = alignWallTextures(map, {a, portal}, a, {128, 128});
    QVERIFY2(result.aligned == 1 && side(map, portal).ypanning == 49, "Lower portal uses neighboring floor origin");
    map.setSectorCeilingZ(1, -6144);
    const auto before = map;
    QVERIFY2(alignWallTextures(map, {a, portal}, a, {128, 128}).skipped == 1 && map == before,
             "Ambiguous two-band portal is unchanged");
    auto s = side(map, portal);
    s.cstat |= 4;
    map.setWallSide(portal.wall, portal.reversed, s);
    QCOMPARE(alignWallTextures(map, {a, portal}, a, {128, 128}).aligned, 1);
    s.cstat |= 2;
    map.setWallSide(portal.wall, portal.reversed, s);
    QCOMPARE(alignWallTextures(map, {a, portal}, a, {128, 128}).skipped, 1);
    QVERIFY2(!alignWallTextures(map, {a, portal}, portal, {128, 128}).error.isEmpty(),
             "Unsupported reference gives diagnostic");
    // The reverse side of the shared edge is owned by the other sector.
    const WallTextureTarget reverse{portal.wall, !portal.reversed};
    map.setSectorCeilingZ(0, -5120);
    s = side(map, reverse);
    s.texture = 1;
    s.yrepeat = 8;
    map.setWallSide(reverse.wall, reverse.reversed, s);
    const auto next = target(map, 1, target(map, 1, 0).wall == portal.wall ? 1 : 0);
    s = side(map, next);
    s.texture = 1;
    s.yrepeat = 8;
    map.setWallSide(next.wall, next.reversed, s);
    const auto reverseBefore = side(map, reverse);
    const auto reverseResult = alignWallTextures(map, {reverse, next}, reverse, {128, 128});
    if (reverseResult.aligned != 1) {
        qWarning() << reverseResult.error << reverseResult.reasons;
    }
    QCOMPARE(reverseResult.aligned, 1);
    QVERIFY2(side(map, reverse) == reverseBefore, "Reverse reference preserved");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    WallTextureAlignmentTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "walltexturealignment_test.moc"
