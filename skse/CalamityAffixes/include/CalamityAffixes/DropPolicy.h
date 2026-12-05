#pragma once

// Itemization phase 4: drops and identification. Rarity is rolled once when
// the player opens a container; Magic and Rare items drop unidentified, with
// their mods already rolled and hidden. Pure and constexpr.

#include "CalamityAffixes/ItemRarity.h"

#include <cstdint>

namespace CalamityAffixes
{
	// Drop odds in percent (Normal 50, Magic 35, Rare 15). Monster modifiers
	// will change these later. Normal and Magic never go below 25%.
	inline constexpr std::uint32_t kDropNormalPct = 50u;
	inline constexpr std::uint32_t kDropMagicPct = 35u;
	inline constexpr std::uint32_t kDropRarePct = 100u - kDropNormalPct - kDropMagicPct;
	static_assert(kDropNormalPct >= 25u && kDropMagicPct >= 25u);
	// Phase 5: chance per corpse for each new orb (before the loot source
	// multiplier). Chaos keeps the Reforge Orb's rate.
	inline constexpr float kDropTransmutationOrbPct = 15.0f;
	inline constexpr float kDropRegalOrbPct = 4.0f;
	inline constexpr float kDropExaltedOrbPct = 1.0f;

	// a_roll is uniform in [0, 100).
	[[nodiscard]] constexpr ItemRarity DropRarityForRoll(std::uint32_t a_roll) noexcept
	{
		if (a_roll < kDropNormalPct) {
			return ItemRarity::kNormal;
		}
		if (a_roll < kDropNormalPct + kDropMagicPct) {
			return ItemRarity::kMagic;
		}
		return ItemRarity::kRare;
	}

	[[nodiscard]] constexpr bool DropsUnidentified(ItemRarity a_rarity) noexcept
	{
		return a_rarity == ItemRarity::kMagic || a_rarity == ItemRarity::kRare;
	}

	// A vendor identifies everything the player carries when trade opens. Free
	// (user decision); the fee hooks stay in case that changes.
	inline constexpr std::int32_t kVendorIdentifyCostMagic = 0;
	inline constexpr std::int32_t kVendorIdentifyCostRare = 0;

	[[nodiscard]] constexpr std::int32_t VendorIdentifyCost(ItemRarity a_rarity) noexcept
	{
		switch (a_rarity) {
		case ItemRarity::kMagic:
			return kVendorIdentifyCostMagic;
		case ItemRarity::kRare:
			return kVendorIdentifyCostRare;
		case ItemRarity::kNormal:
		default:
			return 0;
		}
	}

	// Plain copies of one object in a container that still need a rarity roll:
	// the copies now there minus those already rolled (as Normal) or put there
	// by the player. Taking copies out lowers the ledger.
	struct ContainerPlainRoll
	{
		std::int32_t toRoll{ 0 };
		std::int32_t ledgerAfterTake{ 0 };
	};

	[[nodiscard]] constexpr ContainerPlainRoll ResolveContainerPlainRoll(std::int32_t a_plainNow, std::int32_t a_ledger) noexcept
	{
		const std::int32_t now = a_plainNow > 0 ? a_plainNow : 0;
		const std::int32_t ledger = a_ledger < now ? (a_ledger > 0 ? a_ledger : 0) : now;
		return ContainerPlainRoll{ now - ledger, ledger };
	}
}
