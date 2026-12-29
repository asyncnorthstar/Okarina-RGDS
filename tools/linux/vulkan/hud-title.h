#pragma once
#include "hud-atlas.h"
#include <iterator>

namespace hud_art {
// Each title run stores a length minus one above a nine-bit colour.
// The black stroke has variable alpha. The entire face is opaque.
constexpr unsigned title_ink = 1u << 8;
constexpr unsigned title_repeat = 1u << 9;

// US Rev 1 uses precomposed IA8 images for area names, with no text run
// for the dialogue font to intercept. Match only known English images.
struct TitleLabel {
  uint64_t hash;
  const char *text;
  const char *subtitle = nullptr;
};
inline constexpr TitleLabel area_titles[] = {
    {0x045d9204312109db, "Thieves' Hideout"},
    {0x091777b6bc4b4aec, "Shadow Temple"},
    {0x0c8034e47c9cd8c7, "Inside Ganon's Castle"},
    {0x0fcb991e7df62320, "Stable"},
    {0x1596e603f9469dfb, "Chamber of the Sages"},
    {0x16a80a5da9507f46, "Royal Family's Tomb"},
    {0x17f0bb62da9f155f, "Water Temple"},
    {0x194f43d5760f64d9, "Fire Temple"},
    {0x23c9d1e88ac78bbf, "Castle Courtyard"},
    {0x2836251cf426396e, "Zora's Domain"},
    {0x2a270c3537d996b4, "Zora's Fountain"},
    {0x2a656d0e04d9e73c, "Lost Woods"},
    {0x2ad0d4f10ff48efd, "Great Fairy's Fountain"},
    {0x33cb325123ffdb6b, "Happy Mask Shop"},
    {0x33d6b475fecc127a, "Death Mountain Crater"},
    {0x35caca83dcf54045, "Zora Shop"},
    {0x382404c6890b0b7b, "Gerudo Training Ground"},
    {0x430ef6ffba030b6e, "Spirit Temple"},
    {0x44514e338dcb0a5d, "Gerudo Valley"},
    {0x458cb615efc7ad8a, "Market"},
    {0x4e00addaf434efe0, "Kokiri Forest"},
    {0x4ffaabdfcb66110b, "Lake Hylia"},
    {0x5456df6fc4c99d53, "Desert Colossus"},
    {0x5a9d27a2943f95ec, "Ice Cavern"},
    {0x5dbbb97adb8ca5cb, "Treasure Chest Shop"},
    {0x5f636842db6b66fb, "Hyrule Field"},
    {0x5fe18f5fce5812e3, "House of Skulltula"},
    {0x6bc967580a16330c, "Inside Jabu-Jabu's Belly"},
    {0x6e69f0c11a0a77d3, "Inside the Deku Tree"},
    {0x7512c1b111233504, "Goron Shop"},
    {0x7a2abe63ff764779, "Goron City"},
    {0x7b1371bad7c7493c, "Death Mountain Trail"},
    {0x8374605f0cf5632b, "Haunted Wasteland"},
    {0x84ece7dfa73ba943, "Bombchu Shop"},
    {0x92e0c2d46a45a7e6, "Potion Shop"},
    {0x9975afca15b70a18, "Kakariko Village"},
    {0x9b134289509a7316, "Kokiri Shop"},
    {0x9e1ec887cbf4fbdc, "Gerudo's Fortress"},
    {0xa52bbdf6cae311d5, "Temple of Time"},
    {0xa63d946b43001abc, "Hyrule Castle"},
    {0xaa448bf6acbdd3ed, "Fishing Pond"},
    {0xb216647de3ba2930, "?"},
    {0xb4ca79ee3aeb6216, "Ganon's Castle"},
    {0xba8a08e2497e50a2, "Fairy Fountain"},
    {0xbd75b94cfe5575d2, "Lakeside Laboratory"},
    {0xbe7009ef207f779d, "Bazaar"},
    {0xc2f92afe3e53ec17, "Sacred Forest Meadow"},
    {0xc46d31ae61f49d60, "Shooting Gallery"},
    {0xc4b25a524178c33b, "Bombchu Bowling Alley"},
    {0xc616db4d3c0ce637, "Back Alley"},
    {0xcffed235a6aba526, "Zora's River"},
    {0xd23213492eeb428a, "Dodongo's Cavern"},
    {0xd72a9497c73f42a1, "Forest Temple"},
    {0xe4933906ef74b718, "Gravekeeper's Hut"},
    {0xef6aa9f77ae091bc, "Graveyard"},
    {0xf2e0e16487c043e5, "Bottom of the Well"},
    {0xf62520b604b6d31c, "Lon Lon Ranch"},
};

inline const TitleLabel *area_title(uint64_t hash) {
  auto it = std::lower_bound(std::begin(area_titles), std::end(area_titles), hash,
                             [](const auto &label, uint64_t key) { return label.hash < key; });
  return it != std::end(area_titles) && it->hash == hash ? it : nullptr;
}

// US Rev 1 boss introductions are separate 256x64 IA8 textures. The
// final encounter has just the name, centred higher in the same texture.
inline constexpr TitleLabel boss_titles[] = {
    {0xd2a085b443b57a54, "GOHMA", "Parasitic Armored Arachnid"},
    {0x94db1fdd6f02735b, "KING DODONGO", "Infernal Dinosaur"},
    {0xc3eab119c8903c36, "BARINADE", "Bio-electric Anemone"},
    {0xdc05c14dcc04e9ac, "PHANTOM GANON", "Evil Spirit from Beyond"},
    {0xd350c9a0bc2d3a6e, "VOLVAGIA", "Subterranean Lava Dragon"},
    {0x877d92b3f18f5a0c, "MORPHA", "Giant Aquatic Amoeba"},
    {0xe24bb60a9c4221bc, "TWINROVA", "Sorceress Sisters"},
    {0xec4f073af5aa9d11, "BONGO BONGO", "Phantom Shadow Beast"},
    {0xa0c47162ee394190, "GANONDORF", "Great King of Evil"},
    {0x39135b08b114d9bd, "GANON", nullptr},
};

inline const TitleLabel *boss_title(uint64_t hash) {
  for (const auto &label : boss_titles)
    if (label.hash == hash) return &label;
  return nullptr;
}

} // namespace hud_art
