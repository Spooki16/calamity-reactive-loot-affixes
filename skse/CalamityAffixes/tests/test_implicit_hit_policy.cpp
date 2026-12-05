// Compile-time checks for ImplicitHitPolicy.h (itemization phase 3c).
#include "CalamityAffixes/ImplicitHitPolicy.h"

using namespace CalamityAffixes;

namespace
{
	constexpr bool Near(float a, float b) { return (a > b ? a - b : b - a) < 0.001f; }

	constexpr ImplicitHitOutcome Eval(ImplicitKey k, std::int32_t v, bool power, float dmg = 100.0f, float total = 100.0f, float resisted = 0.0f, bool blocking = false)
	{
		return EvaluateImplicitHit({ .key = k, .value = v, .powerAttack = power, .targetBlocking = blocking, .damage = dmg, .totalDamage = total, .resistedPhysical = resisted });
	}
}

// Sword: power attacks only.
static_assert(Near(Eval(ImplicitKey::k_sword_power_damage, 20, true).damageMult, 1.2f));
static_assert(Near(Eval(ImplicitKey::k_sword_power_damage, 20, false).damageMult, 1.0f));
static_assert(!Eval(ImplicitKey::k_sword_power_damage, 20, false).Any());

// Armour ignore: share of what the armour stopped, rescaled to hook damage.
static_assert(Near(Eval(ImplicitKey::k_mace_armor_pen, 25, false, 100.0f, 100.0f, 40.0f).damageAdd, 10.0f));
static_assert(Near(Eval(ImplicitKey::k_crossbow_armor_pen, 25, false, 50.0f, 100.0f, 40.0f).damageAdd, 5.0f));
static_assert(Near(Eval(ImplicitKey::k_mace_armor_pen, 25, false, 100.0f, 100.0f, 0.0f).damageAdd, 0.0f));

// Bleed: any hit.
static_assert(Near(Eval(ImplicitKey::k_war_axe_bleed, 7, false).bleedChancePct, 7.0f));
static_assert(Near(Eval(ImplicitKey::k_battleaxe_bleed, 12, true).bleedChancePct, 12.0f));
static_assert(Near(ImplicitBleedPerSecond(100.0f), 20.0f));
static_assert(Near(ImplicitBleedPerSecond(-5.0f), 0.0f));

// Greatsword and warhammer: power attacks only.
static_assert(Near(Eval(ImplicitKey::k_greatsword_power_stamina, 15, true).staminaRefundPct, 15.0f));
static_assert(Near(Eval(ImplicitKey::k_greatsword_power_stamina, 15, false).staminaRefundPct, 0.0f));
// Warhammer: always staggers a blocking target, power attack or not; never anyone else.
static_assert(Eval(ImplicitKey::k_warhammer_stagger, 1, false, 100.0f, 100.0f, 0.0f, true).stagger);
static_assert(Eval(ImplicitKey::k_warhammer_stagger, 1, true, 100.0f, 100.0f, 0.0f, true).stagger);
static_assert(!Eval(ImplicitKey::k_warhammer_stagger, 1, true).stagger);

// Passive implicits do nothing on hit; nor does a zero value.
static_assert(!Eval(ImplicitKey::k_dagger_crit, 10, true).Any());
static_assert(!Eval(ImplicitKey::k_sword_power_damage, 0, true).Any());

// Vanilla cost: Steel Greatsword (weight 17) -> (17 + 20) * 2 = 74.
static_assert(Near(ImplicitPowerAttackStaminaCost(17.0f, 1.0f, 20.0f, 2.0f), 74.0f));
