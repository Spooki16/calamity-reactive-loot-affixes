// Compile-time checks for ModPolicy.h (itemization phase 3d).
#include "CalamityAffixes/ModPolicy.h"

#include <array>
#include <string_view>
#include <utility>

using namespace CalamityAffixes;

namespace
{
	constexpr bool Near(float a, float b) { return (a > b ? a - b : b - a) < 0.001f; }
}

// Pools: weapons except staves; body armour of any class.
static_assert(ModPoolFor(ClassifyItem({ .isWeapon = true, .weaponType = 1u })) == ModPool::kWeapon);
static_assert(ModPoolFor(ClassifyItem({ .isWeapon = true, .weaponType = 7u })) == ModPool::kWeapon);
static_assert(!ModPoolFor(ClassifyItem({ .isWeapon = true, .weaponType = 8u })), "staves have no pool yet");
static_assert(ModPoolFor(ClassifyItem({ .isArmor = true, .armorType = 1u, .bipedSlots = 1u << 2 })) == ModPool::kBodyHeavy);
static_assert(ModPoolFor(ClassifyItem({ .isArmor = true, .armorType = 0u, .bipedSlots = 1u << 2 })) == ModPool::kBodyLight);
static_assert(ModPoolFor(ClassifyItem({ .isArmor = true, .armorType = 1u, .bipedSlots = 1u << 7 })) == ModPool::kBoots);
static_assert(ModPoolFor(ClassifyItem({ .isArmor = true, .armorType = 1u, .bipedSlots = 1u << 1 })) == ModPool::kHelmet);
static_assert(ModPoolFor(ClassifyItem({ .isArmor = true, .armorType = 1u, .bipedSlots = 1u << 3 })) == ModPool::kGauntlets);
static_assert(ModPoolFor(ClassifyItem({ .isArmor = true, .armorType = 2u, .bipedSlots = 1u << 6 })) == ModPool::kRing);
static_assert(ModPoolFor(ClassifyItem({ .isArmor = true, .armorType = 2u, .bipedSlots = 1u << 5 })) == ModPool::kAmulet);

// Pools and class filters.
static_assert(ModFitsItem(*FindModDefinition(ModKey::k_boots_sneak), ModPool::kBoots, 2u), "light boots roll sneak");
static_assert(!ModFitsItem(*FindModDefinition(ModKey::k_boots_sneak), ModPool::kBoots, 1u), "heavy boots do not");
static_assert(ModFitsItem(*FindModDefinition(ModKey::k_body_fire_res), ModPool::kBodyRobes, 8u));
static_assert(!ModFitsItem(*FindModDefinition(ModKey::k_body_life), ModPool::kBodyRobes, 8u));
static_assert(ModFitsItem(*FindModDefinition(ModKey::k_piece_life), ModPool::kAmulet, 0u));
static_assert(!ModFitsItem(*FindModDefinition(ModKey::k_piece_life), ModPool::kWeapon, 0u));

// Values: T10 and T1 are the source's ends.
static_assert(Near(ModValue(*FindModDefinition(ModKey::k_body_life), 10u), 5.0f));
static_assert(Near(ModValue(*FindModDefinition(ModKey::k_body_life), 1u), 50.0f));
static_assert(Near(ModValue(*FindModDefinition(ModKey::k_body_life_regen), 10u), 0.5f));
static_assert(Near(ModValue(*FindModDefinition(ModKey::k_body_armour), 1u), 65.0f));
static_assert(Near(ModValue(*FindModDefinition(ModKey::k_weapon_stagger_chance), 1u), 30.0f));
static_assert(Near(ModValue(*FindModDefinition(ModKey::k_body_life), 0u), 0.0f));

