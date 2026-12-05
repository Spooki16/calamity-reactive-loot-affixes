#include "CalamityAffixes/EventBridge.h"
#include "CalamityAffixes/AffixToken.h"
#include "CalamityAffixes/ItemClassificationRuntime.h"
#include "CalamityAffixes/ModPolicy.h"
#include "CalamityAffixes/ModTokens.h"
#include "CalamityAffixes/PluginEditorIds.h"
#include "EventBridge.Loot.Runeword.Detail.h"
#include "InventoryExtraLists.h"

#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

// Itemization phase 5: currency orbs on tiered mods.
// - Transmutation: Normal -> Magic with 1-2 mods.
// - Regal: Magic -> Rare, keeps its mods and adds 1-4 (at least 3 in all).
// - Exalted: adds one mod to a Rare with room.
// - Chaos (the old Reforge Orb): replaces one random mod with a different one.
// - Scouring: removes every mod; the item becomes Normal.
// - Identification: reveals an unidentified drop.
// Orbs need an identified, uncorrupted item. The orb is taken first; the item
// only changes once that succeeded.
// Quality: tempering gives 0-20%, crafted items 20% more (max 40%). It weights
// the better tiers in every roll an orb makes.

namespace CalamityAffixes
{
	using RunewordDetail::ResolveInventoryDisplayName;

	namespace
	{
		[[nodiscard]] float ItemHealth(const RE::ExtraDataList* a_xList)
		{
			if (a_xList) {
				if (const auto* extraHealth = a_xList->GetByType<RE::ExtraHealth>()) {
					return extraHealth->health;
				}
			}
			return 1.0f;
		}

		[[nodiscard]] const char* OrbName(CurrencyOrb a_orb)
		{
			switch (a_orb) {
			case CurrencyOrb::kTransmutation: return "Orb of Transmutation";
			case CurrencyOrb::kRegal: return "Regal Orb";
			case CurrencyOrb::kExalted: return "Exalted Orb";
			case CurrencyOrb::kChaos: return "Chaos Orb";
			case CurrencyOrb::kScouring: return "Scouring Orb";
			case CurrencyOrb::kIdentify:
			default: return "Scroll of Identification";
			}
		}

		[[nodiscard]] std::string OutcomeMessage(CurrencyOrb a_orb, OrbOutcome a_outcome)
		{
			switch (a_outcome) {
			case OrbOutcome::kWrongRarity:
				switch (a_orb) {
				case CurrencyOrb::kTransmutation: return "An Orb of Transmutation needs a Normal item.";
				case CurrencyOrb::kRegal: return "A Regal Orb needs a Magic item.";
				case CurrencyOrb::kExalted: return "An Exalted Orb needs a Rare item.";
				case CurrencyOrb::kChaos: return "A Chaos Orb needs a Magic or Rare item.";
				default: return "That orb can't be used on this item.";
				}
			case OrbOutcome::kNoRoom: return "This item already has six mods.";
			case OrbOutcome::kNoMods: return "This item has no mods to change.";
			case OrbOutcome::kNothingFits: return "No mod can be added to this item.";
			case OrbOutcome::kNotModOrb:
			case OrbOutcome::kApplied:
			default: return {};
			}
		}
	}

	const char* CurrencyOrbEditorId(CurrencyOrb a_orb) noexcept
	{
		switch (a_orb) {
		case CurrencyOrb::kTransmutation: return "CAFF_Misc_OrbTransmutation";
		case CurrencyOrb::kRegal: return "CAFF_Misc_OrbRegal";
		case CurrencyOrb::kExalted: return "CAFF_Misc_OrbExalted";
		case CurrencyOrb::kChaos: return "CAFF_Misc_ReforgeOrb";
		case CurrencyOrb::kScouring: return "CAFF_Misc_ScouringOrb";
		case CurrencyOrb::kIdentify:
		default: return "CAFF_Misc_IdentifyScroll";
		}
	}

	std::uint8_t EventBridge::ResolveInstanceModQuality(std::uint64_t a_instanceKey, const RE::ExtraDataList* a_xList) const
	{
		bool crafted = false;
		if (const auto it = _instanceTrackingState.itemStates.find(a_instanceKey);
			it != _instanceTrackingState.itemStates.end()) {
			crafted = it->second.IsCrafted();
		}
		return ModQualityPct(ImplicitQualityFromHealth(ItemHealth(a_xList)), crafted);
	}

