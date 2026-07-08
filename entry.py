import sys, multiprocessing, traceback
multiprocessing.freeze_support()
from pathlib import Path
from PySide6.QtWidgets import QApplication, QMessageBox
from flasher.ui import MainWindow

def _excepthook(t, v, tb):
    msg = "".join(traceback.format_exception(t, v, tb))
    try:
        QMessageBox.critical(None, "Ошибка приложения", msg[-1500:])
    except Exception:
        pass

sys.excepthook = _excepthook

if hasattr(sys, "_MEIPASS"):
    build_dir = Path(sys._MEIPASS) / "firmware"
else:
    build_dir = Path(__file__).parent / "build"

app = QApplication(sys.argv)
app.setApplicationName("esp32s3-diag Flasher")
w = MainWindow(build_dir)
w.show()
sys.exit(app.exec())