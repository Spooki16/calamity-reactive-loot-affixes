#include "CalamityAffixes/ItemClassification.h"

#include <array>
#include <string_view>

using namespace CalamityAffixes;

namespace
{
	inline constexpr std::array<std::string_view, 2> kSteelGreatswordKeywords{ "WeapTypeGreatsword", "WeapMaterialSteel" };
	inline constexpr std::array<std::string_view, 2> kWarhammerKeywords{ "WeapTypeWarhammer", "WeapMaterialDwarven" };
	inline constexpr std::array<std::string_view, 2> kBattleaxeKeywords{ "WeapTypeBattleaxe", "WeapMaterialIron" };
	inline constexpr std::array<std::string_view, 2> kDaedricCuirassKeywords{ "ArmorCuirass", "ArmorMaterialDaedric" };
	inline constexpr std::array<std::string_view, 1> kStaffKeywords{ "WeapTypeStaff" };
	inline constexpr std::array<std::string_view, 2> kRingKeywords{ "ClothingRing", "ArmorJewelry" };
	inline constexpr std::array<std::string_view, 2> kCircletKeywords{ "ClothingCirclet", "ArmorJewelry" };
	inline constexpr std::array<std::string_view, 1> kLowerCaseMaterial{ "weapmaterialglass" };
	inline constexpr std::array<std::string_view, 2> kTwoMaterials{ "WeapMaterialIron", "WeapMaterialDaedric" };
	inline constexpr std::array<std::string_view, 2> kVampireArmorKeywords{ "ArmorMaterialLeather", "DLC1ArmorMaterialVampire" };
}

// --- Weapons ---

static_assert([] {
	const auto c = ClassifyItem({ .isWeapon = true, .weaponType = 5u, .keywords = kSteelGreatswordKeywords });
	return c.itemClass == ItemClass::kWeapon && c.weapon == WeaponKind::kGreatsword &&
	       c.tiers == kTiersSteel && !c.tiersFromGoldValue && c.largeSocketBase && c.materialNameEn == "Steel";
}(),
	"Steel greatsword: steel tiers, two sockets");

static_assert(ClassifyItem({ .isWeapon = true, .weaponType = 6u, .keywords = kWarhammerKeywords }).weapon == WeaponKind::kWarhammer);
static_assert(ClassifyItem({ .isWeapon = true, .weaponType = 6u, .keywords = kBattleaxeKeywords }).weapon == WeaponKind::kBattleaxe);
static_assert(ClassifyItem({ .isWeapon = true, .weaponType = 2u }).weapon == WeaponKind::kDagger);
static_assert(!ClassifyItem({ .isWeapon = true, .weaponType = 2u }).largeSocketBase, "One-handed weapons take one socket");
static_assert(ClassifyItem({ .isWeapon = true, .weaponType = 7u }).largeSocketBase, "Bows take two sockets");
static_assert(ClassifyItem({ .isWeapon = true, .weaponType = 9u }).weapon == WeaponKind::kCrossbow);
static_assert(!ClassifyItem({ .isWeapon = true, .weaponType = 0u }).IsKnown(), "Fists are not gear");

static_assert([] {
	const auto c = ClassifyItem({ .isWeapon = true, .weaponType = 8u, .goldValue = 700, .keywords = kStaffKeywords });
	return c.weapon == WeaponKind::kStaff && c.tiersFromGoldValue && c.tiers == kTiersElven;
}(),
	"A staff with no material falls back to value tiers");

static_assert(ClassifyItem({ .isWeapon = true, .weaponType = 1u, .keywords = kLowerCaseMaterial }).tiers == kTiersGlass,
	"Keyword matching ignores case");
static_assert(ClassifyItem({ .isWeapon = true, .weaponType = 1u, .keywords = kTwoMaterials }).tiers == kTiersDaedric,
	"With two material keywords the strongest wins");
static_assert([] {
	const auto c = ClassifyItem({ .isArmor = true, .armorType = kArmorTypeLight, .bipedSlots = kBipedBody, .keywords = kVampireArmorKeywords });
	return c.tiers == kTiersElven && c.materialNameEn == "Vampire";
}(),
	"Vampire armour is vampire, not leather (found in game, phase 2 test)");

