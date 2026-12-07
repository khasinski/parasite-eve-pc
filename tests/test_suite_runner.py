"""Verify mandatory suites fail closed using real CTest pass/skip/fail fixtures."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

runner = Path(__file__).resolve().parents[1] / 'tools/run_test_suite.py'
with tempfile.TemporaryDirectory() as directory:
    source = Path(directory)
    (source / 'CMakeLists.txt').write_text('''cmake_minimum_required(VERSION 3.21)
project(suite-fixture NONE)
enable_testing()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME pass COMMAND ${Python3_EXECUTABLE} -c "pass")
add_test(NAME skip COMMAND ${Python3_EXECUTABLE} -c "raise SystemExit(77)")
set_tests_properties(skip PROPERTIES SKIP_RETURN_CODE 77)
add_test(NAME fail COMMAND ${Python3_EXECUTABLE} -c "raise SystemExit(1)")
''')
    build = source / 'build'
    subprocess.run(['cmake', '-S', str(source), '-B', str(build)], check=True, capture_output=True)
    for names, accepted in [(['pass'], True), (['pass', 'skip'], False),
                            (['fail'], False), (['missing'], False), (['pass', 'pass'], False)]:
        manifest = source / 'suite.json'
        manifest.write_text(json.dumps({'targets': [], 'tests': names}))
        result = subprocess.run([sys.executable, str(runner), str(build), str(manifest)], capture_output=True, text=True)
        assert (result.returncode == 0) == accepted, (names, result.stdout, result.stderr)
print('Mandatory suite runner: pass/skip/fail/missing/duplicate checks passed')