// Level gating.
static_assert(ModBestTierForLevel(1u) == 8u);
static_assert(ModBestTierForLevel(30u) == 1u);
static_assert(ModBestTierForLevel(20u) == 3u);
// Targets: iron 8, steel 7, orcish 6, dwarven 5, elven 4, glass 3, ebony 2, daedric 1.
static_assert(ModTargetTier(kTiersIron) == 8u);
static_assert(ModTargetTier(kTiersSteel) == 7u);
static_assert(ModTargetTier(kTiersOrcish) == 6u);
static_assert(ModTargetTier(kTiersDwarven) == 5u);
static_assert(ModTargetTier(kTiersElven) == 4u);
static_assert(ModTargetTier(kTiersGlass) == 3u);
static_assert(ModTargetTier(kTiersEbony) == 2u);
static_assert(ModTargetTier(kTiersDaedric) == 1u);
// Ranges at a high level: up to four better than the target, and every worse tier.
static_assert(ModAllowedTiers(kTiersIron, 60u).best == 4u && ModAllowedTiers(kTiersIron, 60u).worst == 10u);
static_assert(ModAllowedTiers(kTiersDwarven, 60u).best == 1u && ModAllowedTiers(kTiersDwarven, 60u).worst == 10u);
static_assert(ModAllowedTiers(kTiersDaedric, 60u).best == 1u && ModAllowedTiers(kTiersDaedric, 60u).worst == 10u);
// Level cuts the best tiers; T10 is always left.
static_assert(ModAllowedTiers(kTiersIron, 1u).best == 8u && ModAllowedTiers(kTiersIron, 1u).worst == 10u);
static_assert(ModAllowedTiers(kTiersDaedric, 1u).best == 8u && ModAllowedTiers(kTiersDaedric, 1u).worst == 10u);
static_assert(ModAllowedTiers(kTiersSteel, 20u).best == 3u && ModAllowedTiers(kTiersSteel, 20u).worst == 10u);
static_assert(ModAllowedTiers(kTiersSteel, 10u).best == 6u && ModAllowedTiers(kTiersSteel, 10u).worst == 10u);
// Weights: the daedric curve by distance worse than the target, steep better side.
static_assert(ModTierWeight(ModAllowedTiers(kTiersDaedric, 60u), 1u) == 20u);
static_assert(ModTierWeight(ModAllowedTiers(kTiersDaedric, 60u), 6u) == 8u);
static_assert(ModTierWeight(ModAllowedTiers(kTiersDaedric, 60u), 10u) == 2u);
static_assert(ModTierWeight(ModAllowedTiers(kTiersIron, 60u), 8u) == 20u);
static_assert(ModTierWeight(ModAllowedTiers(kTiersIron, 60u), 7u) == 10u);
static_assert(ModTierWeight(ModAllowedTiers(kTiersIron, 60u), 4u) == 1u);
// The daedric curve sums to 100, so its weights are its percentages.
namespace
{
	constexpr std::uint32_t DaedricTotal()
	{
		const auto range = ModAllowedTiers(kTiersDaedric, 60u);
		std::uint32_t total = 0u;
		for (std::uint8_t tier = range.best; tier <= range.worst; ++tier) {
			total += ModTierWeight(range, tier);
		}
		return total;
	}
}
static_assert(DaedricTotal() == 100u);
namespace
{
	constexpr bool TiersStayInWindow()
	{
		ModRng rng{ 42u };
		const auto range = ModAllowedTiers(kTiersSteel, 60u);
		for (int i = 0; i < 300; ++i) {
			const auto tier = RollModTier(range, rng);
			if (tier < range.best || tier > range.worst) {
				return false;
			}
		}
		return true;
	}

	constexpr bool TargetIsTheMostCommon()
	{
		ModRng rng{ 7u };
		std::array<int, 11> counts{};
		const auto range = ModAllowedTiers(kTiersIron, 60u);
		for (int i = 0; i < 400; ++i) {
			counts[RollModTier(range, rng)] += 1;
		}
		// T8 (target) and T9 share the top weight; better tiers fall off fast.
		return counts[8] + counts[9] > counts[4] + counts[5] + counts[6] + counts[7] && counts[4] < counts[8] / 4;
	}

