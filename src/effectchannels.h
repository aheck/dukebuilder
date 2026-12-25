#pragma once
#include "mapdocument.h"
#include <QStringList>
#include <map>

namespace EffectChannels
{
using Mapping = std::map<int, int>;
struct Analysis {
    std::map<int, QStringList> uses;
    std::set<int> consecutive;
    bool unknown = false;
};

/** Identify standard Duke activation and effector links, including implicit multiswitch states. */
Analysis analyze(const MapDocument &document);
/** Allocate unused positive signed tags, keeping overlapping multiswitch ranges together. */
std::optional<Mapping> fresh(const Analysis &source, const MapDocument &destination);
/** Check whether any automatically assigned channels have since been occupied. */
bool available(const Mapping &mapping, const MapDocument &destination);
/** Apply a simultaneous substitution to recognized channel fields of a private fragment. */
void remap(MapDocument &fragment, const Mapping &mapping);
} // namespace EffectChannels
