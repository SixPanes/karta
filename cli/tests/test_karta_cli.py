import importlib.machinery
import importlib.util
import json
import os
import stat
import subprocess
import sys
import tempfile
import unittest
import unittest.mock
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
CLI_PATH = Path(__file__).resolve().parent.parent / "karta-cli"
DEMO_CANVAS = REPO_ROOT / "demo-showcase.canvas"
KARTA_BIN = REPO_ROOT / "build" / "karta"


def setUpModule() -> None:
    temporary = tempfile.TemporaryDirectory()
    unittest.addModuleCleanup(temporary.cleanup)
    root = Path(temporary.name)
    env = unittest.mock.patch.dict(os.environ, {
        "XDG_STATE_HOME": str(root / "state"),
        "XDG_CONFIG_HOME": str(root / "config"),
        "PATH": os.pathsep.join((str(CLI_PATH.parent), os.environ.get("PATH", ""))),
    })
    env.start()
    unittest.addModuleCleanup(env.stop)
    os.environ.pop("KARTA_STATE_DIR", None)
    os.environ.pop("KARTA_CONFIG_DIR", None)


def load_canvas_module():
    loader = importlib.machinery.SourceFileLoader("karta_cli", str(CLI_PATH))
    spec = importlib.util.spec_from_loader("karta_cli", loader)
    assert spec is not None
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


canvas_mod = load_canvas_module()


def run_cli(*args: str, env: dict[str, str] | None = None) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, str(CLI_PATH), *args],
        check=True,
        capture_output=True,
        text=True,
        env=env,
    )


def min_rect_gap(r1: tuple[int, int, int, int], r2: tuple[int, int, int, int]) -> int:
    x1, y1, w1, h1 = r1
    x2, y2, w2, h2 = r2
    dx = max(x2 - (x1 + w1), x1 - (x2 + w2))
    dy = max(y2 - (y1 + h1), y1 - (y2 + h2))
    return max(dx, dy)  # negative indicates overlap depth


def rect_of(node: dict) -> tuple[int, int, int, int]:
    return (node["x"], node["y"], node["width"], node["height"])


