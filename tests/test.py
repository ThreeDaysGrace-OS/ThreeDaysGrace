"""kısa testler ve kayıtlı deneylerin kontrolü"""

import csv
import math
import re
import subprocess
import sys
import tempfile
import time
from collections import Counter, deque
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
WAITS = ("kilit", "dolu", "bos")
COUNTS = ("uretim", "alim", "aktarim", "biten", "yarim") + tuple(
    tur + "_adet" for tur in WAITS
)
TIMES = tuple(tur + "_ms" for tur in WAITS) + ("bloke_ms", "ortalama_ms")


def check(condition, why):
    if not condition:
        raise AssertionError(why)


def close(actual, expected, field, tolerance=1e-6):
    """süreler dosyaya altı ondalık basamakla yazılıyor"""
    check(abs(float(actual) - expected) <= tolerance,
          f"{field} için {expected} beklendi, {actual} bulundu")


def settings(config):
    """ayarlardan tampon boyutlarını ve işçilerin bağlantılarını oku"""
    ayar_metni = re.sub(r"//.*|#.*", "", config.lstrip("\ufeff"))
    ayar_metni = re.sub(r"[^\S\n]+", "", ayar_metni)
    tampon_boyutlari = {
        tampon: int(boyut) for tampon, boyut in re.findall(r"^([A-Z])\[(\d+)\]$", ayar_metni, re.M)
    }
    deney_suresi = int(re.search(r"^t:(\d+)$", ayar_metni, re.M)[1])
    isci_baglantilari = {}
    for kaynak, isci_adi, hedef in re.findall(r"^([A-Z]>)?([PC]\d+)(>[A-Z])?$", ayar_metni, re.M):
        check(isci_adi not in isci_baglantilari, f"{isci_adi} bağlantısı yinelenmiş")
        isci_baglantilari[isci_adi] = (kaynak[:1], hedef[-1:])
    check(isci_baglantilari and tampon_boyutlari, "İşçi veya tampon bulunamadı")
    return tampon_boyutlari, deney_suresi, isci_baglantilari, "deadlock:1" in ayar_metni.splitlines()


