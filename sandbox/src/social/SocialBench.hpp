#pragma once

#include "agi/identity/Identity.hpp"

#include <string>

namespace agi::sandbox {

class VillageSociety;

// The laboratory's social actions (v0.6.5): ways to make things happen in
// the yard that the game cannot make happen yet (nobody walks, talks or
// fights on their own). They go through the same paths as play: damage
// through the RPG core and VillageSociety::onDamage, rumours through
// social::SocialWorld::share and assertClaim. Each returns what to tell.

// Every pair of socialConversations(), in order, shares what it knows.
std::string benchConversationRound(VillageSociety& society);
// Ulf tells Hilda, Sigrid and Ingrid that somebody else did the player's
// last deed: a lie, against what each of them already knows.
std::string benchFalseRumour(VillageSociety& society);
// Ulf strikes `target` (Hilda, or the player): something to protect someone
// from, or to defend oneself against.
std::string benchOutlawStrikes(VillageSociety& society, identity::CharacterId target);
// Forgets every event, piece of knowledge and opinion (owners stay).
std::string benchClearRecord(VillageSociety& society);

} // namespace agi::sandbox
