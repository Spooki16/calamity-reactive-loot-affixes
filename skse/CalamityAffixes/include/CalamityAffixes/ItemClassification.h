#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

// Itemization rework, phase 2: what an item is. Pure logic, no game types: the
// plugin fills ItemClassificationInput from the form (ItemClassificationRuntime)
// and everything here is testable on the host.
//
// The result drives later phases: the item type picks the affix pool, the
// material picks the tier window, and the socket base picks 1 or 2 sockets.
namespace CalamityAffixes
{
	enum class ItemClass : std::uint8_t
	{
		kUnknown = 0,
		kWeapon,
		kArmor,
		kJewellery,
	};

	enum class WeaponKind : std::uint8_t
	{
		kNone = 0,
		kSword,
		kDagger,
		kWarAxe,
		kMace,
		kGreatsword,
		kBattleaxe,
		kWarhammer,
		kBow,
		kCrossbow,
		kStaff,
	};

	enum class ArmorClass : std::uint8_t
	{
		kNone = 0,
		kHeavy,
		kLight,
		kClothes,
		kRobes,
	};

	enum class ArmorSlot : std::uint8_t
	{
		kNone = 0,
		kHelmet,
		kBody,
		kGauntlets,
		kBoots,
		kShield,
	};

	enum class JewelleryKind : std::uint8_t
	{
		kNone = 0,
		kRing,
		kAmulet,
		kCirclet,
	};

	// Tiers run T10 (weakest) to T1 (strongest). A window is inclusive:
	// iron is { best = 8, worst = 10 }, i.e. T10-T8.
	struct TierWindow
	{
		std::uint8_t best{ 10u };
		std::uint8_t worst{ 10u };

		[[nodiscard]] constexpr bool operator==(const TierWindow&) const noexcept = default;

		[[nodiscard]] constexpr bool Contains(std::uint8_t a_tier) const noexcept
		{
			return a_tier >= best && a_tier <= worst;
		}
	};

	inline constexpr std::uint8_t kBestTier = 1u;
	inline constexpr std::uint8_t kWorstTier = 10u;

	// One material keyword and the tiers it unlocks. The ladder follows the
	// itemization plan: iron T10-T8, steel T10-T6, orcish T9-T5, dwarven T8-T4,
	// elven T7-T4, glass T6-T3, ebony and stalhrim T5-T2, daedric and dragon
	// T4-T1. Other vanilla and DLC materials sit next to their closest match.
	struct MaterialEntry
	{
		std::string_view keyword;
		std::string_view nameEn;
		TierWindow tiers;
	};

	inline constexpr TierWindow kTiersIron{ 8u, 10u };
	inline constexpr TierWindow kTiersSteel{ 6u, 10u };
	inline constexpr TierWindow kTiersOrcish{ 5u, 9u };
	inline constexpr TierWindow kTiersDwarven{ 4u, 8u };
	inline constexpr TierWindow kTiersElven{ 4u, 7u };
	inline constexpr TierWindow kTiersGlass{ 3u, 6u };
	inline constexpr TierWindow kTiersEbony{ 2u, 5u };
	inline constexpr TierWindow kTiersDaedric{ 1u, 4u };

