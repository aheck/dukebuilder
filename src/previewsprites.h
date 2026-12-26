#pragma once

#include <libduke/map.h>

// EDuke32 r10664, duke3d/src/game.cpp (A_Spawn) and names.h. Use explicit
// spawn tiles: adjacent animation frames and corpses often keep their map size.
// Only deterministic sizes for map-placed sprites belong here. Do not simulate
// skill filtering, random sizes, actor movement or changes to sprite flags.
namespace PreviewSprites {
inline void applySpawnSize(DukeMapSprite &sprite, int sectorTag)
{
    // Keep hidden/zero-sized sprites hidden. Aligned sprites with shade 127
    // or a faller hitag bypass normal spawn handling, except armed tripbombs.
    if (!sprite.xrepeat || !sprite.yrepeat || (sprite.cstat & 32768)
        || ((sprite.cstat & 48) && sprite.picnum != 2566 && (sprite.shade == 127 || sprite.hitag))) {
        return;
    }

    int repeat;
    switch (sprite.picnum) {
    // Weapons, ammunition, health, inventory and access cards.
    case 21: case 22: case 23: case 24: case 25: case 27: case 28: case 29:
    case 37: case 41: case 42: case 44: case 45: case 46: case 47: case 48: case 49:
    case 51: case 52: case 53: case 54: case 55: case 56: case 57: case 59: case 60:
    case 61: case 100: case 1348:
        repeat = 32;
        break;
    case 40: // Pistol ammo
        repeat = 16;
        break;
    case 26: // Placed pipe bomb
        repeat = 9;
        break;
    case 2566: // Armed tripbomb, distinct from the pickup
        sprite.xrepeat = 4;
        sprite.yrepeat = 5;
        return;
    case 2567: // Laser line
        sprite.xrepeat = 32;
        sprite.yrepeat = 6;
        return;

    // Troopers, octabrains, drones, commanders, pig cops, enforcers and turrets.
    case 1680: case 1681: case 1682: case 1715: case 1725: case 1741: case 1742: case 1744:
    case 1820: case 1821: case 1880: case 1920: case 1921: case 2000: case 2001: case 2045:
    case 2120: case 2121: case 2150: case 2160: case 2165: case 2360: case 2370: case 2420:
    case 4610: case 4670: case 4671: // Atomic GAME.CON sets these New Beast sizes.
        repeat = 40;
        break;
    case 1267: // Rat
        repeat = 48;
        break;
    case 1550: // Shark
    case 1975: // Tank (Atomic GAME.CON)
        repeat = 60;
        break;
    case 2630: case 2631: case 2710: case 2760: case 4740: case 4741:
        repeat = sprite.pal ? 40 : 80;
        break;
    case 1405: // Multiplayer starts use the same standing size as the player marker.
        sprite.xrepeat = 42;
        sprite.yrepeat = 36;
        return;

    // Map-placed effects and props with fixed spawn sizes.
    case 550: case 672: case 673: case 674: // Footprints
        if (sectorTag == 1 || sectorTag == 2) {
            return;
        }
        repeat = 32;
        break;
    case 952: // Bullet hole
        repeat = 3;
        break;
    case 661: case 2270: case 2310: // Water bubble and burning effects
        repeat = 4;
        break;
    case 1233: case 4410: case 4460: // Money, mail and paper
        repeat = 8;
        break;
    case 1620: // Blood
        repeat = 16;
        break;
    case 660: case 940: case 1272: case 2329: case 2380: case 3190:
        repeat = 24;
        break;
    case 1656: case 1817: // Shrinker explosion and cannonball
        repeat = 32;
        break;
    case 1890: case 2219: // Explosions
        repeat = 48;
        break;
    default:
        return;
    }
    sprite.xrepeat = sprite.yrepeat = repeat;
}

/** Apply stock Duke 3D / Atomic sizes to a validated, temporary renderer map only. */
inline void applyGameSizes(DukeMapFile &map)
{
    for (int i = 0; i < map.numsprites; ++i) {
        auto &sprite = *map.sprites[i];
        applySpawnSize(sprite, map.sectors[sprite.sectnum]->lotag);
    }
}
}
