#include "CalamityAffixes/EventBridge.h"
#include "CalamityAffixes/ModPolicy.h"
#include "CalamityAffixes/AffixToken.h"
#include "CalamityAffixes/ItemClassificationRuntime.h"
#include "CalamityAffixes/Hooks.h"
#include "CalamityAffixes/ProcChancePolicy.h"
#include "CalamityAffixes/SuffixFamilySelection.h"

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>


namespace CalamityAffixes
{
	void EventBridge::DeactivateRuntimeState()
	{
		ResetActiveCountsStateForRebuild();

		if (auto* player = RE::PlayerCharacter::GetSingleton()) {
			for (const auto& affix : _affixRuntimeState.affixes) {
				if (affix.passiveSpell) {
					_instanceTrackingState.appliedPassiveSpells.insert(affix.passiveSpell);
				}
			}
			ApplyDesiredPassiveSpells(player, {});
		} else {
			_instanceTrackingState.appliedPassiveSpells.clear();
		}

		ClearTrapRuntimeState();
		_combatState.ResetTransientState();
		// Keep the summon registry: a Calamity summon alive when the MCM turns
		// the mod off stays protected, and so does one a loaded save restores.
		Hooks::ClearRuntimeState(/*a_keepSummonRegistry=*/true);
		_bowDrawSpeed.wanted.store(false, std::memory_order_relaxed);
		RemoveBowDrawSpeed();
		// Phase 3d: take the stat mod spells off and stop the mod tick.
		{
			const std::scoped_lock lock(_stateMutex);
			_playerModTotals = {};
			_wornWeaponImplicits = {};
			_modTickWanted.store(false, std::memory_order_relaxed);
		}
		ReconcileDynamicModSpells();
		_equipResync.nextAtMs = 0u;
		for (auto& affix : _affixRuntimeState.affixes) {
			affix.nextAllowed = {};
		}
	}

	void EventBridge::ResetActiveCountsStateForRebuild()
	{
		_affixRuntimeState.activeCounts.assign(_affixRuntimeState.affixes.size(), 0);
		_lootState.activeProcSlotPenalties.assign(_affixRuntimeState.affixes.size(), {});
		_affixRuntimeState.activeCritDamageBonusPct = 0.0f;
		_affixRuntimeState.RebuildActiveTriggerIndexCaches();
		_lowHealthAffixesActiveHint.store(
			!_affixRuntimeState.activeLowHealthTriggerAffixIndices.empty(),
			std::memory_order_relaxed);
		_instanceTrackingState.equippedInstanceKeysByToken.clear();
		_instanceTrackingState.equippedTokenCacheReady = false;
		_instanceTrackingState.equippedInstanceKeysByToken.reserve(_affixRuntimeState.affixRegistry.affixIndexByToken.size());
	}

	void EventBridge::RefreshInventoryInstanceActiveState(
		RE::InventoryEntryData* a_entry,
		RE::ExtraDataList* a_xList,
		std::unordered_set<RE::SpellItem*>& a_desiredPassives)
	{
		if (!a_entry || !a_xList) {
			return;
		}

		auto* uid = a_xList->GetByType<RE::ExtraUniqueID>();
		if (!uid) {
			return;
		}

		const auto key = MakeInstanceKey(uid->baseID, uid->uniqueID);
		const auto it = _instanceTrackingState.instanceAffixes.find(key);
		if (it == _instanceTrackingState.instanceAffixes.end()) {
			return;
		}

		// Lazy cleanup: strip stale mappings for non-eligible items from older versions/saves.
		if (!IsLootObjectEligibleForAffixes(a_entry->object)) {
			if (_loot.cleanupInvalidLegacyAffixes) {
				CleanupInvalidLootInstance(a_entry, a_xList, key, "RebuildActiveCounts.ineligible");
			}
			return;
		}

		const auto& slots = it->second;
		for (std::uint8_t slot = 0; slot < slots.count; ++slot) {
			if (slots.tokens[slot] != 0u) {
				EnsureInstanceRuntimeState(key, slots.tokens[slot]);
			}
		}

		// Use primary affix for display name.
		if (slots.count > 0) {
			if (const auto idxIt = _affixRuntimeState.affixRegistry.affixIndexByToken.find(slots.tokens[0]); idxIt != _affixRuntimeState.affixRegistry.affixIndexByToken.end() && idxIt->second < _affixRuntimeState.affixes.size()) {
				EnsureMultiAffixDisplayName(a_entry, a_xList, slots);
			}
		}

		const bool worn = a_xList->HasType<RE::ExtraWorn>() || a_xList->HasType<RE::ExtraWornLeft>();
		if (!worn) {
			return;
		}

		AccumulateEquippedAffixState(key, slots, a_desiredPassives);
	}

