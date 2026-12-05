"""Itemization phase 3d: the tiered mod generator."""
from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import gen_mods  # noqa: E402


class GenModsTests(unittest.TestCase):
    def setUp(self) -> None:
        self.source = json.loads(gen_mods.SOURCE.read_text(encoding="utf-8"))

    def test_generated_files_are_current(self) -> None:
        self.assertEqual(gen_mods.MODULE.read_text(encoding="utf-8"), gen_mods.module_text(self.source))
        self.assertEqual(gen_mods.APPENDED.read_text(encoding="utf-8"), gen_mods.appended_text(self.source))
        self.assertEqual(gen_mods.HEADER.read_text(encoding="utf-8"), gen_mods.build_header(self.source))

    def test_tier_ends_match_the_source(self) -> None:
        for mod in self.source["mods"]:
            self.assertAlmostEqual(gen_mods.tier_value(mod, 10, 10), float(mod["t10"]), msg=mod["key"])
            self.assertAlmostEqual(gen_mods.tier_value(mod, 1, 10), float(mod["t1"]), msg=mod["key"])

    def test_values_improve_with_every_tier(self) -> None:
        for mod in self.source["mods"]:
            values = [gen_mods.tier_value(mod, tier, 10) for tier in range(10, 0, -1)]
            self.assertEqual(values, sorted(values), mod["key"])

    def test_every_tier_has_an_entry_that_stays_out_of_loot(self) -> None:
        entries = {entry["id"]: entry for entry in gen_mods.build_module(self.source)}
        appended = gen_mods.build_appended(self.source)
        keywords = {r["keyword"]["editorId"] for r in appended if r["type"] == "Keyword"}
        spells = {r["spell"]["editorId"]: r["spell"] for r in appended if r["type"] == "Spell"}
        for mod in self.source["mods"]:
            for tier in range(1, 11):
                entry = entries[gen_mods.affix_id(mod["key"], tier)]
                self.assertEqual(entry["kid"]["type"], "None")
                self.assertIn(entry["editorId"], keywords)
                self.assertIn(f"(T{tier})", entry["nameEn"])
                passive = entry["runtime"]["action"].get("passiveSpellEditorId")
                if mod["effect"] in gen_mods.PASSIVE_EFFECTS:
                    self.assertIn(passive, spells)
                else:
                    self.assertIsNone(passive)

    def test_multiplier_magnitudes_are_fractions(self) -> None:
        appended = gen_mods.build_appended(self.source)
        for record in appended:
            if record["type"] != "Spell":
                continue
            for effect in record["spell"]["effects"]:
                if "SHOUT_COOLDOWN" in record["spell"]["editorId"]:
                    self.assertLess(effect["magnitude"], 0.0)
                    self.assertGreater(effect["magnitude"], -1.0)
                if "ATTACK_SPEED" in record["spell"]["editorId"]:
                    self.assertGreater(effect["magnitude"], 0.0)
                    self.assertLess(effect["magnitude"], 1.0)

    def test_mod_records_come_after_the_implicits(self) -> None:
        manifest = json.loads((gen_mods.REPO / "affixes" / "affixes.modules.json").read_text(encoding="utf-8"))
        appended = manifest["keywords"]["appendedRecords"]
        # Phase 5 appends the currency orbs after the mods.
        self.assertEqual(appended[-1], "modules/keywords.appended.currency.json")
        self.assertLess(appended.index("modules/keywords.appended.implicits.json"), appended.index("modules/keywords.appended.mods.json"))


if __name__ == "__main__":
    unittest.main()