def replay(log, capacity, routes):
    """günlüğü sırayla okuyup her adımda kuyrukları ve kilitleri kontrol et"""
    kuyruklar = {tampon: deque() for tampon in capacity}
    isci_sayaclari = {isci_adi: Counter() for isci_adi in routes}
    kilit_sahipleri, beklenen_kilitler, eldeki_sayilar = {}, {}, {}
    tampon_bekleyenler = {}
    uretilenler, tamamlananlar = set(), set()
    cevrimdeki_istekler, zaman_asimlari = set(), set()
    onceki_zaman, cevrim_sayisi, olay_sayisi = 0, 0, 0
    with log.open(encoding="utf-8-sig") as gunluk:
        check(next(gunluk).split() == ["zaman_ms", "is_parcacigi", "olay", "tampon", "deger"],
              "Günlük başlığı")
        for olay_sayisi, satir in enumerate(gunluk, 1):
            zaman_ms, isci_adi, olay, tampon, deger = satir.rstrip().split("\t")
            zaman_ms, deger = float(zaman_ms), int(deger)
            check(math.isfinite(zaman_ms) and zaman_ms >= onceki_zaman, "Günlük zamanı")
            onceki_zaman = zaman_ms
            check(isci_adi in routes and tampon in kuyruklar, "Tanımsız işçi veya tampon")
            kaynak, hedef = routes[isci_adi]
            sayac = isci_sayaclari[isci_adi]
            if isci_adi in beklenen_kilitler:
                check(beklenen_kilitler[isci_adi] == tampon
                      and olay in ("KILIT_AL", "DEADLOCK", "ZAMAN_ASIMI"),
                      "Bekleyen işçinin sıradaki işlemi hatalı")
            if olay == "KILIT_AL":
                check(tampon not in kilit_sahipleri, "Bir kilidin aynı anda iki sahibi var")
                beklenen_kilitler.pop(isci_adi, None)
                tampon_bekleyenler.pop(isci_adi, None)
                kilit_sahipleri[tampon] = isci_adi
            elif olay == "KILIT_BIRAK":
                check(kilit_sahipleri.pop(tampon, None) == isci_adi, "Kilit sahibi hatalı")
            elif olay == "KILIT_BEKLE":
                check(kilit_sahipleri.get(tampon) != isci_adi, "İşçi kendi kilidini bekliyor")
                beklenen_kilitler[isci_adi] = tampon
                sayac["kilit_adet"] += 1
            elif olay == "DEADLOCK" and isci_adi in tampon_bekleyenler:
                # Her iki yönde de aktarımın durduğu ek testler
                beklenen, dolu = tampon_bekleyenler[isci_adi]
                check(beklenen == tampon and kaynak and hedef, "Tampon bekleyen aktarıcı")
                for ad, (giris, cikis) in routes.items():
                    if giris and cikis:
                        beklenen = cikis if dolu else giris
                        check(tampon_bekleyenler.get(ad) == (beklenen, dolu),
                              "Aktarıcıların karşılıklı beklemesi doğrulanamadı")
                        check(len(kuyruklar[beklenen]) == (capacity[beklenen] if dolu else 0),
                              "Tampon durumu beklemeyle uyuşmuyor")
                cevrim_sayisi += 1
                check(deger == cevrim_sayisi, "Tampon çevrimi sayacı")
            elif olay == "DEADLOCK":
                # iki üreticinin de birbirinin kilidini beklemesi gerekiyor
                diger_isci = kilit_sahipleri.get(tampon)
                diger_kilit = beklenen_kilitler.get(diger_isci)
                check(beklenen_kilitler.get(isci_adi) == tampon
                      and diger_isci and isci_adi != diger_isci
                      and {tampon, diger_kilit} == {"A", "B"}
                      and kilit_sahipleri.get(diger_kilit) == isci_adi
                      and routes[isci_adi] == ("", diger_kilit)
                      and routes[diger_isci] == ("", tampon),
                      "Karşılıklı iki kilit isteği doğrulanamadı")
                cevrim_sayisi += 1
                check(deger == cevrim_sayisi, "Çevrim sayacı")
                cevrimdeki_istekler.update(((isci_adi, tampon), (diger_isci, diger_kilit)))
            elif olay == "ZAMAN_ASIMI":
                kilit_istegi = isci_adi, tampon
                check(kilit_istegi in cevrimdeki_istekler and kilit_istegi not in zaman_asimlari
                      and beklenen_kilitler.get(isci_adi) == tampon
                      and kilit_sahipleri.get(hedef) == isci_adi,
                      "Çevrimle eşleşmeyen zaman aşımı")
                del beklenen_kilitler[isci_adi]
                zaman_asimlari.add(kilit_istegi)
            elif olay == "BITTI":
                check(kaynak == tampon and not hedef and eldeki_sayilar.pop(isci_adi, None) == deger,
                      "Son tüketicinin elindeki veri farklı")
                check(deger not in tamamlananlar, "Bir sayı iki kez tamamlandı")
                tamamlananlar.add(deger)
                sayac["biten"] += 1
            else:
                check(kilit_sahipleri.get(tampon) == isci_adi, "Kilitsiz tampon işlemi")
                if olay == "BOS_BEKLE":
                    check(kaynak == tampon and not kuyruklar[tampon], "Hatalı boş tampon beklemesi")
                    tampon_bekleyenler[isci_adi] = (tampon, False)
                    sayac["bos_adet"] += 1
                elif olay == "DOLU_BEKLE":
                    check(hedef == tampon and len(kuyruklar[tampon]) == capacity[tampon],
                          "Hatalı dolu beklemesi")
                    tampon_bekleyenler[isci_adi] = (tampon, True)
                    sayac["dolu_adet"] += 1
                elif olay in ("URETIM", "AKTARIM"):
                    check(hedef == tampon and len(kuyruklar[tampon]) < capacity[tampon],
                          "Yanlış hedef veya taşma")
                    if olay == "URETIM":
                        check(not kaynak and deger > 0 and deger not in uretilenler, "Geçersiz üretim")
                        uretilenler.add(deger)
                        sayac["uretim"] += 1
                    else:
                        check(eldeki_sayilar.pop(isci_adi, None) == deger, "Aktarılan sayı farklı")
                        sayac["aktarim"] += 1
                    kuyruklar[tampon].append(deger)
                elif olay == "TUKETIM":
                    check(kaynak == tampon and isci_adi not in eldeki_sayilar,
                          "Yanlış kaynak veya yarım iş")
                    check(kuyruklar[tampon] and kuyruklar[tampon].popleft() == deger,
                          "FIFO sırası bozuldu")
                    eldeki_sayilar[isci_adi] = deger
                    sayac["alim"] += 1
                else:
                    raise AssertionError(f"Bilinmeyen olay: {olay}")
    check(not kilit_sahipleri and not beklenen_kilitler,
          "Kapanışta bırakılmamış kilit veya bekleyen istek var")
    check(not cevrimdeki_istekler or zaman_asimlari, "Kilit çevriminde zaman aşımı görülmedi")
    check(not tampon_bekleyenler, "Kapanışta tampon bekleyen işçi var")
    # her sayı ya tamamlanmış ya bir işçinin elinde ya da kuyrukta olmalı
    kalan_sayilar = list(eldeki_sayilar.values()) + [
        sayi for kuyruk in kuyruklar.values() for sayi in kuyruk
    ]
    check(uretilenler == tamamlananlar.union(kalan_sayilar)
          and len(uretilenler) == len(tamamlananlar) + len(kalan_sayilar),
          "Kayıp veya yinelenen kimlik")
    for isci_adi in eldeki_sayilar:
        isci_sayaclari[isci_adi]["yarim"] += 1
    isci_sayaclari["TOPLAM"] = sum(isci_sayaclari.values(), Counter())
    return isci_sayaclari, kuyruklar, cevrim_sayisi, olay_sayisi, onceki_zaman


