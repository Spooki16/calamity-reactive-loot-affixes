#include "CalamityAffixes/ImplicitPolicy.h"

#include <array>
#include <string_view>

using namespace CalamityAffixes;

namespace
{
	constexpr std::int32_t ValueFor(ImplicitKey a_key, std::uint8_t a_rung, std::uint8_t a_quality)
	{
		const auto* definition = FindImplicitDefinition(a_key);
		return ImplicitApplyQuality(ImplicitRungValue(definition->low, definition->high, a_rung), a_quality);
	}
}

// --- Same numbers as tools/gen_implicits.py (computed there and pasted here) ---

static_assert(ValueFor(ImplicitKey::k_heavy_body, 3u, 0u) == 31);
static_assert(ValueFor(ImplicitKey::k_heavy_body, 7u, 20u) == 72);
static_assert(ValueFor(ImplicitKey::k_dagger_crit, 0u, 0u) == 5);
static_assert(ValueFor(ImplicitKey::k_dagger_crit, 5u, 12u) == 13);
static_assert(ValueFor(ImplicitKey::k_boots, 7u, 20u) == 7);
static_assert(ValueFor(ImplicitKey::k_helmet, 4u, 8u) == 8);
static_assert(ValueFor(ImplicitKey::k_amulet_magicka, 6u, 16u) == 42);

// Ends of the range are the source's low and high.
static_assert([] {
	for (const auto& definition : kImplicitDefinitions) {
		if (ImplicitRungValue(definition.low, definition.high, 0u) != definition.low ||
			ImplicitRungValue(definition.low, definition.high, kImplicitMaterialRungs - 1u) != definition.high) {
			return false;
		}
	}
	return true;
}());

// --- Rungs ---

static_assert(ImplicitRungForTiers(kTiersIron) == 0u);
static_assert(ImplicitRungForTiers(kTiersDwarven) == 3u);
static_assert(ImplicitRungForTiers(kTiersDaedric) == 7u);
static_assert(ImplicitRungForTiers(TierWindow{ 2u, 3u }) == 6u, "Off-ladder windows place by their best tier");

// --- Quality from tempering ---

static_assert(ImplicitQualityFromHealth(1.0f) == 0u);
static_assert(ImplicitQualityFromHealth(1.1f) == 4u, "Fine");
static_assert(ImplicitQualityFromHealth(1.3f) == 12u, "Exquisite");
static_assert(ImplicitQualityFromHealth(1.6f) == 20u, "Legendary");
static_assert(ImplicitQualityFromHealth(9.0f) == 20u);
static_assert(ImplicitQualityFromHealth(0.0f) == 0u);

// --- Which implicit ---

namespace
{
	inline constexpr std::array<std::string_view, 1> kDaedricWeapon{ "WeapMaterialDaedric" };
	inline constexpr std::array<std::string_view, 1> kGlassArmor{ "ArmorMaterialGlass" };
}

static_assert([] {
	const auto c = ClassifyItem({ .isWeapon = true, .weaponType = 2u, .keywords = kDaedricWeapon });
	const auto r = ResolveImplicit(c, 0x139B6u, 1.6f);
	return r && r->definition->key == ImplicitKey::k_dagger_crit && r->value == 18 && r->qualityPct == 20u;
}(),
	"Legendary daedric dagger: 15% * 1.2 = 18% crit");

static_assert(ImplicitKeyFor(ClassifyItem({ .isWeapon = true, .weaponType = 1u }), 1u) == ImplicitKey::k_sword_power_damage);
static_assert(ImplicitKeyFor(ClassifyItem({ .isWeapon = true, .weaponType = 3u }), 1u) == ImplicitKey::k_war_axe_bleed);
static_assert(ImplicitKeyFor(ClassifyItem({ .isWeapon = true, .weaponType = 4u }), 1u) == ImplicitKey::k_mace_armor_pen);
static_assert(ImplicitKeyFor(ClassifyItem({ .isWeapon = true, .weaponType = 5u }), 1u) == ImplicitKey::k_greatsword_power_stamina);
static_assert(ImplicitKeyFor(ClassifyItem({ .isWeapon = true, .weaponType = 6u }), 1u) == ImplicitKey::k_battleaxe_bleed);
namespace
{
	inline constexpr std::array<std::string_view, 1> kWarhammerKeyword{ "WeapTypeWarhammer" };
}
static_assert(ImplicitKeyFor(ClassifyItem({ .isWeapon = true, .weaponType = 6u, .keywords = kWarhammerKeyword }), 1u) == ImplicitKey::k_warhammer_stagger);
static_assert(FindImplicitDefinition(ImplicitKey::k_sword_power_damage)->onHit);
static_assert(!FindImplicitDefinition(ImplicitKey::k_dagger_crit)->onHit);
static_assert(ImplicitKeyFor(ClassifyItem({ .isWeapon = true, .weaponType = 8u }), 1u) == ImplicitKey::k_staff_spell_cost);
static_assert(ImplicitKeyFor(ClassifyItem({ .isWeapon = true, .weaponType = 7u }), 1u) == ImplicitKey::k_bow_draw_speed);
static_assert(ImplicitKeyFor(ClassifyItem({ .isWeapon = true, .weaponType = 9u }), 1u) == ImplicitKey::k_crossbow_armor_pen);
static_assert(ValueFor(ImplicitKey::k_bow_draw_speed, 7u, 20u) == 18);
static_assert(ValueFor(ImplicitKey::k_circlet_spell_cost, 0u, 0u) == 3);

static_assert([] {
	const auto c = ClassifyItem({ .isArmor = true, .armorType = kArmorTypeLight, .bipedSlots = kBipedHead, .keywords = kGlassArmor });
	const auto r = ResolveImplicit(c, 1u, 1.0f);
	return r && r->definition->key == ImplicitKey::k_helmet && r->value == ValueFor(ImplicitKey::k_helmet, 5u, 0u);
}());

static_assert(ImplicitKeyFor(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedBody, .name = "Monk Robes" }), 1u) == ImplicitKey::k_robes_body);
static_assert(ImplicitKeyFor(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedBody, .name = "Fine Clothes" }), 1u) == ImplicitKey::k_clothes_body);
static_assert(ImplicitKeyFor(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeHeavy, .bipedSlots = kBipedBody }), 1u) == ImplicitKey::k_heavy_body);
static_assert(ImplicitKeyFor(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeLight, .bipedSlots = kBipedBody }), 1u) == ImplicitKey::k_light_body);
static_assert(ImplicitKeyFor(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeHeavy, .bipedSlots = kBipedShield }), 1u) == ImplicitKey::k_shield);

// Rings and amulets: one of three, stable per base.
static_assert(ImplicitKeyFor(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedRing }), 3u) == ImplicitKey::k_ring_fire);
static_assert(ImplicitKeyFor(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedRing }), 4u) == ImplicitKey::k_ring_frost);
static_assert(ImplicitKeyFor(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedAmulet }), 5u) == ImplicitKey::k_amulet_magicka);
static_assert(ImplicitKeyFor(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedCirclet }), 5u) == ImplicitKey::k_circlet_spell_cost);