class TestCanvasLayoutSpacing(unittest.TestCase):
    def _write(self, path: Path, data: dict) -> None:
        path.write_text(json.dumps(data, indent="\t") + "\n", encoding="utf-8")

    def _read(self, path: Path) -> dict:
        return json.loads(path.read_text(encoding="utf-8"))

    def _assert_top_level_clearance(self, data: dict, group_gap: int = 120, card_gap: int = 80) -> None:
        nodes = data["nodes"]
        units, _ = canvas_mod.get_top_level_items(nodes)
        for i in range(len(units)):
            for j in range(i + 1, len(units)):
                a, b = units[i], units[j]
                req = group_gap if (a["type"] == "group" or b["type"] == "group") else card_gap
                self.assertFalse(
                    canvas_mod.rects_overlap(rect_of(a), rect_of(b), padding=req),
                    f"Top-level nodes {a['id']} {rect_of(a)} and {b['id']} {rect_of(b)} "
                    f"violate clearance {req}px (actual gap={min_rect_gap(rect_of(a), rect_of(b))})",
                )

    def test_add_near_group_all_directions_and_obstacle(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            cpath = Path(td) / "board.canvas"
            g1 = {"id": "group11111111111", "type": "group", "x": 0, "y": 0, "width": 400, "height": 300, "label": "G1"}
            # Neighbor group sitting right where --dir right would normally land
            g2 = {"id": "group22222222222", "type": "group", "x": 540, "y": 0, "width": 400, "height": 300, "label": "G2"}
            self._write(cpath, {"nodes": [g1, g2], "edges": []})

            for direction in ("right", "below", "left", "above"):
                run_cli("add", str(cpath), "--near", g1["id"], "--dir", direction, "--text", f"Card {direction}")

            data = self._read(cpath)
            self._assert_top_level_clearance(data, group_gap=140, card_gap=80)
            self.assertEqual(len(data["nodes"]), 6)

    def test_add_near_card_inside_group_escapes_cleanly(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            cpath = Path(td) / "board.canvas"
            g1 = {"id": "group11111111111", "type": "group", "x": 0, "y": 0, "width": 468, "height": 400, "label": "G1"}
            c1 = {"id": "card111111111111", "type": "text", "x": 24, "y": 52, "width": 420, "height": 120, "text": "Inside"}
            g_below = {"id": "group22222222222", "type": "group", "x": 0, "y": 480, "width": 468, "height": 200, "label": "Below"}
            self._write(cpath, {"nodes": [g1, g_below, c1], "edges": []})

            # Branch right/left/above should leave G1 with >=140px clearance
            for direction in ("right", "left", "above"):
                run_cli("add", str(cpath), "--near", c1["id"], "--dir", direction, "--text", f"Out {direction}")

            # Branch below stays inside G1 and expands G1 while clearing g_below
            run_cli("add", str(cpath), "--near", c1["id"], "--dir", "below", "--height", "320", "--text", "Stays inside")

            data = self._read(cpath)
            self._assert_top_level_clearance(data, group_gap=140, card_gap=80)
            g1_after = next(n for n in data["nodes"] if n["id"] == g1["id"])
            stay_card = next(n for n in data["nodes"] if n.get("text") == "Stays inside")
            self.assertTrue(canvas_mod.is_inside_group(stay_card, g1_after))

    def test_add_near_standalone_card_avoids_adjacent_group(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            cpath = Path(td) / "board.canvas"
            c1 = {"id": "card111111111111", "type": "text", "x": 0, "y": 0, "width": 240, "height": 100, "text": "Root"}
            g1 = {"id": "group11111111111", "type": "group", "x": 280, "y": 0, "width": 360, "height": 300, "label": "Adjacent"}
            self._write(cpath, {"nodes": [g1, c1], "edges": []})

            run_cli("add", str(cpath), "--near", c1["id"], "--dir", "right", "--text", "Sibling")
            data = self._read(cpath)
            new_card = next(n for n in data["nodes"] if n.get("text") == "Sibling")
            self.assertFalse(canvas_mod.rects_overlap(rect_of(new_card), rect_of(g1), padding=140))

    def test_group_wrap_upward_expansion_clears_neighbor_and_preserves_far_nodes(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            cpath = Path(td) / "board.canvas"
            top_card = {"id": "topcard111111111", "type": "text", "x": 0, "y": 0, "width": 300, "height": 120, "text": "Above"}
            wrap_a = {"id": "wrapa11111111111", "type": "text", "x": 0, "y": 160, "width": 300, "height": 120, "text": "Wrap A"}
            wrap_b = {"id": "wrapb11111111111", "type": "text", "x": 0, "y": 310, "width": 300, "height": 120, "text": "Wrap B"}
            far_card = {"id": "farcard111111111", "type": "text", "x": 2000, "y": 2000, "width": 240, "height": 100, "text": "Far"}
            self._write(cpath, {"nodes": [top_card, wrap_a, wrap_b, far_card], "edges": []})

            # -52px top title-bar expansion (160 - 52 = 108) would overlap top_card (bottom=120)
            run_cli("group", str(cpath), "--wrap", f"{wrap_a['id']},{wrap_b['id']}", "--label", "Wrapped")

            data = self._read(cpath)
            self._assert_top_level_clearance(data, group_gap=140, card_gap=80)

            grp = next(n for n in data["nodes"] if n["type"] == "group")
            wa = next(n for n in data["nodes"] if n["id"] == wrap_a["id"])
            wb = next(n for n in data["nodes"] if n["id"] == wrap_b["id"])
            far_after = next(n for n in data["nodes"] if n["id"] == far_card["id"])

            self.assertTrue(canvas_mod.is_inside_group(wa, grp))
            self.assertTrue(canvas_mod.is_inside_group(wb, grp))
            self.assertEqual((far_after["x"], far_after["y"]), (2000, 2000))

    def test_group_empty_near_and_wrap_tidy_avoid_neighbors(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            cpath = Path(td) / "board.canvas"
            g1 = {"id": "group11111111111", "type": "group", "x": 0, "y": 0, "width": 400, "height": 300, "label": "G1"}
            g2 = {"id": "group22222222222", "type": "group", "x": 540, "y": 0, "width": 400, "height": 300, "label": "G2"}
            c1 = {"id": "card111111111111", "type": "text", "x": 450, "y": 40, "width": 240, "height": 100, "text": "C1"}
            self._write(cpath, {"nodes": [g1, g2, c1], "edges": []})

            # Empty group near g1 should not overlap g2
            run_cli("group", str(cpath), "--label", "EmptyG", "--near", g1["id"], "--dir", "right")
            # Wrap c1 with --tidy should clear both g1 and g2
            run_cli("group", str(cpath), "--wrap", c1["id"], "--label", "WrappedC1", "--tidy")

            data = self._read(cpath)
            self._assert_top_level_clearance(data, group_gap=140, card_gap=80)

    def test_add_near_and_tidy_standalone_card_gap_80(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            cpath = Path(td) / "standalone.canvas"
            a = {"id": "carda11111111111", "type": "text", "x": 0, "y": 0, "width": 260, "height": 120, "text": "Shift Summary"}
            b = {"id": "cardb11111111111", "type": "text", "x": 284, "y": 0, "width": 260, "height": 120, "text": "Wiki"}
            self._write(cpath, {"nodes": [a, b], "edges": []})

            # `tidy` should push standalone cards from 24px -> >=80px apart
            run_cli("tidy", str(cpath))
            data = self._read(cpath)
            self._assert_top_level_clearance(data, group_gap=140, card_gap=80)

            # `add --near` between standalone cards should also default to >=80px clearance
            run_cli("add", str(cpath), "--near", a["id"], "--dir", "below", "--link", "--label", "Calm UX", "--text", "Note")
            data2 = self._read(cpath)
            self._assert_top_level_clearance(data2, group_gap=140, card_gap=80)

            # Adding another card in the same direction should avoid colliding within 80px
            run_cli("add", str(cpath), "--near", a["id"], "--dir", "right", "--text", "Side")
            data3 = self._read(cpath)
            self._assert_top_level_clearance(data3, group_gap=140, card_gap=80)

    def test_tidy_deoverlaps_groups_standalone_and_internal_cards(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            cpath = Path(td) / "messy.canvas"
            # Two overlapping top-level groups + overlapping internal cards + overlapping standalone card
            g1 = {"id": "g111111111111111", "type": "group", "x": 0, "y": 0, "width": 420, "height": 320, "label": "Alpha"}
            g2 = {"id": "g222222222222222", "type": "group", "x": 180, "y": 100, "width": 420, "height": 320, "label": "Beta"}
            a1 = {"id": "a111111111111111", "type": "text", "x": 24, "y": 52, "width": 320, "height": 120, "text": "Alpha 1"}
            a2 = {"id": "a222222222222222", "type": "text", "x": 24, "y": 100, "width": 320, "height": 120, "text": "Alpha 2"}
            b1 = {"id": "b111111111111111", "type": "text", "x": 204, "y": 152, "width": 320, "height": 120, "text": "Beta 1"}
            solo = {"id": "solo111111111111", "type": "text", "x": 50, "y": 280, "width": 260, "height": 120, "text": "Solo"}
            edge = {"id": "e111111111111111", "fromNode": a1["id"], "fromSide": "top", "toNode": b1["id"], "toSide": "bottom", "label": "flows"}
            self._write(cpath, {"nodes": [g1, g2, a1, a2, b1, solo], "edges": [edge]})

            # Note: a2 overlaps a1 inside g1, b1 is inside g2, solo sits near bottom of g1
            run_cli("tidy", str(cpath))
            data = self._read(cpath)
            self._assert_top_level_clearance(data, group_gap=140, card_gap=80)

            nmap = {n["id"]: n for n in data["nodes"]}
            # Members stay inside their parent groups
            self.assertTrue(canvas_mod.is_inside_group(nmap[a1["id"]], nmap[g1["id"]]))
            self.assertTrue(canvas_mod.is_inside_group(nmap[a2["id"]], nmap[g1["id"]]))
            self.assertTrue(canvas_mod.is_inside_group(nmap[b1["id"]], nmap[g2["id"]]))
            # Internal sibling cards do not overlap
            self.assertFalse(canvas_mod.rects_overlap(rect_of(nmap[a1["id"]]), rect_of(nmap[a2["id"]]), padding=20))
            # Edge sides updated from stale top/bottom
            e_after = data["edges"][0]
            expected_fs, expected_ts = canvas_mod.compute_best_sides(nmap[a1["id"]], nmap[b1["id"]])
            self.assertEqual((e_after["fromSide"], e_after["toSide"]), (expected_fs, expected_ts))

            # Idempotent re-run
            snap_before = json.dumps(data, sort_keys=True)
            run_cli("tidy", str(cpath))
            self.assertEqual(json.dumps(self._read(cpath), sort_keys=True), snap_before)

    def test_tidy_preserves_nested_groups(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            cpath = Path(td) / "nested.canvas"
            outer = {"id": "outer11111111111", "type": "group", "x": 0, "y": 0, "width": 600, "height": 500, "label": "Outer"}
            inner = {"id": "inner11111111111", "type": "group", "x": 40, "y": 80, "width": 300, "height": 220, "label": "Inner"}
            inner_card = {"id": "incard1111111111", "type": "text", "x": 64, "y": 132, "width": 240, "height": 100, "text": "Nested card"}
            neighbor = {"id": "neigh11111111111", "type": "group", "x": 300, "y": 50, "width": 400, "height": 300, "label": "Neighbor"}
            self._write(cpath, {"nodes": [outer, inner, neighbor, inner_card], "edges": []})

            run_cli("tidy", str(cpath))
            data = self._read(cpath)
            self._assert_top_level_clearance(data, group_gap=140, card_gap=80)

            nmap = {n["id"]: n for n in data["nodes"]}
            self.assertTrue(canvas_mod.is_group_nested_in(nmap[inner["id"]], nmap[outer["id"]]))
            self.assertTrue(canvas_mod.is_inside_group(nmap[inner_card["id"]], nmap[inner["id"]]))

    def test_skill_flag_outputs_clean_frontmatter(self) -> None:
        res = run_cli("--skill")
        self.assertEqual(res.returncode, 0)
        self.assertEqual(res.stderr, "")
        self.assertTrue(res.stdout.startswith("---\n"))
        self.assertIn("name: karta\n", res.stdout)
        self.assertIn(f"version: {canvas_mod.__version__}\n", res.stdout)
        self.assertNotIn("\x1b[", res.stdout)
        for verb in ("read", "get", "add", "update", "link", "unlink", "group", "tidy", "move", "remove", "undo"):
            self.assertIn(verb, res.stdout)

    @unittest.skipUnless(KARTA_BIN.exists(), "Build karta to test CLI handoff")
    def test_native_skill_handoff_matches_checkout(self) -> None:
        result = subprocess.run([str(KARTA_BIN), "--skill"], capture_output=True, text=True, check=True)
        self.assertEqual(result.stdout, run_cli("--skill").stdout)
        self.assertEqual(result.stderr, "")

    def test_version_flag(self) -> None:
        res = run_cli("--version")
        self.assertEqual(res.returncode, 0)
        self.assertIn(canvas_mod.__version__, res.stdout)

    def test_tidy_smoke_on_temp_copy_of_demo_canvas(self) -> None:
        if not DEMO_CANVAS.exists():
            self.skipTest(f"{DEMO_CANVAS} not found")
        with tempfile.TemporaryDirectory() as td:
            tmp_copy = Path(td) / "demo-copy.canvas"
            original_bytes = DEMO_CANVAS.read_bytes()
            tmp_copy.write_bytes(original_bytes)

            run_cli("tidy", str(tmp_copy))
            data = self._read(tmp_copy)
            self._assert_top_level_clearance(data, group_gap=140, card_gap=80)

            if KARTA_BIN.exists():
                chk = subprocess.run(
                    [str(KARTA_BIN), "check", str(tmp_copy)],
                    check=True,
                    capture_output=True,
                    text=True,
                )
                self.assertIn("OK", chk.stdout)

            # Re-running tidy on the tidied copy must be idempotent
            snap_after = json.dumps(data, sort_keys=True)
            run_cli("tidy", str(tmp_copy))
            self.assertEqual(json.dumps(self._read(tmp_copy), sort_keys=True), snap_after)
            # Confirm original file untouched
            self.assertEqual(DEMO_CANVAS.read_bytes(), original_bytes)


class TestAgentWorkflow(unittest.TestCase):
    def setUp(self) -> None:
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.board = Path(temporary.name) / "board.canvas"
        self.path = str(self.board)
        self.card_id = json.loads(run_cli("add", self.path, "--text", "First", "--json").stdout)["id"]
        run_cli("update", self.path, self.card_id, "--append", "Second")

    def assert_rejected(self, verb: str, *args: str) -> None:
        undo = canvas_mod.get_undo_path(self.board)
        original = self.board.read_bytes()
        history = undo.read_bytes()
        result = subprocess.run(
            [sys.executable, str(CLI_PATH), verb, self.path, *args],
            capture_output=True, text=True, input="sample",
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertTrue(result.stderr)
        self.assertEqual(result.stdout, "")
        self.assertEqual(self.board.read_bytes(), original)
        self.assertEqual(undo.read_bytes(), history)

    def test_blank_ids_preserve_canvas_and_undo(self) -> None:
        for blank in ("", "  ", "\t"):
            self.assert_rejected("remove", blank)
        other = json.loads(run_cli("add", self.path, "--text", "Next", "--near", self.card_id,
                                   "--link", "--json").stdout)
        for blank in ("", "  "):
            self.assert_rejected("unlink", "--id", blank)
            self.assert_rejected("remove", self.card_id, blank)

        run_cli("unlink", self.path, "--id", other["edges"][0]["id"][:6])
        run_cli("remove", self.path, other["id"])
        run_cli("remove", self.path, self.card_id[:6])
        self.assertEqual(json.loads(self.board.read_text())["nodes"], [])

    def test_type_specific_updates(self) -> None:
        link_id = json.loads(run_cli("add", self.path, "--url", "https://example.org", "--json").stdout)["id"]
        for flag, value in (("--text", ""), ("--append", "abc"), ("--prepend", "abc"),
                            ("--check", "1"), ("--uncheck", "1"), ("--file", "x.md"),
                            ("--subpath", "#Title"), ("--label", "group")):
            with self.subTest(flag=flag):
                self.assert_rejected("update", link_id, "--width", "111", flag, value)
        for flag in ("--stdin", "--raw", "--no-resize"):
            self.assert_rejected("update", link_id, flag)
        self.assert_rejected("update", self.card_id, "--url", "https://example.org")
        run_cli("update", self.path, link_id, "--url", "https://example.org/new", "--width", "200")
        link = json.loads(run_cli("get", self.path, link_id, "--json").stdout)["nodes"][0]
        self.assertEqual(link["url"], "https://example.org/new")
        self.assertEqual(link["width"], 200)

    def test_skill_is_standalone(self) -> None:
        self.assert_rejected("update", self.card_id, "--text", "--skill")
        self.assert_rejected("add", "--text", "--skill")
        self.assert_rejected("--skill", "read")
        run_cli("update", self.path, self.card_id, "--text=--skill")
        self.assertEqual(json.loads(self.board.read_text())["nodes"][0]["text"], "--skill")
        subprocess.run([sys.executable, str(CLI_PATH), "update", self.path, self.card_id, "--stdin"],
                       text=True, input="--skill\n", capture_output=True, check=True)
        self.assertEqual(json.loads(self.board.read_text())["nodes"][0]["text"], "--skill\n")

    def test_get_json_and_read_diff(self) -> None:
        other = json.loads(run_cli("add", self.path, "--text", "Next", "--near", self.card_id,
                                   "--link", "--json").stdout)
        selected = json.loads(run_cli("get", self.path, self.card_id[:6], "--json").stdout)
        self.assertEqual([n["id"] for n in selected["nodes"]], [self.card_id])
        self.assertEqual(selected["nodes"][0]["type"], "text")
        self.assertEqual(selected["edges"], other["edges"])
        self.assertEqual(selected["edges"][0]["fromNode"], self.card_id)
        self.assertEqual(selected["edges"][0]["toNode"], other["id"])

        full = json.loads(run_cli("read", self.path, "--full", "--json").stdout)
        self.assertEqual(full["mode"], "full")
        self.assertEqual(full["edges"], selected["edges"])
        data = json.loads(self.board.read_text())
        node = data["nodes"][0]
        node["type"] = "group"
        self.board.write_text(json.dumps(data))
        text = run_cli("read", self.path, "--peek", "--diff-only").stdout
        self.assertIn("changed (type)", text)
        self.assertNotIn("SPATIAL INDEX", text)
        run_cli("read", self.path, "--full", "--peek")
        node["extension"] = None
        data["edges"][0]["label"] = "next"
        self.board.write_text(json.dumps(data))
        diff = json.loads(run_cli("read", self.path, "--json", "--diff-only").stdout)
        self.assertEqual(diff["mode"], "diff")
        change = diff["nodes"]["modified"][0]
        self.assertEqual(change["changed_fields"], ["extension", "type"])
        self.assertEqual(change["before"]["type"], "text")
        self.assertEqual(change["after"], node)
        self.assertEqual(diff["edges"]["modified"][0]["after"], data["edges"][0])
        del node["extension"]
        self.board.write_text(json.dumps(data))
        self.assertIn("changed (extension)", run_cli("read", self.path, "--diff-only").stdout)
        self.assertIn("No changes", run_cli("read", self.path, "--diff-only").stdout)

    def test_diff_distinguishes_nested_booleans_from_numbers(self) -> None:
        previous = {"id": "a", "metadata": {"enabled": True}}
        current = {"id": "a", "metadata": {"enabled": 1}}
        changes = canvas_mod.diff_records([previous], [current])
        self.assertEqual(changes["modified"][0]["changed_fields"], ["metadata"])

    def test_get_json_expands_groups_without_duplicates(self) -> None:
        group = json.loads(run_cli("group", self.path, "--wrap", self.card_id, "--json").stdout)
        result = json.loads(run_cli("get", self.path, group["id"], self.card_id, "--json").stdout)
        self.assertEqual([n["id"] for n in result["nodes"]], [group["id"], self.card_id])

    def test_first_read_without_snapshot(self) -> None:
        snapshot = canvas_mod.get_snapshot_path(self.board)
        snapshot.unlink()
        result = json.loads(run_cli("read", self.path, "--json", "--peek", "--diff-only").stdout)
        self.assertEqual(result["mode"], "full")
        self.assertFalse(snapshot.exists())
        run_cli("read", self.path, "--diff-only")
        self.assertTrue(snapshot.exists())

    def test_read_json_added_and_removed(self) -> None:
        data = json.loads(self.board.read_text())
        original = data["nodes"][0].copy()
        data["nodes"][0]["id"] = "external"
        self.board.write_text(json.dumps(data))
        diff = json.loads(run_cli("read", self.path, "--json").stdout)
        self.assertEqual(diff["nodes"]["added"], data["nodes"])
        self.assertEqual(diff["nodes"]["removed"], [original])
        self.assertEqual(diff["nodes"]["modified"], [])


class TestCanvasSafetyAndState(unittest.TestCase):
    def _env_with_state(self, state_dir: Path) -> dict[str, str]:
        env = os.environ.copy()
        env["KARTA_STATE_DIR"] = str(state_dir)
        return env

    def test_private_state_dir_and_file_permissions(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            state_dir = base / "state"
            cpath = base / "board.canvas"
            cpath.write_text(json.dumps({"nodes": [], "edges": []}), encoding="utf-8")
            env = self._env_with_state(state_dir)

            run_cli("read", str(cpath), env=env)
            run_cli("add", str(cpath), "--text", "Private note", env=env)

            self.assertTrue(state_dir.is_dir())
            self.assertEqual(stat.S_IMODE(state_dir.stat().st_mode), 0o700)
            state_files = list(state_dir.iterdir())
            self.assertGreaterEqual(len(state_files), 3)  # snapshot, undo, lock
            for f in state_files:
                self.assertEqual(stat.S_IMODE(f.stat().st_mode), 0o600, f"Expected 0600 on {f}")

            # Also verify XDG_STATE_HOME fallback
            xdg_home = base / "xdg_state"
            xdg_env = os.environ.copy()
            xdg_env.pop("KARTA_STATE_DIR", None)
            xdg_env["XDG_STATE_HOME"] = str(xdg_home)
            run_cli("read", str(cpath), env=xdg_env)
            xdg_karta = xdg_home / "karta-cli"
            self.assertTrue(xdg_karta.is_dir())
            self.assertEqual(stat.S_IMODE(xdg_karta.stat().st_mode), 0o700)

    def test_empty_existing_file_raises_error(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            cpath = base / "empty.canvas"
            cpath.write_text("", encoding="utf-8")
            env = self._env_with_state(base / "state")

            for cmd in (("read", str(cpath)), ("add", str(cpath), "--text", "Hello")):
                res = subprocess.run(
                    [sys.executable, str(CLI_PATH), *cmd],
                    capture_output=True,
                    text=True,
                    env=env,
                )
                self.assertNotEqual(res.returncode, 0)
                self.assertIn("empty", res.stderr.lower())

    def test_undo_refuses_external_edit_and_preserves_history(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            state_dir = base / "state"
            cpath = base / "board.canvas"
            cpath.write_text(json.dumps({"nodes": [], "edges": []}), encoding="utf-8")
            env = self._env_with_state(state_dir)

            run_cli("add", str(cpath), "--text", "Card 1", env=env)
            run_cli("add", str(cpath), "--text", "Card 2", env=env)

            # Simulate an external GUI edit
            external = json.loads(cpath.read_text(encoding="utf-8"))
            external["nodes"].append(
                {"id": "ext1111111111111", "type": "text", "x": 400, "y": 400, "width": 200, "height": 100, "text": "GUI Edit"}
            )
            cpath.write_text(json.dumps(external, indent="\t") + "\n", encoding="utf-8")

            undo_file = next(state_dir.glob("*.undo.json"))
            history_len_before = len(json.loads(undo_file.read_text(encoding="utf-8")))

            # Undo must refuse without --force and must NOT pop history
            res = subprocess.run(
                [sys.executable, str(CLI_PATH), "undo", str(cpath)],
                capture_output=True,
                text=True,
                env=env,
            )
            self.assertNotEqual(res.returncode, 0)
            self.assertIn("external changes", res.stderr.lower())
            after_refused = json.loads(cpath.read_text(encoding="utf-8"))
            self.assertTrue(any(n["id"] == "ext1111111111111" for n in after_refused["nodes"]))
            self.assertEqual(len(json.loads(undo_file.read_text(encoding="utf-8"))), history_len_before)

            # --force overrides and pops history
            run_cli("undo", str(cpath), "--force", env=env)
            restored = json.loads(cpath.read_text(encoding="utf-8"))
            self.assertEqual([n.get("text") for n in restored["nodes"]], ["Card 1"])
            self.assertEqual(len(json.loads(undo_file.read_text(encoding="utf-8"))), history_len_before - 1)

    def test_atomic_write_preserves_mode_and_no_temp_leftovers(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            cpath = base / "mode.canvas"
            cpath.write_text(json.dumps({"nodes": [], "edges": []}), encoding="utf-8")
            os.chmod(cpath, 0o640)
            env = self._env_with_state(base / "state")

            run_cli("add", str(cpath), "--text", "Atomic", env=env)
            self.assertEqual(stat.S_IMODE(cpath.stat().st_mode), 0o640)
            leftovers = [p for p in base.iterdir() if p.name.endswith(".tmp")]
            self.assertEqual(leftovers, [])

    def test_concurrent_adds_do_not_lose_updates(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            cpath = base / "race.canvas"
            cpath.write_text(json.dumps({"nodes": [], "edges": []}), encoding="utf-8")
            env = self._env_with_state(base / "state")

            procs = [
                subprocess.Popen(
                    [sys.executable, str(CLI_PATH), "add", str(cpath), "--text", f"Card {i}"],
                    stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE,
                    text=True,
                    env=env,
                )
                for i in range(4)
            ]
            for p in procs:
                out, err = p.communicate(timeout=15)
                self.assertEqual(p.returncode, 0, f"stderr={err} stdout={out}")

            data = json.loads(cpath.read_text(encoding="utf-8"))
            texts = sorted(n.get("text", "") for n in data["nodes"])
            self.assertEqual(texts, [f"Card {i}" for i in range(4)])

    def test_expected_hash_rejects_stale_overwrite(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            cpath = base / "stale.canvas"
            initial = {"nodes": [{"id": "n1", "type": "text", "x": 0, "y": 0, "width": 200, "height": 100, "text": "v1"}], "edges": []}
            cpath.write_text(json.dumps(initial), encoding="utf-8")
            old_hash = canvas_mod.canvas_hash(initial)

            # Simulate external writer replacing file before save_canvas
            external = {"nodes": [{"id": "n1", "type": "text", "x": 0, "y": 0, "width": 200, "height": 100, "text": "external"}], "edges": []}
            cpath.write_text(json.dumps(external), encoding="utf-8")

            stale_new = {"nodes": [{"id": "n1", "type": "text", "x": 0, "y": 0, "width": 200, "height": 100, "text": "stale"}], "edges": []}
            with unittest.mock.patch.dict(os.environ, {"KARTA_STATE_DIR": str(base / "state")}):
                with self.assertRaises(RuntimeError):
                    canvas_mod.save_canvas(cpath, stale_new, expected_hash=old_hash)

            on_disk = json.loads(cpath.read_text(encoding="utf-8"))
            self.assertEqual(on_disk["nodes"][0]["text"], "external")

    def test_symlink_preserved_and_shared_undo(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            target = base / "target.canvas"
            link = base / "link.canvas"
            target.write_text(json.dumps({"nodes": [], "edges": []}), encoding="utf-8")
            link.symlink_to(target)
            env = self._env_with_state(base / "state")

            run_cli("add", str(link), "--text", "Via symlink", env=env)
            self.assertTrue(link.is_symlink(), "Symlink must not be replaced by a regular file")
            self.assertEqual(len(json.loads(target.read_text(encoding="utf-8"))["nodes"]), 1)

            run_cli("undo", str(link), env=env)
            self.assertTrue(link.is_symlink())
            self.assertEqual(len(json.loads(target.read_text(encoding="utf-8"))["nodes"]), 0)

    def test_failed_replace_does_not_poison_undo_history(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            state_dir = base / "state"
            cpath = base / "fail.canvas"
            orig = {"nodes": [{"id": "n1", "type": "text", "x": 0, "y": 0, "width": 200, "height": 100, "text": "Original"}], "edges": []}
            cpath.write_text(json.dumps(orig), encoding="utf-8")
            modified = {"nodes": [{"id": "n1", "type": "text", "x": 0, "y": 0, "width": 200, "height": 100, "text": "Changed"}], "edges": []}

            with unittest.mock.patch.dict(os.environ, {"KARTA_STATE_DIR": str(state_dir)}):
                with unittest.mock.patch.object(canvas_mod.os, "replace", side_effect=OSError("boom")):
                    with self.assertRaises(OSError):
                        canvas_mod.save_canvas(cpath, modified)

            self.assertEqual(json.loads(cpath.read_text(encoding="utf-8"))["nodes"][0]["text"], "Original")
            self.assertEqual(list(state_dir.glob("*.undo.json")), [])

    def test_legacy_undo_requires_force(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            state_dir = base / "state"
            state_dir.mkdir(mode=0o700)
            cpath = base / "legacy.canvas"
            curr = {"nodes": [{"id": "n1", "type": "text", "x": 0, "y": 0, "width": 200, "height": 100, "text": "Newer"}], "edges": []}
            legacy_prev = {"nodes": [{"id": "n1", "type": "text", "x": 0, "y": 0, "width": 200, "height": 100, "text": "Legacy"}], "edges": []}
            cpath.write_text(json.dumps(curr), encoding="utf-8")
            key = canvas_mod.state_key_for_path(cpath)
            undo_path = state_dir / f"{key}.undo.json"
            undo_path.write_text(json.dumps([legacy_prev]), encoding="utf-8")
            env = self._env_with_state(state_dir)

            res = subprocess.run(
                [sys.executable, str(CLI_PATH), "undo", str(cpath)],
                capture_output=True,
                text=True,
                env=env,
            )
            self.assertNotEqual(res.returncode, 0)
            self.assertIn("--force", res.stderr)
            self.assertEqual(json.loads(cpath.read_text(encoding="utf-8"))["nodes"][0]["text"], "Newer")
            self.assertEqual(len(json.loads(undo_path.read_text(encoding="utf-8"))), 1)

            run_cli("undo", str(cpath), "--force", env=env)
            self.assertEqual(json.loads(cpath.read_text(encoding="utf-8"))["nodes"][0]["text"], "Legacy")

    def test_move_nested_groups_moves_all_descendants(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            cpath = base / "nested-move.canvas"
            outer = {"id": "outer11111111111", "type": "group", "x": 0, "y": 0, "width": 600, "height": 500, "label": "Outer"}
            inner = {"id": "inner11111111111", "type": "group", "x": 40, "y": 60, "width": 320, "height": 220, "label": "Inner"}
            card = {"id": "card111111111111", "type": "text", "x": 60, "y": 110, "width": 200, "height": 100, "text": "Nested"}
            cpath.write_text(json.dumps({"nodes": [outer, inner, card], "edges": []}), encoding="utf-8")
            env = self._env_with_state(base / "state")

            run_cli("move", str(cpath), outer["id"], "--dx", "100", "--dy", "50", env=env)
            nmap = {n["id"]: n for n in json.loads(cpath.read_text(encoding="utf-8"))["nodes"]}
            self.assertEqual((nmap[outer["id"]]["x"], nmap[outer["id"]]["y"]), (100, 50))
            self.assertEqual((nmap[inner["id"]]["x"], nmap[inner["id"]]["y"]), (140, 110))
            self.assertEqual((nmap[card["id"]]["x"], nmap[card["id"]]["y"]), (160, 160))

    def test_update_expands_enclosing_and_ancestor_groups(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            cpath = base / "nested-expand.canvas"
            outer = {"id": "outer11111111111", "type": "group", "x": 0, "y": 0, "width": 400, "height": 220, "label": "Outer"}
            inner = {"id": "inner11111111111", "type": "group", "x": 20, "y": 50, "width": 340, "height": 150, "label": "Inner"}
            card = {"id": "card111111111111", "type": "text", "x": 40, "y": 90, "width": 260, "height": 90, "text": "Short"}
            cpath.write_text(json.dumps({"nodes": [outer, inner, card], "edges": []}), encoding="utf-8")
            env = self._env_with_state(base / "state")

            long_text = "\\n".join(f"Line {i}" for i in range(18))
            run_cli("update", str(cpath), card["id"], "--text", long_text, env=env)
            nmap = {n["id"]: n for n in json.loads(cpath.read_text(encoding="utf-8"))["nodes"]}
            self.assertTrue(canvas_mod.is_inside_group(nmap[card["id"]], nmap[inner["id"]]))
            self.assertTrue(canvas_mod.is_group_nested_in(nmap[inner["id"]], nmap[outer["id"]]))
            self.assertGreaterEqual(
                nmap[outer["id"]]["y"] + nmap[outer["id"]]["height"],
                nmap[inner["id"]]["y"] + nmap[inner["id"]]["height"],
            )

    def test_read_diff_detects_background_fields(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            cpath = base / "bg.canvas"
            grp = {"id": "g111111111111111", "type": "group", "x": 0, "y": 0, "width": 400, "height": 300, "label": "BG"}
            cpath.write_text(json.dumps({"nodes": [grp], "edges": []}), encoding="utf-8")
            env = self._env_with_state(base / "state")

            run_cli("read", str(cpath), env=env)
            grp["background"] = "bg.png"
            grp["backgroundStyle"] = "cover"
            cpath.write_text(json.dumps({"nodes": [grp], "edges": []}), encoding="utf-8")

            res = run_cli("read", str(cpath), env=env)
            self.assertIn("background", res.stdout)
            self.assertIn("backgroundStyle", res.stdout)

    def test_check_skips_fenced_code_blocks(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            cpath = base / "fenced.canvas"
            text = "```markdown\n- [ ] Fenced example\n```\n~~~\n- [ ] Tilde example\n~~~\n- [ ] Real task"
            card = {"id": "c111111111111111", "type": "text", "x": 0, "y": 0, "width": 300, "height": 200, "text": text}
            cpath.write_text(json.dumps({"nodes": [card], "edges": []}), encoding="utf-8")
            env = self._env_with_state(base / "state")

            res = subprocess.run(
                [sys.executable, str(CLI_PATH), "update", str(cpath), card["id"], "--check", "Fenced example"],
                capture_output=True,
                text=True,
                env=env,
            )
            self.assertNotEqual(res.returncode, 0)

            run_cli("update", str(cpath), card["id"], "--check", "1", env=env)
            updated = json.loads(cpath.read_text(encoding="utf-8"))["nodes"][0]["text"]
            self.assertIn("- [ ] Fenced example", updated)
            self.assertIn("- [ ] Tilde example", updated)
            self.assertIn("- [x] Real task", updated)

    def test_expected_rev_guards_missing_created_and_deleted(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            state_dir = base / "state"
            cpath = base / "rev.canvas"

            # 1. File loaded as MISSING, then created externally -> must refuse overwrite
            with unittest.mock.patch.dict(os.environ, {"KARTA_STATE_DIR": str(state_dir)}):
                _, rev_missing = canvas_mod.load_canvas_with_rev(cpath, create_if_missing=True)
                self.assertEqual(rev_missing, canvas_mod.MISSING_REV)
                cpath.write_text(json.dumps({"nodes": [{"id": "ext", "type": "text", "x": 0, "y": 0, "width": 100, "height": 80, "text": "External"}], "edges": []}), encoding="utf-8")
                with self.assertRaises(RuntimeError):
                    canvas_mod.save_canvas(cpath, {"nodes": [], "edges": []}, expected_rev=rev_missing)
                self.assertEqual(json.loads(cpath.read_text(encoding="utf-8"))["nodes"][0]["text"], "External")

                # 2. File loaded while existing, then deleted externally -> must refuse recreate
                _, rev_existing = canvas_mod.load_canvas_with_rev(cpath)
                cpath.unlink()
                with self.assertRaises(RuntimeError):
                    canvas_mod.save_canvas(cpath, {"nodes": [], "edges": []}, expected_rev=rev_existing)
                self.assertFalse(cpath.exists())

    def test_malformed_nodes_and_negative_dimensions_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            env = self._env_with_state(base / "state")
            bad = base / "bad.canvas"
            bad.write_text(json.dumps({"nodes": {"oops": 1}, "edges": []}), encoding="utf-8")
            res = subprocess.run(
                [sys.executable, str(CLI_PATH), "add", str(bad), "--text", "Hi"],
                capture_output=True,
                text=True,
                env=env,
            )
            self.assertNotEqual(res.returncode, 0)
            self.assertIn("nodes", res.stderr.lower())

            good = base / "good.canvas"
            good.write_text(json.dumps({"nodes": [{"id": "c1", "type": "text", "x": 0, "y": 0, "width": 200, "height": 100, "text": "OK"}], "edges": []}), encoding="utf-8")
            res_neg = subprocess.run(
                [sys.executable, str(CLI_PATH), "update", str(good), "c1", "--width", "-50"],
                capture_output=True,
                text=True,
                env=env,
            )
            self.assertNotEqual(res_neg.returncode, 0)
            self.assertIn("positive", res_neg.stderr.lower())

            res_grp_neg = subprocess.run(
                [sys.executable, str(CLI_PATH), "group", str(good), "--label", "Bad", "--height", "-10"],
                capture_output=True,
                text=True,
                env=env,
            )
            self.assertNotEqual(res_grp_neg.returncode, 0)
            self.assertIn("positive", res_grp_neg.stderr.lower())

    def test_update_explicit_height_expands_enclosing_group(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            cpath = base / "explicit-h.canvas"
            grp = {"id": "g111111111111111", "type": "group", "x": 0, "y": 0, "width": 400, "height": 220, "label": "G"}
            card = {"id": "c111111111111111", "type": "text", "x": 20, "y": 60, "width": 260, "height": 100, "text": "Small"}
            cpath.write_text(json.dumps({"nodes": [grp, card], "edges": []}), encoding="utf-8")
            env = self._env_with_state(base / "state")

            run_cli("update", str(cpath), card["id"], "--height", "900", env=env)
            nmap = {n["id"]: n for n in json.loads(cpath.read_text(encoding="utf-8"))["nodes"]}
            self.assertTrue(canvas_mod.is_inside_group(nmap[card["id"]], nmap[grp["id"]]))
            self.assertGreaterEqual(nmap[grp["id"]]["height"], 900)

    def test_native_create_help_does_not_create_file(self) -> None:
        if not KARTA_BIN.exists():
            self.skipTest(f"{KARTA_BIN} not found")
        with tempfile.TemporaryDirectory() as td:
            res = subprocess.run(
                [str(KARTA_BIN), "create", "--help"],
                cwd=td,
                capture_output=True,
                text=True,
            )
            self.assertEqual(res.returncode, 0)
            self.assertFalse((Path(td) / "--help").exists())

    def test_tidy_refuses_external_swap_after_load(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            state_dir = base / "state"
            cpath = base / "tidy-race.canvas"
            initial = {
                "nodes": [
                    {"id": "a111111111111111", "type": "text", "x": 0, "y": 0, "width": 200, "height": 100, "text": "A"},
                    {"id": "b111111111111111", "type": "text", "x": 10, "y": 10, "width": 200, "height": 100, "text": "B"},
                ],
                "edges": [],
            }
            external = {
                "nodes": [
                    {"id": "ext1111111111111", "type": "text", "x": 0, "y": 0, "width": 200, "height": 100, "text": "External"},
                ],
                "edges": [],
            }
            cpath.write_text(json.dumps(initial), encoding="utf-8")

            orig_load = canvas_mod.load_canvas_with_rev

            def load_then_swap(path: Path, create_if_missing: bool = False):
                data, rev = orig_load(path, create_if_missing=create_if_missing)
                path.write_text(json.dumps(external), encoding="utf-8")
                return data, rev

            import argparse
            args = argparse.Namespace(
                canvas=str(cpath),
                group=None,
                root=None,
                mode="stack",
                cols=2,
                dir="right",
                gap=24,
                top_card_gap=80,
                group_gap=140,
                pack_groups=False,
            )
            with unittest.mock.patch.dict(os.environ, {"KARTA_STATE_DIR": str(state_dir)}):
                with unittest.mock.patch.object(canvas_mod, "load_canvas_with_rev", side_effect=load_then_swap):
                    with self.assertRaises(RuntimeError):
                        canvas_mod.cmd_tidy(args)

            self.assertEqual(json.loads(cpath.read_text(encoding="utf-8")), external)

    def test_add_and_group_json_and_gap_alias(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            cpath = base / "chain.canvas"
            cpath.write_text(json.dumps({"nodes": [], "edges": []}), encoding="utf-8")
            env = self._env_with_state(base / "state")

            r1 = run_cli("add", str(cpath), "--text", "Card 1", "--json", env=env)
            d1 = json.loads(r1.stdout)
            self.assertIn("id", d1)
            c1 = d1["id"]

            r2 = run_cli("add", str(cpath), "--text", "Card 2", "--near", c1, "--json", env=env)
            d2 = json.loads(r2.stdout)
            c2 = d2["id"]
            self.assertNotEqual(c1, c2)

            # group --wrap --json returns new group id
            rw = run_cli("group", str(cpath), "--wrap", c1, "--label", "Wrap", "--json", env=env)
            dw = json.loads(rw.stdout)
            self.assertEqual(dw["mode"], "wrap")
            gid = dw["id"]

            # group --into --json returns destination group id
            ri = run_cli("group", str(cpath), "--into", gid, "--ids", c2, "--json", env=env)
            di = json.loads(ri.stdout)
            self.assertEqual(di["mode"], "into")
            self.assertEqual(di["id"], gid)

            # group --gap alias works for empty group placement
            rg = run_cli("group", str(cpath), "--label", "Far", "--near", gid, "--dir", "right", "--gap", "200", "--json", env=env)
            dg = json.loads(rg.stdout)
            self.assertEqual(dg["mode"], "create")
            nmap = {n["id"]: n for n in json.loads(cpath.read_text(encoding="utf-8"))["nodes"]}
            self.assertGreaterEqual(nmap[dg["id"]]["x"] - (nmap[gid]["x"] + nmap[gid]["width"]), 200)


if __name__ == "__main__":
    unittest.main()
