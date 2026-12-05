#!/usr/bin/env python3
"""Expand tools/mods.source.json into tiered mod affix entries and the C++ table.

Itemization rework, phase 3d. Every mod has ten tiers (T1 best, T10 worst); a
tier's value interpolates linearly from the source's t10 to t1. Each tier is
one internal affix entry, "mod_<key>_t<tier>", so an item stores a mod as an
ordinary affix token. Stat mods carry an always-on ability (passive spell);
the other effects are applied by the plugin (hit hook or the 250 ms tick) from
ModTable.generated.h.

Like the implicits, the records go in an appendedRecords module so they are
allocated after every existing record (FormIDs are append-only).

Outputs:
  affixes/modules/keywords.affixes.mods.json   (the affix entries, no records)
  affixes/modules/keywords.appended.mods.json  (their KYWD, MGEF and SPEL, append-only)
  skse/CalamityAffixes/include/CalamityAffixes/ModTable.generated.h

Usage:
  python3 tools/gen_mods.py          # write the files
  python3 tools/gen_mods.py --check  # exit 1 if any is out of date
"""
from __future__ import annotations

import argparse
import json
import sys
from decimal import ROUND_HALF_UP, Decimal
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
SOURCE = REPO / "tools" / "mods.source.json"
MODULE = REPO / "affixes" / "modules" / "keywords.affixes.mods.json"
APPENDED = REPO / "affixes" / "modules" / "keywords.appended.mods.json"
HEADER = REPO / "skse" / "CalamityAffixes" / "include" / "CalamityAffixes" / "ModTable.generated.h"

# Effects the plugin applies through an always-on ability.
PASSIVE_EFFECTS = {"stat", "shoutCooldown", "attackSpeed"}

EFFECT_ENUM = {
    "stat": "kStat",
    "healthRegen": "kHealthRegen",
    "shoutCooldown": "kShoutCooldown",
    "sprintStamina": "kSprintStamina",
    "flatPhysical": "kFlatPhysical",
    "flatFire": "kFlatFire",
    "flatFrost": "kFlatFrost",
    "flatShock": "kFlatShock",
    "increasedPhysical": "kIncreasedPhysical",
    "increasedFire": "kIncreasedFire",
    "increasedFrost": "kIncreasedFrost",
    "increasedShock": "kIncreasedShock",
    "physicalTaken": "kPhysicalTaken",
    "bashStagger": "kBashStagger",
    "attackSpeed": "kAttackSpeed",
    "bleedChance": "kBleedChance",
    "staggerChance": "kStaggerChance",
}

# Pools, in bit order (ModDefinition::pools is a mask of 1 << enum value).
POOL_ENUM = {
    "weapon": "kWeapon",
    "body_heavy": "kBodyHeavy",
    "body_light": "kBodyLight",
    "body_clothes": "kBodyClothes",
    "body_robes": "kBodyRobes",
    "helmet": "kHelmet",
    "circlet": "kCirclet",
    "gauntlets": "kGauntlets",
    "boots": "kBoots",
    "shield": "kShield",
    "ring": "kRing",
    "amulet": "kAmulet",
}

# Optional armour class filter (ModDefinition::classes; 0 means any class).
CLASS_BITS = {"heavy": 1, "light": 2, "clothes": 4, "robes": 8}


def tier_value(mod: dict, tier: int, tiers: int) -> float:
    """T1 is best. Rounded half up to the mod's decimals."""
    step = tiers - tier  # 0 at the worst tier
    raw = Decimal(str(mod["t10"])) + (Decimal(str(mod["t1"])) - Decimal(str(mod["t10"]))) * step / (tiers - 1)
    quantum = Decimal(1).scaleb(-int(mod.get("decimals", 0)))
    return float(raw.quantize(quantum, rounding=ROUND_HALF_UP))


def format_value(mod: dict, value: float) -> str:
    decimals = int(mod.get("decimals", 0))
    return f"{value:.{decimals}f}" if decimals > 0 else str(int(round(value)))


def mod_text(mod: dict, value: float, korean: bool) -> str:
    template = mod["textKo"] if korean else mod["textEn"]
    return template.replace("{v}", format_value(mod, value))


def affix_id(key: str, tier: int) -> str:
    return f"mod_{key}_t{tier}"


def editor_suffix(key: str, tier: int) -> str:
    return f"{key.upper()}_T{tier}"


