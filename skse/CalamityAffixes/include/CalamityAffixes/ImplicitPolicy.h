#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "CalamityAffixes/ImplicitTable.generated.h"
#include "CalamityAffixes/ItemClassification.h"

// Itemization rework, phase 3a: which implicit an item has and how strong it is.
//
// The value comes from the item's material rung (its tier window) and its
// quality (vanilla tempering, shown as +4%..+20%). The arithmetic here must
// match tools/gen_implicits.py exactly: the script generated one spell per
// value this can return, and the plugin switches on the spell whose affix id
// ImplicitAffixId() names.
namespace CalamityAffixes
{
	// Material rung 0 (iron) .. 7 (daedric / dragon), from the tier window.
	[[nodiscard]] constexpr std::uint8_t ImplicitRungForTiers(TierWindow a_tiers) noexcept
	{
		if (a_tiers == kTiersIron) {
			return 0u;
		}
		if (a_tiers == kTiersSteel) {
			return 1u;
		}
		if (a_tiers == kTiersOrcish) {
			return 2u;
		}
		if (a_tiers == kTiersDwarven) {
			return 3u;
		}
		if (a_tiers == kTiersElven) {
			return 4u;
		}
		if (a_tiers == kTiersGlass) {
			return 5u;
		}
		if (a_tiers == kTiersEbony) {
			return 6u;
		}
		if (a_tiers == kTiersDaedric) {
			return 7u;
		}
		// Any other window: place it by its best tier on the same ladder.
		switch (a_tiers.best) {
		case 1u:
			return 7u;
		case 2u:
			return 6u;
		case 3u:
			return 5u;
		case 4u:
			return 3u;
		case 5u:
			return 2u;
		case 6u:
		case 7u:
			return 1u;
		default:
			return 0u;
		}
	}

	// Quality percent from the item's ExtraHealth (1.0 untempered, 1.1 Fine ...
	// 1.6 Legendary), snapped to the plan's steps.
	[[nodiscard]] constexpr std::uint8_t ImplicitQualityFromHealth(float a_health) noexcept
	{
		if (!(a_health >= 1.05f)) {
			return kImplicitQualitySteps[0];
		}
		if (a_health < 1.15f) {
			return kImplicitQualitySteps[1];
		}
		if (a_health < 1.25f) {
			return kImplicitQualitySteps[2];
		}
		if (a_health < 1.35f) {
			return kImplicitQualitySteps[3];
		}
		if (a_health < 1.45f) {
			return kImplicitQualitySteps[4];
		}
		if (a_health < 1.55f) {
			return kImplicitQualitySteps[5];
		}
		return kImplicitQualitySteps[6];
	}

	[[nodiscard]] constexpr std::int32_t ImplicitRungValue(std::int32_t a_low, std::int32_t a_high, std::uint8_t a_rung) noexcept
	{
		const std::int32_t span = static_cast<std::int32_t>(kImplicitMaterialRungs) - 1;
		const std::int32_t rung = a_rung > span ? span : static_cast<std::int32_t>(a_rung);
		return a_low + (2 * (a_high - a_low) * rung + span) / (2 * span);
	}

	[[nodiscard]] constexpr std::int32_t ImplicitApplyQuality(std::int32_t a_value, std::uint8_t a_qualityPct) noexcept
	{
		return (a_value * (100 + static_cast<std::int32_t>(a_qualityPct)) + 50) / 100;
	}

	[[nodiscard]] constexpr const ImplicitDefinition* FindImplicitDefinition(ImplicitKey a_key) noexcept
	{
		for (const auto& definition : kImplicitDefinitions) {
			if (definition.key == a_key) {
				return &definition;
			}
		}
		return nullptr;
	}