	void EventBridge::AccumulateWornImplicit(
		RE::InventoryEntryData* a_entry,
		RE::ExtraDataList* a_xList,
		std::unordered_set<RE::SpellItem*>& a_desiredPassives)
	{
		// Itemization phase 3a: every worn weapon, armour piece and piece of
		// jewellery grants its implicit, whether or not it has affixes. The value
		// picks one of the generated internal_implicit_* entries; its always-on
		// spell joins the desired set, and ApplyDesiredPassiveSpells adds and
		// removes it with the other passives.
		if (!a_entry || !a_xList || !a_entry->object) {
			return;
		}
		if (!a_xList->HasType<RE::ExtraWorn>() && !a_xList->HasType<RE::ExtraWornLeft>()) {
			return;
		}
		const auto implicit = ResolveItemImplicit(a_entry->object, a_xList);
		if (!implicit) {
			return;
		}
		if (implicit->definition->onHit) {
			// Phase 3c: on-hit implicits have no spell; the damage hook looks
			// them up by the weapon that hit.
			if (a_entry->object->As<RE::TESObjectWEAP>()) {
				const std::size_t hand = a_xList->HasType<RE::ExtraWornLeft>() ? 1u : 0u;
				const std::scoped_lock lock(_stateMutex);
				_wornWeaponImplicits[hand] = WornWeaponImplicit{
					.weaponFormID = a_entry->object->GetFormID(),
					.key = implicit->definition->key,
					.value = implicit->value,
				};
			}
			return;
		}
		const auto id = ImplicitAffixId(*implicit);
		const auto it = _affixRuntimeState.affixRegistry.affixIndexById.find(id);
		if (it == _affixRuntimeState.affixRegistry.affixIndexById.end() || it->second >= _affixRuntimeState.affixes.size()) {
			SKSE::log::warn("CalamityAffixes: implicit '{}' has no generated entry; skipped.", id);
			return;
		}
		if (auto* spell = _affixRuntimeState.affixes[it->second].passiveSpell) {
			a_desiredPassives.insert(spell);
		}
	}

	namespace
	{
		struct ModTokenEntry
		{
			const ModDefinition* mod{ nullptr };
			std::uint8_t tier{ 0u };
		};

		// Token of every mod tier's entry -> the mod and tier (built once).
		[[nodiscard]] const std::unordered_map<std::uint64_t, ModTokenEntry>& ModTokenTable()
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
	}

	void EventBridge::AccumulateWornMods(
		RE::InventoryEntryData* a_entry,
		RE::ExtraDataList* a_xList)
	{
		if (!a_entry || !a_xList || !a_entry->object) {
			return;
		}
		if (!a_xList->HasType<RE::ExtraWorn>() && !a_xList->HasType<RE::ExtraWornLeft>()) {
			return;
		}
		const auto* uid = a_xList->GetByType<RE::ExtraUniqueID>();
		if (!uid) {
			return;
		}
		const std::scoped_lock lock(_stateMutex);
		const auto slotsIt = _instanceTrackingState.instanceAffixes.find(MakeInstanceKey(uid->baseID, uid->uniqueID));
		if (slotsIt == _instanceTrackingState.instanceAffixes.end()) {
			return;
		}
		const auto& table = ModTokenTable();
		WeaponModTotals weapon{};
		for (const auto token : slotsIt->second) {
			const auto it = table.find(token);
			if (it != table.end()) {
				AccumulateMod(*it->second.mod, it->second.tier, weapon, _playerModTotals);
			}
		}
		if (weapon.Any() && a_entry->object->As<RE::TESObjectWEAP>()) {
			const std::size_t hand = a_xList->HasType<RE::ExtraWornLeft>() ? 1u : 0u;
			auto& slot = _wornWeaponImplicits[hand];
			slot.weaponFormID = a_entry->object->GetFormID();
			slot.mods = weapon;
		}
	}

