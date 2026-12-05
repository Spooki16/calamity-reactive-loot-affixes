#include "CalamityAffixes/ItemRarity.h"

using CalamityAffixes::ItemRarity;
using CalamityAffixes::ItemState;

// --- Mod limits per rarity ---

static_assert(CalamityAffixes::MaxModsForRarity(ItemRarity::kNormal) == 0u);
static_assert(CalamityAffixes::MaxModsForRarity(ItemRarity::kMagic) == 2u);
static_assert(CalamityAffixes::MaxModsForRarity(ItemRarity::kRare) == 6u);
static_assert(CalamityAffixes::MinModsForRarity(ItemRarity::kMagic) == 1u);
static_assert(CalamityAffixes::MinModsForRarity(ItemRarity::kRare) == 3u);

static_assert(CalamityAffixes::CanHoldMods(ItemRarity::kMagic, 1u, 1u));
static_assert(CalamityAffixes::CanHoldMods(ItemRarity::kMagic, 0u, 1u));
static_assert(!CalamityAffixes::CanHoldMods(ItemRarity::kMagic, 2u, 0u), "Magic holds at most one prefix");
static_assert(CalamityAffixes::CanHoldMods(ItemRarity::kRare, 3u, 3u));
static_assert(!CalamityAffixes::CanHoldMods(ItemRarity::kRare, 4u, 2u), "Rare holds at most three prefixes");
static_assert(!CalamityAffixes::CanHoldMods(ItemRarity::kNormal, 0u, 1u), "Normal holds no mods");

// Storage must fit a full Rare plus a runeword token.
static_assert(CalamityAffixes::kMaxAffixesPerItem >=
	static_cast<std::size_t>(CalamityAffixes::MaxModsForRarity(ItemRarity::kRare)) + 1u);

// --- Default state ---

static_assert(ItemState{}.IsDefault());
static_assert(ItemState{}.IsIdentified());
static_assert(!ItemState{}.IsCorrupted());
static_assert(CalamityAffixes::CanEquipItem(ItemState{}));
static_assert(CalamityAffixes::CanApplyCurrency(ItemState{}));

// --- Sockets ---

static_assert(CalamityAffixes::ResolveSocketCount(ItemState{}, false) == 1u);
static_assert(CalamityAffixes::ResolveSocketCount(ItemState{}, true) == 2u);
static_assert(CalamityAffixes::ResolveSocketCount(ItemState{ .socketCount = 3u }, false) == 3u);
static_assert(CalamityAffixes::ResolveSocketCount(ItemState{ .socketCount = 9u }, true) == CalamityAffixes::kMaxSocketCount);

// --- Equip and currency rules ---

static_assert([] {
	const ItemState state{ .rarity = ItemRarity::kRare, .flags = CalamityAffixes::kItemStateFlagUnidentified };
	return !state.IsIdentified() && !CalamityAffixes::CanEquipItem(state) && !state.IsDefault();
}(),
	"Unidentified gear can't be worn");

static_assert([] {
	const ItemState state{ .rarity = ItemRarity::kMagic, .flags = CalamityAffixes::kItemStateFlagCorrupted };
	return state.IsCorrupted() && !CalamityAffixes::CanApplyCurrency(state) && CalamityAffixes::CanEquipItem(state);
}(),
	"Corrupted gear can be worn but takes no currency");

// --- Sanitizing loaded or debug-set values ---

static_assert(CalamityAffixes::SanitizeItemState(7u, 0u, 0u).rarity == ItemRarity::kNormal, "Unknown rarity falls back to Normal");
static_assert(CalamityAffixes::SanitizeItemState(2u, 0xFFu, 0u).flags == CalamityAffixes::kItemStateKnownFlags, "Unknown flag bits are dropped");
static_assert(CalamityAffixes::SanitizeItemState(0u, CalamityAffixes::kItemStateFlagUnidentified, 0u).IsIdentified(), "A Normal item is always identified");
static_assert(CalamityAffixes::SanitizeItemState(0u, CalamityAffixes::kItemStateFlagCorrupted, 0u).IsCorrupted(), "A Normal item can still be corrupted");
static_assert(CalamityAffixes::SanitizeItemState(1u, 0u, 12u).socketCount == CalamityAffixes::kMaxSocketCount);
static_assert(CalamityAffixes::SanitizeItemState(0u, 0u, 0u).IsDefault());

// --- Names ---

static_assert(CalamityAffixes::ItemRarityNameEn(ItemRarity::kRare) == "Rare");
static_assert(CalamityAffixes::ItemRarityNameEn(static_cast<ItemRarity>(9u)) == "Normal");

// --- Socket base by weapon type ---

static_assert(CalamityAffixes::IsLargeSocketWeaponType(5u) && CalamityAffixes::IsLargeSocketWeaponType(6u), "Two-handed melee");
static_assert(CalamityAffixes::IsLargeSocketWeaponType(7u) && CalamityAffixes::IsLargeSocketWeaponType(9u), "Bow and crossbow");
static_assert(!CalamityAffixes::IsLargeSocketWeaponType(1u) && !CalamityAffixes::IsLargeSocketWeaponType(8u), "One-handed and staff");

// Phase 4c: rarity name tags.
static_assert(CalamityAffixes::ItemRarityNameTag(CalamityAffixes::ItemRarity::kNormal).empty());
static_assert(CalamityAffixes::ItemRarityNameTag(CalamityAffixes::ItemRarity::kRare) == " [Rare]");
static_assert(CalamityAffixes::StripItemRarityNameTag("Iron Sword** [Rare]") == "Iron Sword**");
static_assert(CalamityAffixes::StripItemRarityNameTag("Iron Sword [Magic]") == "Iron Sword");
static_assert(CalamityAffixes::StripItemRarityNameTag("Iron Sword") == "Iron Sword");
static_assert(CalamityAffixes::StripItemRarityNameTag("[Rare]") == "[Rare]", "a name that is only the tag keeps it");
