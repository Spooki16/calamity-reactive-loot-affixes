#pragma once

// Phase 3d/3e: map an item's affix tokens back to tiered mods. Runtime only
// (the table hashes every mod tier's affix id once).

#include "CalamityAffixes/AffixToken.h"
#include "CalamityAffixes/InstanceAffixSlots.h"
#include "CalamityAffixes/ModPolicy.h"

#include <cstdint>
#include <unordered_map>

namespace CalamityAffixes
{
	struct ModTokenEntry
	{
		const ModDefinition* mod{ nullptr };
		std::uint8_t tier{ 0u };
	};

	[[nodiscard]] inline const std::unordered_map<std::uint64_t, ModTokenEntry>& ModTokenTable()
	{
		static const auto table = [] {
			std::unordered_map<std::uint64_t, ModTokenEntry> out;
			for (const auto& mod : kModDefinitions) {
				for (std::uint8_t tier = 1u; tier <= kModTierCount; ++tier) {
					out.emplace(MakeAffixToken(ModAffixId(mod, tier)), ModTokenEntry{ &mod, tier });
				}
			}
			return out;
		}();
		return table;
	}

	// The item's mods, summed into weapon and player totals.
	inline void AccumulateSlotMods(const InstanceAffixSlots& a_slots, WeaponModTotals& a_weapon, PlayerModTotals& a_player)
	{
		const auto& table = ModTokenTable();
		for (const auto token : a_slots) {
			if (const auto it = table.find(token); it != table.end()) {
				AccumulateMod(*it->second.mod, it->second.tier, a_weapon, a_player);
			}
		}
	}
}
