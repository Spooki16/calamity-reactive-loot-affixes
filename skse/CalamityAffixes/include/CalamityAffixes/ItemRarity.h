#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "CalamityAffixes/InstanceAffixSlots.h"

// PoE-style item state, phase 1 of the itemization rework: rarity, the
// identified / corrupted flags and the rune socket count of one tracked item.
//
// An item with no entry is a plain Normal item: identified, not corrupted, with
// its base socket count. Only items that differ from that are stored (co-save
// record IRAR), so the state of untouched gear costs nothing.
namespace CalamityAffixes
{
	enum class ItemRarity : std::uint8_t
	{
		kNormal = 0,
		kMagic = 1,
		kRare = 2,
	};

	inline constexpr std::uint8_t kItemRarityCount = 3u;

	inline constexpr std::uint8_t kMaxPrefixesPerItem = 3u;
	inline constexpr std::uint8_t kMaxSuffixesPerItem = 3u;
	static_assert(kMaxPrefixesPerItem + kMaxSuffixesPerItem == kMaxStoredRegularAffixesPerItem);

	// Every item has one socket; two-handed weapons and body armour have two.
	// Corruption can add one more.
	inline constexpr std::uint8_t kBaseSocketCount = 1u;
	inline constexpr std::uint8_t kLargeBaseSocketCount = 2u;
	inline constexpr std::uint8_t kMaxSocketCount = 3u;

	// Flag bits as stored in the co-save. Unknown bits are dropped on load.
	inline constexpr std::uint8_t kItemStateFlagUnidentified = 1u << 0u;
	inline constexpr std::uint8_t kItemStateFlagCorrupted = 1u << 1u;
	// Phase 5: made by the player at a forge (20% more mod quality).
	inline constexpr std::uint8_t kItemStateFlagCrafted = 1u << 2u;
	inline constexpr std::uint8_t kItemStateKnownFlags =
		kItemStateFlagUnidentified | kItemStateFlagCorrupted | kItemStateFlagCrafted;

	struct ItemState
	{
		ItemRarity rarity{ ItemRarity::kNormal };
		std::uint8_t flags{ 0u };
		// 0 means "the base socket count for this item type", resolved when the
		// item's type is known (phase 2). A stored non-zero value is explicit.
		std::uint8_t socketCount{ 0u };

		[[nodiscard]] constexpr bool operator==(const ItemState&) const noexcept = default;

		[[nodiscard]] constexpr bool IsIdentified() const noexcept
		{
			return (flags & kItemStateFlagUnidentified) == 0u;
		}

		[[nodiscard]] constexpr bool IsCorrupted() const noexcept
		{
			return (flags & kItemStateFlagCorrupted) != 0u;
		}

		[[nodiscard]] constexpr bool IsCrafted() const noexcept
		{
			return (flags & kItemStateFlagCrafted) != 0u;
		}

		// True when the entry carries nothing beyond the Normal default and so
		// need not be stored.
		[[nodiscard]] constexpr bool IsDefault() const noexcept
		{
			return rarity == ItemRarity::kNormal && flags == 0u && socketCount == 0u;
		}
	};

	[[nodiscard]] constexpr bool IsValidItemRarity(std::uint8_t a_value) noexcept
	{
		return a_value < kItemRarityCount;
	}

	[[nodiscard]] constexpr std::uint8_t MaxPrefixesForRarity(ItemRarity a_rarity) noexcept
	{
		switch (a_rarity) {
		case ItemRarity::kMagic:
			return 1u;
		case ItemRarity::kRare:
			return kMaxPrefixesPerItem;
		case ItemRarity::kNormal:
		default:
			return 0u;
		}
	}

	[[nodiscard]] constexpr std::uint8_t MaxSuffixesForRarity(ItemRarity a_rarity) noexcept
	{
		switch (a_rarity) {
		case ItemRarity::kMagic:
			return 1u;
		case ItemRarity::kRare:
			return kMaxSuffixesPerItem;
		case ItemRarity::kNormal:
		default:
			return 0u;
		}
	}

	[[nodiscard]] constexpr std::uint8_t MaxModsForRarity(ItemRarity a_rarity) noexcept
	{
		return static_cast<std::uint8_t>(MaxPrefixesForRarity(a_rarity) + MaxSuffixesForRarity(a_rarity));
	}

	// Magic rolls 1-2 mods, Rare 3-6, Normal none.
	[[nodiscard]] constexpr std::uint8_t MinModsForRarity(ItemRarity a_rarity) noexcept
	{
		switch (a_rarity) {
		case ItemRarity::kMagic:
			return 1u;
		case ItemRarity::kRare:
			return 3u;
		case ItemRarity::kNormal:
		default:
			return 0u;
		}
	}

	[[nodiscard]] constexpr bool CanHoldMods(
		ItemRarity a_rarity,
		std::uint8_t a_prefixes,
		std::uint8_t a_suffixes) noexcept
	{
		return a_prefixes <= MaxPrefixesForRarity(a_rarity) && a_suffixes <= MaxSuffixesForRarity(a_rarity);
	}

	[[nodiscard]] constexpr std::uint8_t BaseSocketCount(bool a_isTwoHandedOrBodyArmour) noexcept
	{
		return a_isTwoHandedOrBodyArmour ? kLargeBaseSocketCount : kBaseSocketCount;
	}

