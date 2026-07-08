from __future__ import annotations
import io, re, contextlib
from pathlib import Path
from PySide6.QtCore import QThread, Signal

PROGRESS_RE = re.compile(r"\((\d{1,3})\s*%\)")


class _QtStream(io.TextIOBase):
    def __init__(self, worker):
        self._w = worker
        self._buf = ""

    def writable(self):
        return True

    def write(self, s):
        if not s:
            return 0
        self._buf += s
        while "\n" in self._buf:
            line, self._buf = self._buf.split("\n", 1)
            self._w._emit(line.rstrip("\r"))
        if "\r" in self._buf:
            parts = self._buf.split("\r")
            for p in parts[:-1]:
                if p.strip():
                    self._w._emit(p.rstrip())
            self._buf = parts[-1]
        return len(s)

    def flush(self):
        if self._buf.strip():
            self._w._emit(self._buf.rstrip())
        self._buf = ""


class FlashWorker(QThread):
    log   = Signal(str)
    phase = Signal(str)
    done  = Signal(bool)

    def __init__(self, port, build_dir, erase=False):
        super().__init__()
        self._port = port
        self._build = Path(build_dir)
        self._erase = erase

    def _emit(self, line):
        self.log.emit(line)
        m = PROGRESS_RE.search(line)
        if m:
            self.phase.emit(f"pct:{m.group(1)}")

    def _run_esptool(self, argv):
        try:
            import esptool
        except Exception as e:
            self.log.emit(f"[error] esptool import: {e}")
            return False
        stream = _QtStream(self)
        try:
            with contextlib.redirect_stdout(stream), contextlib.redirect_stderr(stream):
                esptool.main(argv)
            stream.flush()
            return True
        except SystemExit as se:
            stream.flush()
            return int(se.code or 0) == 0
        except Exception as e:
            stream.flush()
            self.log.emit(f"[error] {e}")
            return False

    def run(self):
        b = self._build
        boot = str(b / "bootloader" / "bootloader.bin")
        part = str(b / "partition_table" / "partition-table.bin")
        app  = str(b / "esp32s3_diag.bin")
        base = ["--chip", "esp32s3", "-p", self._port, "-b", "460800",
                "--before", "default_reset", "--after", "hard_reset"]
        if self._erase:
            self.phase.emit("erase")
            self.log.emit("=== Erase flash ===")
            if not self._run_esptool(base + ["erase_flash"]):
                self.done.emit(False); return
        self.phase.emit("write")
        self.log.emit("=== Flash ===")
        ok = self._run_esptool(base + ["write_flash",
            "--flash_mode", "dio", "--flash_size", "16MB", "--flash_freq", "80m",
            "0x0", boot, "0x8000", part, "0x10000", app])
        self.done.emit(ok)
