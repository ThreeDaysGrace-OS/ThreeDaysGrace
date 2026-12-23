"""beş deneyi sırayla çalıştır ve sonuçları yeni bir klasöre yaz"""

import os
import re
import subprocess
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


def run(exe, out):
    if not exe.is_file():
        raise FileNotFoundError(f"Çalıştırılabilir dosya bulunamadı: {exe}")
    deneyler = []
    for deney_no in range(1, 6):
        deney_adi = f"deney{deney_no}"
        ayar_dosyasi = ROOT / "config" / f"{deney_adi}.txt"
        if not re.search(r"(?m)^t:60$", ayar_dosyasi.read_text(encoding="utf-8-sig")):
            raise ValueError(f"{ayar_dosyasi.name}: t:60 bulunamadı")
        deneyler.append((deney_adi, ayar_dosyasi))

    # klasör varsa eski sonuçların üzerine yazmadan dur
    out.mkdir(parents=True, exist_ok=False)
    for deney_adi, ayar_dosyasi in deneyler:
        print(f"{deney_adi} başlıyor", flush=True)
        try:
            ayar_yolu = Path(os.path.relpath(ayar_dosyasi, out)).as_posix()
        except ValueError:  # dosyalar farklı sürücülerdeyse tam yolu kullan
            ayar_yolu = str(ayar_dosyasi)
        sonuc = subprocess.run([str(exe), ayar_yolu, deney_adi + ".log", deney_adi + ".csv"],
                               cwd=out, capture_output=True, timeout=80)
        (out / f"{deney_adi}.txt").write_bytes(sonuc.stdout)
        cikti = sonuc.stdout.decode("utf-8", errors="replace")
        print(cikti, flush=True)
        if sonuc.returncode or "Denge=OK" not in cikti:
            hata_mesaji = sonuc.stderr.decode("utf-8", errors="replace").strip()
            raise RuntimeError(f"{deney_adi} tamamlanamadı: {hata_mesaji or 'Denge=OK bulunamadı'}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("Kullanım: python3 tests/deneyler.py ./simulasyon yeni_klasor")
    run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