	inline constexpr std::array kMaterialEntries{
		// Weapons
		MaterialEntry{ "WeapMaterialWood", "Wood", kTiersIron },
		MaterialEntry{ "WeapMaterialIron", "Iron", kTiersIron },
		MaterialEntry{ "WeapMaterialDraugr", "Ancient Nord", kTiersSteel },
		MaterialEntry{ "WeapMaterialSteel", "Steel", kTiersSteel },
		MaterialEntry{ "WeapMaterialImperial", "Imperial", kTiersSteel },
		MaterialEntry{ "WeapMaterialSilver", "Silver", kTiersSteel },
		MaterialEntry{ "WeapMaterialDraugrHoned", "Honed Ancient Nord", kTiersOrcish },
		MaterialEntry{ "WeapMaterialFalmer", "Falmer", kTiersOrcish },
		MaterialEntry{ "WeapMaterialOrcish", "Orcish", kTiersOrcish },
		MaterialEntry{ "WeapMaterialDwarven", "Dwarven", kTiersDwarven },
		MaterialEntry{ "WeapMaterialFalmerHoned", "Honed Falmer", kTiersDwarven },
		MaterialEntry{ "WeapMaterialElven", "Elven", kTiersElven },
		MaterialEntry{ "DLC2WeaponMaterialNordic", "Nordic", kTiersElven },
		MaterialEntry{ "WeapMaterialGlass", "Glass", kTiersGlass },
		MaterialEntry{ "WeapMaterialEbony", "Ebony", kTiersEbony },
		MaterialEntry{ "DLC2WeaponMaterialStalhrim", "Stalhrim", kTiersEbony },
		MaterialEntry{ "WeapMaterialDaedric", "Daedric", kTiersDaedric },
		MaterialEntry{ "DLC1WeapMaterialDragonbone", "Dragonbone", kTiersDaedric },
		// Armour
		MaterialEntry{ "ArmorMaterialHide", "Hide", kTiersIron },
		MaterialEntry{ "ArmorMaterialIron", "Iron", kTiersIron },
		MaterialEntry{ "ArmorMaterialIronBanded", "Banded Iron", kTiersIron },
		MaterialEntry{ "ArmorMaterialStormcloak", "Stormcloak", kTiersIron },
		MaterialEntry{ "ArmorMaterialLeather", "Leather", kTiersSteel },
		MaterialEntry{ "ArmorMaterialStudded", "Studded", kTiersSteel },
		MaterialEntry{ "ArmorMaterialImperialLight", "Imperial", kTiersSteel },
		MaterialEntry{ "ArmorMaterialImperialStudded", "Imperial Studded", kTiersSteel },
		MaterialEntry{ "ArmorMaterialImperialHeavy", "Imperial", kTiersSteel },
		MaterialEntry{ "ArmorMaterialBearStormcloak", "Stormcloak Officer", kTiersSteel },
		MaterialEntry{ "ArmorMaterialForsworn", "Forsworn", kTiersSteel },
		MaterialEntry{ "ArmorMaterialMS02Forsworn", "Forsworn", kTiersSteel },
		MaterialEntry{ "ArmorMaterialSteel", "Steel", kTiersSteel },
		MaterialEntry{ "DLC1ArmorMaterialHunter", "Hunter", kTiersSteel },
		MaterialEntry{ "ArmorMaterialSteelPlate", "Steel Plate", kTiersOrcish },
		MaterialEntry{ "ArmorMaterialOrcish", "Orcish", kTiersOrcish },
		MaterialEntry{ "ArmorMaterialThievesGuild", "Thieves Guild", kTiersOrcish },
		MaterialEntry{ "ArmorMaterialPenitus", "Penitus Oculatus", kTiersOrcish },
		MaterialEntry{ "DLC1ArmorMaterialDawnguard", "Dawnguard", kTiersOrcish },
		MaterialEntry{ "DLC2ArmorMaterialBonemoldLight", "Bonemold", kTiersOrcish },
		MaterialEntry{ "DLC2ArmorMaterialBonemoldHeavy", "Bonemold", kTiersOrcish },
		MaterialEntry{ "ArmorMaterialDwarven", "Dwarven", kTiersDwarven },
		MaterialEntry{ "ArmorMaterialScaled", "Scaled", kTiersDwarven },
		MaterialEntry{ "ArmorMaterialBlades", "Blades", kTiersDwarven },
		MaterialEntry{ "ArmorDarkBrotherhood", "Dark Brotherhood", kTiersDwarven },
		MaterialEntry{ "ArmorMaterialThievesGuildLeader", "Guild Master", kTiersElven },
		MaterialEntry{ "ArmorMaterialElven", "Elven", kTiersElven },
		MaterialEntry{ "ArmorMaterialElvenGilded", "Elven Gilded", kTiersElven },
		MaterialEntry{ "DLC1ArmorMaterialVampire", "Vampire", kTiersElven },
		MaterialEntry{ "DLC2ArmorMaterialChitinLight", "Chitin", kTiersElven },
		MaterialEntry{ "DLC2ArmorMaterialChitinHeavy", "Chitin", kTiersElven },
		MaterialEntry{ "ArmorMaterialGlass", "Glass", kTiersGlass },
		MaterialEntry{ "DLC1ArmorMaterialFalmerHardened", "Falmer Hardened", kTiersGlass },
		MaterialEntry{ "DLC1ArmorMaterialFalmerHeavy", "Falmer Heavy", kTiersGlass },
		MaterialEntry{ "DLC2ArmorMaterialNordicLight", "Nordic Carved", kTiersGlass },
		MaterialEntry{ "DLC2ArmorMaterialNordicHeavy", "Nordic Carved", kTiersGlass },
		MaterialEntry{ "ArmorNightingale", "Nightingale", kTiersEbony },
		MaterialEntry{ "ArmorMaterialEbony", "Ebony", kTiersEbony },
		MaterialEntry{ "DLC2ArmorMaterialStalhrimLight", "Stalhrim", kTiersEbony },
		MaterialEntry{ "DLC2ArmorMaterialStalhrimHeavy", "Stalhrim", kTiersEbony },
		MaterialEntry{ "ArmorMaterialDaedric", "Daedric", kTiersDaedric },
		MaterialEntry{ "ArmorMaterialDragonscale", "Dragonscale", kTiersDaedric },
		MaterialEntry{ "ArmorMaterialDragonplate", "Dragonplate", kTiersDaedric },
	};