	constexpr bool RollsRespectRarity(ItemRarity a_rarity, std::uint32_t a_min, std::uint32_t a_max, std::uint32_t a_maxPerSide)
	{
		constexpr std::array<std::pair<ModPool, std::uint8_t>, 6> kItems{ {
			{ ModPool::kWeapon, 0u },
			{ ModPool::kBodyHeavy, 1u },
			{ ModPool::kBodyRobes, 8u },
			{ ModPool::kBoots, 2u },
			{ ModPool::kShield, 1u },
			{ ModPool::kAmulet, 0u },
		} };
		ModRng rng{ 1234u };
		for (int i = 0; i < 30; ++i) {
			const auto [pool, classBit] = kItems[static_cast<std::size_t>(i) % kItems.size()];
			const auto rolled = RollItemMods(pool, classBit, a_rarity, ModTierRange{ 1u, 10u, 5u }, rng);
			if (rolled.count < a_min || rolled.count > a_max) {
				return false;
			}
			std::uint32_t prefixes = 0;
			std::uint32_t suffixes = 0;
			for (std::uint8_t m = 0; m < rolled.count; ++m) {
				const auto* def = FindModDefinition(rolled.mods[m].key);
				if (!def || !ModFitsItem(*def, pool, classBit)) {
					return false;
				}
				(def->prefix ? prefixes : suffixes) += 1;
				for (std::uint8_t n = 0; n < m; ++n) {
					if (rolled.mods[n].key == rolled.mods[m].key) {
						return false;
					}
				}
			}
			if (prefixes > a_maxPerSide || suffixes > a_maxPerSide) {
				return false;
			}
		}
		return true;
	}
}
static_assert(TiersStayInWindow());
static_assert(TargetIsTheMostCommon());
static_assert(RollsRespectRarity(ItemRarity::kMagic, 1u, 2u, 1u));
static_assert(RollsRespectRarity(ItemRarity::kRare, 3u, 6u, 3u));
static_assert(RollsRespectRarity(ItemRarity::kNormal, 0u, 0u, 0u));

// Totals.
namespace
{
	constexpr WeaponModTotals WeaponTotals()
	{
		WeaponModTotals w{};
		PlayerModTotals p{};
		AccumulateMod(*FindModDefinition(ModKey::k_weapon_flat_fire), 1u, w, p);
		AccumulateMod(*FindModDefinition(ModKey::k_weapon_bleed_chance), 10u, w, p);
		AccumulateMod(*FindModDefinition(ModKey::k_body_life), 1u, w, p);  // ability: no total
		return w;
	}
	constexpr PlayerModTotals PlayerTotals()
	{
		WeaponModTotals w{};
		PlayerModTotals p{};
		AccumulateMod(*FindModDefinition(ModKey::k_body_life_regen), 1u, w, p);
		AccumulateMod(*FindModDefinition(ModKey::k_body_sprint_stamina), 10u, w, p);
		return p;
	}
}
static_assert(Near(WeaponTotals().flatFire, 24.0f) && Near(WeaponTotals().bleedChancePct, 5.0f));
static_assert(Near(PlayerTotals().healthRegenPerSecond, 5.0f) && PlayerTotals().WantsTick());
static_assert(Near(SprintStaminaRefund(10.0f, 30.0f), 3.0f));

// Weapon damage: flat before %, elements scale on their own.
static_assert(Near(ApplyWeaponModsToDamage(10.0f, WeaponModTotals{ .flatPhysical = 4.0f, .increasedPhysicalPct = 50.0f }).physical, 21.0f));
static_assert(Near(ApplyWeaponModsToDamage(10.0f, WeaponModTotals{ .flatFrost = 2.0f, .increasedFrostPct = 50.0f }).frost, 3.0f));
static_assert(Near(ApplyWeaponModsToDamage(10.0f, WeaponModTotals{ .flatFire = 4.0f }).fire, 4.0f));
static_assert(Near(ApplyWeaponModsToDamage(10.0f, WeaponModTotals{ .increasedFirePct = 50.0f }).fire, 0.0f));
static_assert(Near(ApplyWeaponModsToDamage(10.0f, WeaponModTotals{}).physical, 10.0f));
static_assert(Near(SprintStaminaRefund(-1.0f, 30.0f), 0.0f));

