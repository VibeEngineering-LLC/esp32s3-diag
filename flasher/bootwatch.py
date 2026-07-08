from __future__ import annotations
import re, time, urllib.request
import serial
from PySide6.QtCore import QThread, Signal

_IP_RE = re.compile(rb"Connected, IP: (\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3})")


class BootWatcher(QThread):
    """After flash: read boot log from COM, extract board IP, verify HTTP."""
    log      = Signal(str)
    ip_found = Signal(str)
    no_ip    = Signal()

    def __init__(self, port: str, timeout_s: int = 45):
        super().__init__()
        self._port = port
        self._timeout = timeout_s

    def _read_ip(self) -> str | None:
        s = serial.Serial()
        s.port = self._port
        s.baudrate = 115200
        s.timeout = 1
        s.dtr = False   # do not toggle EN/BOOT lines
        s.rts = False
        s.open()
        try:
            buf = b""
            deadline = time.time() + self._timeout
            while time.time() < deadline and not self.isInterruptionRequested():
                buf += s.read(4096)
                m = _IP_RE.search(buf)
                if m:
                    return m.group(1).decode()
                buf = buf[-8192:]
            return None
        finally:
            s.close()

    def _http_ok(self, ip: str) -> bool:
        for _ in range(10):
            if self.isInterruptionRequested():
                return False
            try:
                urllib.request.urlopen(f"http://{ip}/", timeout=2).read(64)
                return True
            except Exception:
                time.sleep(1)
        return False

    def run(self) -> None:
        ip = None
        try:
            ip = self._read_ip()
        except Exception as e:
            self.log.emit(f"[bootwatch] serial: {e}")
        if not ip:
            self.no_ip.emit()
            return
        self.log.emit(f"[bootwatch] IP платы: {ip}")
        if self._http_ok(ip):
            self.log.emit("[bootwatch] веб-сервер платы отвечает")
        self.ip_found.emit(ip)