	// Items with no recognised material (robes, jewellery, most mod-added gear
	// without vanilla keywords) get a window from their base gold value.
	struct ValueTierStep
	{
		std::int32_t maxValue;
		TierWindow tiers;
	};

	inline constexpr std::array kValueTierSteps{
		ValueTierStep{ 50, kTiersIron },
		ValueTierStep{ 150, kTiersSteel },
		ValueTierStep{ 300, kTiersOrcish },
		ValueTierStep{ 600, kTiersDwarven },
		ValueTierStep{ 1200, kTiersElven },
		ValueTierStep{ 2500, kTiersGlass },
		ValueTierStep{ 5000, kTiersEbony },
	};

	[[nodiscard]] constexpr TierWindow TierWindowForGoldValue(std::int32_t a_value) noexcept
	{
		for (const auto& step : kValueTierSteps) {
			if (a_value <= step.maxValue) {
				return step.tiers;
			}
		}
		return kTiersDaedric;
	}

	// RE::BGSBipedObjectForm::BipedObjectSlot bits used here.
	inline constexpr std::uint32_t kBipedHead = 1u << 0u;
	inline constexpr std::uint32_t kBipedHair = 1u << 1u;
	inline constexpr std::uint32_t kBipedBody = 1u << 2u;
	inline constexpr std::uint32_t kBipedHands = 1u << 3u;
	inline constexpr std::uint32_t kBipedAmulet = 1u << 5u;
	inline constexpr std::uint32_t kBipedRing = 1u << 6u;
	inline constexpr std::uint32_t kBipedFeet = 1u << 7u;
	inline constexpr std::uint32_t kBipedShield = 1u << 9u;
	inline constexpr std::uint32_t kBipedLongHair = 1u << 11u;
	inline constexpr std::uint32_t kBipedCirclet = 1u << 12u;

	// RE::BGSBipedObjectForm::ArmorType values.
	inline constexpr std::uint8_t kArmorTypeLight = 0u;
	inline constexpr std::uint8_t kArmorTypeHeavy = 1u;
	inline constexpr std::uint8_t kArmorTypeClothing = 2u;

