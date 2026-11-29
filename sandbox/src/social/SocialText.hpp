#pragma once

#include "agi/identity/Identity.hpp"
#include "agi/social/Social.hpp"

#include <string>
#include <string_view>

namespace agi::sandbox {

class VillageSociety;

// The society of the village in words (v0.6.5): presentation only. Every
// sentence is read from the social world (what a mind knows and believes,
// what it thinks, what the law of the place knows); none of it decides
// anything. Functions that write into a buffer allocate nothing (the social
// page draws every frame); the others are for one-off answers.

// "hostil", "desconfiado", "neutro", "amistoso", "grato".
[[nodiscard]] std::string_view attitudeWord(f32 standing) noexcept;
// What a kind of act is called ("agressão", ...).
[[nodiscard]] std::string_view kindWord(const social::SocialWorld& world, social::KindId kind) noexcept;

// One piece of knowledge as its holder holds it: the act, to whom, who it
// believes did it and how it knows. Returns the length written.
usize knowledgeLine(const VillageSociety& society, const social::Knowledge& knowledge, char* out, usize size) noexcept;
// The last act the bench recorded and what each perceiver made of it.
usize lastRecordLine(const VillageSociety& society, char* out, usize size) noexcept;

// What a person says to the player (E on a person): from what it believes the
// player did, and, for one of the authority, what the law knows.
[[nodiscard]] std::string greeting(const VillageSociety& society, identity::CharacterId who);
// For the bench, after a theft: whose it was and who could tell who took it.
[[nodiscard]] std::string describeTheftForBench(const VillageSociety& society, identity::CharacterId owner);
// Lines for the overlay (F1).
[[nodiscard]] std::string describeSociety(const VillageSociety& society);

} // namespace agi::sandbox
