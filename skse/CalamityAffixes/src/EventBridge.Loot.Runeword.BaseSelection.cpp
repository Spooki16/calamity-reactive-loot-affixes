#include "CalamityAffixes/EventBridge.h"
#include "CalamityAffixes/LootUiGuards.h"
#include "EventBridge.Loot.Runeword.Detail.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace CalamityAffixes
{
	using namespace RunewordDetail;

	std::vector<std::uint64_t> EventBridge::CollectEquippedRunewordBaseCandidates(bool a_ensureUniqueId)
	{
		std::vector<std::uint64_t> keys;

		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player) {
			return keys;
		}

		auto* changes = player->GetInventoryChanges();
		if (!changes || !changes->entryList) {
			return keys;
		}

		for (auto* entry : *changes->entryList) {
			if (!entry || !entry->object || !entry->extraLists) {
				continue;
			}

			if (!IsCraftingBaseEligible(entry->object)) {
				continue;
			}

			for (auto* xList : *entry->extraLists) {
				if (!xList) {
					continue;
				}

				const bool worn = xList->HasType<RE::ExtraWorn>() || xList->HasType<RE::ExtraWornLeft>();
				if (!worn) {
					continue;
				}

				auto* uid = xList->GetByType<RE::ExtraUniqueID>();
				if (!uid && a_ensureUniqueId) {
					auto* created = RE::BSExtraData::Create<RE::ExtraUniqueID>();
					created->baseID = player->GetFormID();
					created->uniqueID = changes->GetNextUniqueID();
					xList->Add(created);
					uid = created;
				}

				if (!uid) {
					continue;
				}

				const auto key = MakeInstanceKey(uid->baseID, uid->uniqueID);
				keys.push_back(key);
			}
		}

		std::sort(keys.begin(), keys.end());
		keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
		return keys;
	}

	namespace
	{
		[[nodiscard]] bool IsWornList(const RE::ExtraDataList* a_xList)
		{
			return a_xList && (a_xList->HasType<RE::ExtraWorn>() || a_xList->HasType<RE::ExtraWornLeft>());
		}

		[[nodiscard]] std::int32_t ListCount(const RE::ExtraDataList* a_xList)
		{
			return a_xList ? std::max<std::int32_t>(a_xList->GetCount(), 1) : 0;
		}

		// CommonLibSSE-NG declares ExtraDataList() but does not define it, and
		// on 1.6.629+ the list starts with a vtable pointer. Build an empty
		// list on the game heap the way the game lays it out: zeroed, the
		// vtable copied from a live list, and a presence bitfield.
		RE::ExtraDataList* CreateEmptyExtraDataList(const RE::ExtraDataList& a_liveTemplate)
		{
			const bool virtualList =
				REL::Module::get().version().compare(SKSE::RUNTIME_SSE_1_6_629) != std::strong_ordering::less;
			const std::size_t size = virtualList ? 0x20u : 0x18u;
			// RE::calloc is plain malloc (CommonLibSSE-NG does not zero it). A
			// stale lock word made the list's BSReadWriteLock spin forever: the
			// phase 3d freeze when selecting a stacked item. Zero everything.
			void* raw = RE::malloc(size);
			if (!raw) {
				return nullptr;
			}
			std::memset(raw, 0, size);
			if (virtualList) {
				std::memcpy(raw, &a_liveTemplate, sizeof(void*));
			}
			auto* presence = RE::malloc<RE::BaseExtraList::PresenceBitfield>(sizeof(RE::BaseExtraList::PresenceBitfield));
			if (!presence) {
				RE::free(raw);
				return nullptr;
			}
			std::memset(presence, 0, sizeof(RE::BaseExtraList::PresenceBitfield));
			reinterpret_cast<RE::BaseExtraList*>(raw)->GetPresence() = presence;
			return static_cast<RE::ExtraDataList*>(raw);
		}

		RE::ExtraUniqueID* EnsureUniqueId(RE::ExtraDataList* a_xList, RE::PlayerCharacter* a_player, RE::InventoryChanges* a_changes)
		{
			auto* uid = a_xList->GetByType<RE::ExtraUniqueID>();
			if (!uid) {
				auto* created = RE::BSExtraData::Create<RE::ExtraUniqueID>();
				created->baseID = a_player->GetFormID();
				created->uniqueID = a_changes->GetNextUniqueID();
				a_xList->Add(created);
				uid = created;
			}
			return uid;
		}
	}

	std::vector<EventBridge::CarriedBaseCandidate> EventBridge::CollectCarriedRunewordBaseCandidates(bool a_ensureUniqueId)
	{
		std::vector<CarriedBaseCandidate> out;

		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player) {
			return out;
		}

		auto* changes = player->GetInventoryChanges();
		if (!changes || !changes->entryList) {
			return out;
		}

		const auto totals = player->GetInventoryCounts();

		for (auto* entry : *changes->entryList) {
			if (!entry || !entry->object || !IsCraftingBaseEligible(entry->object)) {
				continue;
			}

			std::int32_t total = entry->countDelta;
			if (const auto it = totals.find(entry->object); it != totals.end()) {
				total = it->second;
			}
			if (total <= 0) {
				continue;
			}

			std::int32_t inLists = 0;
			if (entry->extraLists) {
				for (auto* xList : *entry->extraLists) {
					if (!xList) {
						continue;
					}
					const auto listCount = ListCount(xList);
					inLists += listCount;

					// A list shared by several copies (ExtraCount > 1) cannot
					// take one unique ID without tying the copies together.
					// Skip it; equipping or dropping one copy separates it.
					const bool worn = IsWornList(xList);
					if (listCount > 1 && !worn) {
						continue;
					}

					auto* uid = a_ensureUniqueId ? EnsureUniqueId(xList, player, changes) : xList->GetByType<RE::ExtraUniqueID>();
					if (!uid) {
						continue;
					}
					out.push_back(CarriedBaseCandidate{
						.key = MakeInstanceKey(uid->baseID, uid->uniqueID),
						.equipped = worn,
						.stack = false,
						.count = 1u });
				}
			}

			if (const auto loose = total - inLists; loose > 0) {
				out.push_back(CarriedBaseCandidate{
					.key = MakeInstanceKey(entry->object->GetFormID(), 0u),
					.equipped = false,
					.stack = true,
					.count = static_cast<std::uint32_t>(loose) });
			}
		}

		std::sort(out.begin(), out.end(), [](const CarriedBaseCandidate& a, const CarriedBaseCandidate& b) {
			return a.key < b.key;
		});
		out.erase(std::unique(out.begin(), out.end(), [](const CarriedBaseCandidate& a, const CarriedBaseCandidate& b) {
			return a.key == b.key;
		}), out.end());
		return out;
	}

	std::optional<std::uint64_t> EventBridge::SplitCarriedStackInstance(RE::FormID a_objectFormID)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* changes = player ? player->GetInventoryChanges() : nullptr;
		if (!changes || !changes->entryList) {
			return std::nullopt;
		}

		const auto totals = player->GetInventoryCounts();
		for (auto* entry : *changes->entryList) {
			if (!entry || !entry->object || entry->object->GetFormID() != a_objectFormID) {
				continue;
			}
			if (!IsCraftingBaseEligible(entry->object)) {
				return std::nullopt;
			}

			std::int32_t total = entry->countDelta;
			if (const auto it = totals.find(entry->object); it != totals.end()) {
				total = it->second;
			}
			std::int32_t inLists = 0;
			if (entry->extraLists) {
				for (auto* xList : *entry->extraLists) {
					inLists += ListCount(xList);
				}
			}
			if (total - inLists <= 0) {
				return std::nullopt;
			}

			// A new list holding only a unique ID takes one plain copy out of
			// the stack; the entry's total count does not change.
			auto* xList = CreateEmptyExtraDataList(player->extraList);
			if (!xList) {
				return std::nullopt;
			}
			auto* uid = EnsureUniqueId(xList, player, changes);
			entry->AddExtraList(xList);
			SKSE::log::info("CalamityAffixes: split one {:08X} off a plain stack as instance {:08X}:{}",
				a_objectFormID, uid->baseID, uid->uniqueID);
			return MakeInstanceKey(uid->baseID, uid->uniqueID);
		}

		return std::nullopt;
	}

	const EventBridge::RunewordRecipe* EventBridge::ResolveCompletedRunewordRecipe(const InstanceAffixSlots& a_slots) const
	{
		const auto cappedCount = std::min<std::uint8_t>(a_slots.count, static_cast<std::uint8_t>(kMaxAffixesPerItem));
		for (std::uint8_t i = 0; i < cappedCount; ++i) {
			const auto token = a_slots.tokens[i];
			if (token == 0u) {
				continue;
			}

			const auto rwIt = _runewordState.recipeIndexByResultAffixToken.find(token);
			if (rwIt == _runewordState.recipeIndexByResultAffixToken.end() || rwIt->second >= _runewordState.recipes.size()) {
				continue;
			}

			const auto& recipe = _runewordState.recipes[rwIt->second];
			if (!HasRunewordRuntimeEffect(recipe)) {
				continue;
			}

			return std::addressof(recipe);
		}

		return nullptr;
	}

	const EventBridge::RunewordRecipe* EventBridge::ResolveCompletedRunewordRecipe(std::uint64_t a_instanceKey) const
	{
		const auto it = _instanceTrackingState.instanceAffixes.find(a_instanceKey);
		if (it == _instanceTrackingState.instanceAffixes.end()) {
			return nullptr;
		}

		return ResolveCompletedRunewordRecipe(it->second);
	}

	bool EventBridge::SelectRunewordBase(std::uint64_t a_instanceKey)
	{
		const std::scoped_lock lock(_stateMutex);
		if (!_configLoaded || a_instanceKey == 0u) {
			return false;
		}

		SanitizeRunewordState();

		// A stack row (unique ID 0) names an object: split one copy off first.
		if ((a_instanceKey & 0xFFFFu) == 0u) {
			const auto split = SplitCarriedStackInstance(static_cast<RE::FormID>(a_instanceKey >> 16));
			if (!split) {
				return false;
			}
			a_instanceKey = *split;
		}

		RE::InventoryEntryData* entry = nullptr;
		RE::ExtraDataList* xList = nullptr;
		if (!ResolvePlayerInventoryInstance(a_instanceKey, entry, xList) || !entry || !entry->object) {
			return false;
		}

		if (!IsCraftingBaseEligible(entry->object)) {
			return false;
		}
		const RunewordRecipe* completedRecipe = ResolveCompletedRunewordRecipe(a_instanceKey);

		_runewordState.selectedBaseKey = a_instanceKey;

		const auto candidates = CollectEquippedRunewordBaseCandidates(true);
		if (const auto cursor = ResolveRunewordBaseCycleCursor(candidates, a_instanceKey); cursor) {
			_runewordState.baseCycleCursor = *cursor;
		}

		if (completedRecipe) {
			_runewordState.instanceStates.erase(a_instanceKey);
		} else {
			auto& state = _runewordState.instanceStates[a_instanceKey];
			if (state.recipeToken == 0u) {
				if (const auto* recipe = GetCurrentRunewordRecipe()) {
					state.recipeToken = recipe->token;
				}
			}
		}

		const std::string selectedName = ResolveInventoryDisplayName(entry, xList);
		const auto* recipe = ResolveSelectedRunewordRecipe(a_instanceKey, completedRecipe);
		const auto baseType = ResolveInstanceLootType(a_instanceKey);

		std::string note = "Runeword Base: " + selectedName;
		if (recipe) {
			note.append(" | ");
			note.append(recipe->HudName());
			AppendRunewordSelectionRecommendation(note, *recipe, baseType);
		}

		EmitHudNotification(note.c_str());
		return true;
	}

	std::vector<EventBridge::RunewordBaseInventoryEntry> EventBridge::GetRunewordBaseInventoryEntries()
	{
		const std::scoped_lock lock(_stateMutex);
		std::vector<RunewordBaseInventoryEntry> entries;
		if (!_configLoaded) {
			return entries;
		}

		SanitizeRunewordState();
		const auto candidates = CollectCarriedRunewordBaseCandidates(true);
		entries.reserve(candidates.size());

		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* changes = player ? player->GetInventoryChanges() : nullptr;

		for (const auto& candidate : candidates) {
			const auto key = candidate.key;
			RE::InventoryEntryData* entry = nullptr;
			RE::ExtraDataList* xList = nullptr;
			if (candidate.stack) {
				if (changes && changes->entryList) {
					const auto objectId = static_cast<RE::FormID>(key >> 16);
					for (auto* e : *changes->entryList) {
						if (e && e->object && e->object->GetFormID() == objectId) {
							entry = e;
							break;
						}
					}
				}
				if (!entry) {
					continue;
				}
			} else if (!ResolvePlayerInventoryInstance(key, entry, xList) || !entry || !entry->object) {
				continue;
			}

			std::string baseName = ResolveInventoryDisplayName(entry, xList);
			std::string displayName = baseName;
			std::string runewordNameEn;
			std::string runewordNameKo;
			if (const auto* completed = ResolveCompletedRunewordRecipe(key)) {
				displayName.append(" [Runeword: ");
				displayName.append(completed->displayName);
				displayName.push_back(']');
				runewordNameEn = completed->displayNameEn;
				runewordNameKo = completed->displayNameKo;
			}

			entries.push_back(RunewordBaseInventoryEntry{
				.instanceKey = key,
				.displayName = std::move(displayName),
				.baseName = std::move(baseName),
				.runewordNameEn = std::move(runewordNameEn),
				.runewordNameKo = std::move(runewordNameKo),
				.selected = (_runewordState.selectedBaseKey && *_runewordState.selectedBaseKey == key),
				.equipped = candidate.equipped,
				.stack = candidate.stack,
				.count = candidate.count
			});
		}

		// Worn gear first, then by name; the view keeps this order.
		std::stable_sort(entries.begin(), entries.end(), [](const RunewordBaseInventoryEntry& a, const RunewordBaseInventoryEntry& b) {
			if (a.equipped != b.equipped) {
				return a.equipped;
			}
			return a.baseName < b.baseName;
		});

		return entries;
	}
}