	struct ItemClassificationInput
	{
		bool isWeapon{ false };
		bool isArmor{ false };
		std::uint8_t weaponType{ 0u };   // RE::WEAPON_TYPE
		std::uint8_t armorType{ 0u };    // RE::BGSBipedObjectForm::ArmorType
		std::uint32_t bipedSlots{ 0u };  // RE::BGSBipedObjectForm::BipedObjectSlot mask
		std::int32_t goldValue{ 0 };
		std::string_view name{};
		std::span<const std::string_view> keywords{};
	};

	struct ItemClassification
	{
		ItemClass itemClass{ ItemClass::kUnknown };
		WeaponKind weapon{ WeaponKind::kNone };
		ArmorClass armorClass{ ArmorClass::kNone };
		ArmorSlot armorSlot{ ArmorSlot::kNone };
		JewelleryKind jewellery{ JewelleryKind::kNone };
		std::string_view materialNameEn{};  // empty when no material keyword matched
		TierWindow tiers{};
		bool tiersFromGoldValue{ false };
		bool largeSocketBase{ false };

		[[nodiscard]] constexpr bool IsKnown() const noexcept { return itemClass != ItemClass::kUnknown; }
	};

	namespace detail
	{
		[[nodiscard]] constexpr char LowerAscii(char a_char) noexcept
		{
			return (a_char >= 'A' && a_char <= 'Z') ? static_cast<char>(a_char - 'A' + 'a') : a_char;
		}

		[[nodiscard]] constexpr bool EqualsIgnoreCase(std::string_view a_left, std::string_view a_right) noexcept
		{
			if (a_left.size() != a_right.size()) {
				return false;
			}
			for (std::size_t i = 0; i < a_left.size(); ++i) {
				if (LowerAscii(a_left[i]) != LowerAscii(a_right[i])) {
					return false;
				}
			}
			return true;
		}

		[[nodiscard]] constexpr bool ContainsIgnoreCase(std::string_view a_text, std::string_view a_pattern) noexcept
		{
			if (a_pattern.empty() || a_pattern.size() > a_text.size()) {
				return a_pattern.empty();
			}
			for (std::size_t i = 0; i + a_pattern.size() <= a_text.size(); ++i) {
				if (EqualsIgnoreCase(a_text.substr(i, a_pattern.size()), a_pattern)) {
					return true;
				}
			}
			return false;
		}

		[[nodiscard]] constexpr bool HasKeyword(std::span<const std::string_view> a_keywords, std::string_view a_keyword) noexcept
		{
			for (const auto keyword : a_keywords) {
				if (EqualsIgnoreCase(keyword, a_keyword)) {
					return true;
				}
			}
			return false;
		}
	}

	[[nodiscard]] constexpr const MaterialEntry* FindMaterial(std::span<const std::string_view> a_keywords) noexcept
	{
		// Some items carry two material keywords, e.g. vampire armour is tagged
		// both leather and vampire. The strongest window wins (best tier first,
		// then worst tier); table order only breaks exact ties.
		const MaterialEntry* found = nullptr;
		for (const auto& entry : kMaterialEntries) {
			if (!detail::HasKeyword(a_keywords, entry.keyword)) {
				continue;
			}
			if (!found || entry.tiers.best < found->tiers.best ||
				(entry.tiers.best == found->tiers.best && entry.tiers.worst < found->tiers.worst)) {
				found = &entry;
			}
		}
		return found;
	}

	[[nodiscard]] constexpr WeaponKind ClassifyWeaponKind(
		std::uint8_t a_weaponType,
		std::span<const std::string_view> a_keywords) noexcept
	{
		// RE::WEAPON_TYPE: 1 sword, 2 dagger, 3 war axe, 4 mace, 5 greatsword,
		// 6 battleaxe or warhammer, 7 bow, 8 staff, 9 crossbow.
		switch (a_weaponType) {
		case 1u:
			return WeaponKind::kSword;
		case 2u:
			return WeaponKind::kDagger;
		case 3u:
			return WeaponKind::kWarAxe;
		case 4u:
			return WeaponKind::kMace;
		case 5u:
			return WeaponKind::kGreatsword;
		case 6u:
			// Battleaxes and warhammers share a weapon type; the vanilla type
			// keyword tells them apart.
			return detail::HasKeyword(a_keywords, "WeapTypeWarhammer") ? WeaponKind::kWarhammer : WeaponKind::kBattleaxe;
		case 7u:
			return WeaponKind::kBow;
		case 8u:
			return WeaponKind::kStaff;
		case 9u:
			return WeaponKind::kCrossbow;
		default:
			return WeaponKind::kNone;
		}
	}

