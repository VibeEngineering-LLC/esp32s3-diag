from __future__ import annotations
import sys
from pathlib import Path
from PySide6.QtWidgets import QApplication
from .ui import MainWindow

def main():
    if hasattr(sys, "_MEIPASS"):
        build_dir = Path(sys._MEIPASS) / "firmware"
    else:
        build_dir = Path(__file__).parent.parent / "build"
    app = QApplication(sys.argv)
    app.setApplicationName("esp32s3-diag Flasher")
    w = MainWindow(build_dir)
    w.show()
    sys.exit(app.exec())

if __name__ == "__main__":
    main()
