#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include <RE/Skyrim.h>

#include "CalamityAffixes/ImplicitPolicy.h"
#include "CalamityAffixes/ItemClassification.h"

// Reads a weapon or armour form into ItemClassificationInput and classifies it.
// Kept apart from ItemClassification.h so the policy stays testable without
// the game headers.
namespace CalamityAffixes
{
	namespace detail
	{
		inline void CollectKeywordNames(const RE::BGSKeywordForm* a_form, std::vector<std::string_view>& a_out)
		{
			if (!a_form || !a_form->keywords) {
				return;
			}
			a_out.reserve(a_out.size() + a_form->numKeywords);
			for (std::uint32_t i = 0; i < a_form->numKeywords; ++i) {
				const auto* keyword = a_form->keywords[i];
				if (!keyword) {
					continue;
				}
				// A keyword keeps its own editor ID in memory; this reads the
				// field directly rather than through the engine's lookups.
				const char* editorId = keyword->formEditorID.c_str();
				if (editorId && editorId[0] != '\0') {
					a_out.emplace_back(editorId);
				}
			}
		}
	}

	[[nodiscard]] inline ItemClassification ClassifyItemForm(const RE::TESBoundObject* a_object)
	{
		if (!a_object) {
			return {};
		}

		ItemClassificationInput input{};
		std::vector<std::string_view> keywords;

		if (const auto* weapon = a_object->As<RE::TESObjectWEAP>()) {
			input.isWeapon = true;
			input.weaponType = static_cast<std::uint8_t>(weapon->GetWeaponType());
			detail::CollectKeywordNames(weapon, keywords);
		} else if (const auto* armor = a_object->As<RE::TESObjectARMO>()) {
			input.isArmor = true;
			input.armorType = static_cast<std::uint8_t>(armor->GetArmorType());
			input.bipedSlots = static_cast<std::uint32_t>(armor->GetSlotMask());
			detail::CollectKeywordNames(armor, keywords);
		} else {
			return {};
		}

		input.goldValue = a_object->GetGoldValue();
		if (const char* name = a_object->GetName()) {
			input.name = name;
		}
		input.keywords = keywords;
		return ClassifyItem(input);
	}

	// The implicit of one inventory stack: its base decides the implicit and
	// the stack's tempering (ExtraHealth) decides the quality.
	[[nodiscard]] inline std::optional<ResolvedImplicit> ResolveItemImplicit(
		const RE::TESBoundObject* a_object,
		const RE::ExtraDataList* a_xList)
	{
		if (!a_object) {
			return std::nullopt;
		}
		float health = 1.0f;
		if (a_xList) {
			if (const auto* extraHealth = a_xList->GetByType<RE::ExtraHealth>()) {
				health = extraHealth->health;
			}
		}
		return ResolveImplicit(ClassifyItemForm(a_object), a_object->GetFormID(), health);
	}
}