def spell_id(key: str, tier: int) -> str:
    return f"CAFF_SPEL_MOD_{editor_suffix(key, tier)}"


def mgef_id(key: str, index: int) -> str:
    return f"CAFF_MGEF_MOD_{key.upper()}" + ("" if index == 0 else f"_{index + 1}")


def actor_values(mod: dict) -> list[str]:
    if mod.get("actorValues"):
        return list(mod["actorValues"])
    return [mod["actorValue"]]


def pool_mask(mod: dict) -> int:
    mask = 0
    for pool in mod["pools"]:
        mask |= 1 << list(POOL_ENUM).index(pool)
    return mask


def class_mask(mod: dict) -> int:
    mask = 0
    for name in mod.get("classes", []):
        mask |= CLASS_BITS[name]
    return mask


def spell_magnitude(mod: dict, value: float) -> float:
    effect = mod["effect"]
    if effect == "shoutCooldown":
        # ShoutRecoveryMult is a multiplier based at 1: -0.20 is 20% shorter.
        return -round(value / 100.0, 4)
    if effect == "attackSpeed":
        # Based at 1 (0 read as 1; the plugin sets the base to 1): +0.20 is 20% faster.
        return round(value / 100.0, 4)
    return value


def build_module(source: dict) -> list[dict]:
    tiers = source["tiers"]
    out: list[dict] = []
    for mod in source["mods"]:
        key = mod["key"]
        for tier in range(1, tiers + 1):
            value = tier_value(mod, tier, tiers)
            text_en = mod_text(mod, value, False)
            text_ko = mod_text(mod, value, True)
            action: dict = {"type": "DebugNotify"}
            if mod["effect"] in PASSIVE_EFFECTS:
                action["passiveSpellEditorId"] = spell_id(key, tier)
            out.append({
                "id": affix_id(key, tier),
                "editorId": f"CAFF_INTERNAL_MOD_{editor_suffix(key, tier)}",
                "name": f"{text_ko} (T{tier})",
                "nameEn": f"{text_en} (T{tier})",
                "nameKo": f"{text_ko} (T{tier})",
                "kid": {
                    "type": "None",
                    "strings": "NONE",
                    "formFilters": "NONE",
                    "traits": "-E",
                    "chance": 0.0,
                },
                "runtime": {
                    "trigger": "Hit",
                    "procChancePercent": 0.0,
                    "action": action,
                },
                "slot": mod["slot"],
            })
    return out


def build_appended(source: dict) -> list[dict]:
    """A KYWD per entry; for passive mods, the mod's MGEF(s) once, then a SPEL per tier.

    Mods are emitted in source order, so appending a mod never moves a record.
    """
    tiers = source["tiers"]
    out: list[dict] = []
    for mod in source["mods"]:
        key = mod["key"]
        passive = mod["effect"] in PASSIVE_EFFECTS
        if passive:
            for index, actor_value in enumerate(actor_values(mod)):
                out.append({
                    "type": "MagicEffect",
                    "magicEffect": {
                        "editorId": mgef_id(key, index),
                        "name": f"Calamity Mod: {mod['textEn'].replace('{v}', '#')} / {mod['textKo'].replace('{v}', '#')}",
                        "actorValue": actor_value,
                        "hostile": False,
                        "recover": True,
                    },
                })
        for tier in range(1, tiers + 1):
            value = tier_value(mod, tier, tiers)
            out.append({"type": "Keyword", "keyword": {"editorId": f"CAFF_INTERNAL_MOD_{editor_suffix(key, tier)}"}})
            if not passive:
                continue
            magnitude = spell_magnitude(mod, value)
            out.append({
                "type": "Spell",
                "spell": {
                    "editorId": spell_id(key, tier),
                    "name": f"Calamity Mod: {mod_text(mod, value, False)} / {mod_text(mod, value, True)}",
                    "delivery": "Self",
                    "spellType": "Ability",
                    "castType": "ConstantEffect",
                    "effects": [
                        {"magicEffectEditorId": mgef_id(key, index), "magnitude": magnitude, "duration": 0, "area": 0}
                        for index in range(len(actor_values(mod)))
                    ],
                },
            })
    return out


def cpp_string(text: str) -> str:
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def cpp_float(value: float) -> str:
    text = repr(float(value))
    return (text if "." in text or "e" in text else text + ".0") + "f"


