"""Exercise disc import, editing, compilation and native gameplay lookups together."""
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

disc = os.environ.get("PE_TEST_DISC")
if not disc:
    sys.exit(1 if os.environ.get("PE_REQUIRE_GAME_ASSETS") else 77)
tool = Path(__file__).resolve().parents[1] / "tools" / "resident_tables.py"
with TemporaryDirectory() as tmp:
    source = Path(tmp) / "gameplay.json"
    binary = Path(tmp) / "gameplay.dat"
    subprocess.run([sys.executable, tool, "export", disc, source], check=True)
    data = json.loads(source.read_text())
    data["items"][0]["bonusStats"][2] = -27
    data["growth"][6][127] = 34567
    data["levels"][0]["hp"] = 913
    data["experience"][99] = 7654321
    data["spells"][19]["cost"] = 87
    source.write_text(json.dumps(data))
    subprocess.run([sys.executable, tool, "compile", source, binary], check=True)
    subprocess.run([sys.argv[1], "--edited-tables"], check=True,
                   env={**os.environ, "PE_RESIDENT_TABLES": str(binary)})
    # A fresh host process must apply the edited HP during new-game initialization.
    launch = subprocess.run(
        [sys.argv[2], "--disc", disc, "--headless", "--frame-limit", "120"],
        env={**os.environ, "PE_CONFIG_HOME": tmp, "PE_RESIDENT_TABLES": str(binary),
             "SDL_AUDIODRIVER": "dummy"},
        capture_output=True, check=True, timeout=30)
    state = next(json.loads(line) for line in (launch.stdout + launch.stderr).splitlines()
                 if line.startswith(b'{"event":"frame_limit"'))
    if state["character"]["saved_max_hp"] != 913:
        raise AssertionError("the new game did not use the edited level table")
