// Compile-time checks for ModPolicy.h (itemization phase 3d).
#include "CalamityAffixes/ModPolicy.h"

#include <array>
#include <string_view>

using namespace CalamityAffixes;

namespace
{
	constexpr bool Near(float a, float b) { return (a > b ? a - b : b - a) < 0.001f; }
}

// Pools: weapons except staves; body armour of any class.
static_assert(ModPoolFor(ClassifyItem({ .isWeapon = true, .weaponType = 1u })) == ModPool::kWeapon);
static_assert(ModPoolFor(ClassifyItem({ .isWeapon = true, .weaponType = 7u })) == ModPool::kWeapon);
static_assert(!ModPoolFor(ClassifyItem({ .isWeapon = true, .weaponType = 8u })), "staves have no pool yet");
static_assert(ModPoolFor(ClassifyItem({ .isArmor = true, .armorType = 1u, .bipedSlots = 1u << 2 })) == ModPool::kBodyArmour);
static_assert(!ModPoolFor(ClassifyItem({ .isArmor = true, .armorType = 1u, .bipedSlots = 1u << 7 })), "boots have no pool yet");

// Values: T10 and T1 are the source's ends.
static_assert(Near(ModValue(*FindModDefinition(ModKey::k_body_life), 10u), 5.0f));
static_assert(Near(ModValue(*FindModDefinition(ModKey::k_body_life), 1u), 50.0f));
static_assert(Near(ModValue(*FindModDefinition(ModKey::k_body_life_regen), 10u), 0.5f));
static_assert(Near(ModValue(*FindModDefinition(ModKey::k_body_armour), 1u), 65.0f));
static_assert(Near(ModValue(*FindModDefinition(ModKey::k_weapon_stagger_chance), 1u), 30.0f));
static_assert(Near(ModValue(*FindModDefinition(ModKey::k_body_life), 0u), 0.0f));

// Level gating.
static_assert(ModBestTierForLevel(1u) == 10u);
static_assert(ModBestTierForLevel(45u) == 1u);
static_assert(ModBestTierForLevel(20u) == 5u);
// Iron (8..10) at level 1 rolls only T10; daedric (1..4) at level 1 is floored to T4.
static_assert(ModAllowedTiers(kTiersIron, 1u).best == 10u && ModAllowedTiers(kTiersIron, 1u).worst == 10u);
static_assert(ModAllowedTiers(kTiersDaedric, 1u).best == 4u && ModAllowedTiers(kTiersDaedric, 1u).worst == 4u);
static_assert(ModAllowedTiers(kTiersDaedric, 60u).best == 1u && ModAllowedTiers(kTiersDaedric, 60u).worst == 4u);
static_assert(ModAllowedTiers(kTiersSteel, 20u).best == 6u && ModAllowedTiers(kTiersSteel, 20u).worst == 10u);

namespace
{
	constexpr bool TiersStayInWindow()
	{
		ModRng rng{ 42u };
		for (int i = 0; i < 300; ++i) {
			const auto tier = RollModTier(TierWindow{ 3u, 7u }, rng);
			if (tier < 3u || tier > 7u) {
				return false;
			}
		}
		return true;
	}

	constexpr bool WorseTiersAreCommoner()
	{
		ModRng rng{ 7u };
		int best = 0;
		int worst = 0;
		for (int i = 0; i < 400; ++i) {
			const auto tier = RollModTier(TierWindow{ 1u, 4u }, rng);
			best += tier == 1u;
			worst += tier == 4u;
		}
		return worst > best * 2;
	}

	constexpr bool RollsRespectRarity(ItemRarity a_rarity, std::uint32_t a_min, std::uint32_t a_max, std::uint32_t a_maxPerSide)
	{
		ModRng rng{ 1234u };
		for (int i = 0; i < 40; ++i) {
			const auto rolled = RollItemMods(i % 2 ? ModPool::kWeapon : ModPool::kBodyArmour, a_rarity, TierWindow{ 1u, 10u }, rng);
			if (rolled.count < a_min || rolled.count > a_max) {
				return false;
			}
			std::uint32_t prefixes = 0;
			std::uint32_t suffixes = 0;
			for (std::uint8_t m = 0; m < rolled.count; ++m) {
				const auto* def = FindModDefinition(rolled.mods[m].key);
				if (!def || def->pool != (i % 2 ? ModPool::kWeapon : ModPool::kBodyArmour)) {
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
static_assert(WorseTiersAreCommoner());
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

// Stat mods sum into their mod's dynamic total.
namespace
{
	constexpr float LifeTotal()
	{
		WeaponModTotals w{};
		PlayerModTotals p{};
		AccumulateMod(*FindModDefinition(ModKey::k_body_life), 1u, w, p);
		AccumulateMod(*FindModDefinition(ModKey::k_body_life), 10u, w, p);
		for (std::size_t i = 0; i < kModDefinitions.size(); ++i) {
			if (kModDefinitions[i].key == ModKey::k_body_life) {
				return p.dynamic[i];
			}
		}
		return -1.0f;
	}
}
static_assert(Near(LifeTotal(), 55.0f));
static_assert(!FindModDefinition(ModKey::k_body_life)->dynamicSpell.empty());
static_assert(FindModDefinition(ModKey::k_body_shout_cooldown)->dynamicSpell.empty());
static_assert(Near(FindModDefinition(ModKey::k_weapon_attack_speed)->dynamicScale, 0.01f));
static_assert(Near(SprintStaminaRefund(10.0f, 30.0f), 3.0f));
static_assert(Near(SprintStaminaRefund(-1.0f, 30.0f), 0.0f));
