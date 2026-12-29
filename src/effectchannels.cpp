#include "effectchannels.h"
#include "effectlinks.h"
#include "spritelotags.h"

namespace
{
enum class Field { SpriteLow, SpriteHigh, ForwardWall, ReverseWall };

int channelWidth(int tile)
{
    return tile >= 146 && tile <= 149 ? 4 : 1;
}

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
std::vector<MapCheckResult> warnings(const MapDocument &doc)
{
    using Target = MapCheckResult::Target;
    struct Endpoint {
        MapCheckResult location;
        int tag;
        int width;
        bool trigger;
    };
    struct Teleporters {
        int sources = 0;
        int exits = 0;
    };
    std::map<int, Teleporters> teleporters;
    std::set<int> triggers, receivers;
    std::vector<Endpoint> endpoints;
    bool unknown = false;

    // Keep teleport hitags separate from activation channels. A multiswitch
    // can address any of four consecutive channels from one wall or sprite.
    visit(doc, [&](int tag, int tile, const QString &name, size_t id, Field field) {
        if (tag <= 0 || tag >= 65535) {
            return;
        }
        if (field == Field::SpriteHigh && tile == 1) {
            const int type = doc.sprites()[id].lotag;
            if (type == 7) {
                ++teleporters[tag].sources;
            } else if (type == 23) {
                ++teleporters[tag].exits;
            } else if (type == 12) {
                // The light-switch helper links directly to the light effector.
                receivers.insert(tag);
            }
            return;
        }
        const bool wall = field == Field::ForwardWall || field == Field::ReverseWall;
        const bool trigger = isSwitchTile(tile) || (!wall && tile == 3);
        const int width = channelWidth(tile);
        for (int n = 0; n < width; ++n) {
            (trigger ? triggers : receivers).insert(tag + n);
        }
        if (trigger || (!wall && (tile == 2 || tile == 4))) {
            endpoints.push_back({{false, name, wall ? Target::Wall : Target::Sprite, id,
                                  field == Field::ReverseWall}, tag, width, trigger});
        }
    }, unknown);

    std::vector<MapCheckResult> result;
    for (size_t id = 0; id < doc.sprites().size(); ++id) {
        const auto &sprite = doc.sprites()[id];
        if (sprite.texture != 1 || (sprite.lotag != 7 && sprite.lotag != 23)) {
            continue;
        }
        const auto group = teleporters.find(sprite.hitag);
        if (group == teleporters.end()) {
            continue;
        }
        const auto [sources, exits] = group->second;
        QString reason;
        if (sprite.lotag == 23 && !sources) {
            reason = "no SE 7 source";
        } else if (sprite.lotag == 7) {
            const int destinations = sources - 1 + exits;
            if (!destinations) {
                reason = "no matching SE 7 or SE 23 destination";
            } else if (destinations > 1) {
                reason = "multiple possible destinations";
            }
        }
        if (!reason.isEmpty()) {
            result.push_back({false, QString("Teleporter SE %1, hitag %2: %3.")
                .arg(sprite.lotag).arg(sprite.hitag).arg(reason), Target::Sprite, id});
        }
    }
    for (const auto &endpoint : endpoints) {
        const auto &partners = endpoint.trigger ? receivers : triggers;
        const auto partner = partners.lower_bound(endpoint.tag);
        if (partner != partners.end() && *partner < endpoint.tag + endpoint.width) {
            continue;
        }
        auto issue = endpoint.location;
        issue.message = QString("%1, channel %2: no recognized %3.")
            .arg(issue.message).arg(endpoint.tag).arg(endpoint.trigger ? "target" : "trigger");
        result.push_back(issue);
    }
    return result;
}

Analysis analyze(const MapDocument &doc)
{
    Analysis result;
    visit(
        doc,
        [&](int tag, int tile, QString label, size_t, Field) {
            if (tag <= 0 || tag >= 65535) {
                return;
            }
            const int width = channelWidth(tile);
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

namespace EffectLinks
{
// Duke groups engines and cars by both hitag and the first eligible adjacent track sector.
static std::optional<size_t> trainTrack(const MapDocument &doc, std::optional<size_t> owner)
{
    if (!owner || *owner >= doc.sectors().size()) {
        return std::nullopt;
    }
    for (auto id : doc.sectors()[*owner].walls) {
        const auto &wall = doc.walls()[id];
        const auto adjacent = wall.forwardSector == owner ? wall.reverseSector : wall.forwardSector;
        if (adjacent && adjacent != owner) {
            const auto &sector = doc.sectors()[*adjacent];
            if (sector.hitag == 0 && sector.lotag < 3) {
                return adjacent;
            }
        }
    }
    return std::nullopt;
}

std::vector<Link> resolve(const MapDocument &doc, const Selection &selection, const std::set<size_t> &hidden)
{
    enum class Domain { Activation, Teleport, Rotation, Train };
    struct Member {
        Endpoint point;
        bool selected;
        bool source;
        std::optional<size_t> track;
    };
    std::map<std::pair<Domain, int>, std::vector<Member>> groups;

    // Share prefab recognition, but keep unrelated uses of the same number separate.
    bool unknown = false;
    visit(doc, [&](int tag, int tile, const QString &, size_t id, Field field) {
        if (tag <= 0 || tag >= 65535) {
            return;
        }
        Domain domain = Domain::Activation;
        Member member{};
        member.source = isSwitchTile(tile) || tile == 3;
        if (field == Field::ForwardWall || field == Field::ReverseWall) {
            const auto &wall = doc.walls()[id];
            const bool reverse = field == Field::ReverseWall;
            member.selected = selection.walls.count(id) && (!wall.isTwoSided() || reverse == selection.reversed);
            member.point.wall = id;
            member.point.position = (doc.vertices()[wall.start].position + doc.vertices()[wall.end].position) / 2;
            if (hidden.count(*(reverse ? wall.reverseSector : wall.forwardSector))) {
                return;
            }
        } else {
            const auto &sprite = doc.sprites()[id];
            auto owner = sprite.sectorId;
            if (!owner) {
                const auto sectors = doc.sectorsAt(sprite.position);
                if (sectors.size() == 1) {
                    owner = sectors.front();
                }
            }
            if (owner && hidden.count(*owner)) {
                return;
            }
            member.selected = selection.sprites.count(id) ||
                              (owner && selection.sectors.count(*owner));
            member.point.position = sprite.position;
            if (tile == 1 || tile == 2 || tile == 4 || tile == 8) {
                member.point.sector = owner;
            }
            if (tile == 1) {
                const int type = sprite.lotag;
                switch (type) {
                case 7:
                case 23:
                    domain = Domain::Teleport;
                    member.source = type == 7;
                    break;
                case 0:
                case 1:
                    domain = Domain::Rotation;
                    member.source = type == 0;
                    break;
                case 6:
                case 14:
                    domain = Domain::Train;
                    member.source = type == 6;
                    member.track = trainTrack(doc, owner);
                    if (!member.track) {
                        return;
                    }
                    break;
                default:
                    return;
                }
            }
        }
        const int width = channelWidth(tile);
        for (int n = 0; n < width; ++n) {
            groups[{domain, tag + n}].push_back(member);
        }
    }, unknown);

    // Only expand selected endpoints. Visit a selected pair once, even across sectors.
    std::vector<Link> links;
    for (const auto &[key, members] : groups) {
        for (const auto &a : members) {
            if (!a.selected) {
                continue;
            }
            for (const auto &b : members) {
                if (a.track != b.track || (b.selected && &b <= &a)) {
                    continue;
                }
                if (a.source != b.source) {
                    links.push_back({a.source ? a.point : b.point, a.source ? b.point : a.point, true});
                } else if (key.first == Domain::Teleport && a.source) {
                    links.push_back({a.point, b.point, false});
                }
            }
        }
    }
    return links;
}
} // namespace EffectLinks
