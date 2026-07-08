from __future__ import annotations
import os, re, subprocess, sys, webbrowser
from pathlib import Path
from PySide6.QtCore import Qt, QThread, Signal
from PySide6.QtGui import QFont, QCloseEvent
from PySide6.QtWidgets import (
    QApplication, QComboBox, QHBoxLayout, QLabel,
    QMainWindow, QMessageBox, QPlainTextEdit,
    QProgressBar, QPushButton, QVBoxLayout, QWidget,
)
from . import __version__
from .ports import list_candidates
from .worker import FlashWorker
from .bootwatch import BootWatcher

_PCT_RE = re.compile(r"\((\d{1,3})\s*%\)")

STEPS = [
    "1. Прошивка платы",
    "2. Загрузка платы, поиск IP",
    "3. Открытие диагностики в браузере",
]

ICON_WAIT  = "   "
ICON_RUN   = ">> "
ICON_OK    = "OK "
ICON_ERR   = "!! "


class MainWindow(QMainWindow):
    def __init__(self, build_dir: Path) -> None:
        super().__init__()
        self._build = build_dir
        self._worker: FlashWorker | None = None
        self._watch: BootWatcher | None = None
        self._last_port: str = ""
        self.setWindowTitle(f"esp32s3-diag Flasher {__version__}")
        self.setFixedSize(600, 460)

        cw = QWidget()
        self.setCentralWidget(cw)
        root = QVBoxLayout(cw)
        root.setContentsMargins(16, 16, 16, 16)
        root.setSpacing(10)

        # --- COM row ---
        row = QHBoxLayout()
        row.addWidget(QLabel("COM-порт:"))
        self.cbo = QComboBox()
        row.addWidget(self.cbo, 1)
        btn_r = QPushButton("Обновить")
        btn_r.clicked.connect(self._refresh)
        row.addWidget(btn_r)
        root.addLayout(row)

        # --- Steps ---
        self._step_labels: list[QLabel] = []
        steps_font = QFont("Consolas", 10)
        for s in STEPS:
            lbl = QLabel(f"{ICON_WAIT}{s}")
            lbl.setFont(steps_font)
            root.addWidget(lbl)
            self._step_labels.append(lbl)

        # --- Progress ---
        self._progress = QProgressBar()
        self._progress.setRange(0, 100)
        self._progress.setValue(0)
        self._progress.setFormat("готов")
        self._progress.setMinimumHeight(24)
        root.addWidget(self._progress)

        # --- Board URL (manual fallback) ---
        self._link = QLabel("")
        self._link.setTextInteractionFlags(Qt.TextBrowserInteraction)
        self._link.setOpenExternalLinks(True)
        self._link.setWordWrap(True)
        lf = QFont(); lf.setPointSize(11); lf.setBold(True)
        self._link.setFont(lf)
        root.addWidget(self._link)

        # --- Log ---
        self._log = QPlainTextEdit()
        self._log.setReadOnly(True)
        self._log.setMaximumBlockCount(2000)
        self._log.setFont(QFont("Consolas", 9))
        root.addWidget(self._log, 1)

        # --- Start button ---
        self.btn_start = QPushButton("Начать диагностику")
        f = QFont(); f.setBold(True); f.setPointSize(12)
        self.btn_start.setFont(f)
        self.btn_start.setMinimumHeight(48)
        self.btn_start.clicked.connect(self._start)
        root.addWidget(self.btn_start)

        self._refresh()

    def _refresh(self) -> None:
        self.cbo.clear()
        for p in list_candidates():
            if not p.is_blacklisted:
                self.cbo.addItem(p.display, p)
        self._log.appendPlainText(f"[ports] {self.cbo.count()} порт(ов) найдено")

    def _info(self, s: str) -> None:
        self._log.appendPlainText(s)
        m = _PCT_RE.search(s)
        if m:
            v = int(m.group(1))
            self._progress.setValue(v)
            self._progress.setFormat(f"{v}%")

    def _set_step(self, idx: int, icon: str) -> None:
        lbl = self._step_labels[idx]
        text = STEPS[idx]
        lbl.setText(f"{icon}{text}")

    def _start(self) -> None:
        pi = self.cbo.currentData()
        if pi is None:
            QMessageBox.warning(self, "Ошибка", "Выберите COM-порт.")
            return
        bin_path = self._build / "esp32s3_diag.bin"
        if not bin_path.exists():
            QMessageBox.critical(self, "Ошибка", f"Прошивка не найдена:\n{bin_path}")
            return
        self.btn_start.setEnabled(False)
        self.cbo.setEnabled(False)
        self._link.setText("")
        self._last_port = pi.device
        for i in range(len(STEPS)):
            self._set_step(i, ICON_WAIT)
        self._progress.setValue(0)
        self._progress.setFormat("прошивка...")
        self._set_step(0, ICON_RUN)
        self._worker = FlashWorker(pi.device, self._build, erase=False)
        self._worker.log.connect(self._info)
        self._worker.phase.connect(self._on_phase)
        self._worker.done.connect(self._on_flash_done)
        self._worker.start()

    def _on_phase(self, s: str) -> None:
        if s == "erase":
            self._progress.setRange(0, 0)
            self._progress.setFormat("стирание...")
        elif s == "write":
            self._progress.setRange(0, 100)
            self._progress.setValue(0)
        elif s.startswith("pct:"):
            v = int(s[4:])
            self._progress.setValue(v)
            self._progress.setFormat(f"{v}%")

    def _on_flash_done(self, ok: bool) -> None:
        if self._worker:
            self._worker.deleteLater()
            self._worker = None
        if not ok:
            self._set_step(0, ICON_ERR)
            self._progress.setFormat("ошибка")
            self.btn_start.setEnabled(True)
            self.cbo.setEnabled(True)
            QMessageBox.critical(self, "Ошибка", "Ошибка прошивки. Проверьте порт и повторите.")
            return
        self._set_step(0, ICON_OK)
        self._progress.setValue(100)
        self._set_step(1, ICON_RUN)
        self._progress.setFormat("плата грузится, ищу IP...")
        self._watch = BootWatcher(self._last_port)
        self._watch.log.connect(self._info)
        self._watch.ip_found.connect(self._on_ip)
        self._watch.no_ip.connect(self._on_no_ip)
        self._watch.start()

    def _open_url(self, url: str) -> bool:
        try:
            if sys.platform == "win32":
                os.startfile(url); return True
        except Exception as e:
            self._info(f"[browser] startfile: {e}")
        try:
            if webbrowser.open(url): return True
        except Exception as e:
            self._info(f"[browser] wb: {e}")
        try:
            subprocess.Popen(["cmd","/c","start","",url]); return True
        except Exception as e:
            self._info(f"[browser] cmd: {e}"); return False

    def _on_ip(self, ip: str) -> None:
        self._set_step(1, ICON_OK)
        self._set_step(2, ICON_RUN)
        url = f"http://{ip}/"
        self._link.setText(
            f'Страница платы: <a href="{url}">{url}</a><br>'
            f'Если не открылась сама — кликните ссылку или введите адрес в браузере.')
        self._progress.setFormat("открываю браузер...")
        ok = self._open_url(url)
        self._set_step(2, ICON_OK if ok else ICON_ERR)
        self._progress.setFormat("готово")
        self._info(f"=== Готово. Диагностика: {url} ===")
        self._finish_buttons()

    def _on_no_ip(self) -> None:
        self._set_step(1, ICON_ERR)
        self._link.setText(
            'IP платы не найден за 45 с.<br>'
            'Попробуйте <a href="http://esp32s3-diag.local/">http://esp32s3-diag.local/</a> '
            'или найдите IP платы в списке клиентов роутера и откройте http://&lt;IP&gt;/')
        self._progress.setFormat("IP не найден")
        self._info("=== IP не найден. Откройте страницу платы вручную (см. ссылку выше) ===")
        self._finish_buttons()

    def _finish_buttons(self) -> None:
        self.btn_start.setText("Запустить снова")
        self.btn_start.setEnabled(True)
        self.cbo.setEnabled(True)

    def closeEvent(self, e: QCloseEvent) -> None:
        if self._worker and self._worker.isRunning():
            r = QMessageBox.question(self, "Выход",
                "Прошивка ещё идёт. Выйти? Плата может не загрузиться.")
            if r != QMessageBox.Yes:
                e.ignore()
                return
            self._worker.wait(5000)
        if self._watch and self._watch.isRunning():
            self._watch.requestInterruption()
            self._watch.wait(2000)
        super().closeEvent(e)