	[[nodiscard]] constexpr ItemClassification ClassifyItem(const ItemClassificationInput& a_input) noexcept
	{
		ItemClassification result{};

		if (a_input.isWeapon) {
			result.weapon = ClassifyWeaponKind(a_input.weaponType, a_input.keywords);
			if (result.weapon == WeaponKind::kNone) {
				return result;  // fists and unknown types are not gear
			}
			result.itemClass = ItemClass::kWeapon;
			result.largeSocketBase = result.weapon == WeaponKind::kGreatsword ||
			                         result.weapon == WeaponKind::kBattleaxe ||
			                         result.weapon == WeaponKind::kWarhammer ||
			                         result.weapon == WeaponKind::kBow ||
			                         result.weapon == WeaponKind::kCrossbow;
		} else if (a_input.isArmor) {
			const auto slots = a_input.bipedSlots;
			const bool wornPiece = (slots & (kBipedBody | kBipedHands | kBipedFeet | kBipedShield)) != 0u;
			const bool headPiece = (slots & (kBipedHead | kBipedHair | kBipedLongHair)) != 0u;

			if (!wornPiece && !headPiece && (slots & (kBipedRing | kBipedAmulet | kBipedCirclet)) != 0u) {
				result.itemClass = ItemClass::kJewellery;
				result.jewellery = (slots & kBipedRing) != 0u   ? JewelleryKind::kRing :
				                   (slots & kBipedAmulet) != 0u ? JewelleryKind::kAmulet :
				                                                  JewelleryKind::kCirclet;
			} else if (!wornPiece && headPiece && (slots & kBipedCirclet) != 0u &&
			           a_input.armorType == kArmorTypeClothing &&
			           detail::HasKeyword(a_input.keywords, "ClothingCirclet")) {
				// Vanilla circlets also claim the hair slots.
				result.itemClass = ItemClass::kJewellery;
				result.jewellery = JewelleryKind::kCirclet;
			} else if (wornPiece || headPiece) {
				result.itemClass = ItemClass::kArmor;
				result.armorSlot = (slots & kBipedBody) != 0u   ? ArmorSlot::kBody :
				                   (slots & kBipedShield) != 0u ? ArmorSlot::kShield :
				                   (slots & kBipedHands) != 0u  ? ArmorSlot::kGauntlets :
				                   (slots & kBipedFeet) != 0u   ? ArmorSlot::kBoots :
				                                                  ArmorSlot::kHelmet;
				switch (a_input.armorType) {
				case kArmorTypeHeavy:
					result.armorClass = ArmorClass::kHeavy;
					break;
				case kArmorTypeLight:
					result.armorClass = ArmorClass::kLight;
					break;
				default: {
					// Vanilla mage robes and hoods carry no keyword of their own,
					// so the name decides. Robes can't be shields or gauntlets.
					const bool robeSlot = result.armorSlot == ArmorSlot::kBody || result.armorSlot == ArmorSlot::kHelmet;
					const bool robeName = detail::ContainsIgnoreCase(a_input.name, "robe") ||
					                      detail::ContainsIgnoreCase(a_input.name, "hood") ||
					                      detail::ContainsIgnoreCase(a_input.name, "cowl");
					result.armorClass = (robeSlot && robeName) ? ArmorClass::kRobes : ArmorClass::kClothes;
					break;
				}
				}
				result.largeSocketBase = result.armorSlot == ArmorSlot::kBody;
			} else {
				return result;  // skins, decorations and slotless armour are not gear
			}
		} else {
			return result;
		}

		if (const auto* material = FindMaterial(a_input.keywords)) {
			result.materialNameEn = material->nameEn;
			result.tiers = material->tiers;
		} else {
			result.tiers = TierWindowForGoldValue(a_input.goldValue);
			result.tiersFromGoldValue = true;
		}
		return result;
	}