def verify_csv(csv_file, stats):
    with csv_file.open(encoding="utf-8-sig", newline="") as olcum_dosyasi:
        satirlar = list(csv.DictReader(olcum_dosyasi))
    check(len(satirlar) == len(stats) and satirlar[-1]["id"] == "TOPLAM"
          and {satir["id"] for satir in satirlar} == stats.keys(), "CSV işçi listesi")
    for satir in satirlar:
        isci_adi = satir["id"]
        sayaclar = stats[isci_adi]
        for alan in COUNTS:
            check(int(satir[alan]) == sayaclar[alan], f"CSV {isci_adi} {alan}")
        for alan in TIMES:
            check(math.isfinite(float(satir[alan])) and float(satir[alan]) >= 0, f"CSV {isci_adi} {alan}")
        for tur in WAITS:
            if not sayaclar[tur + "_adet"]:
                check(float(satir[tur + "_ms"]) == 0, f"{isci_adi} için beklemesiz süre")
        bekleme_sayisi = sum(sayaclar[tur + "_adet"] for tur in WAITS)
        bekleme_suresi = sum(float(satir[tur + "_ms"]) for tur in WAITS)
        close(satir["bloke_ms"], bekleme_suresi, isci_adi + " bloke", 3e-6)
        close(satir["ortalama_ms"], bekleme_suresi / max(1, bekleme_sayisi), isci_adi + " ortalama", 3e-6)
    # süreler ayrı ayrı yuvarlandığı için toplamda küçük bir fark çıkabilir
    toplam_satiri = satirlar[-1]
    for alan in ("kilit_ms", "dolu_ms", "bos_ms", "bloke_ms"):
        close(toplam_satiri[alan], math.fsum(float(satir[alan]) for satir in satirlar[:-1]), alan,
              (len(satirlar) + 1) * 0.5e-6)
    return toplam_satiri


def verify(config, log, csv_file, output, tampon_cevrimi=0):
    tampon_boyutlari, sure, baglantilar, kilitlenme_deneyi = settings(config)
    try:
        sayaclar, kuyruklar, cevrim_sayisi, olay_sayisi, son_olay_ms = replay(
            log, tampon_boyutlari, baglantilar
        )
    except (AssertionError, ValueError, KeyError) as hata:
        raise AssertionError(f"{log}: {hata}") from hata
    toplam_satiri = verify_csv(csv_file, sayaclar)
    toplam = sayaclar["TOPLAM"]
    ozet = dict(re.findall(r"(\w+)=([^\s]+)", output))
    check(ozet["Denge"] == "OK", "Dengesiz sonuç")
    check(int(ozet["Sure_s"]) == sure and sure - 0.002 <= float(ozet["Gecen_s"])
          < sure + 2, "Deney süresi")
    check(son_olay_ms <= float(ozet["Gecen_s"]) * 1000 + 0.002, "Kapanıştan sonra olay")
    check(int(ozet["Baslayan"]) == int(ozet["Katilan"]) == len(baglantilar), "İşçi sayısı")
    check(cevrim_sayisi == int(kilitlenme_deneyi) + tampon_cevrimi == int(ozet["Deadlock"]),
          "Çevrim sayısı")
    check(output.count("DEADLOCK: ") == cevrim_sayisi, "Terminaldeki kilitlenme bildirimleri")
    for tampon in set(tampon_boyutlari) | {"A", "B"}:
        check(len(kuyruklar.get(tampon, ())) == int(ozet[tampon + "_kalan"]), tampon + " kalan")
    for baslik, alan in (("Uretim", "uretim"), ("Alim", "alim"), ("Aktarim", "aktarim"),
                       ("Biten", "biten"), ("Yarim", "yarim"), ("Kilit_cekismesi", "kilit_adet"),
                       ("Dolu_bekleme", "dolu_adet"), ("Bos_bekleme", "bos_adet")):
        check(int(ozet[baslik]) == toplam[alan], "Terminal " + baslik)
    check(int(ozet["Bekleme_adedi"]) == sum(toplam[tur + "_adet"] for tur in WAITS),
          "Bekleme sayısı")
    close(ozet["Bloke_toplam_ms"], float(toplam_satiri["bloke_ms"]), "Toplam bloke süresi")
    close(ozet["Ort_bekleme_ms"], float(toplam_satiri["ortalama_ms"]), "Ortalama bekleme")
    close(ozet["Verim_alim_s"], toplam["alim"] / sure, "Verim")
    close(ozet["Nihai_is_s"], toplam["biten"] / sure, "Nihai iş hızı")
    close(ozet["Deadlock_dk"], cevrim_sayisi * 60 / sure, "Dakikadaki çevrim sayısı")
    return f"{olay_sayisi} olay, {toplam['uretim']} sayı, {cevrim_sayisi} çevrim, {len(baglantilar)} işçi"