def build_header(source: dict) -> str:
    tiers = source["tiers"]
    levels = source["tierLevelRequirement"]["levels"]
    if len(levels) != tiers:
        raise SystemExit("gen_mods: tierLevelRequirement.levels needs one level per tier")
    lines = [
        "#pragma once",
        "",
        "// GENERATED by tools/gen_mods.py from tools/mods.source.json.",
        "// Do not edit by hand: change the source and rerun the script.",
        "",
        "#include <array>",
        "#include <cstdint>",
        "#include <string_view>",
        "",
        "namespace CalamityAffixes",
        "{",
        "\tenum class ModKey : std::uint8_t",
        "\t{",
        "\t\tkNone = 0,",
    ]
    for mod in source["mods"]:
        lines.append(f"\t\tk_{mod['key']},")
    lines += [
        "\t};",
        "",
        "\tenum class ModPool : std::uint8_t",
        "\t{",
    ]
    for name in POOL_ENUM.values():
        lines.append(f"\t\t{name},")
    lines += [
        "\t};",
        "",
        "\tenum class ModEffect : std::uint8_t",
        "\t{",
    ]
    for name in EFFECT_ENUM.values():
        lines.append(f"\t\t{name},")
    lines += [
        "\t};",
        "",
        f"\tinline constexpr std::uint8_t kModTierCount = {tiers}u;",
        "",
        "\t// Minimum player level for each tier; index 0 is T1.",
        f"\tinline constexpr std::array<std::uint8_t, {tiers}> kModTierLevelRequirement{{ "
        + ", ".join(f"{level}u" for level in levels)
        + " };",
        "",
        "\tstruct ModDefinition",
        "\t{",
        "\t\tModKey key;",
        "\t\tstd::string_view id;",
        "\t\tstd::uint32_t pools;    // mask of 1 << ModPool",
        "\t\tstd::uint8_t classes;   // armour class mask (1 heavy, 2 light, 4 clothes, 8 robes); 0 = any",
        "\t\tbool prefix;",
        "\t\tModEffect effect;",
        f"\t\tstd::array<float, {tiers}> values;  // index 0 is T1",
        "\t};",
        "",
        f"\tinline constexpr std::array<ModDefinition, {len(source['mods'])}> kModDefinitions{{",
    ]
    for mod in source["mods"]:
        values = ", ".join(cpp_float(tier_value(mod, tier, tiers)) for tier in range(1, tiers + 1))
        lines.append(
            "\t\tModDefinition{ "
            f"ModKey::k_{mod['key']}, {cpp_string(mod['key'])}, 0x{pool_mask(mod):X}u, {class_mask(mod)}u, "
            f"{'true' if mod['slot'] == 'prefix' else 'false'}, ModEffect::{EFFECT_ENUM[mod['effect']]}, "
            f"{{ {values} }} }},"
        )
    lines += ["\t};", "}", ""]
    return "\n".join(lines)


def module_text(source: dict) -> str:
    return json.dumps(build_module(source), ensure_ascii=False, indent=2) + "\n"


def appended_text(source: dict) -> str:
    return json.dumps(build_appended(source), ensure_ascii=False, indent=2) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="fail if the generated files are out of date")
    args = parser.parse_args()

    source = json.loads(SOURCE.read_text(encoding="utf-8"))
    for mod in source["mods"]:
        if (mod["effect"] not in EFFECT_ENUM or not mod.get("pools") or any(p not in POOL_ENUM for p in mod["pools"])
                or any(c not in CLASS_BITS for c in mod.get("classes", [])) or mod["slot"] not in ("prefix", "suffix")):
            raise SystemExit(f"gen_mods: bad effect, pool or slot on {mod['key']}")
        if mod["effect"] in PASSIVE_EFFECTS and not (mod.get("actorValue") or mod.get("actorValues")):
            raise SystemExit(f"gen_mods: {mod['key']} needs an actorValue")
    wanted = {MODULE: module_text(source), APPENDED: appended_text(source), HEADER: build_header(source)}

    if args.check:
        stale = [path for path, text in wanted.items() if not path.is_file() or path.read_text(encoding="utf-8") != text]
        for path in stale:
            print(f"gen_mods: {path.relative_to(REPO)} is out of date; run python3 tools/gen_mods.py", file=sys.stderr)
        return 1 if stale else 0

    for path, text in wanted.items():
        path.write_text(text, encoding="utf-8", newline="\n")
    print(f"gen_mods: {len(build_module(source))} mod entries, {len(build_appended(source))} appended records")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
