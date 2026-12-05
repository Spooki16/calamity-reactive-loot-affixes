#include "CalamityAffixes/EventBridge.h"
#include "CalamityAffixes/AffixToken.h"
#include "CalamityAffixes/DropPolicy.h"
#include "CalamityAffixes/ItemClassificationRuntime.h"
#include "CalamityAffixes/ModPolicy.h"
#include "CalamityAffixes/PluginEditorIds.h"
#include "EventBridge.Loot.Runeword.Detail.h"
#include "InventoryExtraLists.h"

#include <algorithm>
#include <mutex>
#include <random>
#include <string>
#include <vector>

// Itemization phase 4: drops and identification.
// - Opening a container (not a vendor) rolls rarity once for each weapon,
//   armour piece and piece of jewellery in it: Normal 50, Magic 35, Rare 15.
// - Magic and Rare items get their mods at once and drop unidentified; the
//   tooltip hides the mods until they are identified.
// - Unidentified gear cannot be equipped.
// - Identify with a Scroll of Identification (the panel's Identify action) or
//   at any vendor, who identifies everything the player carries for free.

namespace CalamityAffixes
{
	using RunewordDetail::ResolveInventoryDisplayName;

	std::optional<InstanceAffixSlots> EventBridge::RollModsForItem(
		const RE::TESBoundObject* a_object,
		ItemRarity a_rarity,
		std::string* a_outNote)
	{
		const auto classification = ClassifyItemForm(a_object);
		const auto pool = ModPoolFor(classification);
		if (!pool) {
			return std::nullopt;
		}
		auto* player = RE::PlayerCharacter::GetSingleton();
		const std::uint16_t level = player ? player->GetLevel() : 1u;
		const auto allowed = ModAllowedTiers(classification.tiers, level);
		ModRng rng{};
		{
			std::lock_guard<std::mutex> rngLock(_rngMutex);
			rng.state = (static_cast<std::uint64_t>(_rng()) << 32) ^ _rng();
		}
		const auto rolled = RollItemMods(*pool, ModClassBit(classification), a_rarity, allowed, rng);
		InstanceAffixSlots slots{};
		for (std::uint8_t i = 0; i < rolled.count; ++i) {
			if (const auto* mod = FindModDefinition(rolled.mods[i].key)) {
				slots.AddToken(MakeAffixToken(ModAffixId(*mod, rolled.mods[i].tier)));
			}
		}
		if (a_outNote) {
			a_outNote->append("rolled ");
			a_outNote->append(std::to_string(rolled.count));
			a_outNote->append(" mods (tiers T");
			a_outNote->append(std::to_string(allowed.best));
			a_outNote->append("-T");
			a_outNote->append(std::to_string(allowed.worst));
			a_outNote->append(", mostly T");
			a_outNote->append(std::to_string(allowed.target));
			a_outNote->append(", level ");
			a_outNote->append(std::to_string(level));
			a_outNote->append(")");
		}
		return slots;
	}