def experiment(i):
    return (ROOT / "config" / f"deney{i}.txt").read_text(encoding="utf-8")


def verify_all(path):
    for deney_no in range(1, 6):
        dosya_yolu = path / f"deney{deney_no}"
        sonuc = verify(experiment(deney_no), dosya_yolu.with_suffix(".log"),
                       dosya_yolu.with_suffix(".csv"),
                       dosya_yolu.with_suffix(".txt").read_text(encoding="utf-8"))
        print(f"OK  Deney {deney_no}  {sonuc}")


def check_paths(exe, root, basic):
    # yollar farklı yazılsa da aynı dosyayı gösteriyorsa içeriği korunmalı
    cakisan_yollar = [
        ("./test.txt", "olcum.csv"),
        ("olay.log", "./test.txt"),
        ("olay.log", "./olay.log"),
    ]
    for gunluk_adi, olcum_adi in cakisan_yollar:
        dosyalar = {"test.txt": basic.encode(), "olay.log": b"log", "olcum.csv": b"csv"}
        for dosya_adi, icerik in dosyalar.items():
            (root / dosya_adi).write_bytes(icerik)
        sonuc = subprocess.run([str(exe), "test.txt", gunluk_adi, olcum_adi], cwd=root,
                               capture_output=True, timeout=4)
        check(sonuc.returncode == 1 and sonuc.stderr,
              f"Yol çakışması kabul edildi: {gunluk_adi}, {olcum_adi}")
        for dosya_adi, icerik in dosyalar.items():
            check((root / dosya_adi).read_bytes() == icerik,
                  f"Yol çakışmasında dosya bozuldu: {dosya_adi}")
    print(f"OK  {len(cakisan_yollar)} yol çakışması reddedildi, dosyalar korundu.")


