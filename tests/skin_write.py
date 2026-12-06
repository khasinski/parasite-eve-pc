"""Run the production writer fault tests in an isolated, automatically removed folder."""
import pathlib, subprocess, sys, tempfile
with tempfile.TemporaryDirectory() as directory:
    subprocess.run([sys.argv[1], directory], check=True)
    assert not list(pathlib.Path(directory).glob('.skin-*')), 'Transaction left temporary files'