	void EventBridge::RollContainerLoot(RE::TESObjectREFR* a_container)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!a_container || !player || a_container == player) {
			return;
		}
		const std::scoped_lock lock(_stateMutex);
		if (!_configLoaded || !_runtimeSettings.enabled.load(std::memory_order_relaxed)) {
			return;
		}
		auto* changes = a_container->GetInventoryChanges();
		if (!changes) {
			return;
		}

		const auto containerId = a_container->GetFormID();
		auto& ledger = _containerPlainLedger[containerId];
		const auto totals = a_container->GetInventoryCounts();
		std::uint32_t magic = 0u;
		std::uint32_t rare = 0u;

		for (const auto& [object, total] : totals) {
			if (!object || total <= 0 || !ModPoolFor(ClassifyItemForm(object))) {
				continue;
			}
			if (!IsLootObjectEligibleForAffixes(object)) {
				continue;
			}

			RE::InventoryEntryData* entry = nullptr;
			if (changes->entryList) {
				for (auto* candidate : *changes->entryList) {
					if (candidate && candidate->object == object) {
						entry = candidate;
						break;
					}
				}
			}

			// Plain copies: no extra data, or a single copy's list with no unique
			// ID yet (a corpse's worn gear, a tempered sword). Copies with a
			// unique ID were rolled before, or are someone's tracked item.
			std::int32_t inLists = 0;
			std::vector<RE::ExtraDataList*> plainLists;
			if (entry && entry->extraLists) {
				for (auto* xList : *entry->extraLists) {
					if (!xList) {
						continue;
					}
					const auto count = std::max<std::int32_t>(xList->GetCount(), 1);
					inLists += count;
					if (count == 1 && !xList->GetByType<RE::ExtraUniqueID>()) {
						plainLists.push_back(xList);
					}
				}
			}
			const std::int32_t loose = std::max<std::int32_t>(total - inLists, 0);
			const std::int32_t plainNow = loose + static_cast<std::int32_t>(plainLists.size());
			const auto plan = ResolveContainerPlainRoll(plainNow, ledger[object->GetFormID()]);
			std::int32_t normalsKept = 0;
			std::int32_t plainLeft = plainNow;

			for (std::int32_t i = 0; i < plan.toRoll; ++i) {
				std::uint32_t roll = 0u;
				{
					std::lock_guard<std::mutex> rngLock(_rngMutex);
					roll = std::uniform_int_distribution<std::uint32_t>(0u, 99u)(_rng);
				}
				const auto rarity = DropRarityForRoll(roll);
				if (rarity == ItemRarity::kNormal) {
					++normalsKept;
					continue;
				}

				RE::ExtraDataList* xList = nullptr;
				if (!plainLists.empty()) {
					xList = plainLists.back();
					plainLists.pop_back();
				} else {
					if (!entry) {
						entry = new RE::InventoryEntryData(object, 0);
						changes->AddEntryData(entry);
					}
					xList = CreateEmptyExtraDataList(player->extraList);
					if (!xList) {
						break;
					}
					entry->AddExtraList(xList);
				}
				auto* uid = EnsureInventoryUniqueId(xList, containerId, changes);
				const auto key = MakeInstanceKey(uid->baseID, uid->uniqueID);
				--plainLeft;

				ItemState state{};
				state.rarity = rarity;
				if (DropsUnidentified(rarity)) {
					state.flags |= kItemStateFlagUnidentified;
				}
				_instanceTrackingState.itemStates[key] =
					SanitizeItemState(static_cast<std::uint8_t>(state.rarity), state.flags, state.socketCount);
				InstanceAffixSlots rolledSlots{};
				if (const auto slots = RollModsForItem(object, rarity, nullptr); slots && slots->count > 0u) {
					rolledSlots = *slots;
					_instanceTrackingState.instanceAffixes[key] = rolledSlots;
				}
				MarkLootEvaluatedInstance(key);
				// The rarity tag in the name (stars stay hidden until identified).
				EnsureMultiAffixDisplayName(entry, xList, rolledSlots);
				(rarity == ItemRarity::kRare ? rare : magic) += 1u;
			}
			// What stays plain is now evaluated: Normal rolls and earlier copies.
			ledger[object->GetFormID()] = std::min(plan.ledgerAfterTake + normalsKept, plainLeft);
		}

		if (magic + rare > 0u) {
			SKSE::log::info(
				"CalamityAffixes: container {:08X} dropped {} Magic and {} Rare items.",
				containerId,
				magic,
				rare);
			RequestContainerMenuRefresh();
		}
	}

	void EventBridge::NoteContainerDeposit(RE::FormID a_container, RE::FormID a_baseObject, std::int32_t a_count)
	{
		// A plain item the player puts in a container was never looted: it must
		// not be rolled when the container is opened again.
		if (a_container == 0u || a_baseObject == 0u || a_count <= 0) {
			return;
		}
		auto it = _containerPlainLedger.find(a_container);
		if (it == _containerPlainLedger.end()) {
			// Never opened: rolled with everything else on first open. Record
			// the deposit so that first open leaves it alone.
			it = _containerPlainLedger.emplace(a_container, std::unordered_map<RE::FormID, std::int32_t>{}).first;
		}
		it->second[a_baseObject] += a_count;
	}

	void EventBridge::RequestContainerMenuRefresh()
	{
		if (auto* tasks = SKSE::GetTaskInterface()) {
			tasks->AddTask([]() {
				auto* ui = RE::UI::GetSingleton();
				if (!ui || !ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME)) {
					return;
				}
				if (auto menu = ui->GetMenu<RE::ContainerMenu>()) {
					if (auto* itemList = menu->GetRuntimeData().itemList) {
						itemList->Update();
					}
				}
			});
		}
	}

	bool EventBridge::IsInstanceUnidentified(std::uint64_t a_instanceKey) const
	{
		const auto it = _instanceTrackingState.itemStates.find(a_instanceKey);
		return it != _instanceTrackingState.itemStates.end() && !it->second.IsIdentified();
	}

	void EventBridge::MarkInstanceIdentified(
		std::uint64_t a_instanceKey,
		RE::InventoryEntryData* a_entry,
		RE::ExtraDataList* a_xList)
	{
		const auto it = _instanceTrackingState.itemStates.find(a_instanceKey);
		if (it == _instanceTrackingState.itemStates.end()) {
			return;
		}
		auto state = it->second;
		state.flags &= static_cast<std::uint8_t>(~kItemStateFlagUnidentified);
		state = SanitizeItemState(static_cast<std::uint8_t>(state.rarity), state.flags, state.socketCount);
		if (state.IsDefault()) {
			_instanceTrackingState.itemStates.erase(it);
		} else {
			it->second = state;
		}
		InstanceAffixSlots slots{};
		if (const auto slotsIt = _instanceTrackingState.instanceAffixes.find(a_instanceKey);
			slotsIt != _instanceTrackingState.instanceAffixes.end()) {
			slots = slotsIt->second;
		}
		EnsureMultiAffixDisplayName(a_entry, a_xList, slots);
	}

	EventBridge::OperationResult EventBridge::IdentifyDropWithScroll(
		std::uint64_t a_instanceKey,
		RE::InventoryEntryData* a_entry,
		RE::ExtraDataList* a_xList)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* scroll = PluginEditorIds::Lookup<RE::TESObjectMISC>(detail::CraftCurrency(AffixCraftAction::kIdentify).data());
		if (!player || !scroll) {
			return OperationResult{ false, "Crafting currency unavailable. Install the matching ESP and DLL." };
		}
		const auto ownedBefore = std::max(0, player->GetItemCount(scroll));
		if (ownedBefore < 1) {
			return OperationResult{ false, "You need a Scroll of Identification." };
		}
		// Reveal first, while the entry and list are still valid: RemoveItem can
		// re-enter engine code. If the scroll was not taken, undo the reveal.
		const auto name = ResolveInventoryDisplayName(a_entry, a_xList);
		const auto stateBefore = _instanceTrackingState.itemStates[a_instanceKey];
		MarkInstanceIdentified(a_instanceKey, a_entry, a_xList);
		player->RemoveItem(scroll, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
		if (std::max(0, player->GetItemCount(scroll)) != ownedBefore - 1) {
			_instanceTrackingState.itemStates[a_instanceKey] = stateBefore;
			return OperationResult{ false, "Currency transaction failed; the item stays unidentified." };
		}
		return OperationResult{ true, "Identified: " + name };
	}

	void EventBridge::VendorIdentifyAll()
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* changes = player ? player->GetInventoryChanges() : nullptr;
		auto* gold = RE::TESForm::LookupByID<RE::TESObjectMISC>(0x0000000F);
		if (!changes || !changes->entryList || !gold) {
			return;
		}
		const std::scoped_lock lock(_stateMutex);
		if (!_configLoaded || !_runtimeSettings.enabled.load(std::memory_order_relaxed)) {
			return;
		}

		struct Pending
		{
			std::uint64_t key;
			ItemRarity rarity;
			RE::InventoryEntryData* entry;
			RE::ExtraDataList* xList;
		};
		std::vector<Pending> pending;
		for (auto* entry : *changes->entryList) {
			if (!entry || !entry->extraLists) {
				continue;
			}
			for (auto* xList : *entry->extraLists) {
				const auto* uid = xList ? xList->GetByType<RE::ExtraUniqueID>() : nullptr;
				if (!uid) {
					continue;
				}
				const auto key = MakeInstanceKey(uid->baseID, uid->uniqueID);
				const auto it = _instanceTrackingState.itemStates.find(key);
				if (it != _instanceTrackingState.itemStates.end() && !it->second.IsIdentified()) {
					pending.push_back(Pending{ key, it->second.rarity, entry, xList });
				}
			}
		}
		if (pending.empty()) {
			return;
		}
		// With too little gold, Rares are identified first.
		std::stable_sort(pending.begin(), pending.end(), [](const Pending& a, const Pending& b) {
			return static_cast<std::uint8_t>(a.rarity) > static_cast<std::uint8_t>(b.rarity);
		});

		std::int32_t gold_owned = std::max(0, player->GetItemCount(gold));
		std::int32_t spent = 0;
		std::uint32_t identified = 0u;
		std::uint32_t unaffordable = 0u;
		for (const auto& item : pending) {
			const auto cost = VendorIdentifyCost(item.rarity);
			if (cost > gold_owned - spent) {
				++unaffordable;
				continue;
			}
			spent += cost;
			MarkInstanceIdentified(item.key, item.entry, item.xList);
			++identified;
		}
		if (spent > 0) {
			player->RemoveItem(gold, spent, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
		}

		std::string note;
		if (identified > 0u) {
			note = "The merchant identified " + std::to_string(identified) + (identified == 1u ? " item" : " items");
			note.append(spent > 0 ? " for " + std::to_string(spent) + " gold." : ".");
		}
		if (unaffordable > 0u) {
			if (!note.empty()) {
				note.push_back(' ');
			}
			note.append("Not enough gold to identify " + std::to_string(unaffordable) +
				(unaffordable == 1u ? " more item." : " more items."));
		}
		SKSE::log::info("CalamityAffixes: vendor identify ({} identified, {} gold, {} unaffordable).", identified, spent, unaffordable);
		EmitHudNotification(note.c_str());
	}

	bool EventBridge::BlockUnidentifiedEquip(RE::FormID a_baseObject, std::uint16_t a_uniqueID)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player || a_uniqueID == 0u) {
			return false;
		}
		if (!IsInstanceUnidentified(MakeInstanceKey(player->GetFormID(), a_uniqueID))) {
			return false;
		}
		if (auto* tasks = SKSE::GetTaskInterface()) {
			tasks->AddTask([a_baseObject, a_uniqueID]() {
				auto* player = RE::PlayerCharacter::GetSingleton();
				auto* changes = player ? player->GetInventoryChanges() : nullptr;
				auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(a_baseObject);
				auto* equipManager = RE::ActorEquipManager::GetSingleton();
				if (!changes || !changes->entryList || !object || !equipManager) {
					return;
				}
				for (auto* entry : *changes->entryList) {
					if (!entry || entry->object != object || !entry->extraLists) {
						continue;
					}
					for (auto* xList : *entry->extraLists) {
						const auto* uid = xList ? xList->GetByType<RE::ExtraUniqueID>() : nullptr;
						if (uid && uid->uniqueID == a_uniqueID) {
							equipManager->UnequipObject(player, object, xList);
							return;
						}
					}
				}
			});
		}
		EmitHudNotification("Identify this item before equipping it.");
		return true;
	}
}
