#include "CalamityAffixes/EventBridge.h"
#include "CalamityAffixes/ImplicitHitPolicy.h"
#include "CalamityAffixes/PluginEditorIds.h"
#include "CalamityAffixes/PointerSafety.h"

#include <chrono>
#include <cmath>
#include <vector>
#include <mutex>
#include <random>
#include <string>
#include <string_view>
#include <array>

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
		std::array<RE::SpellItem*, 3> elementalSpells{};
		{
			const std::scoped_lock lock(_stateMutex);
			if (!_configLoaded || !_runtimeSettings.enabled.load(std::memory_order_relaxed)) {
				return out;
			}
			const auto weaponId = a_hitData->weapon->GetFormID();
			for (const auto& worn : _wornWeaponImplicits) {
				if (worn.weaponFormID == weaponId && (worn.key != ImplicitKey::kNone || worn.mods.Any())) {
					slot = worn;
					break;
				}
			}
			if (slot.key == ImplicitKey::kNone && !slot.mods.Any()) {
				return out;
			}
			if (!_implicitBleedSpell) {
				_implicitBleedSpell = PluginEditorIds::Lookup<RE::SpellItem>(std::string(kImplicitOnHitSpell_BLEED));
			}
			bleedSpell = _implicitBleedSpell;
			if (slot.mods.flatFire > 0.0f || slot.mods.flatFrost > 0.0f || slot.mods.flatShock > 0.0f) {
				// Calamity's instant elemental hits, resisted by fire, frost and
				// shock resistance; the mod sets the magnitude.
				static constexpr std::array<std::string_view, 3> kElementalSpells{
					"CAFF_SPEL_FIRE_DAMAGE", "CAFF_SPEL_FROST_DAMAGE", "CAFF_SPEL_SHOCK_DAMAGE"
				};
				for (std::size_t i = 0; i < kElementalSpells.size(); ++i) {
					if (!_modElementalSpells[i]) {
						_modElementalSpells[i] = PluginEditorIds::Lookup<RE::SpellItem>(std::string(kElementalSpells[i]));
					}
				}
				elementalSpells = _modElementalSpells;
			}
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
		const auto& mods = slot.mods;
		if (!outcome.Any() && !mods.Any()) {
			return out;
		}

		// Phase 3d: the weapon's own mods stack on its implicit.
		out.damageMult = outcome.damageMult * (1.0f + mods.increasedPhysicalPct / 100.0f);
		out.damageAdd = outcome.damageAdd + mods.flatPhysical;

		const float bleedChance = outcome.bleedChancePct + mods.bleedChancePct;
		float bleedRoll = 100.0f;
		float staggerRoll = 100.0f;
		if (bleedChance > 0.0f || mods.staggerChancePct > 0.0f) {
			std::lock_guard<std::mutex> lock(_rngMutex);
			std::uniform_real_distribution<float> dist(0.0f, 100.0f);
			bleedRoll = dist(_rng);
			staggerRoll = dist(_rng);
		}

		if (bleedChance > 0.0f && bleedRoll < bleedChance && bleedSpell) {
			out.bleedSpellFormID = bleedSpell->GetFormID();
			out.bleedPerSecond = ImplicitBleedPerSecond(a_damage * out.damageMult + out.damageAdd);
		}
		out.stagger = outcome.stagger || (mods.staggerChancePct > 0.0f && staggerRoll < mods.staggerChancePct);

		const std::array<float, 3> elemental{ mods.flatFire, mods.flatFrost, mods.flatShock };
		for (std::size_t i = 0; i < elemental.size(); ++i) {
			if (elemental[i] > 0.0f && elementalSpells[i]) {
				out.elementalSpellFormIDs[i] = elementalSpells[i]->GetFormID();
				out.elementalMagnitudes[i] = elemental[i];
			}
		}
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
				"CalamityAffixes: implicit hit weapon={:08X} key={} value={} mult={:.2f} add={:.1f} bleed={:.1f}/s stagger={} refund={:.1f} fire={:.0f} frost={:.0f} shock={:.0f}",
				slot.weaponFormID,
				static_cast<int>(slot.key),
				slot.value,
				out.damageMult,
				out.damageAdd,
				out.bleedPerSecond,
				out.stagger,
				out.staminaRefund,
				out.elementalMagnitudes[0],
				out.elementalMagnitudes[1],
				out.elementalMagnitudes[2]);
		}
		return out;
	}

	void EventBridge::ReconcileDynamicModSpells()
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* magicTarget = player ? player->AsMagicTarget() : nullptr;
		auto* caster = player ? player->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant) : nullptr;
		if (!magicTarget || !caster) {
			return;
		}

		std::array<float, kModDefinitions.size()> desired{};
		std::array<RE::SpellItem*, kModDefinitions.size()> spells{};
		{
			const std::scoped_lock lock(_stateMutex);
			for (std::size_t i = 0; i < kModDefinitions.size(); ++i) {
				const auto& mod = kModDefinitions[i];
				if (mod.dynamicSpell.empty()) {
					continue;
				}
				if (!_modDynamicSpells[i]) {
					_modDynamicSpells[i] = PluginEditorIds::Lookup<RE::SpellItem>(std::string(mod.dynamicSpell));
				}
				spells[i] = _modDynamicSpells[i];
				desired[i] = _playerModTotals.dynamic[i] * mod.dynamicScale;
			}
		}

		auto* effects = magicTarget->GetActiveEffectList();
		for (std::size_t i = 0; i < kModDefinitions.size(); ++i) {
			auto* spell = spells[i];
			if (!spell) {
				continue;
			}
			float current = 0.0f;
			std::vector<RE::ActiveEffect*> ours;
			if (effects) {
				for (auto* activeEffect : *effects) {
					activeEffect = SanitizeObjectPointer(activeEffect);
					if (!activeEffect || activeEffect->spell != spell ||
						activeEffect->flags.any(RE::ActiveEffect::Flag::kDispelled)) {
						continue;
					}
					current += activeEffect->magnitude;
					ours.push_back(activeEffect);
				}
			}
			if (std::abs(current - desired[i]) < 0.0005f && ours.size() <= 1u) {
				continue;
			}
			for (auto* activeEffect : ours) {
				activeEffect->Dispel(true);
			}
			if (desired[i] > 0.0f) {
				caster->CastSpellImmediate(spell, true, player, 1.0f, false, desired[i], player);
			}
			SKSE::log::info(
				"CalamityAffixes: mod {} total {:.3f} -> {:.3f}.",
				kModDefinitions[i].id,
				current,
				desired[i]);
		}
	}

	void EventBridge::TickMods()
	{
		// Phase 3d: health regeneration and the sprinting stamina refund, on
		// the game thread every 250 ms (TrapSystem's tick).
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* owner = player ? player->AsActorValueOwner() : nullptr;
		if (!owner) {
			return;
		}
		const std::scoped_lock lock(_stateMutex);
		const auto now = std::chrono::steady_clock::now();
		auto* ui = RE::UI::GetSingleton();
		const bool paused = ui && ui->GameIsPaused();
		const float stamina = owner->GetActorValue(RE::ActorValue::kStamina);
		if (!_modTickPrimed || paused || player->IsDead()) {
			_modTickPrimed = !paused;
			_modTickLast = now;
			_modTickLastStamina = stamina;
			return;
		}
		float seconds = std::chrono::duration<float>(now - _modTickLast).count();
		_modTickLast = now;
		if (seconds > 0.5f) {
			seconds = 0.5f;  // a hitch or a long menu is not regeneration time
		}

		if (_playerModTotals.healthRegenPerSecond > 0.0f && seconds > 0.0f) {
			owner->RestoreActorValue(
				RE::ACTOR_VALUE_MODIFIER::kDamage,
				RE::ActorValue::kHealth,
				_playerModTotals.healthRegenPerSecond * seconds);
		}

		float refund = 0.0f;
		if (_playerModTotals.sprintStaminaReductionPct > 0.0f && player->AsActorState() &&
			player->AsActorState()->IsSprinting()) {
			refund = SprintStaminaRefund(_modTickLastStamina - stamina, _playerModTotals.sprintStaminaReductionPct);
			if (refund > 0.0f) {
				owner->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kStamina, refund);
			}
		}
		_modTickLastStamina = owner->GetActorValue(RE::ActorValue::kStamina);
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