	std::uint8_t EventBridge::CountProcPenaltySlots(const InstanceAffixSlots& a_slots) const
	{
		// The multi-affix proc penalty damps proc stacking, so its tier counts only
		// tokens that can actually proc (IsProcPenaltyEligible): suffixes, 0%-chance
		// passive prefixes, DebugNotify entries, and unresolved tokens must not drag
		// down the real proc affixes sharing the item.
		return CountProcCapableSlots(a_slots.count, [&](std::uint8_t a_slot) {
			const auto token = a_slots.tokens[a_slot];
			if (token == 0u) {
				return false;
			}
			const auto idxIt = _affixRuntimeState.affixRegistry.affixIndexByToken.find(token);
			if (idxIt == _affixRuntimeState.affixRegistry.affixIndexByToken.end() ||
				idxIt->second >= _affixRuntimeState.affixes.size()) {
				return false;
			}
			const auto& affix = _affixRuntimeState.affixes[idxIt->second];
			return IsProcPenaltyEligible(
				affix.slot == AffixSlot::kSuffix,
				std::max(affix.procChancePct, affix.normalWeaponHitProcChancePct),
				affix.action.type != ActionType::kDebugNotify);
		});
	}

	void EventBridge::AccumulateEquippedAffixState(
		std::uint64_t a_instanceKey,
		const InstanceAffixSlots& a_slots,
		std::unordered_set<RE::SpellItem*>& a_desiredPassives)
	{
		if (a_slots.count == 0) {
			return;
		}

		const auto penalty = ResolveMultiAffixProcPenalty(CountProcPenaltySlots(a_slots));

		for (std::uint8_t slot = 0; slot < a_slots.count; ++slot) {
			const auto token = a_slots.tokens[slot];
			if (token != 0u) {
				_instanceTrackingState.equippedInstanceKeysByToken[token].push_back(a_instanceKey);
			}

			const auto idxIt = _affixRuntimeState.affixRegistry.affixIndexByToken.find(token);
			if (idxIt == _affixRuntimeState.affixRegistry.affixIndexByToken.end()) {
				SKSE::log::warn(
					"CalamityAffixes: RebuildActiveCounts — worn token {:016X} not found in _affixRuntimeState.affixRegistry.affixIndexByToken (instance={:016X}, slot={}).",
					token,
					a_instanceKey,
					slot);
				continue;
			}
			const auto affixIdx = idxIt->second;

			if (affixIdx < _affixRuntimeState.activeCounts.size()) {
				_affixRuntimeState.activeCounts[affixIdx] += 1;
			}

			// Family-less passives (including runewords) keep their existing behavior.
			// Tiered suffix families are selected once, after all worn items are counted.
			if (!_runtimeSettings.disablePassiveSuffixSpells &&
				affixIdx < _affixRuntimeState.affixes.size() &&
				_affixRuntimeState.affixes[affixIdx].passiveSpell) {
				const auto& affix = _affixRuntimeState.affixes[affixIdx];
				const bool deferTieredSuffix = detail::ShouldDeferTieredSuffixFamily({
					.isSuffix = affix.slot == AffixSlot::kSuffix,
					.hasFamily = !affix.family.empty(),
				});
				if (!deferTieredSuffix) {
					a_desiredPassives.insert(affix.passiveSpell);
				}
			}

			// Family-less suffix values keep their legacy additive behavior.
			// Tiered families are resolved once after all worn items are counted.
			if (affixIdx < _affixRuntimeState.affixes.size()) {
				const auto& affix = _affixRuntimeState.affixes[affixIdx];
				if (detail::ShouldAccumulateFamilylessSuffixValue({
						.isSuffix = affix.slot == AffixSlot::kSuffix,
						.hasFamily = !affix.family.empty(),
					}) &&
					affix.critDamageBonusPct > 0.0f) {
					_affixRuntimeState.activeCritDamageBonusPct += affix.critDamageBonusPct;
				}
			}

			// Standard trigger duplicates on different equipped items retain each
			// item's local penalty. Keep the strongest three deterministically; the
			// proc policy combines their failure probabilities but executes once.
			if (affixIdx < _affixRuntimeState.affixes.size() &&
				affixIdx < _lootState.activeProcSlotPenalties.size()) {
				const auto& affix = _affixRuntimeState.affixes[affixIdx];
				const bool usesStandardTriggerProcLane = IsStandardTriggerProcLaneAction(affix.action.type);
				if (usesStandardTriggerProcLane &&
					affix.slot != AffixSlot::kSuffix &&
					(affix.procChancePct > 0.0f || affix.normalWeaponHitProcChancePct > 0.0f)) {
					auto& penalties = _lootState.activeProcSlotPenalties[affixIdx];
					penalties.push_back(std::clamp(penalty, 0.0f, 1.0f));
					std::sort(penalties.begin(), penalties.end(), [](float a_lhs, float a_rhs) {
						return a_lhs > a_rhs;
					});
					if (penalties.size() > kMaxEquippedDuplicateProcCopies) {
						penalties.resize(kMaxEquippedDuplicateProcCopies);
					}
				}
			}
		}
	}

