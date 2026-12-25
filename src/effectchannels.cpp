#include "effectchannels.h"
#include "spritelotags.h"

namespace
{
enum class Field { SpriteLow, SpriteHigh, ForwardWall, ReverseWall };

bool forceField(int tile)
{
    return tile == 230 || (tile >= 663 && tile <= 665);
}

// Use one traversal for detection and substitution so their tag rules cannot diverge.
template <class Visitor> void visit(const MapDocument &doc, Visitor channel, bool &unknown)
{
    for (size_t i = 0; i < doc.sprites().size(); ++i) {
        const auto &s = doc.sprites()[i];
        const int tile = s.texture;
        if (tile == 1) {
            switch (s.lotag) {
            case 10:
                // The automatic closer stores a delay, even when it matches a channel.
                break;
            case 0:
            case 1:
            case 3:
            case 6:
            case 7:
            case 8:
            case 9:
            case 11:
            case 12:
            case 14:
            case 15:
            case 17:
            case 19:
            case 23:
                channel(s.hitag, tile, "SE " + QString::number(s.lotag), i, Field::SpriteHigh);
                break;
            default:
                unknown |= s.hitag != 0;
            }
        } else if (tile == 7) {
            channel(s.hitag, tile, "Cycler", i, Field::SpriteHigh);
        } else if (isSwitchTile(tile) || tile == 2 || tile == 3 || tile == 4 || tile == 8 || tile == 9) {
            const char *names[] = {"", "", "Activator", "Touchplate",    "Locked activator",
                                   "", "", "",          "Master switch", "Respawn"};
            channel(s.lotag, tile, tile > 9 ? "Switch" : names[tile], i, Field::SpriteLow);
        } else if (tile > 10 && (s.lotag || s.hitag)) {
            unknown = true;
        }
    }
    for (size_t i = 0; i < doc.walls().size(); ++i) {
        const auto &w = doc.walls()[i];
        for (bool reverse : {false, true}) {
            if (!(reverse ? w.reverseSector : w.forwardSector)) {
                continue;
            }
            const auto &side = reverse ? w.reverseSide : w.forwardSide;
            if (isSwitchTile(side.texture) || forceField(side.overlayTexture) || forceField(side.texture)) {
                channel(side.lotag, side.texture, isSwitchTile(side.texture) ? "Wall switch" : "Forcefield",
                        i, reverse ? Field::ReverseWall : Field::ForwardWall);
            } else if (side.lotag) {
                unknown = true;
            }
        }
    }
}

// Reserve unclassified numeric tags too. A custom tile may listen on one of them.
std::set<int> occupied(const MapDocument &doc)
{
    std::set<int> used;
    for (const auto &entry : EffectChannels::analyze(doc).uses) {
        used.insert(entry.first);
    }
    for (const auto &s : doc.sprites()) {
        used.insert({s.hitag, s.lotag});
    }
    for (const auto &s : doc.sectors()) {
        used.insert({s.hitag, s.lotag});
    }
    for (const auto &w : doc.walls()) {
        used.insert({w.forwardSide.hitag, w.forwardSide.lotag, w.reverseSide.hitag, w.reverseSide.lotag});
    }
    return used;
}
} // namespace

namespace EffectChannels
{
Analysis analyze(const MapDocument &doc)
{
    Analysis result;
    visit(
        doc,
        [&](int tag, int tile, QString label, size_t, Field) {
            if (tag <= 0 || tag >= 65535) {
                return;
            }
            const int width = tile >= 146 && tile <= 149 ? 4 : 1;
            for (int n = 0; n < width; ++n) {
                result.uses[tag + n].append(label);
                if (n) {
                    result.consecutive.insert(tag + n);
                }
            }
        },
        result.unknown);
    return result;
}

std::optional<Mapping> fresh(const Analysis &source, const MapDocument &destination)
{
    auto used = occupied(destination);
    Mapping result;
    for (const auto &entry : source.uses) {
        used.insert(entry.first);
    }
    // Allocate ranges before singletons to avoid fragmenting the remaining space.
    std::map<int, std::vector<int>, std::greater<int>> groups;
    for (const auto &[tag, labels] : source.uses) {
        if (!source.consecutive.count(tag)) {
            int width = 1;
            while (source.consecutive.count(tag + width)) {
                ++width;
            }
            groups[width].push_back(tag);
        }
    }
    for (const auto &[width, bases] : groups) {
        int next = 1;
        for (int base : bases) {
            while (true) {
                const auto collision = used.lower_bound(next);
                if (next + width - 1 > 32767) {
                    return std::nullopt;
                }
                if (collision == used.end() || *collision >= next + width) {
                    break;
                }
                next = *collision + 1;
            }
            for (int i = 0; i < width; ++i) {
                result[base + i] = next;
                used.insert(next++);
            }
        }
    }
    return result;
}

bool available(const Mapping &mapping, const MapDocument &destination)
{
    const auto used = occupied(destination);
    for (const auto &entry : mapping) {
        if (used.count(entry.second)) {
            return false;
        }
    }
    return true;
}

void remap(MapDocument &doc, const Mapping &mapping)
{
    bool unknown = false;
    visit(
        doc,
        [&](int tag, int, QString, size_t id, Field field) {
            if (tag <= 0 || tag >= 65535) {
                return;
            }
            auto it = mapping.find(tag);
            if (it == mapping.end()) {
                return;
            }
            if (field == Field::ForwardWall || field == Field::ReverseWall) {
                const bool reverse = field == Field::ReverseWall;
                auto side = reverse ? doc.walls()[id].reverseSide : doc.walls()[id].forwardSide;
                side.lotag = it->second;
                doc.setWallSide(id, reverse, side);
            } else if (field == Field::SpriteHigh) {
                doc.setSpriteHitag(id, it->second);
            } else {
                doc.setSpriteLotag(id, it->second);
            }
        },
        unknown);
}
} // namespace EffectChannels
