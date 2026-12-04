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
            for rung in range(source["materialRungs"]):
                base = gen_implicits.rung_value(implicit["low"], implicit["high"], rung, source["materialRungs"])
                for quality in source["qualitySteps"]:
                    value = gen_implicits.apply_quality(base, quality)
                    self.assertIn(gen_implicits.affix_id(implicit["key"], value), ids)

    def test_entries_stay_out_of_loot(self) -> None:
        source = json.loads(gen_implicits.SOURCE.read_text(encoding="utf-8"))
        for entry in gen_implicits.build_module(source):
            self.assertTrue(entry["id"].startswith("internal_implicit_"))
            self.assertEqual(entry["kid"]["type"], "None")
            self.assertEqual(entry["runtime"]["action"]["passiveSpellEditorId"], entry["records"]["spell"]["editorId"])
            self.assertEqual(entry["records"]["spell"]["spellType"], "Ability")


if __name__ == "__main__":
    unittest.main()
