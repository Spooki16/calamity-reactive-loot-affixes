#include "CalamityAffixes/EventBridge.h"
#include "CalamityAffixes/ModTokens.h"
#include "CalamityAffixes/ItemClassificationRuntime.h"
#include "CalamityAffixes/LootUiGuards.h"
#include "CalamityAffixes/ProcChancePolicy.h"
#include "EventBridge.Loot.Runeword.SummaryText.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace CalamityAffixes
{
	namespace
	{
		[[nodiscard]] bool IsPreviewItemSource(std::string_view a_source) noexcept
		{
			return a_source == "barter" || a_source == "container" || a_source == "gift";
		}

		[[nodiscard]] bool IsSynthesizedRunewordAffixId(std::string_view a_affixId) noexcept
		{
			if (a_affixId.size() < 5 || a_affixId.substr(a_affixId.size() - 5) != "_auto") {
				return false;
			}

			// Synthesized runtime runewords are currently emitted as rw_*_auto.
			// Keep runeword_*_auto for backward compatibility with legacy/generated ids.
			return a_affixId.rfind("rw_", 0) == 0 || a_affixId.rfind("runeword_", 0) == 0;
		}
	}

	namespace
	{
		// Phase 3e: tooltip lines the view draws specially start with \x01, a
		// tag and '|': SEP (a separator), DMG (weapon damage), ENC
		// (enchantment), RUNE (runeword) and CORR (corrupted). tooltip.js.
		[[nodiscard]] std::string MarkedTooltipLine(std::string_view a_tag, std::string_view a_text)
		{
			std::string line("\x01");
			line.append(a_tag);
			line.push_back('|');
			line.append(a_text);
			return line;
		}

		// The item's enchantment, one line per effect ("Fire Damage 10").
		[[nodiscard]] std::vector<std::string> TooltipEnchantmentLines(
			const RE::TESBoundObject* a_object,
			const RE::ExtraDataList* a_xList)
		{
			std::vector<std::string> lines;
			const RE::EnchantmentItem* enchantment = nullptr;
			if (a_xList) {
				if (const auto* extra = a_xList->GetByType<RE::ExtraEnchantment>()) {
					enchantment = extra->enchantment;
				}
			}
			if (!enchantment && a_object) {
				if (const auto* enchantable = a_object->As<RE::TESEnchantableForm>()) {
					enchantment = enchantable->formEnchanting;
				}
			}
			if (!enchantment) {
				return lines;
			}
			for (const auto* effect : enchantment->effects) {
				if (!effect || !effect->baseEffect) {
					continue;
				}
				// Effects flagged hidden (helper "dummy" effects other mods use
				// to drive scripts) are not shown, as in the vanilla menus.
				if (effect->baseEffect->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kHideInUI)) {
					continue;
				}
				const char* name = effect->baseEffect->GetFullName();
				if (!name || !*name) {
					continue;
				}
				std::string text(name);
				const float magnitude = effect->effectItem.magnitude;
				if (magnitude > 0.0f) {
					text.push_back(' ');
					text.append(std::to_string(static_cast<long>(magnitude + 0.5f)));
				}
				lines.push_back(MarkedTooltipLine("ENC", text));
			}
			if (lines.empty()) {
				if (const char* name = enchantment->GetFullName(); name && *name) {
					lines.push_back(MarkedTooltipLine("ENC", name));
				}
			}
			return lines;
		}

		// Joins non-empty blocks with a separator line between them.
		[[nodiscard]] std::string JoinTooltipBlocks(const std::vector<std::string>& a_blocks)
		{
			std::string out;
			for (const auto& block : a_blocks) {
				if (block.empty()) {
					continue;
				}
				if (!out.empty()) {
					out.push_back('\n');
					out.append(MarkedTooltipLine("SEP", ""));
					out.push_back('\n');
				}
				out.append(block);
			}
			return out;
		}

		void AppendTooltipLine(std::string& a_block, std::string_view a_line)
		{
			if (a_line.empty()) {
				return;
			}
			if (!a_block.empty()) {
				a_block.push_back('\n');
			}
			a_block.append(a_line);
		}
	}

	std::optional<std::string> EventBridge::GetInstanceAffixTooltip(
		const RE::InventoryEntryData* a_item,
		std::string_view a_selectedDisplayName,
		int a_uiLanguageMode,
		std::string_view a_itemSource,
		RE::FormID a_sourceContainerFormID,
		std::uint64_t a_preferredInstanceKey)
	{
		const std::scoped_lock lock(_stateMutex);
		if (!_configLoaded) {
			return std::nullopt;
		}
		if (!a_item) {
			return std::nullopt;
		}

		// Itemization phase 3a: a plain stack (no extra data, or none with a
		// unique ID) still shows its implicit, at quality 0 or the stack's own.
		auto implicitOnlyTooltip = [&](const RE::ExtraDataList* a_xList) -> std::optional<std::string> {
			const auto implicit = ResolveItemImplicit(a_item->object, a_xList);
			if (!implicit) {
				return std::nullopt;
			}
			std::string line = (a_uiLanguageMode == 1 ? "고유: " : "Implicit: ") + ImplicitText(*implicit, a_uiLanguageMode);
			if (implicit->qualityPct > 0u) {
				line.append(a_uiLanguageMode == 1 ? " (품질 +" : " (quality +");
				line.append(std::to_string(implicit->qualityPct));
				line.append("%)");
			}
			std::string enchantments;
			for (const auto& enchantmentLine : TooltipEnchantmentLines(a_item->object, a_xList)) {
				AppendTooltipLine(enchantments, enchantmentLine);
			}
			return JoinTooltipBlocks({ enchantments, line });
		};

		if (!a_item->extraLists) {
			return implicitOnlyTooltip(nullptr);
		}

		std::optional<LootItemType> itemType{};
		if (a_item->object && a_item->object->As<RE::TESObjectWEAP>()) {
			itemType = LootItemType::kWeapon;
		} else if (a_item->object && a_item->object->As<RE::TESObjectARMO>()) {
			itemType = LootItemType::kArmor;
		}

		// Preview-time synthetic affix rolls are disabled by policy.
		// Tooltip now surfaces only already-materialized instance data.
		const bool allowPreview = ShouldEnableSyntheticLootPreviewTooltip() &&
			itemType.has_value() &&
			IsPreviewItemSource(a_itemSource) &&
			IsLootObjectEligibleForAffixes(a_item->object);
		(void)a_sourceContainerFormID;

		struct TooltipCandidate
		{
			std::uint64_t instanceKey{ 0u };
			std::uint64_t primaryToken{ 0u };
			std::string rowName{};
			InstanceAffixSlots slots{};
			ItemState itemState{};
			bool hasItemState{ false };
			std::string implicitLine{};
			std::string damageLine{};
			std::vector<std::string> enchantmentLines{};
			bool preview{ false };
			bool worn{ false };
		};

		// Base socket count: two for two-handed weapons, bows, crossbows and body
		// armour, one for everything else.
		bool largeSocketBase = false;
		if (const auto* weapon = a_item->object ? a_item->object->As<RE::TESObjectWEAP>() : nullptr) {
			largeSocketBase = IsLargeSocketWeaponType(static_cast<std::uint8_t>(weapon->GetWeaponType()));
		} else if (const auto* armor = a_item->object ? a_item->object->As<RE::TESObjectARMO>() : nullptr) {
			largeSocketBase = armor->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kBody);
		}

		std::vector<TooltipCandidate> candidates;
		for (auto* xList : *a_item->extraLists) {
			if (!xList) {
				continue;
			}

			auto* uid = xList->GetByType<RE::ExtraUniqueID>();
			if (!uid && allowPreview) {
				auto* player = RE::PlayerCharacter::GetSingleton();
				auto* changes = player ? player->GetInventoryChanges() : nullptr;
				if (changes) {
					auto* created = RE::BSExtraData::Create<RE::ExtraUniqueID>();
					if (created) {
						created->baseID = a_sourceContainerFormID != 0u ?
							a_sourceContainerFormID : player->GetFormID();
						created->uniqueID = changes->GetNextUniqueID();
						xList->Add(created);
						uid = created;
					}
				}
			}

			if (!uid) {
				continue;
			}

			const auto key = MakeInstanceKey(uid->baseID, uid->uniqueID);

			TooltipCandidate candidate{};
			candidate.instanceKey = key;
			candidate.preview = false;
			candidate.worn = xList->HasType<RE::ExtraWorn>() || xList->HasType<RE::ExtraWornLeft>();
			candidate.slots.Clear();

			if (const auto mappedIt = _instanceTrackingState.instanceAffixes.find(key); mappedIt != _instanceTrackingState.instanceAffixes.end()) {
				candidate.slots = mappedIt->second;
			}
			if (const auto stateIt = _instanceTrackingState.itemStates.find(key); stateIt != _instanceTrackingState.itemStates.end()) {
				candidate.itemState = stateIt->second;
				candidate.hasItemState = true;
			}
			// Itemization phase 3a: every weapon, armour piece and piece of
			// jewellery shows its implicit, with this stack's quality applied.
			if (const auto implicit = ResolveItemImplicit(a_item->object, xList)) {
				candidate.implicitLine = (a_uiLanguageMode == 1 ? "고유: " : "Implicit: ") + ImplicitText(*implicit, a_uiLanguageMode);
				if (implicit->qualityPct > 0u) {
					candidate.implicitLine.append(a_uiLanguageMode == 1 ? " (품질 +" : " (quality +");
					candidate.implicitLine.append(std::to_string(implicit->qualityPct));
					candidate.implicitLine.append("%)");
				}
			}

			candidate.enchantmentLines = TooltipEnchantmentLines(a_item->object, xList);

			// Phase 3e: a weapon's damage with its local mods, as a marked line
			// the view draws with a colour per damage type (tooltip.js).
			if (candidate.slots.count > 0 && a_item->object->As<RE::TESObjectWEAP>()) {
				WeaponModTotals weaponMods{};
				PlayerModTotals unusedPlayerMods{};
				AccumulateSlotMods(candidate.slots, weaponMods, unusedPlayerMods);
				if (weaponMods.ChangesDamage()) {
					auto* player = RE::PlayerCharacter::GetSingleton();
					const float base = player ? player->GetDamage(const_cast<RE::InventoryEntryData*>(a_item)) : 0.0f;
					const auto damage = ApplyWeaponModsToDamage(base, weaponMods);
					auto rounded = [](float a_value) {
						return std::to_string(static_cast<long>(a_value + 0.5f));
					};
					candidate.damageLine = std::string("\x01" "DMG|") + rounded(damage.physical) + "|" + rounded(damage.fire) + "|" +
						rounded(damage.frost) + "|" + rounded(damage.shock);
				}
			}

			if (candidate.slots.count == 0 && allowPreview) {
				if (const auto* previewSlots = FindLootPreviewSlots(key)) {
					candidate.slots = *previewSlots;
					candidate.preview = true;
				} else if (const auto generatedPreview = BuildLootPreviewAffixSlots(
					key,
					*itemType,
					detail::ResolveWeaponSubtype(a_item->object->As<RE::TESObjectWEAP>()));
					generatedPreview.has_value()) {
					RememberLootPreviewSlots(key, *generatedPreview);
					if (const auto* storedPreview = FindLootPreviewSlots(key)) {
						candidate.slots = *storedPreview;
						candidate.preview = true;
					}
				}
			}

			// For normal runtime candidates, skip items without mapped slots.
			// For preview mode, keep zero-slot candidates so users can see "no affix" before pickup.
			// Items with a rarity state (e.g. an unidentified Rare) are kept too.
			if (candidate.slots.count == 0 && !candidate.preview && !candidate.hasItemState && candidate.implicitLine.empty() &&
				candidate.enchantmentLines.empty()) {
				continue;
			}

			candidate.primaryToken = candidate.slots.GetPrimary();
			const char* rowNameRaw = xList->GetDisplayName(a_item->object);
			candidate.rowName = rowNameRaw ? rowNameRaw : "";
			candidates.push_back(std::move(candidate));
		}

		if (candidates.empty()) {
			const RE::ExtraDataList* firstList = nullptr;
			for (auto* xList : *a_item->extraLists) {
				if (xList) {
					firstList = xList;
					break;
				}
			}
			return implicitOnlyTooltip(firstList);
		}

		auto formatAffixDetail = [
			this,
			a_uiLanguageMode,
			itemType
		](const AffixRuntime& a_affix, std::size_t a_affixIndex, const TooltipCandidate& a_candidate) -> std::string {
			std::string detail;
			const auto* state = FindInstanceRuntimeState(a_candidate.instanceKey, a_affix.token);
			const auto& action = a_affix.action;

			if (action.modeCycleEnabled && !action.modeCycleSpells.empty()) {
				const bool adaptiveManualMode =
					(action.type == ActionType::kCastSpellAdaptiveElement) && action.modeCycleManualOnly;
				const auto modeCount = adaptiveManualMode ?
					static_cast<std::uint32_t>(action.modeCycleSpells.size() + 1u) :
					static_cast<std::uint32_t>(action.modeCycleSpells.size());
				const std::uint32_t idx = modeCount > 0u ? ((state ? state->modeIndex : 0u) % modeCount) : 0u;

				auto labelAt = [&](std::size_t a_index, bool a_korean) -> std::string {
					const auto& localized = a_korean ? action.modeCycleLabelsKo : action.modeCycleLabelsEn;
					if (a_index < localized.size() && !localized[a_index].empty()) {
						return localized[a_index];
					}
					if (a_index < action.modeCycleLabels.size()) {
						return action.modeCycleLabels[a_index];
					}
					return {};
				};
				auto modeText = [&](bool a_korean) {
					std::string text(a_korean ? "모드 " : "Mode ");
					if (adaptiveManualMode && idx == 0u) {
						text.append(a_korean ? "자동" : "Auto");
					} else {
						const std::size_t labelIdx = adaptiveManualMode ?
							static_cast<std::size_t>(idx - 1u) :
							static_cast<std::size_t>(idx);
						if (const auto label = labelAt(labelIdx, a_korean); !label.empty()) {
							text.append(label);
						} else {
							const auto displayIndex = adaptiveManualMode ? idx : (idx + 1u);
							const auto displayCount = adaptiveManualMode ?
								static_cast<std::uint32_t>(action.modeCycleSpells.size()) :
								modeCount;
							text.append(std::to_string(displayIndex));
							text.push_back('/');
							text.append(std::to_string(displayCount));
						}
					}
					if (action.modeCycleManualOnly) {
						text.append(a_korean ? " (수동)" : " (Manual)");
					}
					return text;
				};
				switch (a_uiLanguageMode) {
				case 0:
					detail.append(modeText(false));
					break;
				case 1:
					detail.append(modeText(true));
					break;
				default: {
					const auto ko = modeText(true);
					const auto en = modeText(false);
					detail.append(ko);
					if (en != ko) {
						detail.append(" / ");
						detail.append(en);
					}
					break;
				}
				}
			}

			auto formatFloat1 = [](float a_value) {
				char buf[32]{};
				std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(a_value));
				return std::string(buf);
			};

			auto triggerTextEn = [](Trigger a_trigger) -> std::string_view {
				switch (a_trigger) {
				case Trigger::kHit:
					return "On hit";
				case Trigger::kIncomingHit:
					return "On taking a hit";
				case Trigger::kDotApply:
					return "On DoT apply";
				case Trigger::kKill:
					return "On kill";
				case Trigger::kLowHealth:
					return "On low health";
				}
				return "On trigger";
			};

			auto triggerTextKo = [](Trigger a_trigger) -> std::string_view {
				switch (a_trigger) {
				case Trigger::kHit:
					return "적중 시";
				case Trigger::kIncomingHit:
					return "피격 시";
				case Trigger::kDotApply:
					return "지속 피해 적용 시";
				case Trigger::kKill:
					return "처치 시";
				case Trigger::kLowHealth:
					return "저체력 시";
				}
				return "트리거 시";
			};

			auto formatNumberCompact = [&](float a_value) {
				std::string text = formatFloat1(a_value);
				if (text.size() >= 2 && text.compare(text.size() - 2, 2, ".0") == 0) {
					text.erase(text.size() - 2);
				}
				return text;
			};

			auto maxSpellDurationSeconds = [](RE::SpellItem* a_spell) {
				if (!a_spell) {
					return 0.0f;
				}
				float maxDuration = 0.0f;
				for (const auto* effect : a_spell->effects) {
					if (!effect || effect->effectItem.duration == 0u) {
						continue;
					}
					maxDuration = std::max(maxDuration, static_cast<float>(effect->effectItem.duration));
				}
				return maxDuration;
			};

			auto actionDurationSeconds = [&](const Action& a_action) {
				switch (a_action.type) {
				case ActionType::kCastSpell:
					return maxSpellDurationSeconds(a_action.spell);
				case ActionType::kCastOnCrit:
					return maxSpellDurationSeconds(a_action.spell);
				case ActionType::kCastSpellAdaptiveElement: {
					float maxDuration = 0.0f;
					if (a_action.adaptiveFire) {
						maxDuration = std::max(maxDuration, maxSpellDurationSeconds(a_action.adaptiveFire));
					}
					if (a_action.adaptiveFrost) {
						maxDuration = std::max(maxDuration, maxSpellDurationSeconds(a_action.adaptiveFrost));
					}
					if (a_action.adaptiveShock) {
						maxDuration = std::max(maxDuration, maxSpellDurationSeconds(a_action.adaptiveShock));
					}
					return maxDuration;
				}
				case ActionType::kSpawnTrap:
					if (a_action.trapTtl > std::chrono::milliseconds::zero()) {
						return static_cast<float>(a_action.trapTtl.count()) / 1000.0f;
					}
					return maxSpellDurationSeconds(a_action.spell);
				default:
					return 0.0f;
				}
			};

			auto spellNameOr = [](RE::SpellItem* a_spell, std::string_view a_fallback) {
				if (!a_spell) {
					return std::string(a_fallback);
				}
				const char* rawName = a_spell->GetName();
				if (!rawName || rawName[0] == '\0') {
					return std::string(a_fallback);
				}
				return std::string(rawName);
			};

			auto buildRunewordAutoSummary = [&](const AffixRuntime& a_autoAffix) -> std::string {
				if (!IsSynthesizedRunewordAffixId(a_autoAffix.id)) {
					return {};
				}

				RunewordSummary::BaseType baseType = RunewordSummary::BaseType::kUnknown;
				if (itemType.has_value()) {
					baseType = (*itemType == LootItemType::kWeapon) ?
					               RunewordSummary::BaseType::kWeapon :
					               RunewordSummary::BaseType::kArmor;
				}

				std::string_view recipeId = a_autoAffix.id;
				if (recipeId.size() > 5 && recipeId.substr(recipeId.size() - 5) == "_auto") {
					recipeId = recipeId.substr(0, recipeId.size() - 5);
				}
				const auto summaryKey = RunewordSummary::ResolveEffectSummaryKey(recipeId, baseType);

				const auto chancePct = std::clamp(a_autoAffix.procChancePct, 0.0f, 100.0f);
				const auto icdSec = static_cast<float>(a_autoAffix.icd.count()) / 1000.0f;
				const auto perTargetIcdSec = static_cast<float>(a_autoAffix.perTargetIcd.count()) / 1000.0f;
				const auto durationSec = actionDurationSeconds(a_autoAffix.action);

				std::string effectEn;
				std::string effectKo;
				switch (a_autoAffix.action.type) {
				case ActionType::kCastSpell: {
					const auto spellName = spellNameOr(a_autoAffix.action.spell, "Spell");
					if (a_autoAffix.action.applyToSelf) {
						effectEn = "Self-cast " + spellName;
						effectKo = "자신에게 " + spellName + " 시전";
					} else {
						effectEn = "Cast " + spellName;
						effectKo = "대상에게 " + spellName + " 시전";
					}
					break;
				}
				case ActionType::kCastSpellAdaptiveElement: {
					std::vector<std::string_view> elemsEn;
					std::vector<std::string_view> elemsKo;
					if (a_autoAffix.action.adaptiveFire) {
						elemsEn.push_back("Fire");
						elemsKo.push_back("화염");
					}
					if (a_autoAffix.action.adaptiveFrost) {
						elemsEn.push_back("Frost");
						elemsKo.push_back("냉기");
					}
					if (a_autoAffix.action.adaptiveShock) {
						elemsEn.push_back("Shock");
						elemsKo.push_back("번개");
					}

					auto joinElems = [](const std::vector<std::string_view>& a_values) {
						std::string out;
						for (std::size_t i = 0; i < a_values.size(); ++i) {
							if (i > 0) {
								out.append("/");
							}
							out.append(a_values[i]);
						}
						return out;
					};

					const auto elemEn = joinElems(elemsEn);
					const auto elemKo = joinElems(elemsKo);
					effectEn = elemEn.empty() ? "Adaptive elemental cast" : ("Adaptive elemental cast (" + elemEn + ")");
					effectKo = elemKo.empty() ? "적응형 원소 시전" : ("적응형 원소 시전 (" + elemKo + ")");
					break;
				}
				case ActionType::kSpawnTrap: {
					const auto spellName = spellNameOr(a_autoAffix.action.spell, "Trap");
					effectEn = "Deploy trap: " + spellName;
					effectKo = "함정 설치: " + spellName;
					break;
				}
				default:
					effectEn = "Auto-generated runeword effect";
					effectKo = "자동 생성된 룬워드 효과";
					break;
				}

				std::string headerEn;
				headerEn.append(triggerTextEn(a_autoAffix.trigger));
				headerEn.push_back(' ');
				if (chancePct > 0.0f) {
					headerEn.append(formatNumberCompact(chancePct));
					headerEn.append("% chance to ");
				} else {
					headerEn.append("Always ");
				}
				const auto mappedEn = RunewordSummary::ActionSummaryTextEnByKey(summaryKey);
				if (!mappedEn.empty()) {
					headerEn.append(mappedEn);
				} else if (!effectEn.empty()) {
					headerEn.append(effectEn);
				} else {
					headerEn.append("trigger an effect");
				}
				if (icdSec > 0.0f) {
					headerEn.append(" (Cooldown ");
					headerEn.append(formatNumberCompact(icdSec));
					headerEn.append("s)");
				}
				if (perTargetIcdSec > 0.0f) {
					headerEn.append(" (Per-target cooldown ");
					headerEn.append(formatNumberCompact(perTargetIcdSec));
					headerEn.append("s)");
				}
				if (durationSec > 0.0f &&
					!RunewordSummary::StatesDurationSeconds(mappedEn, formatNumberCompact(durationSec), "s")) {
					headerEn.append(" (Duration ");
					headerEn.append(formatNumberCompact(durationSec));
					headerEn.append("s)");
				}

				std::string headerKo;
				headerKo.append(triggerTextKo(a_autoAffix.trigger));
				headerKo.push_back(' ');
				if (chancePct > 0.0f) {
					headerKo.append(formatNumberCompact(chancePct));
					headerKo.append("% 확률로 ");
				} else {
					headerKo.append("항상 ");
				}
				const auto mappedKo = RunewordSummary::ActionSummaryTextByKey(summaryKey);
				if (!mappedKo.empty()) {
					headerKo.append(mappedKo);
				} else if (!effectKo.empty()) {
					headerKo.append(effectKo);
				} else {
					headerKo.append("효과 발동");
				}
				if (icdSec > 0.0f) {
					headerKo.append(" (쿨타임 ");
					headerKo.append(formatNumberCompact(icdSec));
					headerKo.append("초)");
				}
				if (perTargetIcdSec > 0.0f) {
					headerKo.append(" (대상별 쿨타임 ");
					headerKo.append(formatNumberCompact(perTargetIcdSec));
					headerKo.append("초)");
				}
				if (durationSec > 0.0f &&
					!RunewordSummary::StatesDurationSeconds(mappedKo, formatNumberCompact(durationSec), "초")) {
					headerKo.append(" (지속 ");
					headerKo.append(formatNumberCompact(durationSec));
					headerKo.append("초)");
				}

				switch (a_uiLanguageMode) {
				case 0:
					return headerEn;
				case 1:
					return headerKo;
				case 2:
				default:
					return headerKo + " / " + headerEn;
				}
			};

			const auto autoSummary = buildRunewordAutoSummary(a_affix);
			if (!autoSummary.empty()) {
				if (!detail.empty()) {
					detail.push_back('\n');
				}
				detail.append(autoSummary);
			}

			const bool usesStandardTriggerProcLane = IsStandardTriggerProcLaneAction(a_affix.action.type);
			const bool usesSpecialProcLane =
				a_affix.action.type == ActionType::kCastOnCrit ||
				a_affix.action.type == ActionType::kConvertDamage ||
				a_affix.action.type == ActionType::kMindOverMatter ||
				a_affix.action.type == ActionType::kArchmage ||
				a_affix.action.type == ActionType::kCorpseExplosion ||
				a_affix.action.type == ActionType::kSummonCorpseExplosion;
			if ((usesStandardTriggerProcLane || usesSpecialProcLane) &&
				a_affix.procChancePct > 0.0f &&
				a_affix.luckyHitChancePct <= 0.0f &&
				a_affix.slot != AffixSlot::kSuffix) {
				bool exactInstanceCached = false;
				if (const auto equippedIt = _instanceTrackingState.equippedInstanceKeysByToken.find(a_affix.token);
					equippedIt != _instanceTrackingState.equippedInstanceKeysByToken.end()) {
					exactInstanceCached = std::find(
						equippedIt->second.begin(),
						equippedIt->second.end(),
						a_candidate.instanceKey) != equippedIt->second.end();
				}

				const bool affixActive =
					a_affixIndex < _affixRuntimeState.activeCounts.size() &&
					_affixRuntimeState.activeCounts[a_affixIndex] > 0u;
				const auto displayMode = ResolveProcChanceDisplayMode(
					_runtimeSettings.enabled.load(std::memory_order_relaxed),
					a_candidate.worn,
					_instanceTrackingState.equippedTokenCacheReady,
					exactInstanceCached,
					affixActive);

				const bool useCurrentChance = displayMode == ProcChanceDisplayMode::kCurrent;
				const float currentTriggerChance = useCurrentChance && usesStandardTriggerProcLane ?
					ResolveTriggerProcChancePct(a_affix, a_affixIndex) :
					0.0f;
				const float effectiveChance = ResolveDisplayedProcChancePct(
					displayMode,
					usesStandardTriggerProcLane,
					a_affix.procChancePct,
					_runtimeSettings.procChanceMult,
					ResolveMultiAffixProcPenalty(CountProcPenaltySlots(a_candidate.slots)),
					currentTriggerChance);

				const bool inactive = displayMode == ProcChanceDisplayMode::kInactive;
				if (inactive || ShouldShowAdjustedProcChance(a_affix.procChancePct, effectiveChance)) {
					const auto baseText = formatNumberCompact(std::clamp(a_affix.procChancePct, 0.0f, 100.0f));
					const auto effectiveText = formatNumberCompact(effectiveChance);
					const std::string chanceEn = inactive ?
						("Currently inactive (base proc chance " + baseText + "%)") :
						(useCurrentChance ?
							("Current effective proc chance " + effectiveText + "% (base " + baseText + "%)") :
							("If equipped alone: effective proc chance " + effectiveText + "% (base " + baseText + "%)"));
					const std::string chanceKo = inactive ?
						("현재 비활성 (기본 발동률 " + baseText + "%)") :
						(useCurrentChance ?
							("현재 유효 발동률 " + effectiveText + "% (기본 " + baseText + "%)") :
							("단독 장착 시 예상 발동률 " + effectiveText + "% (기본 " + baseText + "%)"));

					if (!detail.empty()) {
						detail.push_back('\n');
					}
					switch (a_uiLanguageMode) {
					case 0:
						detail.append(chanceEn);
						break;
					case 1:
						detail.append(chanceKo);
						break;
					case 2:
					default:
						detail.append(chanceKo + " / " + chanceEn);
						break;
					}
				}
			}

			return detail;
		};

		auto resolveDisplayName = [&](const AffixRuntime& a_affix) -> std::string {
			switch (a_uiLanguageMode) {
			case 0:
				return a_affix.displayNameEn;
			case 1:
				return a_affix.displayNameKo;
			case 2:
			default:
				if (a_affix.displayNameKo == a_affix.displayNameEn || a_affix.displayNameEn.empty()) {
					return a_affix.displayNameKo;
				}
				if (a_affix.displayNameKo.empty()) {
					return a_affix.displayNameEn;
				}
				return a_affix.displayNameKo + " / " + a_affix.displayNameEn;
			}
		};

		// Phase 3e layout: the rarity line; enchantments and runeword; the
		// implicit; weapon damage; the rolled mods; separators between the
		// blocks, and Corrupted in red at the bottom.
		auto formatTooltip = [&](const TooltipCandidate& a_candidate) -> std::string {
			std::string stateHeader;
			if (a_candidate.hasItemState) {
				stateHeader = BuildItemStateHeader(
					a_candidate.itemState,
					ResolveSocketCount(a_candidate.itemState, largeSocketBase),
					a_uiLanguageMode,
					false);
			}
			std::string corruptedLine;
			if (a_candidate.hasItemState && a_candidate.itemState.IsCorrupted()) {
				corruptedLine = MarkedTooltipLine("CORR", a_uiLanguageMode == 1 ? "타락" : "Corrupted");
			}
			// The rarity line in its colour: blue Magic, yellow Rare.
			if (!stateHeader.empty() && a_candidate.hasItemState) {
				if (a_candidate.itemState.rarity == ItemRarity::kMagic) {
					stateHeader = MarkedTooltipLine("MAGIC", stateHeader);
				} else if (a_candidate.itemState.rarity == ItemRarity::kRare) {
					stateHeader = MarkedTooltipLine("RARE", stateHeader);
				}
			}
			auto finish = [&](std::vector<std::string> a_blocks) {
				std::string out = stateHeader;
				const std::string body = JoinTooltipBlocks(a_blocks);
				if (!body.empty()) {
					if (!out.empty()) {
						out.push_back('\n');
					}
					out.append(body);
				}
				if (!corruptedLine.empty()) {
					if (!out.empty()) {
						out.push_back('\n');
					}
					out.append(corruptedLine);
				}
				return out;
			};

			std::string topBlock;
			for (const auto& enchantmentLine : a_candidate.enchantmentLines) {
				AppendTooltipLine(topBlock, enchantmentLine);
			}

			// The implicit shows on every rarity, identified or not.
			if (a_candidate.hasItemState) {
				// An unidentified item shows its rarity only; its mods stay hidden.
				if (!a_candidate.itemState.IsIdentified()) {
					return finish({ topBlock, a_candidate.implicitLine });
				}
			}

			if (a_candidate.slots.count == 0) {
				if (a_candidate.preview) {
					return "Preview: No affix";
				}
				return finish({ topBlock, a_candidate.implicitLine, a_candidate.damageLine });
			}

			std::string modsBlock;
			if (a_candidate.preview) {
				modsBlock.append("Preview");
			}

			for (std::uint8_t s = 0; s < a_candidate.slots.count; ++s) {
				const auto token = a_candidate.slots.tokens[s];
				const auto idxIt = _affixRuntimeState.affixRegistry.affixIndexByToken.find(token);
				if (idxIt == _affixRuntimeState.affixRegistry.affixIndexByToken.end() || idxIt->second >= _affixRuntimeState.affixes.size()) {
					continue;
				}

				const auto& affix = _affixRuntimeState.affixes[idxIt->second];
				auto resolvedName = resolveDisplayName(affix);
				if (resolvedName.empty()) {
					continue;
				}

				// Runeword result affixes are slotted as prefixes but hold the head
				// slot themselves; they go up top, in the rune colour.
				const bool runeword = _runewordState.recipeIndexByResultAffixToken.contains(affix.token);
				std::string line;
				if (a_candidate.slots.count > 1 && !runeword) {
					line.push_back('[');
					if (affix.slot == AffixSlot::kPrefix) {
						line.push_back('P');
					} else if (affix.slot == AffixSlot::kSuffix) {
						line.push_back('S');
					}
					line.append(std::to_string(s + 1));
					line.push_back('/');
					line.append(std::to_string(a_candidate.slots.count));
					line.append("] ");
				}
				line.append(resolvedName);

				const auto detail = formatAffixDetail(affix, idxIt->second, a_candidate);
				if (runeword) {
					AppendTooltipLine(topBlock, MarkedTooltipLine("RUNE", line));
					if (!detail.empty()) {
						AppendTooltipLine(topBlock, detail);
					}
					continue;
				}
				AppendTooltipLine(modsBlock, line);
				if (!detail.empty()) {
					AppendTooltipLine(modsBlock, detail);
				}
			}

			return finish({ topBlock, a_candidate.implicitLine, a_candidate.damageLine, modsBlock });
		};

		std::vector<TooltipResolutionCandidate> resolutionCandidates;
		resolutionCandidates.reserve(candidates.size());
		for (const auto& candidate : candidates) {
			resolutionCandidates.push_back(TooltipResolutionCandidate{
				.rowName = candidate.rowName,
				.affixToken = candidate.primaryToken,
				.instanceKey = candidate.instanceKey
			});
		}

		if (a_preferredInstanceKey != 0u) {
			const auto preferredIt = std::find_if(
				candidates.begin(),
				candidates.end(),
				[a_preferredInstanceKey](const TooltipCandidate& a_candidate) {
					return a_candidate.instanceKey == a_preferredInstanceKey;
				});

			if (preferredIt == candidates.end()) {
				return std::nullopt;
			}

			const auto preferredTooltip = formatTooltip(*preferredIt);
			if (preferredTooltip.empty()) {
				return std::nullopt;
			}
			return preferredTooltip;
		}

		const auto resolution = ResolveTooltipCandidateSelection(resolutionCandidates, a_selectedDisplayName);
		if (resolution.matchedIndex &&
			*resolution.matchedIndex < candidates.size() &&
			!resolution.ambiguous) {
			const auto& matched = candidates[*resolution.matchedIndex];
			const auto formatted = formatTooltip(matched);
			if (formatted.empty()) {
				return std::nullopt;
			}
			return formatted;
		}

		if (!a_selectedDisplayName.empty()) {
			return std::nullopt;
		}

		const auto fallback = formatTooltip(candidates.front());
		if (fallback.empty()) {
			return std::nullopt;
		}
		return fallback;
	}
}
