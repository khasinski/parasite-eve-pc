"""Exercise the launcher's actual snapshot/write block with a local document provider."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
home = os.environ.get("JAVA_HOME")
javac = str(Path(home) / "bin/javac") if home else shutil.which("javac")
java = str(Path(home) / "bin/java") if home else shutil.which("java")
if not javac or not java or subprocess.run([javac, "-version"], capture_output=True).returncode:
    print("SKIP: Java compiler unavailable")
    raise SystemExit(77)
source = (root / "android/app/src/main/java/com/khasinski/parasiteeve/LauncherActivity.java").read_text()
start = source.index("                ArrayList<byte[]> snapshots", source.index("private void exportSaves"))
end = source.index('                result = "Saves exported.', start)
block = source[start:end]
fixture = r'''
import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.util.zip.*;
class SnapshotTest {
    int opened;
    SnapshotTest getContentResolver() { return this; }
    OutputStream openOutputStream(Path destination, String mode) throws IOException {
        ++opened;
        return Files.newOutputStream(destination);
    }
    void export(ArrayList<File> files, Path destination) throws IOException {
BLOCK
    }
    public static void main(String[] args) throws Exception {
        Path root = Path.of(args[0]), card = Files.createDirectory(root.resolve("bu00"));
        Path a = card.resolve("BASLUS-006620000000A"), b = card.resolve("BASLUS-006620000000B");
        Path dest = root.resolve("backup.zip");
        byte[] first = new byte[8192], second = new byte[8192], sentinel = {1, 2, 3, 4};
        Arrays.fill(first, (byte)31); Arrays.fill(second, (byte)79);
        Files.write(a, first);
        ArrayList<File> files = new ArrayList<>(List.of(a.toFile(), b.toFile()));
        SnapshotTest t = new SnapshotTest();
        for (int length : new int[]{8191, 8193, -1}) {
            Files.write(dest, sentinel);
            if (length < 0) Files.deleteIfExists(b); else Files.write(b, new byte[length]);
            boolean refused = false;
            try { t.export(files, dest); } catch (IOException expected) { refused = true; }
            if (!refused || t.opened != 0 || !Arrays.equals(Files.readAllBytes(dest), sentinel))
                throw new AssertionError("Bad source opened or truncated destination: " + length);
        }
        Files.write(b, second);
        t.export(files, dest);
        if (t.opened != 1) throw new AssertionError("Destination must open exactly once");
        try (ZipInputStream zip = new ZipInputStream(Files.newInputStream(dest))) {
            for (int i = 0; i < 2; ++i) {
                ZipEntry entry = zip.getNextEntry();
                String name = "bu00/" + files.get(i).getName();
                if (entry == null || !entry.getName().equals(name) ||
                    !Arrays.equals(zip.readAllBytes(), i == 0 ? first : second))
                    throw new AssertionError("Exported save differs");
            }
            if (zip.getNextEntry() != null) throw new AssertionError("Unexpected ZIP member");
        }
    }
}
'''.replace("BLOCK", block)
with tempfile.TemporaryDirectory(prefix="pe-export-snapshot-") as temp:
    path = Path(temp)
    (path / "SnapshotTest.java").write_text(fixture)
    subprocess.run([javac, str(path / "SnapshotTest.java")], check=True)
    subprocess.run([java, "-cp", temp, "SnapshotTest", temp], check=True)
print("PASS Android export: short/long/missing source preserves destination; ZIP round trip")
