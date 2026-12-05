#pragma once

// Building per-item extra data by hand (phase 3b split, phase 4 drops).

#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>

#include <compare>
#include <cstring>

namespace CalamityAffixes
{
	// CommonLibSSE-NG declares ExtraDataList() but does not define it, and on
	// 1.6.629+ the list starts with a vtable pointer. Build an empty list on the
	// game heap the way the game lays it out: zeroed, the vtable copied from a
	// live list, and a zeroed presence bitfield. RE::calloc is plain malloc
	// (it does not zero); a stale lock word once made the list's
	// BSReadWriteLock spin forever (the phase 3d freeze).
	[[nodiscard]] inline RE::ExtraDataList* CreateEmptyExtraDataList(const RE::ExtraDataList& a_liveTemplate)
	{
		const bool virtualList =
			REL::Module::get().version().compare(SKSE::RUNTIME_SSE_1_6_629) != std::strong_ordering::less;
		const std::size_t size = virtualList ? 0x20u : 0x18u;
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

	// The list's unique ID, adding one owned by a_ownerFormID when it has none.
	inline RE::ExtraUniqueID* EnsureInventoryUniqueId(
		RE::ExtraDataList* a_xList,
		RE::FormID a_ownerFormID,
		RE::InventoryChanges* a_changes)
	{
		auto* uid = a_xList->GetByType<RE::ExtraUniqueID>();
		if (!uid) {
			auto* created = RE::BSExtraData::Create<RE::ExtraUniqueID>();
			created->baseID = a_ownerFormID;
			created->uniqueID = a_changes->GetNextUniqueID();
			a_xList->Add(created);
			uid = created;
		}
		return uid;
	}
}
