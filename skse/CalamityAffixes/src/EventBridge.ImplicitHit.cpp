#include "CalamityAffixes/EventBridge.h"
#include "CalamityAffixes/ImplicitHitPolicy.h"
#include "CalamityAffixes/PluginEditorIds.h"

#include <chrono>
#include <mutex>
#include <random>
#include <string>

// Itemization phase 3c: on-hit weapon implicits (sword, war axe, mace,
// greatsword, battleaxe, warhammer, crossbow). The rules are in
// ImplicitHitPolicy.h; this file feeds them the hit and applies the result.

namespace CalamityAffixes
{
	namespace
	{
		[[nodiscard]] float GameSettingFloat(const char* a_name, float a_fallback)
		{
			if (auto* settings = RE::GameSettingCollection::GetSingleton()) {
				if (auto* setting = settings->GetSetting(a_name)) {
					return setting->GetFloat();
				}
			}
			return a_fallback;
		}
	}

	EventBridge::ImplicitHitEffects EventBridge::EvaluateImplicitHit(
		RE::Actor* a_attacker,
		RE::Actor* a_target,
		const RE::HitData* a_hitData,
		float a_damage)
	{
		ImplicitHitEffects out{};
		if (!a_attacker || !a_attacker->IsPlayerRef() || !a_hitData || !a_hitData->weapon) {
			return out;
		}
		// A bash hits with the weapon but is not a swing.
		if (a_hitData->flags.any(RE::HitData::Flag::kBash)) {
			return out;
		}

		WornWeaponImplicit slot{};
		RE::SpellItem* bleedSpell = nullptr;
		{
			const std::scoped_lock lock(_stateMutex);
			if (!_configLoaded || !_runtimeSettings.enabled.load(std::memory_order_relaxed)) {
				return out;
			}
			const auto weaponId = a_hitData->weapon->GetFormID();
			for (const auto& worn : _wornWeaponImplicits) {
				if (worn.weaponFormID == weaponId && worn.key != ImplicitKey::kNone) {
					slot = worn;
					break;
				}
			}
			if (slot.key == ImplicitKey::kNone) {
				return out;
			}
			if (!_implicitBleedSpell) {
				_implicitBleedSpell = PluginEditorIds::Lookup<RE::SpellItem>(std::string(kImplicitOnHitSpell_BLEED));
			}
			bleedSpell = _implicitBleedSpell;
		}

		const auto outcome = ::CalamityAffixes::EvaluateImplicitHit(ImplicitHitInput{
			.key = slot.key,
			.value = slot.value,
			.powerAttack = a_hitData->flags.any(RE::HitData::Flag::kPowerAttack),
			.targetBlocking = a_hitData->flags.any(RE::HitData::Flag::kBlocked, RE::HitData::Flag::kBlockWithWeapon) ||
			                  (a_target && a_target->IsBlocking()),
			.damage = a_damage,
			.totalDamage = a_hitData->totalDamage,
			.resistedPhysical = a_hitData->resistedPhysicalDamage,
		});
		if (!outcome.Any()) {
			return out;
		}

		out.damageMult = outcome.damageMult;
		out.damageAdd = outcome.damageAdd;

		float bleedRoll = 100.0f;
		if (outcome.bleedChancePct > 0.0f) {
			std::lock_guard<std::mutex> lock(_rngMutex);
			std::uniform_real_distribution<float> dist(0.0f, 100.0f);
			bleedRoll = dist(_rng);
		}

		if (outcome.bleedChancePct > 0.0f && bleedRoll < outcome.bleedChancePct && bleedSpell) {
			out.bleedSpellFormID = bleedSpell->GetFormID();
			out.bleedPerSecond = ImplicitBleedPerSecond(a_damage * out.damageMult + out.damageAdd);
		}
		out.stagger = outcome.stagger;
		if (outcome.staminaRefundPct > 0.0f) {
			const auto now = std::chrono::steady_clock::now();
			const std::scoped_lock lock(_stateMutex);
			const auto window = std::chrono::duration<float>(kImplicitStaminaRefundWindowSeconds);
			if (now - _lastImplicitStaminaRefund >= window) {
				_lastImplicitStaminaRefund = now;
				const float cost = ImplicitPowerAttackStaminaCost(
					a_hitData->weapon->GetWeight(),
					GameSettingFloat("fStaminaAttackWeaponMult", 1.0f),
					GameSettingFloat("fStaminaAttackWeaponBase", 20.0f),
					GameSettingFloat("fPowerAttackStaminaPenalty", 2.0f));
				out.staminaRefund = cost * outcome.staminaRefundPct / 100.0f;
			}
		}

		if (_loot.debugLog) {
			SKSE::log::debug(
				"CalamityAffixes: implicit hit weapon={:08X} key={} value={} mult={:.2f} add={:.1f} bleed={:.1f}/s stagger={} refund={:.1f}",
				slot.weaponFormID,
				static_cast<int>(slot.key),
				slot.value,
				out.damageMult,
				out.damageAdd,
				out.bleedPerSecond,
				out.stagger,
				out.staminaRefund);
		}
		return out;
	}

	void EventBridge::ApplyImplicitHitSideEffects(
		RE::Actor* a_attacker,
		RE::Actor* a_target,
		bool a_stagger,
		float a_staminaRefund)
	{
		if (a_stagger && a_target && !a_target->IsDead()) {
			// The usual SKSE stagger: a medium stagger from the front.
			a_target->SetGraphVariableFloat("staggerDirection", 0.0f);
			a_target->SetGraphVariableFloat("staggerMagnitude", 0.6f);
			const bool accepted = a_target->NotifyAnimationGraph("staggerStart");
			SKSE::log::info(
				"CalamityAffixes: implicit stagger on {:08X} (graph accepted={}).",
				a_target->GetFormID(),
				accepted);
		}
		if (a_staminaRefund > 0.0f && a_attacker) {
			if (auto* owner = a_attacker->AsActorValueOwner()) {
				const float before = owner->GetActorValue(RE::ActorValue::kStamina);
				owner->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kStamina, a_staminaRefund);
				const float after = owner->GetActorValue(RE::ActorValue::kStamina);
				SKSE::log::info(
					"CalamityAffixes: implicit stamina refund {:.1f} (stamina {:.1f} -> {:.1f}).",
					a_staminaRefund,
					before,
					after);
			}
		}
	}
}
