#pragma once

// Itemization phase 3d: tiered mods. Which pool an item rolls from, which
// tiers its material and the player's level allow, and how a Magic or Rare
// item's mods are picked. Pure and constexpr; ModTable.generated.h holds the
// data (tools/mods.source.json).

#include "CalamityAffixes/ItemClassification.h"
#include "CalamityAffixes/ItemRarity.h"
#include "CalamityAffixes/ModTable.generated.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace CalamityAffixes
{
	[[nodiscard]] constexpr std::optional<ModPool> ModPoolFor(const ItemClassification& a_class) noexcept
	{
		if (a_class.itemClass == ItemClass::kWeapon && a_class.weapon != WeaponKind::kNone &&
			a_class.weapon != WeaponKind::kStaff) {
			return ModPool::kWeapon;
		}
		if (a_class.itemClass == ItemClass::kArmor && a_class.armorSlot == ArmorSlot::kBody) {
			return ModPool::kBodyArmour;
		}
		return std::nullopt;
	}

	[[nodiscard]] constexpr const ModDefinition* FindModDefinition(ModKey a_key) noexcept
	{
		for (const auto& definition : kModDefinitions) {
			if (definition.key == a_key) {
				return &definition;
			}
		}
		return nullptr;
	}

	[[nodiscard]] constexpr float ModValue(const ModDefinition& a_mod, std::uint8_t a_tier) noexcept
	{
		if (a_tier < 1u || a_tier > kModTierCount) {
			return 0.0f;
		}
		return a_mod.values[a_tier - 1u];
	}

	// The best (lowest-numbered) tier the player's level allows.
	[[nodiscard]] constexpr std::uint8_t ModBestTierForLevel(std::uint16_t a_level) noexcept
	{
		for (std::uint8_t tier = 1u; tier <= kModTierCount; ++tier) {
			if (a_level >= kModTierLevelRequirement[tier - 1u]) {
				return tier;
			}
		}
		return kModTierCount;
	}

	// The tiers an item may roll: its material window, cut by the player's
	// level. When the level allows nothing in the window, the window's worst
	// tier is the floor (a daedric drop at level 1 still rolls T4).
	[[nodiscard]] constexpr TierWindow ModAllowedTiers(TierWindow a_material, std::uint16_t a_level) noexcept
	{
		TierWindow window = a_material;
		if (window.best < 1u) {
			window.best = 1u;
		}
		if (window.worst > kModTierCount || window.worst < window.best) {
			window.worst = kModTierCount;
		}
		const auto levelBest = ModBestTierForLevel(a_level);
		if (levelBest > window.worst) {
			return TierWindow{ window.worst, window.worst };
		}
		if (levelBest > window.best) {
			window.best = levelBest;
		}
		return window;
	}

	// Deterministic generator (SplitMix64): the runtime seeds it, tests fix it.
	struct ModRng
	{
		std::uint64_t state{ 0x9E3779B97F4A7C15ull };

		constexpr std::uint64_t Next() noexcept
		{
			std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
			z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
			z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
			return z ^ (z >> 31);
		}

		// Uniform in [0, a_bound).
		constexpr std::uint32_t Below(std::uint32_t a_bound) noexcept
		{
			return a_bound == 0u ? 0u : static_cast<std::uint32_t>(Next() % a_bound);
		}
	};

	// Worse tiers are more common: in a window of n tiers, the worst has weight
	// n and the best weight 1.
	[[nodiscard]] constexpr std::uint8_t RollModTier(TierWindow a_allowed, ModRng& a_rng) noexcept
	{
		const std::uint32_t count = static_cast<std::uint32_t>(a_allowed.worst - a_allowed.best) + 1u;
		const std::uint32_t total = count * (count + 1u) / 2u;
		std::uint32_t pick = a_rng.Below(total);
		for (std::uint32_t i = 0; i < count; ++i) {
			const std::uint32_t weight = i + 1u;  // i = 0 is the best tier
			if (pick < weight) {
				return static_cast<std::uint8_t>(a_allowed.best + i);
			}
			pick -= weight;
		}
		return a_allowed.worst;
	}

	struct RolledMod
	{
		ModKey key{ ModKey::kNone };
		std::uint8_t tier{ 0u };
	};

	struct RolledMods
	{
		std::array<RolledMod, 6> mods{};
		std::uint8_t count{ 0u };
	};

	// Magic: one or two mods, at most one prefix and one suffix. Rare: three to
	// six, at most three of each. Normal: none. A mod never appears twice.
	[[nodiscard]] constexpr RolledMods RollItemMods(
		ModPool a_pool,
		ItemRarity a_rarity,
		TierWindow a_allowed,
		ModRng& a_rng) noexcept
	{
		RolledMods out{};
		std::uint32_t wanted = 0u;
		std::uint32_t maxPerSide = 0u;
		switch (a_rarity) {
		case ItemRarity::kMagic:
			wanted = 1u + a_rng.Below(2u);
			maxPerSide = 1u;
			break;
		case ItemRarity::kRare:
			wanted = 3u + a_rng.Below(4u);
			maxPerSide = 3u;
			break;
		case ItemRarity::kNormal:
		default:
			return out;
		}

		std::uint32_t prefixes = 0u;
		std::uint32_t suffixes = 0u;
		auto taken = [&](ModKey a_key) {
			for (std::uint8_t i = 0; i < out.count; ++i) {
				if (out.mods[i].key == a_key) {
					return true;
				}
			}
			return false;
		};
		auto available = [&](bool a_prefix) {
			std::uint32_t n = 0u;
			for (const auto& mod : kModDefinitions) {
				if (mod.pool == a_pool && mod.prefix == a_prefix && !taken(mod.key)) {
					++n;
				}
			}
			return n;
		};

		while (out.count < wanted && out.count < out.mods.size()) {
			const bool prefixOpen = prefixes < maxPerSide && available(true) > 0u;
			const bool suffixOpen = suffixes < maxPerSide && available(false) > 0u;
			if (!prefixOpen && !suffixOpen) {
				break;
			}
			const bool prefix = prefixOpen && (!suffixOpen || a_rng.Below(2u) == 0u);
			std::uint32_t pick = a_rng.Below(available(prefix));
			for (const auto& mod : kModDefinitions) {
				if (mod.pool != a_pool || mod.prefix != prefix || taken(mod.key)) {
					continue;
				}
				if (pick == 0u) {
					out.mods[out.count++] = RolledMod{ mod.key, RollModTier(a_allowed, a_rng) };
					break;
				}
				--pick;
			}
			if (prefix) {
				++prefixes;
			} else {
				++suffixes;
			}
		}
		return out;
	}

	// The affix id gen_mods.py gave a mod tier's entry.
	[[nodiscard]] inline std::string ModAffixId(const ModDefinition& a_mod, std::uint8_t a_tier)
	{
		std::string id("mod_");
		id.append(a_mod.id);
		id.append("_t");
		id.append(std::to_string(a_tier));
		return id;
	}

	// What the worn mods add up to, for the effects the plugin applies itself.
	struct WeaponModTotals
	{
		float flatPhysical{ 0.0f };
		float increasedPhysicalPct{ 0.0f };
		float flatFire{ 0.0f };
		float flatFrost{ 0.0f };
		float flatShock{ 0.0f };
		float bleedChancePct{ 0.0f };
		float staggerChancePct{ 0.0f };

		[[nodiscard]] constexpr bool Any() const noexcept
		{
			return flatPhysical > 0.0f || increasedPhysicalPct > 0.0f || flatFire > 0.0f || flatFrost > 0.0f ||
			       flatShock > 0.0f || bleedChancePct > 0.0f || staggerChancePct > 0.0f;
		}
	};

	struct PlayerModTotals
	{
		float healthRegenPerSecond{ 0.0f };
		float sprintStaminaReductionPct{ 0.0f };
		bool attackSpeed{ false };
		// Summed value of each mod cast as one spell (kModDefinitions order).
		std::array<float, kModDefinitions.size()> dynamic{};

		[[nodiscard]] constexpr bool WantsTick() const noexcept
		{
			return healthRegenPerSecond > 0.0f || sprintStaminaReductionPct > 0.0f;
		}
	};

	constexpr void AccumulateMod(const ModDefinition& a_mod, std::uint8_t a_tier, WeaponModTotals& a_weapon, PlayerModTotals& a_player) noexcept
	{
		const float value = ModValue(a_mod, a_tier);
		if (!a_mod.dynamicSpell.empty()) {
			for (std::size_t i = 0; i < kModDefinitions.size(); ++i) {
				if (kModDefinitions[i].key == a_mod.key) {
					a_player.dynamic[i] += value;
				}
			}
		}
		switch (a_mod.effect) {
		case ModEffect::kFlatPhysical:
			a_weapon.flatPhysical += value;
			break;
		case ModEffect::kIncreasedPhysical:
			a_weapon.increasedPhysicalPct += value;
			break;
		case ModEffect::kFlatFire:
			a_weapon.flatFire += value;
			break;
		case ModEffect::kFlatFrost:
			a_weapon.flatFrost += value;
			break;
		case ModEffect::kFlatShock:
			a_weapon.flatShock += value;
			break;
		case ModEffect::kBleedChance:
			a_weapon.bleedChancePct += value;
			break;
		case ModEffect::kStaggerChance:
			a_weapon.staggerChancePct += value;
			break;
		case ModEffect::kHealthRegen:
			a_player.healthRegenPerSecond += value;
			break;
		case ModEffect::kSprintStamina:
			a_player.sprintStaminaReductionPct += value;
			break;
		case ModEffect::kAttackSpeed:
			a_player.attackSpeed = true;
			break;
		case ModEffect::kStat:
		case ModEffect::kShoutCooldown:
		default:
			break;  // a spell: dynamic (above) or one ability per tier
		}
	}

	// Sprinting refund for one tick: the share of the stamina lost while sprinting.
	[[nodiscard]] constexpr float SprintStaminaRefund(float a_lost, float a_reductionPct) noexcept
	{
		if (a_lost <= 0.0f || a_reductionPct <= 0.0f) {
			return 0.0f;
		}
		const float pct = a_reductionPct > 100.0f ? 100.0f : a_reductionPct;
		return a_lost * pct / 100.0f;
	}
}
