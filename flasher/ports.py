from __future__ import annotations
from dataclasses import dataclass
import serial.tools.list_ports

BLACKLIST = ("sound", "audio", "blaster", "printer", "mouse", "wacom")
ESP_KW    = ("ch340", "ch343", "cp210", "ftdi", "ft232", "usb serial", "silicon labs", "wch")

@dataclass(frozen=True)
class PortInfo:
    device: str
    description: str
    is_esp: bool
    is_blacklisted: bool

    @property
    def display(self) -> str:
        tag = " (not ESP?)" if not self.is_esp else ""
        return f"{self.device} — {self.description}{tag}"

def list_candidates() -> list[PortInfo]:
    out = []
    for p in serial.tools.list_ports.comports():
        d = ((p.description or "") + " " + (p.manufacturer or "")).lower()
        esp = any(k in d for k in ESP_KW)
        blk = any(k in d for k in BLACKLIST)
        out.append(PortInfo(p.device, p.description or "?", esp, blk))
    out.sort(key=lambda x: (x.is_blacklisted, not x.is_esp, x.device))
    return out

def pick_default(items: list[PortInfo]) -> PortInfo | None:
    for p in items:
        if p.is_esp and not p.is_blacklisted:
            return p
    return None