// Phase 5: quality weights the better tiers; crafted items get 20% more.
static_assert(ModQualityPct(0u, false) == 0u);
static_assert(ModQualityPct(20u, false) == 20u);
static_assert(ModQualityPct(0u, true) == 20u);
static_assert(ModQualityPct(20u, true) == kMaxModQualityPct);
static_assert(ModQualityPct(40u, true) == kMaxModQualityPct, "never above 40%");
namespace
{
	constexpr ModTierRange WithQuality(ModTierRange a_range, std::uint8_t a_quality)
	{
		a_range.qualityPct = a_quality;
		return a_range;
	}
}
// No quality: the curve unchanged. 40%: one tier better weighs 10 * 140 against
// the target's 20 * 100.
static_assert(ModTierRollWeight(ModAllowedTiers(kTiersIron, 60u), 7u) == 10u);
static_assert(ModTierRollWeight(WithQuality(ModAllowedTiers(kTiersIron, 60u), 40u), 7u) == 1400u);
static_assert(ModTierRollWeight(WithQuality(ModAllowedTiers(kTiersIron, 60u), 40u), 8u) == 2000u);
static_assert(ModTierRollWeight(WithQuality(ModAllowedTiers(kTiersIron, 60u), 40u), 10u) == 1600u);
namespace
{
	constexpr int BetterRolls(std::uint8_t a_quality)
	{
		ModRng rng{ 99u };
		const auto range = WithQuality(ModAllowedTiers(kTiersIron, 60u), a_quality);
		int better = 0;
		for (int i = 0; i < 400; ++i) {
			better += RollModTier(range, rng) < range.target ? 1 : 0;
		}
		return better;
	}
}
static_assert(BetterRolls(40u) > BetterRolls(0u), "quality makes better tiers more common");

// Phase 5: orbs.
namespace
{
	constexpr auto kSteelRange = ModAllowedTiers(kTiersSteel, 60u);

	constexpr bool SidesWithinCaps(const OrbItem& a_item)
	{
		const auto cap = MaxModsPerSide(a_item.rarity);
		return CountModSide(a_item.mods, true) <= cap && CountModSide(a_item.mods, false) <= cap;
	}

	constexpr bool NoDuplicates(const RolledMods& a_mods)
	{
		for (std::uint8_t i = 0; i < a_mods.count; ++i) {
			for (std::uint8_t j = i + 1u; j < a_mods.count; ++j) {
				if (a_mods.mods[i].key == a_mods.mods[j].key) {
					return false;
				}
			}
		}
		return true;
	}

