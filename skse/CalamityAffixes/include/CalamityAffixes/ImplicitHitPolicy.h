#pragma once

// Itemization phase 3c: what a weapon's on-hit implicit does to one hit.
// Pure and constexpr so the rules are tested without the game; the runtime
// (EventBridge.ImplicitHit.cpp) supplies the inputs and applies the outcome.

#include "CalamityAffixes/ImplicitTable.generated.h"

#include <cstdint>

namespace CalamityAffixes
{
	// Bleed deals this share of the triggering hit's damage, spread over the
	// bleed spell's duration (tools/implicits.source.json onHitRecords BLEED).
	inline constexpr float kImplicitBleedShareOfHit = 1.00f;
	inline constexpr float kImplicitBleedDurationSeconds = 5.0f;

	// A sweep can land one power attack on several targets: refund once.
	inline constexpr float kImplicitStaminaRefundWindowSeconds = 0.6f;

	struct ImplicitHitInput
	{
		ImplicitKey key{ ImplicitKey::kNone };
		std::int32_t value{ 0 };
		bool powerAttack{ false };
		bool targetBlocking{ false };  // the hit was blocked, or the target is blocking
		float damage{ 0.0f };             // health damage about to be dealt
		float totalDamage{ 0.0f };        // HitData::totalDamage (same scale as resisted)
		float resistedPhysical{ 0.0f };   // HitData::resistedPhysicalDamage
	};

	struct ImplicitHitOutcome
	{
		float damageMult{ 1.0f };
		float damageAdd{ 0.0f };
		float bleedChancePct{ 0.0f };
		bool stagger{ false };
		float staminaRefundPct{ 0.0f };

		[[nodiscard]] constexpr bool Any() const noexcept
		{
			return damageMult != 1.0f || damageAdd > 0.0f || bleedChancePct > 0.0f ||
			       stagger || staminaRefundPct > 0.0f;
		}
	};

	[[nodiscard]] constexpr ImplicitHitOutcome EvaluateImplicitHit(const ImplicitHitInput& a_in) noexcept
	{
		ImplicitHitOutcome out{};
		if (a_in.value <= 0) {
			return out;
		}
		const float pct = static_cast<float>(a_in.value);
		switch (a_in.key) {
		case ImplicitKey::k_sword_power_damage:
			if (a_in.powerAttack) {
				out.damageMult = 1.0f + pct / 100.0f;
			}
			break;
		case ImplicitKey::k_mace_armor_pen:
		case ImplicitKey::k_crossbow_armor_pen:
			// Ignoring X% of the armour gives back about X% of what the armour
			// stopped. resistedPhysical is on HitData's scale; rescale it to the
			// damage this hook sees (difficulty and other multipliers apply).
			if (a_in.resistedPhysical > 0.0f && a_in.damage > 0.0f) {
				const float scale = a_in.totalDamage > 0.0f ? a_in.damage / a_in.totalDamage : 1.0f;
				out.damageAdd = a_in.resistedPhysical * scale * pct / 100.0f;
			}
			break;
		case ImplicitKey::k_war_axe_bleed:
		case ImplicitKey::k_battleaxe_bleed:
			out.bleedChancePct = pct;
			break;
		case ImplicitKey::k_greatsword_power_stamina:
			if (a_in.powerAttack) {
				out.staminaRefundPct = pct;
			}
			break;
		case ImplicitKey::k_warhammer_stagger:
			// Any attack, power or not, staggers a blocking target; nothing else.
			out.stagger = a_in.targetBlocking;
			break;
		default:
			break;
		}
		return out;
	}

	// Bleed magnitude per second for a hit of a_damage.
	[[nodiscard]] constexpr float ImplicitBleedPerSecond(float a_damage) noexcept
	{
		return a_damage > 0.0f ? a_damage * kImplicitBleedShareOfHit / kImplicitBleedDurationSeconds : 0.0f;
	}

	// Vanilla power attack cost: (weight * fStaminaAttackWeaponMult +
	// fStaminaAttackWeaponBase) * fPowerAttackStaminaPenalty (UESP Stamina).
	[[nodiscard]] constexpr float ImplicitPowerAttackStaminaCost(
		float a_weight,
		float a_weaponMult,
		float a_weaponBase,
		float a_powerPenalty) noexcept
	{
		const float cost = (a_weight * a_weaponMult + a_weaponBase) * a_powerPenalty;
		return cost > 0.0f ? cost : 0.0f;
	}
}