// --- Armour ---

static_assert([] {
	const auto c = ClassifyItem({ .isArmor = true, .armorType = kArmorTypeHeavy, .bipedSlots = kBipedBody, .keywords = kDaedricCuirassKeywords });
	return c.itemClass == ItemClass::kArmor && c.armorClass == ArmorClass::kHeavy && c.armorSlot == ArmorSlot::kBody &&
	       c.tiers == kTiersDaedric && c.largeSocketBase;
}(),
	"Daedric cuirass: heavy body, T4-T1, two sockets");

static_assert(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeLight, .bipedSlots = kBipedHead | kBipedHair }).armorSlot == ArmorSlot::kHelmet);
static_assert(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeLight, .bipedSlots = kBipedHands }).armorSlot == ArmorSlot::kGauntlets);
static_assert(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeHeavy, .bipedSlots = kBipedFeet }).armorSlot == ArmorSlot::kBoots);
static_assert(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeHeavy, .bipedSlots = kBipedShield }).armorSlot == ArmorSlot::kShield);
static_assert(!ClassifyItem({ .isArmor = true, .armorType = kArmorTypeLight, .bipedSlots = kBipedShield }).largeSocketBase);

static_assert(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedBody, .name = "Novice Robes" }).armorClass == ArmorClass::kRobes);
static_assert(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedHead | kBipedHair, .name = "Black Mage Hood" }).armorClass == ArmorClass::kRobes);
static_assert(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedBody, .name = "Fine Clothes" }).armorClass == ArmorClass::kClothes);
static_assert(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedFeet, .name = "Mage Robe Boots" }).armorClass == ArmorClass::kClothes,
	"Only body and head pieces can be robes");
static_assert(!ClassifyItem({ .isArmor = true, .armorType = kArmorTypeLight, .bipedSlots = 1u << 13u }).IsKnown(), "Slotless decorations are not gear");

// --- Jewellery ---

static_assert([] {
	const auto c = ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedRing, .goldValue = 30, .keywords = kRingKeywords });
	return c.itemClass == ItemClass::kJewellery && c.jewellery == JewelleryKind::kRing && c.tiersFromGoldValue && c.tiers == kTiersIron && !c.largeSocketBase;
}(),
	"A silver ring is jewellery with value tiers");

static_assert(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedAmulet }).jewellery == JewelleryKind::kAmulet);
static_assert(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedCirclet }).jewellery == JewelleryKind::kCirclet);
static_assert(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeClothing, .bipedSlots = kBipedCirclet | kBipedHair, .keywords = kCircletKeywords }).jewellery == JewelleryKind::kCirclet,
	"Circlets that also claim the hair slot are still jewellery");
static_assert(ClassifyItem({ .isArmor = true, .armorType = kArmorTypeLight, .bipedSlots = kBipedHead | kBipedCirclet }).itemClass == ItemClass::kArmor,
	"A helmet that hides circlets is a helmet");

// --- Tier windows ---

static_assert(kTiersIron.Contains(10u) && kTiersIron.Contains(8u) && !kTiersIron.Contains(7u));
static_assert(kTiersDaedric.Contains(1u) && !kTiersDaedric.Contains(5u));
static_assert(TierWindowForGoldValue(0) == kTiersIron);
static_assert(TierWindowForGoldValue(99999) == kTiersDaedric);

// The plan's anchor points.
static_assert(kTiersIron == TierWindow{ 8u, 10u });
static_assert(kTiersSteel == TierWindow{ 6u, 10u });
static_assert(kTiersDwarven == TierWindow{ 4u, 8u });

// Every material window is a valid range inside T1-T10.
static_assert([] {
	for (const auto& entry : kMaterialEntries) {
		if (entry.tiers.best < kBestTier || entry.tiers.worst > kWorstTier || entry.tiers.best > entry.tiers.worst ||
			entry.keyword.empty() || entry.nameEn.empty()) {
			return false;
		}
	}
	return true;
}());