	constexpr bool OrbLadder()
	{
		for (std::uint64_t seed = 1u; seed <= 20u; ++seed) {
			ModRng rng{ seed };
			OrbItem item{};
			// Only Transmutation works on Normal.
			if (ApplyModOrb(CurrencyOrb::kRegal, item, ModPool::kWeapon, 0u, kSteelRange, rng) != OrbOutcome::kWrongRarity ||
				ApplyModOrb(CurrencyOrb::kExalted, item, ModPool::kWeapon, 0u, kSteelRange, rng) != OrbOutcome::kWrongRarity ||
				ApplyModOrb(CurrencyOrb::kChaos, item, ModPool::kWeapon, 0u, kSteelRange, rng) != OrbOutcome::kWrongRarity ||
				ApplyModOrb(CurrencyOrb::kScouring, item, ModPool::kWeapon, 0u, kSteelRange, rng) != OrbOutcome::kNoMods) {
				return false;
			}
			if (ApplyModOrb(CurrencyOrb::kTransmutation, item, ModPool::kWeapon, 0u, kSteelRange, rng) != OrbOutcome::kApplied ||
				item.rarity != ItemRarity::kMagic || item.mods.count < 1u || item.mods.count > 2u || !SidesWithinCaps(item)) {
				return false;
			}
			const auto magicMods = item.mods;
			if (ApplyModOrb(CurrencyOrb::kRegal, item, ModPool::kWeapon, 0u, kSteelRange, rng) != OrbOutcome::kApplied ||
				item.rarity != ItemRarity::kRare || item.mods.count < 3u || !SidesWithinCaps(item) || !NoDuplicates(item.mods)) {
				return false;
			}
			// Regal keeps the Magic mods.
			for (std::uint8_t i = 0; i < magicMods.count; ++i) {
				if (!HasMod(item.mods, magicMods.mods[i].key)) {
					return false;
				}
			}
			// Exalt until full, then it refuses and leaves the item alone.
			while (item.mods.count < 6u) {
				const auto before = item.mods.count;
				if (ApplyModOrb(CurrencyOrb::kExalted, item, ModPool::kWeapon, 0u, kSteelRange, rng) != OrbOutcome::kApplied ||
					item.mods.count != before + 1u || !SidesWithinCaps(item) || !NoDuplicates(item.mods)) {
					return false;
				}
			}
			const auto full = item.mods;
			if (ApplyModOrb(CurrencyOrb::kExalted, item, ModPool::kWeapon, 0u, kSteelRange, rng) != OrbOutcome::kNoRoom ||
				item.mods.count != full.count) {
				return false;
			}
			// Chaos changes exactly one mod and keeps the count.
			if (ApplyModOrb(CurrencyOrb::kChaos, item, ModPool::kWeapon, 0u, kSteelRange, rng) != OrbOutcome::kApplied ||
				item.mods.count != full.count || !SidesWithinCaps(item) || !NoDuplicates(item.mods)) {
				return false;
			}
			std::uint32_t kept = 0u;
			for (std::uint8_t i = 0; i < full.count; ++i) {
				kept += HasMod(item.mods, full.mods[i].key) ? 1u : 0u;
			}
			if (kept != full.count - 1u) {
				return false;
			}
			// Scouring returns a Normal item without mods.
			if (ApplyModOrb(CurrencyOrb::kScouring, item, ModPool::kWeapon, 0u, kSteelRange, rng) != OrbOutcome::kApplied ||
				item.rarity != ItemRarity::kNormal || item.mods.count != 0u) {
				return false;
			}
			if (ApplyModOrb(CurrencyOrb::kIdentify, item, ModPool::kWeapon, 0u, kSteelRange, rng) != OrbOutcome::kNotModOrb) {
				return false;
			}
		}
		return true;
	}

	constexpr bool ChaosOnMagicStaysMagic()
	{
		for (std::uint64_t seed = 1u; seed <= 20u; ++seed) {
			ModRng rng{ seed };
			OrbItem item{};
			(void)ApplyModOrb(CurrencyOrb::kTransmutation, item, ModPool::kRing, 0u, kSteelRange, rng);
			const auto count = item.mods.count;
			if (ApplyModOrb(CurrencyOrb::kChaos, item, ModPool::kRing, 0u, kSteelRange, rng) != OrbOutcome::kApplied ||
				item.rarity != ItemRarity::kMagic || item.mods.count != count || !SidesWithinCaps(item)) {
				return false;
			}
		}
		return true;
	}
}
static_assert(OrbLadder());
static_assert(ChaosOnMagicStaysMagic());

// Phase 5: -1% fire, frost and shock resistance per level, no floor.
static_assert(Near(LevelResistancePenalty(1u), -1.0f));
static_assert(Near(LevelResistancePenalty(50u), -50.0f));
static_assert(Near(LevelResistancePenalty(120u), -120.0f));