	EventBridge::OperationResult EventBridge::ApplyCurrencyOrbToInstance(CurrencyOrb a_orb, std::uint64_t a_instanceKey)
	{
		auto fail = [](std::string a_message) { return OperationResult{ false, std::move(a_message) }; };
		RE::InventoryEntryData* entry = nullptr;
		RE::ExtraDataList* xList = nullptr;
		if (!ResolvePlayerInventoryInstance(a_instanceKey, entry, xList) || !entry || !entry->object || !xList) {
			return fail("That item is no longer in your inventory.");
		}

		if (a_orb == CurrencyOrb::kIdentify) {
			if (!IsInstanceUnidentified(a_instanceKey)) {
				return fail("This item is already identified.");
			}
			return IdentifyDropWithScroll(a_instanceKey, entry, xList);
		}

		auto state = ItemState{};
		if (const auto it = _instanceTrackingState.itemStates.find(a_instanceKey);
			it != _instanceTrackingState.itemStates.end()) {
			state = it->second;
		}
		if (!state.IsIdentified()) {
			return fail("Identify this item first.");
		}
		if (state.IsCorrupted()) {
			return fail("Corrupted items can't be changed.");
		}

		const auto classification = ClassifyItemForm(entry->object);
		const auto pool = ModPoolFor(classification);
		if (!pool) {
			return fail("This item can't have mods.");
		}

		// Split the item's tokens: tiered mods change, anything else (a
		// runeword, older Calamity affixes) stays unless the item is scoured.
		InstanceAffixSlots previous{};
		if (const auto it = _instanceTrackingState.instanceAffixes.find(a_instanceKey);
			it != _instanceTrackingState.instanceAffixes.end()) {
			previous = it->second;
		}
		const auto& tokenTable = ModTokenTable();
		OrbItem item{ state.rarity, {} };
		std::vector<std::uint64_t> otherTokens;
		for (const auto token : previous) {
			if (const auto it = tokenTable.find(token); it != tokenTable.end() && item.mods.count < item.mods.mods.size()) {
				item.mods.mods[item.mods.count++] = RolledMod{ it->second.mod->key, it->second.tier };
			} else {
				otherTokens.push_back(token);
			}
		}
		if (a_orb == CurrencyOrb::kScouring) {
			// Scouring also removes older affixes, but never a runeword.
			const auto* recipe = ResolveCompletedRunewordRecipe(a_instanceKey);
			const auto runewordToken = recipe ? recipe->resultAffixToken : 0u;
			otherTokens.clear();
			if (runewordToken != 0u && previous.HasToken(runewordToken)) {
				otherTokens.push_back(runewordToken);
			}
		}

		auto* player = RE::PlayerCharacter::GetSingleton();
		const std::uint16_t level = player ? player->GetLevel() : 1u;
		auto allowed = ModAllowedTiers(classification.tiers, level);
		allowed.qualityPct = ResolveInstanceModQuality(a_instanceKey, xList);
		ModRng rng{};
		{
			std::lock_guard<std::mutex> rngLock(_rngMutex);
			rng.state = (static_cast<std::uint64_t>(_rng()) << 32) ^ _rng();
		}

		OrbItem next = item;
		auto outcome = ApplyModOrb(a_orb, next, *pool, ModClassBit(classification), allowed, rng);
		// A Normal item that only has older affixes is still scoured.
		const bool scourOlder = a_orb == CurrencyOrb::kScouring && outcome == OrbOutcome::kNoMods &&
		                        std::any_of(previous.begin(), previous.end(), [&](std::uint64_t a_token) {
			                        return std::find(otherTokens.begin(), otherTokens.end(), a_token) == otherTokens.end();
		                        });
		if (scourOlder) {
			outcome = OrbOutcome::kApplied;
			next = OrbItem{};
		}
		if (outcome != OrbOutcome::kApplied) {
			return fail(OutcomeMessage(a_orb, outcome));
		}

		auto* orb = PluginEditorIds::Lookup<RE::TESObjectMISC>(CurrencyOrbEditorId(a_orb));
		if (!player || !orb) {
			return fail("Currency unavailable. Install the matching ESP and DLL.");
		}
		const auto ownedBefore = std::max(0, player->GetItemCount(orb));
		if (ownedBefore < 1) {
			return fail(std::string("You need a ") + OrbName(a_orb) + ".");
		}
		player->RemoveItem(orb, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
		if (std::max(0, player->GetItemCount(orb)) != ownedBefore - 1) {
			return fail("Currency transaction failed; the item is unchanged.");
		}
		// RemoveItem can re-enter engine code: find the item again.
		if (!ResolvePlayerInventoryInstance(a_instanceKey, entry, xList) || !entry || !entry->object || !xList) {
			return fail("The item moved while the orb was used.");
		}

		InstanceAffixSlots slots{};
		for (const auto token : otherTokens) {
			(void)slots.AddToken(token);
		}
		for (std::uint8_t i = 0; i < next.mods.count; ++i) {
			if (const auto* mod = FindModDefinition(next.mods.mods[i].key)) {
				(void)slots.AddToken(MakeAffixToken(ModAffixId(*mod, next.mods.mods[i].tier)));
			}
		}
		EraseInstanceRuntimeStates(a_instanceKey);
		ForgetLootPreviewSlots(a_instanceKey);
		if (slots.count > 0u) {
			_instanceTrackingState.instanceAffixes[a_instanceKey] = slots;
		} else {
			_instanceTrackingState.instanceAffixes.erase(a_instanceKey);
		}
		MarkLootEvaluatedInstance(a_instanceKey);
		state = SanitizeItemState(static_cast<std::uint8_t>(next.rarity), state.flags, state.socketCount);
		if (state.IsDefault()) {
			_instanceTrackingState.itemStates.erase(a_instanceKey);
		} else {
			_instanceTrackingState.itemStates[a_instanceKey] = state;
		}
		EnsureMultiAffixDisplayName(entry, xList, slots);
		RebuildActiveCounts();
		RequestInventoryMenuRefresh();

		std::string message = std::string(OrbName(a_orb)) + ": " + ResolveInventoryDisplayName(entry, xList);
		SKSE::log::info(
			"CalamityAffixes: {} on {:016X} -> {} with {} mods (quality {}%).",
			OrbName(a_orb),
			a_instanceKey,
			ItemRarityNameEn(next.rarity),
			next.mods.count,
			allowed.qualityPct);
		return OperationResult{ true, std::move(message) };
	}

	EventBridge::OperationResult EventBridge::ApplyCurrencyOrbToSelected(CurrencyOrb a_orb, std::uint64_t a_expectedInstanceKey)
	{
		const std::scoped_lock lock(_stateMutex);
		if (!_configLoaded || !_runtimeSettings.enabled.load(std::memory_order_relaxed)) {
			return OperationResult{ false, "Calamity is not ready." };
		}
		std::uint64_t instanceKey = 0u;
		RE::InventoryEntryData* entry = nullptr;
		RE::ExtraDataList* xList = nullptr;
		std::string failure;
		if (!ResolveSelectedRunewordBaseInstance(instanceKey, entry, xList, &failure, false) ||
			(a_expectedInstanceKey != 0u && instanceKey != a_expectedInstanceKey)) {
			return OperationResult{ false, "Select the item again." };
		}
		return ApplyCurrencyOrbToInstance(a_orb, instanceKey);
	}

	EventBridge::OperationResult EventBridge::ApplyCurrencyOrbToInventoryItem(
		CurrencyOrb a_orb,
		RE::FormID a_baseObject,
		RE::FormID a_uidOwner,
		std::uint16_t a_uniqueID,
		bool a_hasPlainList)
	{
		const std::scoped_lock lock(_stateMutex);
		if (!_configLoaded || !_runtimeSettings.enabled.load(std::memory_order_relaxed)) {
			return OperationResult{ false, "Calamity is not ready." };
		}
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* changes = player ? player->GetInventoryChanges() : nullptr;
		if (!changes) {
			return OperationResult{ false, "Calamity is not ready." };
		}
		std::uint64_t instanceKey = a_uniqueID != 0u ? MakeInstanceKey(a_uidOwner, a_uniqueID) : 0u;
		if (instanceKey == 0u && a_hasPlainList) {
			// A single copy with extra data but no ID yet (e.g. tempered): give
			// its list an ID.
			if (changes->entryList) {
				for (auto* entry : *changes->entryList) {
					if (!entry || !entry->object || entry->object->GetFormID() != a_baseObject || !entry->extraLists) {
						continue;
					}
					for (auto* xList : *entry->extraLists) {
						if (!xList || xList->HasType<RE::ExtraUniqueID>() || xList->GetCount() > 1) {
							continue;
						}
						if (auto* uid = EnsureInventoryUniqueId(xList, player->GetFormID(), changes)) {
							instanceKey = MakeInstanceKey(uid->baseID, uid->uniqueID);
						}
						break;
					}
					break;
				}
			}
		}
		if (instanceKey == 0u) {
			// A plain stack: one copy is split off and changed.
			if (const auto split = SplitCarriedStackInstance(a_baseObject)) {
				instanceKey = *split;
			}
		}
		if (instanceKey == 0u) {
			return OperationResult{ false, "This item can't take an orb." };
		}
		return ApplyCurrencyOrbToInstance(a_orb, instanceKey);
	}

	void EventBridge::NoteItemCrafted(RE::TESBoundObject* a_object)
	{
		if (!a_object || !ModPoolFor(ClassifyItemForm(a_object))) {
			return;
		}
		const auto formId = a_object->GetFormID();
		// The crafted copy joins the plain stack after the event: mark it once
		// the engine has added it.
		SKSE::GetTaskInterface()->AddTask([formId]() {
			auto* bridge = EventBridge::GetSingleton();
			if (!bridge) {
				return;
			}
			const std::scoped_lock lock(bridge->_stateMutex);
			if (!bridge->_configLoaded) {
				return;
			}
			const auto key = bridge->SplitCarriedStackInstance(formId);
			if (!key) {
				return;
			}
			auto state = ItemState{};
			if (const auto it = bridge->_instanceTrackingState.itemStates.find(*key);
				it != bridge->_instanceTrackingState.itemStates.end()) {
				state = it->second;
			}
			state.flags |= kItemStateFlagCrafted;
			bridge->_instanceTrackingState.itemStates[*key] = state;
			bridge->MarkLootEvaluatedInstance(*key);
			SKSE::log::info("CalamityAffixes: crafted {:08X} marked as instance {:016X} (+20% quality).", formId, *key);
		});
	}
}