	void EventBridge::CollectBestSuffixFamilyState(
		std::unordered_set<RE::SpellItem*>& a_desiredPassives)
	{
		std::unordered_map<std::string_view, detail::SuffixFamilyRankSelection> suffixFamilySelections;
		for (std::size_t affixIdx = 0; affixIdx < _affixRuntimeState.affixes.size(); ++affixIdx) {
			const auto& affix = _affixRuntimeState.affixes[affixIdx];
			if (affix.slot != AffixSlot::kSuffix || affix.family.empty()) {
				continue;
			}

			auto& selection = suffixFamilySelections[affix.family];
			selection.ConsiderDefinition(affix.id);
			if (affixIdx < _affixRuntimeState.activeCounts.size()) {
				selection.ConsiderEquipped(affix.id, affixIdx, _affixRuntimeState.activeCounts[affixIdx]);
			}
		}

		for (std::size_t affixIdx = 0; affixIdx < _affixRuntimeState.affixes.size(); ++affixIdx) {
			const auto& affix = _affixRuntimeState.affixes[affixIdx];
			if (affix.slot == AffixSlot::kSuffix && !affix.family.empty()) {
				suffixFamilySelections[affix.family].ConsiderEffectiveDefinition(affix.id, affixIdx);
			}
		}

		for (const auto& [_, selection] : suffixFamilySelections) {
			const auto best = selection.ResolveEffectiveCandidate();
			if (!best.selected || best.index >= _affixRuntimeState.affixes.size()) {
				continue;
			}

			const auto& affix = _affixRuntimeState.affixes[best.index];
			_affixRuntimeState.activeCritDamageBonusPct += affix.critDamageBonusPct;
			if (!_runtimeSettings.disablePassiveSuffixSpells && affix.passiveSpell) {
				a_desiredPassives.insert(affix.passiveSpell);
			}
		}
	}

