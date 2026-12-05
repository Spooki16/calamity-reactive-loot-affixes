#!/usr/bin/env python3
"""Expand tools/mods.source.json into tiered mod affix entries and the C++ table.

Itemization rework, phase 3d. Every mod has ten tiers (T1 best, T10 worst); a
tier's value interpolates linearly from the source's t10 to t1. Each tier is
one internal affix entry, "mod_<key>_t<tier>", so an item stores a mod as an
ordinary affix token.

CalamityAffixes.esp is a light plugin (FormIDs 0x800-0xFFF) and the implicits
nearly filled it, so mods cost as few records as possible:
  - entries are "noKeyword": the generator makes no KYWD for them;
  - stat and attack speed mods share one MGEF and one SPEL per mod: the plugin
    casts that spell on the player with the summed value as its magnitude, and
    recasts it when the total changes (active effects live in the save);
  - shout cooldown needs a negative magnitude, so it keeps one ability per tier;
  - every other effect is applied by the plugin (hit hook or the 250 ms tick).
The records go in an appendedRecords module, after every existing record.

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

# One always-on ability per tier (the entry's passive spell).
PASSIVE_EFFECTS = {"shoutCooldown"}
# One spell per mod, cast by the plugin with the summed value as its magnitude.
DYNAMIC_EFFECTS = {"stat", "attackSpeed"}
# Effectively permanent; the plugin dispels and recasts on changes.
DYNAMIC_DURATION_SECONDS = 31536000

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
    "attackSpeed": "kAttackSpeed",
    "bleedChance": "kBleedChance",
    "staggerChance": "kStaggerChance",
}

POOL_ENUM = {"body_armour": "kBodyArmour", "weapon": "kWeapon"}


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


def mgef_id(key: str) -> str:
    return f"CAFF_MGEF_MOD_{key.upper()}"


def dynamic_spell_id(key: str) -> str:
    return f"CAFF_SPEL_MOD_{key.upper()}"


def dynamic_scale(mod: dict) -> float:
    """Spell magnitude per point of the mod's value."""
    # WeaponSpeedMult is based at 1 (the plugin makes a base of 0 into 1).
    return 0.01 if mod["effect"] == "attackSpeed" else 1.0


def spell_magnitude(mod: dict, value: float) -> float:
    # Only shout cooldown has per-tier spells. ShoutRecoveryMult is a
    # multiplier based at 1: -0.20 is 20% shorter.
    return -round(value / 100.0, 4)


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
                "noKeyword": True,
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
    """For each mod with a spell: its MGEF, then its SPEL (dynamic) or one SPEL per tier.

    No KYWD: the entries are noKeyword. Mods are emitted in source order, so
    appending a mod never moves a record.
    """
    tiers = source["tiers"]
    out: list[dict] = []
    for mod in source["mods"]:
        key = mod["key"]
        effect = mod["effect"]
        if effect not in PASSIVE_EFFECTS and effect not in DYNAMIC_EFFECTS:
            continue
        label = f"{mod['textEn'].replace('{v}', '#')} / {mod['textKo'].replace('{v}', '#')}"
        out.append({
            "type": "MagicEffect",
            "magicEffect": {
                "editorId": mgef_id(key),
                "name": f"Calamity Mod: {label}",
                "actorValue": mod["actorValue"],
                "hostile": False,
                "recover": True,
            },
        })
        if effect in DYNAMIC_EFFECTS:
            out.append({
                "type": "Spell",
                "spell": {
                    "editorId": dynamic_spell_id(key),
                    "name": f"Calamity Mod: {label}",
                    "delivery": "Self",
                    "effect": {
                        "magicEffectEditorId": mgef_id(key),
                        "magnitude": 1,
                        "duration": DYNAMIC_DURATION_SECONDS,
                        "area": 0,
                    },
                },
            })
            continue
        for tier in range(1, tiers + 1):
            value = tier_value(mod, tier, tiers)
            out.append({
                "type": "Spell",
                "spell": {
                    "editorId": spell_id(key, tier),
                    "name": f"Calamity Mod: {mod_text(mod, value, False)} / {mod_text(mod, value, True)}",
                    "delivery": "Self",
                    "spellType": "Ability",
                    "castType": "ConstantEffect",
                    "effect": {
                        "magicEffectEditorId": mgef_id(key),
                        "magnitude": spell_magnitude(mod, value),
                        "duration": 0,
                        "area": 0,
                    },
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
        "\t\tModPool pool;",
        "\t\tbool prefix;",
        "\t\tModEffect effect;",
        f"\t\tstd::array<float, {tiers}> values;  // index 0 is T1",
        "\t\tstd::string_view dynamicSpell;  // cast with the summed value; empty when none",
        "\t\tfloat dynamicScale;  // spell magnitude per point of value",
        "\t};",
        "",
        f"\tinline constexpr std::array<ModDefinition, {len(source['mods'])}> kModDefinitions{{",
    ]
    for mod in source["mods"]:
        values = ", ".join(cpp_float(tier_value(mod, tier, tiers)) for tier in range(1, tiers + 1))
        lines.append(
            "\t\tModDefinition{ "
            f"ModKey::k_{mod['key']}, {cpp_string(mod['key'])}, ModPool::{POOL_ENUM[mod['pool']]}, "
            f"{'true' if mod['slot'] == 'prefix' else 'false'}, ModEffect::{EFFECT_ENUM[mod['effect']]}, "
            f"{{ {values} }}, "
            f"{cpp_string(dynamic_spell_id(mod['key']) if mod['effect'] in DYNAMIC_EFFECTS else '')}, "
            f"{cpp_float(dynamic_scale(mod))} }},"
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
        if mod["effect"] not in EFFECT_ENUM or mod["pool"] not in POOL_ENUM or mod["slot"] not in ("prefix", "suffix"):
            raise SystemExit(f"gen_mods: bad effect, pool or slot on {mod['key']}")
        if (mod["effect"] in PASSIVE_EFFECTS or mod["effect"] in DYNAMIC_EFFECTS) and not mod.get("actorValue"):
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
