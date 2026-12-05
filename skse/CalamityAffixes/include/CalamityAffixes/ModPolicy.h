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
	// Which pool an item rolls from. Staves have none yet; body armour splits
	// by class; head armour is a helmet unless it is a circlet (jewellery).
	[[nodiscard]] constexpr std::optional<ModPool> ModPoolFor(const ItemClassification& a_class) noexcept
	{
		switch (a_class.itemClass) {
		case ItemClass::kWeapon:
			if (a_class.weapon == WeaponKind::kNone || a_class.weapon == WeaponKind::kStaff) {
				return std::nullopt;
			}
			return ModPool::kWeapon;
		case ItemClass::kArmor:
			switch (a_class.armorSlot) {
			case ArmorSlot::kBody:
				switch (a_class.armorClass) {
				case ArmorClass::kHeavy:
					return ModPool::kBodyHeavy;
				case ArmorClass::kLight:
					return ModPool::kBodyLight;
				case ArmorClass::kClothes:
					return ModPool::kBodyClothes;
				case ArmorClass::kRobes:
					return ModPool::kBodyRobes;
				case ArmorClass::kNone:
				default:
					return std::nullopt;
				}
			case ArmorSlot::kHelmet:
				return ModPool::kHelmet;
			case ArmorSlot::kGauntlets:
				return ModPool::kGauntlets;
			case ArmorSlot::kBoots:
				return ModPool::kBoots;
			case ArmorSlot::kShield:
				return ModPool::kShield;
			case ArmorSlot::kNone:
			default:
				return std::nullopt;
			}
		case ItemClass::kJewellery:
			switch (a_class.jewellery) {
			case JewelleryKind::kRing:
				return ModPool::kRing;
			case JewelleryKind::kAmulet:
				return ModPool::kAmulet;
			case JewelleryKind::kCirclet:
				return ModPool::kCirclet;
			case JewelleryKind::kNone:
			default:
				return std::nullopt;
			}
		case ItemClass::kUnknown:
		default:
			return std::nullopt;
		}
	}

	// The item's armour class as ModDefinition::classes bits (0 when none).
	[[nodiscard]] constexpr std::uint8_t ModClassBit(const ItemClassification& a_class) noexcept
	{
		switch (a_class.armorClass) {
		case ArmorClass::kHeavy:
			return 1u;
		case ArmorClass::kLight:
			return 2u;
		case ArmorClass::kClothes:
			return 4u;
		case ArmorClass::kRobes:
			return 8u;
		case ArmorClass::kNone:
		default:
			return 0u;
		}
	}

	// Whether a mod can roll on an item of this pool and armour class.
	[[nodiscard]] constexpr bool ModFitsItem(const ModDefinition& a_mod, ModPool a_pool, std::uint8_t a_classBit) noexcept
	{
		if ((a_mod.pools & (1u << static_cast<std::uint32_t>(a_pool))) == 0u) {
			return false;
		}
		return a_mod.classes == 0u || (a_mod.classes & a_classBit) != 0u;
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

	// Each material has a target tier it rolls most often. It can roll up to
	// four tiers better than the target and every tier worse, down to T10.
	// The weights are the user's daedric curve (target T1): T1 20, T2 20,
	// T3 16, T4 14, T5 10, then T6-T10 together 20% (8, 5, 3, 2, 2). Every
	// material uses the same curve by distance from its target, plus a steep
	// better side (one tier better 10, then 5, 2, 1). Weights are relative:
	// they are normalised over the tiers the range and the level allow.
	// The target comes from the material's window: iron 8, steel 7, orcish 6,
	// dwarven 5, elven 4, glass 3, ebony 2, daedric 1.
	struct ModTierRange
	{
		std::uint8_t best{ 1u };
		std::uint8_t worst{ kModTierCount };
		std::uint8_t target{ kModTierCount };
		// Item quality (phase 5): each 1% adds 1% weight to tiers better than
		// the target. Tempering gives 0-20%, crafted items 20% more (max 40%).
		std::uint8_t qualityPct{ 0u };
	};

	inline constexpr std::uint8_t kCraftedQualityBonusPct = 20u;
	inline constexpr std::uint8_t kMaxModQualityPct = 40u;

	[[nodiscard]] constexpr std::uint8_t ModQualityPct(std::uint8_t a_temperingQualityPct, bool a_crafted) noexcept
	{
		const std::uint32_t total = static_cast<std::uint32_t>(a_temperingQualityPct) + (a_crafted ? kCraftedQualityBonusPct : 0u);
		return static_cast<std::uint8_t>(total > kMaxModQualityPct ? kMaxModQualityPct : total);
	}

	inline constexpr std::uint8_t kModTierRangeBetter = 4u;

	[[nodiscard]] constexpr std::uint8_t ModTargetTier(TierWindow a_material) noexcept
	{
		const std::uint32_t middle = (static_cast<std::uint32_t>(a_material.best) + a_material.worst) / 2u;
		const std::uint32_t target = middle > 1u ? middle - 1u : 1u;
		return static_cast<std::uint8_t>(target > kModTierCount ? kModTierCount : target);
	}

	// The tiers an item may roll: the material's range, with tiers better than
	// the player's level allows cut off. The worst tier is always T10, so the
	// level always leaves something to roll.
	[[nodiscard]] constexpr ModTierRange ModAllowedTiers(TierWindow a_material, std::uint16_t a_level) noexcept
	{
		ModTierRange range{};
		range.target = ModTargetTier(a_material);
		range.best = range.target > kModTierRangeBetter ? static_cast<std::uint8_t>(range.target - kModTierRangeBetter) : 1u;
		range.worst = kModTierCount;
		const auto levelBest = ModBestTierForLevel(a_level);
		if (levelBest > range.worst) {
			range.best = range.worst;
		} else if (levelBest > range.best) {
			range.best = levelBest;
		}
		return range;
	}

	// Weight by how many tiers worse than the target (index 0 is the target).
	inline constexpr std::array<std::uint32_t, 10> kModTierWeightWorse{ 20u, 20u, 16u, 14u, 10u, 8u, 5u, 3u, 2u, 2u };
	// Weight by how many tiers better than the target (index 0 is one better).
	inline constexpr std::array<std::uint32_t, kModTierRangeBetter> kModTierWeightBetter{ 10u, 5u, 2u, 1u };

	[[nodiscard]] constexpr std::uint32_t ModTierWeight(const ModTierRange& a_range, std::uint8_t a_tier) noexcept
	{
		if (a_tier >= a_range.target) {
			const std::size_t worse = static_cast<std::size_t>(a_tier - a_range.target);
			return worse < kModTierWeightWorse.size() ? kModTierWeightWorse[worse] : kModTierWeightWorse.back();
		}
		const std::size_t better = static_cast<std::size_t>(a_range.target - a_tier) - 1u;
		return better < kModTierWeightBetter.size() ? kModTierWeightBetter[better] : 0u;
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

	// The weight a roll uses: the curve above, with quality boosting the
	// better side. Without quality it is the curve unchanged.
	[[nodiscard]] constexpr std::uint32_t ModTierRollWeight(const ModTierRange& a_range, std::uint8_t a_tier) noexcept
	{
		const auto weight = ModTierWeight(a_range, a_tier);
		if (a_range.qualityPct == 0u) {
			return weight;
		}
		const std::uint32_t scale = a_tier < a_range.target ? 100u + a_range.qualityPct : 100u;
		return weight * scale;
	}

	[[nodiscard]] constexpr std::uint8_t RollModTier(const ModTierRange& a_range, ModRng& a_rng) noexcept
	{
		std::uint32_t total = 0u;
		for (std::uint8_t tier = a_range.best; tier <= a_range.worst; ++tier) {
			total += ModTierRollWeight(a_range, tier);
		}
		std::uint32_t pick = a_rng.Below(total);
		for (std::uint8_t tier = a_range.best; tier <= a_range.worst; ++tier) {
			const auto weight = ModTierRollWeight(a_range, tier);
			if (pick < weight) {
				return tier;
			}
			pick -= weight;
		}
		return a_range.worst;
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

	[[nodiscard]] constexpr bool HasMod(const RolledMods& a_mods, ModKey a_key) noexcept
	{
		for (std::uint8_t i = 0; i < a_mods.count; ++i) {
			if (a_mods.mods[i].key == a_key) {
				return true;
			}
		}
		return false;
	}

	[[nodiscard]] constexpr std::uint32_t CountModSide(const RolledMods& a_mods, bool a_prefix) noexcept
	{
		std::uint32_t n = 0u;
		for (std::uint8_t i = 0; i < a_mods.count; ++i) {
			if (const auto* mod = FindModDefinition(a_mods.mods[i].key); mod && mod->prefix == a_prefix) {
				++n;
			}
		}
		return n;
	}

	// Adds one random mod the item can take: a side with room (picked evenly
	// when both have room), then a mod of that side it does not have yet
	// (and not a_exclude), at a rolled tier. False when nothing fits.
	constexpr bool AddRandomMod(
		RolledMods& a_mods,
		ModPool a_pool,
		std::uint8_t a_classBit,
		std::uint32_t a_maxPerSide,
		const ModTierRange& a_allowed,
		ModRng& a_rng,
		ModKey a_exclude = ModKey::kNone) noexcept
	{
		if (a_mods.count >= a_mods.mods.size()) {
			return false;
		}
		auto fits = [&](const ModDefinition& a_mod, bool a_prefix) {
			return ModFitsItem(a_mod, a_pool, a_classBit) && a_mod.prefix == a_prefix && a_mod.key != a_exclude &&
			       !HasMod(a_mods, a_mod.key);
		};
		auto available = [&](bool a_prefix) {
			std::uint32_t n = 0u;
			for (const auto& mod : kModDefinitions) {
				if (fits(mod, a_prefix)) {
					++n;
				}
			}
			return n;
		};
		const bool prefixOpen = CountModSide(a_mods, true) < a_maxPerSide && available(true) > 0u;
		const bool suffixOpen = CountModSide(a_mods, false) < a_maxPerSide && available(false) > 0u;
		if (!prefixOpen && !suffixOpen) {
			return false;
		}
		const bool prefix = prefixOpen && (!suffixOpen || a_rng.Below(2u) == 0u);
		std::uint32_t pick = a_rng.Below(available(prefix));
		for (const auto& mod : kModDefinitions) {
			if (!fits(mod, prefix)) {
				continue;
			}
			if (pick == 0u) {
				a_mods.mods[a_mods.count++] = RolledMod{ mod.key, RollModTier(a_allowed, a_rng) };
				return true;
			}
			--pick;
		}
		return false;
	}

	[[nodiscard]] constexpr std::uint32_t MaxModsPerSide(ItemRarity a_rarity) noexcept
	{
		switch (a_rarity) {
		case ItemRarity::kMagic:
			return 1u;
		case ItemRarity::kRare:
			return 3u;
		case ItemRarity::kNormal:
		default:
			return 0u;
		}
	}

	// Magic: one or two mods, at most one prefix and one suffix. Rare: three to
	// six, at most three of each. Normal: none. A mod never appears twice.
	[[nodiscard]] constexpr RolledMods RollItemMods(
		ModPool a_pool,
		std::uint8_t a_classBit,
		ItemRarity a_rarity,
		const ModTierRange& a_allowed,
		ModRng& a_rng) noexcept
	{
		RolledMods out{};
		std::uint32_t wanted = 0u;
		switch (a_rarity) {
		case ItemRarity::kMagic:
			wanted = 1u + a_rng.Below(2u);
			break;
		case ItemRarity::kRare:
			wanted = 3u + a_rng.Below(4u);
			break;
		case ItemRarity::kNormal:
		default:
			return out;
		}
		while (out.count < wanted && AddRandomMod(out, a_pool, a_classBit, MaxModsPerSide(a_rarity), a_allowed, a_rng)) {
		}
		return out;
	}

	// Phase 5 currency. Each returns what happened; on anything but kApplied
	// the item is unchanged and the orb is not spent.
	enum class CurrencyOrb : std::uint8_t
	{
		kTransmutation,
		kRegal,
		kExalted,
		kChaos,
		kScouring,
		kIdentify,
	};
	inline constexpr std::uint8_t kCurrencyOrbCount = 6u;

	enum class OrbOutcome : std::uint8_t
	{
		kApplied,
		kWrongRarity,   // e.g. Transmutation on a Magic item
		kNoRoom,        // Exalted on a full Rare
		kNoMods,        // Chaos or Scouring with nothing to change
		kNothingFits,   // the pool has no mod left to add
		kNotModOrb,     // Identify is handled by the caller
	};

	// Phase 5: fire, frost and shock resistance fall 1% per player level, with
	// no floor (-50% at level 50). The runtime applies it and keeps it out of
	// saves.
	inline constexpr float kResistancePenaltyPerLevel = 1.0f;

	[[nodiscard]] constexpr float LevelResistancePenalty(std::uint16_t a_level) noexcept
	{
		return -kResistancePenaltyPerLevel * static_cast<float>(a_level);
	}

	// The MISC record each orb is (runtime, EventBridge.Currency.cpp).
	[[nodiscard]] const char* CurrencyOrbEditorId(CurrencyOrb a_orb) noexcept;

	struct OrbItem
	{
		ItemRarity rarity{ ItemRarity::kNormal };
		RolledMods mods{};
	};

	[[nodiscard]] constexpr OrbOutcome ApplyModOrb(
		CurrencyOrb a_orb,
		OrbItem& a_item,
		ModPool a_pool,
		std::uint8_t a_classBit,
		const ModTierRange& a_allowed,
		ModRng& a_rng) noexcept
	{
		OrbItem next = a_item;
		switch (a_orb) {
		case CurrencyOrb::kTransmutation:
			if (next.rarity != ItemRarity::kNormal) {
				return OrbOutcome::kWrongRarity;
			}
			next.rarity = ItemRarity::kMagic;
			next.mods = RollItemMods(a_pool, a_classBit, ItemRarity::kMagic, a_allowed, a_rng);
			if (next.mods.count == 0u) {
				return OrbOutcome::kNothingFits;
			}
			break;
		case CurrencyOrb::kRegal: {
			if (next.rarity != ItemRarity::kMagic) {
				return OrbOutcome::kWrongRarity;
			}
			next.rarity = ItemRarity::kRare;
			// Keeps its mods, adds one to four, and is topped up to the
			// three a Rare always has.
			const std::uint32_t adds = 1u + a_rng.Below(4u);
			std::uint32_t added = 0u;
			while (added < adds &&
				   AddRandomMod(next.mods, a_pool, a_classBit, MaxModsPerSide(ItemRarity::kRare), a_allowed, a_rng)) {
				++added;
			}
			while (next.mods.count < MinModsForRarity(ItemRarity::kRare) &&
				   AddRandomMod(next.mods, a_pool, a_classBit, MaxModsPerSide(ItemRarity::kRare), a_allowed, a_rng)) {
				++added;
			}
			if (added == 0u) {
				return OrbOutcome::kNothingFits;
			}
			break;
		}
		case CurrencyOrb::kExalted:
			if (next.rarity != ItemRarity::kRare) {
				return OrbOutcome::kWrongRarity;
			}
			if (next.mods.count >= MaxModsForRarity(ItemRarity::kRare)) {
				return OrbOutcome::kNoRoom;
			}
			if (!AddRandomMod(next.mods, a_pool, a_classBit, MaxModsPerSide(ItemRarity::kRare), a_allowed, a_rng)) {
				return OrbOutcome::kNothingFits;
			}
			break;
		case CurrencyOrb::kChaos: {
			if (next.rarity == ItemRarity::kNormal) {
				return OrbOutcome::kWrongRarity;
			}
			if (next.mods.count == 0u) {
				return OrbOutcome::kNoMods;
			}
			// One random mod is replaced by a different one (either side).
			const auto index = static_cast<std::uint8_t>(a_rng.Below(next.mods.count));
			const auto removed = next.mods.mods[index].key;
			for (std::uint8_t i = index; i + 1u < next.mods.count; ++i) {
				next.mods.mods[i] = next.mods.mods[i + 1u];
			}
			next.mods.mods[--next.mods.count] = RolledMod{};
			if (!AddRandomMod(next.mods, a_pool, a_classBit, MaxModsPerSide(next.rarity), a_allowed, a_rng, removed)) {
				return OrbOutcome::kNothingFits;
			}
			break;
		}
		case CurrencyOrb::kScouring:
			if (next.rarity == ItemRarity::kNormal && next.mods.count == 0u) {
				return OrbOutcome::kNoMods;
			}
			next = OrbItem{};
			break;
		case CurrencyOrb::kIdentify:
		default:
			return OrbOutcome::kNotModOrb;
		}
		a_item = next;
		return OrbOutcome::kApplied;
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
		float increasedFirePct{ 0.0f };
		float increasedFrostPct{ 0.0f };
		float increasedShockPct{ 0.0f };
		float bleedChancePct{ 0.0f };
		float staggerChancePct{ 0.0f };

		[[nodiscard]] constexpr bool Any() const noexcept
		{
			return flatPhysical > 0.0f || increasedPhysicalPct > 0.0f || flatFire > 0.0f || flatFrost > 0.0f ||
			       flatShock > 0.0f || bleedChancePct > 0.0f || staggerChancePct > 0.0f;
		}

		[[nodiscard]] constexpr bool ChangesDamage() const noexcept
		{
			return flatPhysical > 0.0f || increasedPhysicalPct > 0.0f || flatFire > 0.0f || flatFrost > 0.0f ||
			       flatShock > 0.0f;
		}
	};

	// Phase 3e: a weapon's damage with its local mods, PoE style. Flat added
	// damage joins the base before the % increases; % increased elemental
	// damage scales only that element's added damage.
	struct WeaponDamage
	{
		float physical{ 0.0f };
		float fire{ 0.0f };
		float frost{ 0.0f };
		float shock{ 0.0f };
	};

	[[nodiscard]] constexpr WeaponDamage ApplyWeaponModsToDamage(float a_basePhysical, const WeaponModTotals& a_mods) noexcept
	{
		WeaponDamage out{};
		out.physical = (a_basePhysical + a_mods.flatPhysical) * (1.0f + a_mods.increasedPhysicalPct / 100.0f);
		out.fire = a_mods.flatFire * (1.0f + a_mods.increasedFirePct / 100.0f);
		out.frost = a_mods.flatFrost * (1.0f + a_mods.increasedFrostPct / 100.0f);
		out.shock = a_mods.flatShock * (1.0f + a_mods.increasedShockPct / 100.0f);
		return out;
	}

	struct PlayerModTotals
	{
		float healthRegenPerSecond{ 0.0f };
		float sprintStaminaReductionPct{ 0.0f };
		float physicalTakenReductionPct{ 0.0f };
		float bashStaggerChancePct{ 0.0f };
		bool attackSpeed{ false };

		[[nodiscard]] constexpr bool WantsTick() const noexcept
		{
			return healthRegenPerSecond > 0.0f || sprintStaminaReductionPct > 0.0f;
		}
	};

	constexpr void AccumulateMod(const ModDefinition& a_mod, std::uint8_t a_tier, WeaponModTotals& a_weapon, PlayerModTotals& a_player) noexcept
	{
		const float value = ModValue(a_mod, a_tier);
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
		case ModEffect::kIncreasedFire:
			a_weapon.increasedFirePct += value;
			break;
		case ModEffect::kIncreasedFrost:
			a_weapon.increasedFrostPct += value;
			break;
		case ModEffect::kIncreasedShock:
			a_weapon.increasedShockPct += value;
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
		case ModEffect::kPhysicalTaken:
			a_player.physicalTakenReductionPct += value;
			break;
		case ModEffect::kBashStagger:
			a_player.bashStaggerChancePct += value;
			break;
		case ModEffect::kStat:
		case ModEffect::kShoutCooldown:
		default:
			break;  // always-on abilities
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