	void EventBridge::LogActiveAffixListDebug() const
	{
		if (_loot.debugLog) {
			std::uint32_t shown = 0;
			for (std::size_t i = 0; i < _affixRuntimeState.affixes.size() && i < _affixRuntimeState.activeCounts.size(); i++) {
				if (_affixRuntimeState.activeCounts[i] == 0) {
					continue;
				}
				SKSE::log::debug("CalamityAffixes: active affix (id={}, count={})", _affixRuntimeState.affixes[i].id, _affixRuntimeState.activeCounts[i]);
				shown += 1;
				if (shown >= 50) {
					break;
				}
			}
			if (shown == 0) {
				SKSE::log::debug("CalamityAffixes: active affix list is empty (no equipped affix instances detected).");
			}
		}
	}

	void EventBridge::ApplyDesiredPassiveSpells(
		RE::PlayerCharacter* a_player,
		const std::unordered_set<RE::SpellItem*>& a_desiredPassives,
		bool a_refreshConfiguredPassivesOnPostLoad)
	{
		if (!a_player) {
			return;
		}

		std::unordered_set<RE::SpellItem*> knownPassiveSpells = _instanceTrackingState.appliedPassiveSpells;
		for (const auto& affix : _affixRuntimeState.affixes) {
			if (affix.passiveSpell) {
				knownPassiveSpells.insert(affix.passiveSpell);
			}
		}
		for (auto* spell : a_desiredPassives) {
			if (spell) {
				knownPassiveSpells.insert(spell);
			}
		}
		std::unordered_set<RE::SpellItem*> refreshRequestedPassives;
		if (a_refreshConfiguredPassivesOnPostLoad) {
			for (const auto& affix : _affixRuntimeState.affixes) {
				if (affix.refreshPassiveSpellOnPostLoad &&
					affix.passiveSpell &&
					a_desiredPassives.contains(affix.passiveSpell)) {
					refreshRequestedPassives.insert(affix.passiveSpell);
				}
			}
		}

		const bool passivesDisabled = _runtimeSettings.disablePassiveSuffixSpells;
		auto findPassiveAddFeedback = [this](RE::SpellItem* a_spell) -> const Action* {
			for (const auto& affix : _affixRuntimeState.affixes) {
				if (affix.passiveSpell == a_spell &&
					affix.action.feedback.playOn == ActionFeedbackPlayOn::kPassiveAdd) {
					return std::addressof(affix.action);
				}
			}
			return nullptr;
		};
		for (auto* spell : knownPassiveSpells) {
			if (!spell) {
				continue;
			}

			const bool desired = a_desiredPassives.find(spell) != a_desiredPassives.end();
			const bool present = a_player->HasSpell(spell);
			const bool refreshRequested = refreshRequestedPassives.contains(spell);
			switch (detail::ResolvePassiveSpellReconcileAction(detail::PassiveSpellReconcileInput{
				.desired = desired,
				.present = present,
				.passivesDisabled = passivesDisabled,
				.refreshRequested = refreshRequested,
			})) {
			case detail::PassiveSpellReconcileAction::kAdd:
				a_player->AddSpell(spell);
				if (const auto* feedbackAction = findPassiveAddFeedback(spell)) {
					PlayActionFeedback(*feedbackAction, a_player, nullptr, ActionFeedbackPlayOn::kPassiveAdd);
				}
				SKSE::log::debug("CalamityAffixes: applied passive spell {:08X}.", spell->GetFormID());
				break;
			case detail::PassiveSpellReconcileAction::kRemove:
				a_player->RemoveSpell(spell);
				SKSE::log::debug("CalamityAffixes: removed stale passive spell {:08X}.", spell->GetFormID());
				break;
			case detail::PassiveSpellReconcileAction::kRefresh:
				a_player->RemoveSpell(spell);
				a_player->AddSpell(spell);
				SKSE::log::debug("CalamityAffixes: refreshed passive spell {:08X} after load.", spell->GetFormID());
				break;
			case detail::PassiveSpellReconcileAction::kKeep:
			default:
				break;
			}
		}

		_instanceTrackingState.appliedPassiveSpells.clear();
		if (!passivesDisabled) {
			for (auto* spell : a_desiredPassives) {
				if (spell) {
					_instanceTrackingState.appliedPassiveSpells.insert(spell);
				}
			}
		}
	}

