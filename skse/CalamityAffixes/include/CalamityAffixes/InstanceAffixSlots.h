#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace CalamityAffixes
{
	// Crafting cap of the current (2.3.x) identify / unlock-slot rules. The
	// itemization rework replaces those rules with rarity-based limits
	// (ItemRarity.h); until it does, crafting keeps using this cap.
	static constexpr std::size_t kMaxRegularAffixesPerItem = 3;
	// Storage capacity: a Rare item holds up to 3 prefixes + 3 suffixes.
	static constexpr std::size_t kMaxStoredRegularAffixesPerItem = 6;
	static constexpr std::size_t kMaxRunewordAffixesPerItem = 1;
	static_assert(kMaxRegularAffixesPerItem <= kMaxStoredRegularAffixesPerItem);
	// Slot model: runeword(1) + stored regular affixes(6) = total(7).
	static constexpr std::size_t kMaxAffixesPerItem =
		kMaxStoredRegularAffixesPerItem + kMaxRunewordAffixesPerItem;
	// The 2.3.x save layout (IAXF v7) stored 4 tokens per item.
	static constexpr std::size_t kLegacyV7AffixesPerItem = 4;

	struct InstanceAffixSlots
	{
		std::array<std::uint64_t, kMaxAffixesPerItem> tokens{};
		std::uint8_t count = 0;

		[[nodiscard]] constexpr auto begin() const noexcept { return tokens.begin(); }
		[[nodiscard]] constexpr auto end() const noexcept { return tokens.begin() + count; }

		[[nodiscard]] constexpr bool HasToken(std::uint64_t a_token) const noexcept
		{
			for (std::uint8_t i = 0; i < count; ++i) {
				if (tokens[i] == a_token) {
					return true;
				}
			}
			return false;
		}

		constexpr bool AddToken(std::uint64_t a_token) noexcept
		{
			if (a_token == 0u) {
				return false;
			}
			if (count >= kMaxAffixesPerItem) {
				return false;
			}
			if (HasToken(a_token)) {
				return false;
			}
			tokens[count] = a_token;
			++count;
			return true;
		}

		constexpr bool PromoteTokenToPrimary(std::uint64_t a_token) noexcept
		{
			if (a_token == 0u) {
				return false;
			}

			std::uint8_t existingIndex = count;
			for (std::uint8_t i = 0; i < count; ++i) {
				if (tokens[i] == a_token) {
					existingIndex = i;
					break;
				}
			}

			// Token already at position 0 — only valid when we actually found it (count > 0).
			if (existingIndex == 0u && count > 0u) {
				return true;
			}

			if (existingIndex < count) {
				const auto matched = tokens[existingIndex];
				for (std::uint8_t i = existingIndex; i > 0; --i) {
					tokens[i] = tokens[i - 1u];
				}
				tokens[0] = matched;
				return true;
			}

			if (count >= kMaxAffixesPerItem) {
				return false;
			}

			for (std::uint8_t i = count; i > 0; --i) {
				tokens[i] = tokens[i - 1u];
			}
			tokens[0] = a_token;
			++count;
			return true;
		}

		[[nodiscard]] constexpr std::uint64_t GetPrimary() const noexcept
		{
			return (count > 0) ? tokens[0] : 0u;
		}

		constexpr void Clear() noexcept
		{
			tokens.fill(0u);
			count = 0;
		}

		constexpr bool RemoveToken(std::uint64_t a_token) noexcept
		{
			if (a_token == 0u) {
				return false;
			}
			for (std::uint8_t i = 0; i < count; ++i) {
				if (tokens[i] == a_token) {
					for (std::uint8_t j = i; j + 1u < count; ++j) {
						tokens[j] = tokens[j + 1u];
					}
					tokens[count - 1u] = 0u;
					--count;
					return true;
				}
			}
			return false;
		}

		constexpr void ReplaceAll(std::uint64_t a_singleToken) noexcept
		{
			Clear();
			if (a_singleToken != 0u) {
				tokens[0] = a_singleToken;
				count = 1;
			}
		}
	};
}