	[[nodiscard]] constexpr std::uint8_t ResolveSocketCount(const ItemState& a_state, bool a_isTwoHandedOrBodyArmour) noexcept
	{
		if (a_state.socketCount == 0u) {
			return BaseSocketCount(a_isTwoHandedOrBodyArmour);
		}
		return a_state.socketCount > kMaxSocketCount ? kMaxSocketCount : a_state.socketCount;
	}

	// Cleans a state read from a save or a debug command: unknown rarity becomes
	// Normal, unknown flag bits are dropped, and sockets are clamped. A Normal item
	// is always identified.
	[[nodiscard]] constexpr ItemState SanitizeItemState(std::uint8_t a_rarity, std::uint8_t a_flags, std::uint8_t a_sockets) noexcept
	{
		ItemState state{};
		state.rarity = IsValidItemRarity(a_rarity) ? static_cast<ItemRarity>(a_rarity) : ItemRarity::kNormal;
		state.flags = static_cast<std::uint8_t>(a_flags & kItemStateKnownFlags);
		if (state.rarity == ItemRarity::kNormal) {
			state.flags = static_cast<std::uint8_t>(state.flags & ~kItemStateFlagUnidentified);
		}
		state.socketCount = a_sockets > kMaxSocketCount ? kMaxSocketCount : a_sockets;
		return state;
	}

	// Rule from the design: unidentified gear can't be worn.
	[[nodiscard]] constexpr bool CanEquipItem(const ItemState& a_state) noexcept
	{
		return a_state.IsIdentified();
	}

	// Rule from the design: no currency works on a corrupted item.
	[[nodiscard]] constexpr bool CanApplyCurrency(const ItemState& a_state) noexcept
	{
		return !a_state.IsCorrupted();
	}

	// Two-handed melee weapons, bows and crossbows take two sockets. Takes the
	// RE::WEAPON_TYPE value: 5-6 two-handed melee, 7 bow, 9 crossbow.
	[[nodiscard]] constexpr bool IsLargeSocketWeaponType(std::uint8_t a_weaponType) noexcept
	{
		return a_weaponType == 5u || a_weaponType == 6u || a_weaponType == 7u || a_weaponType == 9u;
	}

	[[nodiscard]] constexpr std::string_view ItemRarityNameEn(ItemRarity a_rarity) noexcept
	{
		switch (a_rarity) {
		case ItemRarity::kMagic:
			return "Magic";
		case ItemRarity::kRare:
			return "Rare";
		case ItemRarity::kNormal:
		default:
			return "Normal";
		}
	}

	[[nodiscard]] constexpr std::string_view ItemRarityNameKo(ItemRarity a_rarity) noexcept
	{
		switch (a_rarity) {
		case ItemRarity::kMagic:
			return "마법";
		case ItemRarity::kRare:
			return "희귀";
		case ItemRarity::kNormal:
		default:
			return "일반";
		}
	}

	// One tooltip line describing the item's state, e.g. "Rare · Unidentified ·
	// 2 sockets". a_languageMode follows the panel: 0 English, 1 Korean, 2 both.
	// a_includeCorrupted: the tooltip shows Corrupted on its own red line at
	// the bottom (phase 3e) and passes false.
	[[nodiscard]] inline std::string BuildItemStateHeader(
		const ItemState& a_state,
		std::uint8_t a_resolvedSockets,
		int a_languageMode,
		bool a_includeCorrupted = true)
	{
		auto build = [&](bool a_korean) {
			std::string text(a_korean ? ItemRarityNameKo(a_state.rarity) : ItemRarityNameEn(a_state.rarity));
			if (!a_state.IsIdentified()) {
				text.append(a_korean ? " · 미확인" : " · Unidentified");
			}
			if (a_state.IsCrafted()) {
				text.append(a_korean ? " · 제작" : " · Crafted");
			}
			if (a_includeCorrupted && a_state.IsCorrupted()) {
				text.append(a_korean ? " · 타락" : " · Corrupted");
			}
			text.append(" · ");
			text.append(std::to_string(a_resolvedSockets));
			if (a_korean) {
				text.append("소켓");
			} else {
				text.append(a_resolvedSockets == 1u ? " socket" : " sockets");
			}
			return text;
		};
		switch (a_languageMode) {
		case 0:
			return build(false);
		case 1:
			return build(true);
		default:
			return build(true) + " / " + build(false);
		}
	}

	// Phase 4c: the rarity tag Calamity puts at the end of an item's name, so
	// the rarity shows in every menu ("Iron Sword** [Rare]"). Empty for Normal.
	[[nodiscard]] constexpr std::string_view ItemRarityNameTag(ItemRarity a_rarity) noexcept
	{
		switch (a_rarity) {
		case ItemRarity::kMagic:
			return " [Magic]";
		case ItemRarity::kRare:
			return " [Rare]";
		case ItemRarity::kNormal:
		default:
			return {};
		}
	}

	// The name without a trailing rarity tag (and the spaces before it).
	[[nodiscard]] constexpr std::string_view StripItemRarityNameTag(std::string_view a_name) noexcept
	{
		for (const auto tag : { std::string_view(" [Magic]"), std::string_view(" [Rare]") }) {
			if (a_name.size() >= tag.size() && a_name.substr(a_name.size() - tag.size()) == tag) {
				auto stripped = a_name.substr(0, a_name.size() - tag.size());
				while (!stripped.empty() && stripped.back() == ' ') {
					stripped.remove_suffix(1);
				}
				return stripped;
			}
		}
		return a_name;
	}
}
