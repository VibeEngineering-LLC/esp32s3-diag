# -*- mode: python -*-
import os
from pathlib import Path
from PyInstaller.utils.hooks import collect_all

block_cipher = None
ROOT = Path(SPECPATH)

PYSIDE6 = r'C:\Users\1\AppData\Roaming\Python\Python314\site-packages\PySide6'

added_files = [
    (str(ROOT / "build" / "esp32s3_diag.bin"),                        "firmware"),
    (str(ROOT / "build" / "bootloader" / "bootloader.bin"),           "firmware/bootloader"),
    (str(ROOT / "build" / "partition_table" / "partition-table.bin"), "firmware/partition_table"),
    (os.path.join(PYSIDE6, "plugins", "platforms"), "PySide6/plugins/platforms"),
    (os.path.join(PYSIDE6, "plugins", "styles"),    "PySide6/plugins/styles"),
    (os.path.join(PYSIDE6, "plugins", "imageformats"), "PySide6/plugins/imageformats"),
]

flasher_datas, flasher_bins, flasher_hidden = collect_all("flasher")
esptool_datas, esptool_bins, esptool_hidden = collect_all("esptool")

a = Analysis(
    [str(ROOT / "entry.py")],
    pathex=[str(ROOT)],
    binaries=flasher_bins + esptool_bins,
    datas=added_files + flasher_datas + esptool_datas,
    hiddenimports=flasher_hidden + esptool_hidden + ["esptool", "serial", "serial.tools.list_ports",
                                    "PySide6.QtCore", "PySide6.QtGui", "PySide6.QtWidgets"],
    hookspath=[],
    runtime_hooks=[],
    excludes=[],
    cipher=block_cipher,
)

pyz = PYZ(a.pure, a.zipped_data, cipher=block_cipher)

exe = EXE(
    pyz,
    a.scripts,
    a.binaries,
    a.zipfiles,
    a.datas,
    name="esp32s3-diag-flasher",
    debug=False,
    strip=False,
    upx=False,
    console=False,
    onefile=True,
)