	void EventBridge::LogRebuildActiveCountsDebugSummary(
		const std::unordered_set<RE::SpellItem*>& a_desiredPassives) const
	{
		if (_loot.debugLog) {
			std::uint32_t totalActive = 0;
			std::uint32_t totalWornInstances = 0;
			for (std::size_t i = 0; i < _affixRuntimeState.activeCounts.size(); ++i) {
				if (_affixRuntimeState.activeCounts[i] > 0) {
					++totalActive;
				}
			}
			for (const auto& [token, keys] : _instanceTrackingState.equippedInstanceKeysByToken) {
				totalWornInstances += static_cast<std::uint32_t>(keys.size());
			}
			SKSE::log::debug(
				"CalamityAffixes: RebuildActiveCounts — {} active affixes, {} worn instances, {} desired passives, {} applied passives, {} total affixes loaded.",
				totalActive,
				totalWornInstances,
				a_desiredPassives.size(),
				_instanceTrackingState.appliedPassiveSpells.size(),
				_affixRuntimeState.affixes.size());
		}
	}

	void EventBridge::RebuildActiveCounts(bool a_refreshConfiguredPassivesOnPostLoad)
	{
		if (!_configLoaded) {
			return;
		}
		if (!_runtimeSettings.enabled.load(std::memory_order_relaxed)) {
			DeactivateRuntimeState();
			return;
		}

		ResetActiveCountsStateForRebuild();
		std::unordered_set<RE::SpellItem*> desiredPassives;
		{
			const std::scoped_lock lock(_stateMutex);
			_wornWeaponImplicits = {};
			_playerModTotals = {};
		}

		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player) {
			return;
		}

		auto* changes = player->GetInventoryChanges();
		if (!changes || !changes->entryList) {
			return;
		}

		for (auto* entry : *changes->entryList) {
			if (!entry || !entry->extraLists) {
				continue;
			}

			for (auto* xList : *entry->extraLists) {
				RefreshInventoryInstanceActiveState(entry, xList, desiredPassives);
				AccumulateWornImplicit(entry, xList, desiredPassives);
				AccumulateWornMods(entry, xList);
			}
		}

		ReconcileDynamicModSpells();
		{
			const std::scoped_lock lock(_stateMutex);
			_modTickWanted.store(_playerModTotals.WantsTick(), std::memory_order_relaxed);
			_modTickPrimed = false;
			// Attack speed mods add to WeaponSpeedMult, which the engine reads
			// as 1 when it is 0: a base of 0 would turn +0.2 into 0.2 (five
			// times slower). A base of 1 changes nothing on its own.
			if (_playerModTotals.attackSpeed) {
				if (auto* avOwner = player->AsActorValueOwner()) {
					if (avOwner->GetBaseActorValue(RE::ActorValue::kWeaponSpeedMult) <= 0.0f) {
						avOwner->SetBaseActorValue(RE::ActorValue::kWeaponSpeedMult, 1.0f);
						SKSE::log::info("CalamityAffixes: WeaponSpeedMult base was 0; set to 1 for attack speed mods.");
					}
				}
			}
		}

		CollectBestSuffixFamilyState(desiredPassives);

		for (auto& [_, keys] : _instanceTrackingState.equippedInstanceKeysByToken) {
			std::sort(keys.begin(), keys.end());
			keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
		}
		_affixRuntimeState.RebuildActiveTriggerIndexCaches();
		_lowHealthAffixesActiveHint.store(
			!_affixRuntimeState.activeLowHealthTriggerAffixIndices.empty(),
			std::memory_order_relaxed);
		_instanceTrackingState.equippedTokenCacheReady = true;

		LogActiveAffixListDebug();
		ApplyDesiredPassiveSpells(player, desiredPassives, a_refreshConfiguredPassivesOnPostLoad);
		RefreshBowDrawSpeedWanted();
		LogRebuildActiveCountsDebugSummary(desiredPassives);
	}

}