def short_tests(exe):
    temel_ayar = "A[1]\nt:1\nP1>A\nP2>A\nA>C1\nP1:1\nP2:1\nC1:10\n"
    aktarim = "A[1]\nB[1]\nt:1\nA>C1>B\nB>C2>A\nC1:25\nC2:25\n"
    dolu = aktarim + "P1>A\nP2>B\nP1:1\nP2:1\n"
    senaryolar = [(f"Deney {sira}", experiment(sira).replace("t:60", "t:1")) for sira in range(1, 6)]
    senaryolar += [
        ("PDF örneği", (ROOT / "config/ornek.txt").read_text(encoding="utf-8").replace("t:20", "t:1")),
        ("Dolu + boş tampon", "B[1]\n" + temel_ayar.replace("A>C1", "B>C1")),
        ("Uzun uyku", temel_ayar.replace("P1:1", "P1:60000").replace("P2:1", "P2:60000")),
        ("Dolu hedefte aktarım", "B[1]\n" + temel_ayar.replace("A>C1", "A>C1>B")),
        ("Dolu tampon çevrimi", dolu),
        ("Boş tampon çevrimi", aktarim + "Z[2]\nP1>Z\nZ>C3\nP1:5\nC3:5\n"),
        ("Yer açan tüketici", dolu + "A>C3\nC3:20\n"),
        ("BOM ve yorum", "\ufeff# test\n C1:10 // önce süre\n" + temel_ayar.replace("C1:10", "")),
        ("A -> Z", "A[1]\nZ[2]\nt:1\nP1>A\nA>C1>Z\nZ>C2\nP1:4\nC1:3\nC2:2\n"),
        ("Z'de iki üretici", temel_ayar.replace("A", "Z")),
        ("A -> B -> Z", "A[2]\nB[2]\nZ[1]\nt:1\nP7>A\nA>C9>B\nB>C8>Z\nZ>C3\n"
         "P7:3\nC9:2\nC8:2\nC3:4\n"),
    ]
    hatali_ayarlar = [
        temel_ayar.replace("A[1]", "A[0]"), temel_ayar.replace("P1:1", "P1:0"),
        temel_ayar.replace("A>C1", "B>C1"), temel_ayar + "P1>A\n", temel_ayar + "C1:2\n",
        temel_ayar.replace("t:1", "t:-1"), temel_ayar + "XYZ\n", temel_ayar.replace("P1:1", ""),
        temel_ayar.replace("P1:1", "P1:1000000000000"), temel_ayar + "deadlock:1\n",
        temel_ayar.replace("P1>A\n", "").replace("P1:1\n", ""), temel_ayar + "x" * 520,
        temel_ayar.replace("A>C1", "A>C1>A"), temel_ayar.replace("A>C1", "A>P3"),
        temel_ayar + "Z[2]\nZ>C1\n", temel_ayar + "A[2]\n", temel_ayar + "t:1\n",
        temel_ayar.replace("A>C1", "A>C1>Z"), temel_ayar.replace("P1", "P01"),
        temel_ayar.replace("P1:1", "P1:1\x00geçersiz"),
    ]
    with tempfile.TemporaryDirectory() as gecici_yol:
        klasor = Path(gecici_yol)
        ayar, gunluk, olcum = (klasor / dosya_adi for dosya_adi in ["test.txt", "olay.log", "olcum.csv"])
        for test_adi, ayar_metni in senaryolar:
            ayar.write_text(ayar_metni, encoding="utf-8")
            baslangic = time.monotonic()
            sonuc = subprocess.run([str(exe), ayar.name, gunluk.name, olcum.name], cwd=klasor,
                                   capture_output=True, timeout=6)
            check(sonuc.returncode == 0 and time.monotonic() - baslangic < 5, (test_adi, sonuc.stderr))
            cikti = sonuc.stdout.decode("utf-8", errors="replace")
            cevrim = test_adi in ("Dolu tampon çevrimi", "Boş tampon çevrimi")
            kontrol_sonucu = verify(ayar_metni, gunluk, olcum, cikti, int(cevrim))
            sayaclar = dict(re.findall(r"(\w+)=(\d+)", cikti))
            if cevrim:
                durum = "dolu" if test_adi.startswith("Dolu") else "bos"
                check(f"DEADLOCK: {durum} tamponlar arasinda cevrim: A B" in cikti,
                      "Hatalı tampon çevrimi bildirimi")
            elif test_adi == "Dolu + boş tampon":
                check(int(sayaclar["Dolu_bekleme"]) >= 2 and int(sayaclar["Bos_bekleme"]) >= 1,
                      "Dolu ve boş durumda bekleyenler")
            elif test_adi == "Uzun uyku":
                check(int(sayaclar["Uretim"]) == 0, "Erken üretim")
            elif test_adi == "Dolu hedefte aktarım":
                check(int(sayaclar["B_kalan"]) == 1 and int(sayaclar["Yarim"]) == 1,
                      "Aktarıcının elindeki iş veya dolu hedef")
            elif "->" in test_adi:
                check(int(sayaclar["Aktarim"]) > 0 and int(sayaclar["Biten"]) > 0, "Aktarım zinciri")
            else:
                check(int(sayaclar["Biten"]) > 0, "Hiç iş tamamlanmadı")
            print(f"OK  {test_adi}  {kontrol_sonucu}")
        for sira, ayar_metni in enumerate(hatali_ayarlar, 1):
            ayar.write_text(ayar_metni, encoding="utf-8")
            sonuc = subprocess.run([str(exe), ayar.name], cwd=klasor, capture_output=True, timeout=3)
            check(sonuc.returncode == 1 and sonuc.stderr, f"Geçersiz ayar {sira}")
        print(f"OK  {len(hatali_ayarlar)} geçersiz ayar reddedildi.")
        check_paths(exe, klasor, temel_ayar)


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--verify":
        verify_all(Path(sys.argv[2]))
    elif len(sys.argv) == 2:
        short_tests(Path(sys.argv[1]).resolve())
    else:
        sys.exit("Kullanım: test.py ./simulasyon veya test.py --verify deney_klasoru")
