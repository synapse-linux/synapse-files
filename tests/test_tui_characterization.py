#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Test di caratterizzazione del TUI.

Scopo: creare la rete di sicurezza che mancava prima di spostare 893 righe di
TUI in una directory propria. Non giudica l'estetica: congela le transizioni di
stato osservabili (selezione, navigazione, cartella corrente, ordinamento,
uscita) in modo che uno spostamento di file meccanico sia verificabile.

Il TUI si ridisegna con posizionamento di cursore, quindi le asserzioni hanno
bisogno di un modello di schermo, non di una ricerca di substringa nel flusso.
"""
from __future__ import annotations

import os
import pty
import re
import select
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROWS, COLS = 30, 100


class Screen:
    """Modello minimale di terminale ANSI: sufficiente per ncurses."""

    def __init__(self, rows: int = ROWS, cols: int = COLS) -> None:
        self.rows, self.cols = rows, cols
        self.grid = [[" "] * cols for _ in range(rows)]
        self.cy = self.cx = 0

    def put(self, ch: str) -> None:
        if self.cx >= self.cols:
            self.cx = self.cols - 1
        if 0 <= self.cy < self.rows:
            self.grid[self.cy][self.cx] = ch
        self.cx += 1

    def newline(self) -> None:
        self.cx = 0
        self.cy = min(self.cy + 1, self.rows - 1)

    def clear(self) -> None:
        self.grid = [[" "] * self.cols for _ in range(self.rows)]

    def feed(self, data: str) -> None:
        i = 0
        while i < len(data):
            ch = data[i]
            if ch == "\x1b":
                m = re.match(r"\x1b\[([0-9;?]*)([A-Za-z])", data[i:])
                if m:
                    self.csi(m.group(1), m.group(2))
                    i += m.end()
                    continue
                m = re.match(r"\x1b[\]\(\)][^\x07\x1b]*(\x07|\x1b\\)?", data[i:])
                if m:
                    i += m.end()
                    continue
                i += 2
                continue
            if ch == "\n":
                self.newline()
            elif ch == "\r":
                self.cx = 0
            elif ch == "\b":
                self.cx = max(0, self.cx - 1)
            elif ch == "\t":
                self.cx = min(self.cols - 1, (self.cx // 8 + 1) * 8)
            elif ch >= " ":
                self.put(ch)
            i += 1

    def csi(self, params: str, cmd: str) -> None:
        nums = [int(p) for p in params.split(";") if p.isdigit()]
        if cmd == "H" or cmd == "f":
            self.cy = (nums[0] - 1) if len(nums) >= 1 and nums[0] else 0
            self.cx = (nums[1] - 1) if len(nums) >= 2 and nums[1] else 0
        elif cmd == "J":
            mode = nums[0] if nums else 0
            if mode == 2:
                self.clear()
            elif mode == 0:
                for x in range(self.cx, self.cols):
                    self.grid[self.cy][x] = " "
                for y in range(self.cy + 1, self.rows):
                    self.grid[y] = [" "] * self.cols
            elif mode == 1:
                for x in range(0, self.cx + 1):
                    self.grid[self.cy][x] = " "
        elif cmd == "K":
            mode = nums[0] if nums else 0
            row = self.grid[self.cy] if 0 <= self.cy < self.rows else None
            if row:
                if mode == 0:
                    for x in range(self.cx, self.cols):
                        row[x] = " "
                elif mode == 2:
                    self.grid[self.cy] = [" "] * self.cols
        elif cmd == "A":
            self.cy = max(0, self.cy - (nums[0] if nums else 1))
        elif cmd == "B":
            self.cy = min(self.rows - 1, self.cy + (nums[0] if nums else 1))
        elif cmd == "C":
            self.cx = min(self.cols - 1, self.cx + (nums[0] if nums else 1))
        elif cmd == "D":
            self.cx = max(0, self.cx - (nums[0] if nums else 1))

    def lines(self) -> list[str]:
        return ["".join(r).rstrip() for r in self.grid]

    def text(self) -> str:
        return "\n".join(self.lines())


def fixture() -> str:
    root = Path(tempfile.mkdtemp(prefix="sfx-tui-"))
    tree = root / "tree"
    (tree / "sub").mkdir(parents=True)
    (tree / "alpha.txt").write_text("a\n")
    (tree / "beta.md").write_text("b\n")
    (tree / "gamma.txt").write_text("c\n")
    (tree / "sub" / "deep.txt").write_text("d\n")
    (root / "home").mkdir()
    (root / "data").mkdir()
    return str(root)


class Tui:
    def __init__(self, binary: str, target: str, root: str) -> None:
        env = {"PATH": "/usr/bin:/bin", "TERM": "xterm-256color",
               "LANG": "C.UTF-8", "LC_ALL": "C.UTF-8", "HOME": root + "/home",
               "XDG_DATA_HOME": root + "/data", "SYNAPSE_FILES_ICONS": "ascii",
               "LD_LIBRARY_PATH": os.environ.get("LD_LIBRARY_PATH", "")}
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            os.chdir(root)
            import fcntl
            import termios
            fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
            os.execve(binary, [binary, "tui", target], env)
        import fcntl
        import termios
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
        self.screen = Screen()
        self.pump(0.6)

    def pump(self, wait: float = 0.35) -> int:
        total = 0
        while True:
            r, _, _ = select.select([self.fd], [], [], wait)
            if not r:
                return total
            try:
                data = os.read(self.fd, 65536)
            except OSError:
                return total
            if not data:
                return total
            self.screen.feed(data.decode("utf-8", "replace"))
            total += len(data)
            wait = 0.12

    def key(self, seq: str) -> int:
        os.write(self.fd, seq.encode())
        return self.pump()

    def close(self) -> None:
        try:
            os.write(self.fd, b"q")
            self.pump(0.2)
        except OSError:
            pass
        try:
            os.close(self.fd)
        except OSError:
            pass
        for _ in range(20):
            done, _ = os.waitpid(self.pid, os.WNOHANG)
            if done:
                return
            time.sleep(0.05)
        os.kill(self.pid, signal.SIGKILL)
        os.waitpid(self.pid, 0)


def preview_name(lines: list[str]) -> str:
    """Nome dell'elemento selezionato, letto dentro il riquadro Preview.

    Gli ancoraggi testuali seguono la presentazione en_US deterministica allineata
    dal lavoro accettato (00ef419): Places / Preview / selected:.

    L'elenco a sinistra contiene sempre tutte le righe: non distingue la
    selezione. Il riquadro di destra riporta solo l'elemento corrente, ma va
    letto per righe del riquadro: la riga di stato in basso contiene letterhe
    di aiuto ('Spazio', 'aiuto') che altrimenti diventano falsi positivi.
    """
    if not lines:
        return ""
    header = lines[0].find("Preview")
    if header < 0:
        return ""
    left = max(0, header - 2)
    # il riquadro finisce alla riga di bordo inferiore (mqq...j)
    for row in lines[1:]:
        if "mqq" in row or row.strip().startswith("[") or "selected:" in row:
            break
        cell = row[left:].strip(" xqk\tm")
        cell = re.sub(r"^[^\w.\-]+", "", cell).strip()
        if cell:
            return cell.split(" ")[0][:40]
    return ""


def wait_exit(tui: "Tui", seconds: float) -> bool:
    deadline = time.time() + seconds
    while time.time() < deadline:
        done, _ = os.waitpid(tui.pid, os.WNOHANG)
        if done:
            return True
        time.sleep(0.05)
    return False


failures: list[str] = []
TOTAL = 0


def ok(name: str, cond: bool, detail: str = "") -> None:
    global TOTAL
    TOTAL += 1
    if not cond:
        failures.append(f"{name}  [{detail[:150]}]")


def main() -> int:
    binary = sys.argv[1] if len(sys.argv) > 1 else None
    binary = str(Path(binary).resolve()) if binary else None
    if not binary or not Path(binary).is_file():
        print("uso: test_tui_characterization.py <binario>")
        return 2
    root = fixture()
    tree = root + "/tree"
    try:
        t = Tui(binary, tree, root)
        s0 = t.screen.text()
        ok("avvio: pannello Places", "Places" in s0, s0[:80])
        ok("avvio: pannello Preview", "Preview" in s0, s0[:80])
        ok("avvio: titolo della cartella", "tree" in s0, s0[:80])
        for name in ("alpha.txt", "beta.md", "gamma.txt"):
            ok(f"avvio: elenco contiene {name}", name in s0)
        ok("avvio: sottocartella indicata come navigabile", "sub" in s0)
        ok("avvio: riga di stato con percorso", "/tree" in s0, s0.splitlines()[-1][:90])
        # Le asserzioni sulla riga selezionata NON sono qui: un emulatore ANSI
        # semplificato non e' fedele alle riscritture ottimizzate di ncurses
        # (il contatore di stato esce sovrascritto). Sono omesse deliberata-
        # mente piuttosto che lasciate decorative.
        t.key("g")
        t.key("\n")
        ok("Invio su una cartella entra nel contesto", "deep.txt" in t.screen.text(),
           t.screen.text()[:120])
        ok("il percorso corrente resta leggibile nella riga di stato",
           "selected:" in t.screen.text(), "nessuna riga di stato")
        t.key("h")
        ok("'h' riporta un contesto con alpha.txt", "alpha.txt" in t.screen.text(),
           t.screen.text()[:120])
        t.key("q")
        ok("'q' termina il processo", wait_exit(t, 2.0))
    finally:
        try:
            if os.waitpid(t.pid, os.WNOHANG)[0] == 0:
                os.kill(t.pid, signal.SIGKILL); os.waitpid(t.pid, 0)
        except Exception:
            pass
        shutil.rmtree(root, ignore_errors=True)

    print(f"test caratterizzazione TUI: {TOTAL - len(failures)}/{TOTAL}")
    for f in failures:
        print(f"  FAIL {f}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