	// Which implicit an item gets. Weapon implicits marked onHit (phase 3c)
	// are applied in the damage hook (ImplicitHitPolicy.h), not as a spell.
	// Rings and amulets pick one of three by FormID so a given base is stable.
	[[nodiscard]] constexpr ImplicitKey ImplicitKeyFor(const ItemClassification& a_class, std::uint32_t a_formId) noexcept
	{
		switch (a_class.itemClass) {
		case ItemClass::kWeapon:
			switch (a_class.weapon) {
			case WeaponKind::kDagger:
				return ImplicitKey::k_dagger_crit;
			case WeaponKind::kStaff:
				return ImplicitKey::k_staff_spell_cost;
			case WeaponKind::kBow:
				return ImplicitKey::k_bow_draw_speed;
			case WeaponKind::kSword:
				return ImplicitKey::k_sword_power_damage;
			case WeaponKind::kWarAxe:
				return ImplicitKey::k_war_axe_bleed;
			case WeaponKind::kMace:
				return ImplicitKey::k_mace_armor_pen;
			case WeaponKind::kGreatsword:
				return ImplicitKey::k_greatsword_power_stamina;
			case WeaponKind::kBattleaxe:
				return ImplicitKey::k_battleaxe_bleed;
			case WeaponKind::kWarhammer:
				return ImplicitKey::k_warhammer_stagger;
			case WeaponKind::kCrossbow:
				return ImplicitKey::k_crossbow_armor_pen;
			default:
				return ImplicitKey::kNone;
			}
		case ItemClass::kArmor:
			switch (a_class.armorSlot) {
			case ArmorSlot::kBody:
				switch (a_class.armorClass) {
				case ArmorClass::kHeavy:
					return ImplicitKey::k_heavy_body;
				case ArmorClass::kLight:
					return ImplicitKey::k_light_body;
				case ArmorClass::kRobes:
					return ImplicitKey::k_robes_body;
				case ArmorClass::kClothes:
					return ImplicitKey::k_clothes_body;
				case ArmorClass::kNone:
				default:
					return ImplicitKey::kNone;
				}
			case ArmorSlot::kHelmet:
				return ImplicitKey::k_helmet;
			case ArmorSlot::kGauntlets:
				return ImplicitKey::k_gauntlets;
			case ArmorSlot::kBoots:
				return ImplicitKey::k_boots;
			case ArmorSlot::kShield:
				return ImplicitKey::k_shield;
			case ArmorSlot::kNone:
			default:
				return ImplicitKey::kNone;
			}
		case ItemClass::kJewellery:
			switch (a_class.jewellery) {
			case JewelleryKind::kRing:
				switch (a_formId % 3u) {
				case 0u:
					return ImplicitKey::k_ring_fire;
				case 1u:
					return ImplicitKey::k_ring_frost;
				default:
					return ImplicitKey::k_ring_shock;
				}
			case JewelleryKind::kAmulet:
				switch (a_formId % 3u) {
				case 0u:
					return ImplicitKey::k_amulet_health;
				case 1u:
					return ImplicitKey::k_amulet_stamina;
				default:
					return ImplicitKey::k_amulet_magicka;
				}
			case JewelleryKind::kCirclet:
				return ImplicitKey::k_circlet_spell_cost;
			case JewelleryKind::kNone:
			default:
				return ImplicitKey::kNone;
			}
		case ItemClass::kUnknown:
		default:
			return ImplicitKey::kNone;
		}
	}

	struct ResolvedImplicit
	{
		const ImplicitDefinition* definition{ nullptr };
		std::int32_t value{ 0 };
		std::uint8_t qualityPct{ 0u };
	};

	[[nodiscard]] constexpr std::optional<ResolvedImplicit> ResolveImplicit(
		const ItemClassification& a_class,
		std::uint32_t a_formId,
		float a_health) noexcept
	{
		const auto* definition = FindImplicitDefinition(ImplicitKeyFor(a_class, a_formId));
		if (!definition) {
			return std::nullopt;
		}
		const auto quality = ImplicitQualityFromHealth(a_health);
		const auto base = ImplicitRungValue(definition->low, definition->high, ImplicitRungForTiers(a_class.tiers));
		return ResolvedImplicit{ definition, ImplicitApplyQuality(base, quality), quality };
	}

	// The internal affix id gen_implicits.py gave this value's entry.
	[[nodiscard]] inline std::string ImplicitAffixId(const ResolvedImplicit& a_implicit)
	{
		std::string id("internal_implicit_");
		id.append(a_implicit.definition->id);
		id.push_back('_');
		id.append(std::to_string(a_implicit.value));
		return id;
	}

	// Tooltip text, e.g. "+12% Magic Resistance". a_languageMode: 0 English,
	// 1 Korean, 2 both.
	[[nodiscard]] inline std::string ImplicitText(const ResolvedImplicit& a_implicit, int a_languageMode)
	{
		auto fill = [&](std::string_view a_template) {
			std::string text(a_template);
			if (const auto pos = text.find("{v}"); pos != std::string::npos) {
				text.replace(pos, 3, std::to_string(a_implicit.value));
			}
			return text;
		};
		switch (a_languageMode) {
		case 0:
			return fill(a_implicit.definition->textEn);
		case 1:
			return fill(a_implicit.definition->textKo);
		default:
			return fill(a_implicit.definition->textKo) + " / " + fill(a_implicit.definition->textEn);
		}
	}
}
