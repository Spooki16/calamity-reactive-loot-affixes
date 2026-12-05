#!/usr/bin/env python3
"""Expand tools/implicits.source.json into the implicit affix module and the C++ table.

Itemization rework, phase 3a. An implicit's value depends on the item's material
rung and its quality (tempering), and passive spells have a fixed magnitude, so
every distinct value an implicit can take gets its own internal affix entry with
an always-on ability spell. The plugin computes the value with the same integer
arithmetic (ImplicitPolicy.h) and switches on the matching entry's spell.

The records go in an appendedRecords module, not in the affix entries, so the
generator allocates them after every existing record: Calamity's FormIDs are
an append-only contract (RepoSpecRegressionTests, plugin_editor_id_tests).

Phase 3c adds on-hit implicits ("onHit": true): the plugin applies them in its
damage hook, so they need no affix entry and no per-value records. An on-hit
implicit may name an "onHitSpell" from "onHitRecords" (the bleed); that shared
MGEF and SPEL are emitted once, just before the first implicit that uses them.

Outputs:
  affixes/modules/keywords.affixes.implicits.json   (the affix entries, no records)
  affixes/modules/keywords.appended.implicits.json  (their KYWD, MGEF and SPEL, append-only)
  skse/CalamityAffixes/include/CalamityAffixes/ImplicitTable.generated.h

Usage:
  python3 tools/gen_implicits.py          # write both files
  python3 tools/gen_implicits.py --check  # exit 1 if either is out of date
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
SOURCE = REPO / "tools" / "implicits.source.json"
MODULE = REPO / "affixes" / "modules" / "keywords.affixes.implicits.json"
APPENDED = REPO / "affixes" / "modules" / "keywords.appended.implicits.json"
HEADER = REPO / "skse" / "CalamityAffixes" / "include" / "CalamityAffixes" / "ImplicitTable.generated.h"


def rung_value(low: int, high: int, rung: int, rungs: int) -> int:
    # Rounded linear interpolation in integers; mirrored by ImplicitRungValue().
    span = rungs - 1
    return low + (2 * (high - low) * rung + span) // (2 * span)


def apply_quality(value: int, quality_pct: int) -> int:
    # Mirrored by ImplicitApplyQuality().
    return (value * (100 + quality_pct) + 50) // 100


def implicit_values(entry: dict, rungs: int, quality_steps: list[int]) -> list[int]:
    values = set()
    for rung in range(rungs):
        base = rung_value(entry["low"], entry["high"], rung, rungs)
        for quality in quality_steps:
            values.add(apply_quality(base, quality))
    return sorted(values)


def affix_id(key: str, value: int) -> str:
    return f"internal_implicit_{key}_{value}"


def build_module(source: dict) -> list[dict]:
    rungs = source["materialRungs"]
    quality_steps = source["qualitySteps"]
    out: list[dict] = []
    for entry in source["implicits"]:
        if entry.get("onHit"):
            continue
        key = entry["key"]
        upper = key.upper()
        for value in implicit_values(entry, rungs, quality_steps):
            text_en = entry["textEn"].replace("{v}", str(value))
            text_ko = entry["textKo"].replace("{v}", str(value))
            mgef_id = f"CAFF_MGEF_IMPLICIT_{upper}_{value}"
            spell_id = f"CAFF_SPEL_IMPLICIT_{upper}_{value}"
            out.append({
                "id": affix_id(key, value),
                "editorId": f"CAFF_INTERNAL_IMPLICIT_{upper}_{value}",
                "name": f"INTERNAL: Implicit {text_en}",
                "nameEn": f"INTERNAL: Implicit {text_en}",
                "nameKo": f"INTERNAL: 고유 {text_ko}",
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
                    "action": {
                        "type": "DebugNotify",
                        "passiveSpellEditorId": spell_id,
                    },
                },
                "slot": "prefix",
            })
    return out


def shared_mgef_id(key: str) -> str:
    return f"CAFF_MGEF_IMPLICIT_SHARED_{key}"


def on_hit_mgef_id(key: str) -> str:
    return f"CAFF_MGEF_IMPLICIT_ONHIT_{key}"


def on_hit_spell_id(key: str) -> str:
    return f"CAFF_SPEL_IMPLICIT_ONHIT_{key}"


def build_on_hit_records(record: dict) -> list[dict]:
    name = f"Calamity Implicit: {record['nameEn']} / {record['nameKo']}"
    return [
        {
            "type": "MagicEffect",
            "magicEffect": {
                "editorId": on_hit_mgef_id(record["key"]),
                "name": name,
                "actorValue": record["actorValue"],
                "hostile": True,
                "recover": False,
                "magicSkill": record["magicSkill"],
            },
        },
        {
            "type": "Spell",
            "spell": {
                "editorId": on_hit_spell_id(record["key"]),
                "name": name,
                "delivery": "TargetActor",
                "effect": {
                    "magicEffectEditorId": on_hit_mgef_id(record["key"]),
                    "magnitude": record["magnitude"],
                    "duration": record["duration"],
                    "area": 0,
                },
            },
        },
    ]


def build_appended(source: dict) -> list[dict]:
    """KYWD, MGEF and SPEL for each implicit entry, in a stable order.

    Order is a FormID contract: implicits are emitted in source order, and a
    shared magic effect is emitted just before the first implicit that uses it,
    so appending an implicit to the source never moves an earlier record.
    """
    rungs = source["materialRungs"]
    quality_steps = source["qualitySteps"]
    shared = {effect["key"]: effect for effect in source.get("sharedMagicEffects", [])}
    emitted_shared: set[str] = set()
    on_hit_records = {record["key"]: record for record in source.get("onHitRecords", [])}
    emitted_on_hit: set[str] = set()
    out: list[dict] = []
    for entry in source["implicits"]:
        if entry.get("onHit"):
            spell_key = entry.get("onHitSpell")
            if spell_key and spell_key not in emitted_on_hit:
                out.extend(build_on_hit_records(on_hit_records[spell_key]))
                emitted_on_hit.add(spell_key)
            continue
        upper = entry["key"].upper()
        shared_keys = entry.get("sharedEffects")
        if shared_keys:
            for shared_key in shared_keys:
                if shared_key in emitted_shared:
                    continue
                effect = shared[shared_key]
                magic_effect = {
                    "editorId": shared_mgef_id(shared_key),
                    "name": f"Calamity Implicit: {effect['nameEn']} / {effect['nameKo']}",
                    "actorValue": effect["actorValue"],
                    "hostile": False,
                    "recover": True,
                }
                if "archetype" in effect:
                    magic_effect["archetype"] = effect["archetype"]
                out.append({"type": "MagicEffect", "magicEffect": magic_effect})
                emitted_shared.add(shared_key)
        for value in implicit_values(entry, rungs, quality_steps):
            text_en = entry["textEn"].replace("{v}", str(value))
            text_ko = entry["textKo"].replace("{v}", str(value))
            mgef_id = f"CAFF_MGEF_IMPLICIT_{upper}_{value}"
            spell_id = f"CAFF_SPEL_IMPLICIT_{upper}_{value}"
            out.append({"type": "Keyword", "keyword": {"editorId": f"CAFF_INTERNAL_IMPLICIT_{upper}_{value}"}})
            if shared_keys:
                out.append({
                    "type": "Spell",
                    "spell": {
                        "editorId": spell_id,
                        "name": f"Calamity Implicit: {text_en} / {text_ko}",
                        "delivery": "Self",
                        "spellType": "Ability",
                        "castType": "ConstantEffect",
                        "effects": [
                            {"magicEffectEditorId": shared_mgef_id(key), "magnitude": value, "duration": 0, "area": 0}
                            for key in shared_keys
                        ],
                    },
                })
                continue
            out.append({
                "type": "MagicEffect",
                "magicEffect": {
                    "editorId": mgef_id,
                    "name": f"Calamity Implicit: {text_en} / {text_ko}",
                    "actorValue": entry["actorValue"],
                    "hostile": False,
                    "recover": True,
                },
            })
            out.append({
                "type": "Spell",
                "spell": {
                    "editorId": spell_id,
                    "name": f"Calamity Implicit: {text_en} / {text_ko}",
                    "delivery": "Self",
                    "spellType": "Ability",
                    "castType": "ConstantEffect",
                    "effect": {
                        "magicEffectEditorId": mgef_id,
                        "magnitude": value,
                        "duration": 0,
                        "area": 0,
                    },
                },
            })
    return out


def cpp_string(text: str) -> str:
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def build_header(source: dict) -> str:
    rungs = source["materialRungs"]
    quality_steps = source["qualitySteps"]
    lines = [
        "#pragma once",
        "",
        "// GENERATED by tools/gen_implicits.py from tools/implicits.source.json.",
        "// Do not edit by hand: change the source and rerun the script.",
        "",
        "#include <array>",
        "#include <cstdint>",
        "#include <string_view>",
        "",
        "namespace CalamityAffixes",
        "{",
        "\tenum class ImplicitKey : std::uint8_t",
        "\t{",
        "\t\tkNone = 0,",
    ]
    for entry in source["implicits"]:
        lines.append(f"\t\tk_{entry['key']},")
    lines += [
        "\t};",
        "",
        "\tstruct ImplicitDefinition",
        "\t{",
        "\t\tImplicitKey key;",
        "\t\tstd::string_view id;",
        "\t\tstd::int32_t low;",
        "\t\tstd::int32_t high;",
        "\t\tstd::string_view textEn;",
        "\t\tstd::string_view textKo;",
        "\t\tbool onHit;",
        "\t};",
        "",
        f"\tinline constexpr std::uint8_t kImplicitMaterialRungs = {rungs}u;",
        f"\tinline constexpr std::array<std::uint8_t, {len(quality_steps)}> kImplicitQualitySteps{{ "
        + ", ".join(f"{q}u" for q in quality_steps)
        + " };",
        "",
        f"\tinline constexpr std::array<ImplicitDefinition, {len(source['implicits'])}> kImplicitDefinitions{{",
    ]
    for entry in source["implicits"]:
        lines.append(
            "\t\tImplicitDefinition{ "
            f"ImplicitKey::k_{entry['key']}, {cpp_string(entry['key'])}, {entry['low']}, {entry['high']}, "
            f"{cpp_string(entry['textEn'])}, {cpp_string(entry['textKo'])}, "
            f"{'true' if entry.get('onHit') else 'false'} }},"
        )
    lines.append("\t};")
    for record in source.get("onHitRecords", []):
        lines += [
            "",
            f"\tinline constexpr std::string_view kImplicitOnHitSpell_{record['key']} = {cpp_string(on_hit_spell_id(record['key']))};",
        ]
    lines += ["}", ""]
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
    wanted = {MODULE: module_text(source), APPENDED: appended_text(source), HEADER: build_header(source)}

    if args.check:
        stale = [path for path, text in wanted.items() if not path.is_file() or path.read_text(encoding="utf-8") != text]
        for path in stale:
            print(f"gen_implicits: {path.relative_to(REPO)} is out of date; run python3 tools/gen_implicits.py", file=sys.stderr)
        return 1 if stale else 0

    for path, text in wanted.items():
        path.write_text(text, encoding="utf-8", newline="\n")
    print(f"gen_implicits: {len(build_module(source))} implicit entries")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