	[[nodiscard]] constexpr std::string_view WeaponKindNameEn(WeaponKind a_kind) noexcept
	{
		switch (a_kind) {
		case WeaponKind::kSword:
			return "Sword";
		case WeaponKind::kDagger:
			return "Dagger";
		case WeaponKind::kWarAxe:
			return "War Axe";
		case WeaponKind::kMace:
			return "Mace";
		case WeaponKind::kGreatsword:
			return "Greatsword";
		case WeaponKind::kBattleaxe:
			return "Battleaxe";
		case WeaponKind::kWarhammer:
			return "Warhammer";
		case WeaponKind::kBow:
			return "Bow";
		case WeaponKind::kCrossbow:
			return "Crossbow";
		case WeaponKind::kStaff:
			return "Staff";
		case WeaponKind::kNone:
		default:
			return "None";
		}
	}

	[[nodiscard]] constexpr std::string_view ArmorClassNameEn(ArmorClass a_class) noexcept
	{
		switch (a_class) {
		case ArmorClass::kHeavy:
			return "Heavy";
		case ArmorClass::kLight:
			return "Light";
		case ArmorClass::kClothes:
			return "Clothes";
		case ArmorClass::kRobes:
			return "Robes";
		case ArmorClass::kNone:
		default:
			return "None";
		}
	}

	[[nodiscard]] constexpr std::string_view ArmorSlotNameEn(ArmorSlot a_slot) noexcept
	{
		switch (a_slot) {
		case ArmorSlot::kHelmet:
			return "Helmet";
		case ArmorSlot::kBody:
			return "Body";
		case ArmorSlot::kGauntlets:
			return "Gauntlets";
		case ArmorSlot::kBoots:
			return "Boots";
		case ArmorSlot::kShield:
			return "Shield";
		case ArmorSlot::kNone:
		default:
			return "None";
		}
	}

	[[nodiscard]] constexpr std::string_view JewelleryKindNameEn(JewelleryKind a_kind) noexcept
	{
		switch (a_kind) {
		case JewelleryKind::kRing:
			return "Ring";
		case JewelleryKind::kAmulet:
			return "Amulet";
		case JewelleryKind::kCirclet:
			return "Circlet";
		case JewelleryKind::kNone:
		default:
			return "None";
		}
	}

	// Debug / log text, e.g. "Greatsword · Steel · T10-T6 · 2 sockets" or
	// "Body · Robes · value tiers T8-T4 · 2 sockets".
	[[nodiscard]] inline std::string DescribeClassification(const ItemClassification& a_class)
	{
		std::string text;
		switch (a_class.itemClass) {
		case ItemClass::kWeapon:
			text.append(WeaponKindNameEn(a_class.weapon));
			break;
		case ItemClass::kArmor:
			text.append(ArmorClassNameEn(a_class.armorClass));
			text.push_back(' ');
			text.append(ArmorSlotNameEn(a_class.armorSlot));
			break;
		case ItemClass::kJewellery:
			text.append(JewelleryKindNameEn(a_class.jewellery));
			break;
		case ItemClass::kUnknown:
		default:
			return "Not gear";
		}

		text.append(" · ");
		if (a_class.tiersFromGoldValue) {
			text.append("no material, value tiers ");
		} else {
			text.append(a_class.materialNameEn);
			text.push_back(' ');
		}
		text.push_back('T');
		text.append(std::to_string(a_class.tiers.worst));
		text.append("-T");
		text.append(std::to_string(a_class.tiers.best));
		text.append(" · ");
		text.append(a_class.largeSocketBase ? "2 sockets" : "1 socket");
		return text;
	}
}
