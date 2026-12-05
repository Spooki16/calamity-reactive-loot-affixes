"""Itemization phase 3a: the implicit module and C++ table stay in sync with their source."""
from __future__ import annotations

import json
import subprocess
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools"))

import gen_implicits  # noqa: E402


class GenImplicitsTests(unittest.TestCase):
    def test_generated_files_are_up_to_date(self) -> None:
        result = subprocess.run(
            [sys.executable, str(REPO / "tools" / "gen_implicits.py"), "--check"],
            capture_output=True,
            text=True,
        )
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_module_is_listed_in_the_manifest(self) -> None:
        manifest = json.loads((REPO / "affixes" / "affixes.modules.json").read_text(encoding="utf-8"))
        self.assertIn("modules/keywords.affixes.implicits.json", manifest["keywords"]["affixes"])

    def test_every_rung_and_quality_has_an_entry(self) -> None:
        source = json.loads(gen_implicits.SOURCE.read_text(encoding="utf-8"))
        ids = {entry["id"] for entry in gen_implicits.build_module(source)}
        for implicit in source["implicits"]:
            if implicit.get("onHit"):
                continue
            for rung in range(source["materialRungs"]):
                base = gen_implicits.rung_value(implicit["low"], implicit["high"], rung, source["materialRungs"])
                for quality in source["qualitySteps"]:
                    value = gen_implicits.apply_quality(base, quality)
                    self.assertIn(gen_implicits.affix_id(implicit["key"], value), ids)

    def test_on_hit_implicits_get_no_entries_and_one_shared_bleed(self) -> None:
        source = json.loads(gen_implicits.SOURCE.read_text(encoding="utf-8"))
        on_hit = [implicit["key"] for implicit in source["implicits"] if implicit.get("onHit")]
        self.assertTrue(on_hit)
        ids = {entry["id"] for entry in gen_implicits.build_module(source)}
        for key in on_hit:
            self.assertFalse(any(i.startswith(f"internal_implicit_{key}_") for i in ids), key)
        appended = gen_implicits.build_appended(source)
        bleed = [r for r in appended if r["type"] == "Spell" and r["spell"]["editorId"] == "CAFF_SPEL_IMPLICIT_ONHIT_BLEED"]
        self.assertEqual(len(bleed), 1)
        self.assertEqual(bleed[0]["spell"]["delivery"], "TargetActor")
        header = gen_implicits.build_header(source)
        self.assertIn('kImplicitOnHitSpell_BLEED = "CAFF_SPEL_IMPLICIT_ONHIT_BLEED"', header)

    def test_entries_stay_out_of_loot(self) -> None:
        source = json.loads(gen_implicits.SOURCE.read_text(encoding="utf-8"))
        appended = gen_implicits.build_appended(source)
        spells = {record["spell"]["editorId"]: record["spell"] for record in appended if record["type"] == "Spell"}
        keywords = {record["keyword"]["editorId"] for record in appended if record["type"] == "Keyword"}
        for entry in gen_implicits.build_module(source):
            self.assertTrue(entry["id"].startswith("internal_implicit_"))
            self.assertEqual(entry["kid"]["type"], "None")
            self.assertNotIn("records", entry, "records belong in the append-only module")
            self.assertIn(entry["editorId"], keywords)
            spell = spells[entry["runtime"]["action"]["passiveSpellEditorId"]]
            self.assertEqual(spell["spellType"], "Ability")

    def test_records_are_appended_after_the_root_tail(self) -> None:
        manifest = json.loads((REPO / "affixes" / "affixes.modules.json").read_text(encoding="utf-8"))
        # The implicits come first; later phases append after them (3d: mods).
        self.assertEqual(manifest["keywords"].get("appendedRecords")[0], "modules/keywords.appended.implicits.json")
        composed = json.loads((REPO / "affixes" / "affixes.json").read_text(encoding="utf-8"))
        root = json.loads((REPO / "affixes" / "modules" / "spec.root.json").read_text(encoding="utf-8"))
        root_tail = root["keywords"]["appendedRecords"]
        self.assertEqual(composed["keywords"]["appendedRecords"][: len(root_tail)], root_tail)


if __name__ == "__main__":
    unittest.main()
