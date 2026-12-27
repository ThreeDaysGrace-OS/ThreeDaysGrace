# ThreeDaysGrace

Sakarya Üniversitesi Siber Güvenlik Mühendisliği

İşletim Sistemleri dönem projesi, 2026–2027 güz dönemi

Üreticiler tam sayı üretip sınırlı bir kuyruğa ekliyor. Tüketiciler sıradaki sayıyı alıp işliyor. Bazıları da işlediği sayıyı başka bir kuyruğa aktarıyor. Her üretici ve tüketici ayrı bir iş parçacığında çalışıyor.

| Grup üyesi | Öğrenci no | Görev |
|---|---|---|
| Yunus Emre Şahin (grup temsilcisi) | B251208004 | Ayar dosyası, tamponlar ve testleri |
| Andaç Mete Doğan | B251208013 | Kilit takibi, bekleme grafiği ve kilitlenme testleri |
| Mustafa Kerim Küpçüoğlu | B251208001 | Üreticiler, tüketiciler, zamanlama, kapanış ve ölçümler |

## Nasıl çalıştırılır?

Komutları `Makefile` dosyasının olduğu klasörde çalıştırın. Program için GCC, GNU Make ve pthreads gerekiyor.

**Linux, macOS veya Cygwin**

```sh
make
./simulasyon config/hizli.txt
head -n 18 olaylar.log
cat olcum.csv
```

**Windows**

MSYS2 UCRT64 üzerinden GCC, Winpthreads ve mingw32-make kuruluysa `CALISTIR.cmd` dosyasına çift tıklayabilirsiniz. UCRT64 araçları PATH içindeyse PowerShell üzerinden de çalışır.

```powershell
mingw32-make
.\simulasyon.exe config\hizli.txt
Get-Content olaylar.log -TotalCount 18
Get-Content olcum.csv
```

Üç saniyelik örnekte P1 sayıyı A'ya koyuyor, C1 onu B'ye taşıyor ve C2 işi bitiriyor. Sonunda `Baslayan=3 Katilan=3`, `Deadlock=0` ve `Denge=OK` görünmeli. Üretilen sayı adedi her çalıştırmada değişebilir.

## Ayarlar ve çıktılar

[Örnek ayar dosyasında](config/ornek.txt) `A[22]` tamponun kapasitesini, `t:20` çalışma süresini saniye olarak gösteriyor. `B>C3>A` ve `C3:2` satırları C3'ün B'den aldığı sayıyı 2 ms işleyip A'ya aktardığını anlatıyor.

Her işçinin bağlantısını ve süresini ayrı satırlara yazın. Yönergedeki örneğin son satırı ekranda kesiliyor. Program yalnızca diğer ayarlar bu örnekle aynıysa eksik `C3:2` satırını uyarı vererek tamamlıyor.

`./simulasyon config/deney3.txt d3.log d3.csv` komutuyla tek bir deneyi farklı dosyalara kaydedebilirsiniz. Dosya adlarını vermezseniz program `olaylar.log` ve `olcum.csv` dosyalarının üzerine yazar.

## Deneyler ve rapor

Beş deneyin her biri 60 saniye sürüyor. İlk iki deneyde düşük ve yüksek yükü, dördüncüde üreticiler yavaşladığında tüketicilerin ne kadar beklediğini görebilirsiniz.

- [Deney 3](docs/deneyler/deney3.txt) için `deadlock:1` açık. P1 ve P2, A ve B kilitlerini ters sırada istiyor. Bekleme grafiğinde çevrim görülünce program kilitlenmeyi bildiriyor. İkinci kilitteki 250 ms sınırı sayesinde deney devam ediyor.
- [Deney 5](docs/deneyler/deney5.txt) sırasında sayılar A ve B arasında gidip gelebiliyor. Bu yüzden aynı sayı birkaç kez kuyruktan alınabiliyor. Örneğin bu deneyde 3.368 alım yapıldı ve 1.128 iş tamamlandı.

[Deney klasöründe](docs/deneyler/) her deneyin terminal çıktısı (`.txt`), olay sırası (`.log`) ve işçi ölçümleri (`.csv`) var. [Teknik raporda](docs/REPORT.pdf) kilitlerin nasıl çalıştığı, bekleme süreleri ve beş deneyin sonuçları yer alıyor.

## Testler

`make test` içinde iki tamponun birbirini beklediği durumları da deniyoruz. Örneğin A ve B doluyken C1, B’ye yazmayı, C2 de A’ya yazmayı bekliyor. Başka tüketici yoksa program kilitlenmeyi ekrana ve günlüğe bir kez yazıyor. A’dan sayı alabilen bir tüketici eklediğimizde ise aktarım devam edebiliyor. Boş tamponlarda da veri bekleyenleri aynı şekilde kontrol ediyoruz.

`make unit` dışındaki test ve deney komutları için Python 3.9 veya üzeri gerekiyor. Ek paket gerekmiyor.

| Komut | Ne yapıyor? |
|---|---|
| `make unit` | Tampon, ayar dosyası ve kilitlenme testlerini çalıştırıyor |
| `make test` | Birim testlerine ek olarak 16 kısa senaryoyu, 20 hatalı ayarı ve 3 dosya yolu çakışmasını deniyor |
| `make verify` | Kayıtlı deneylerde kuyruk sırasını, kilitleri, sayıların izini ve ölçümleri kontrol ediyor |
| `make experiments` | Beş deneyi sırayla çalıştırıp sonuçları doğruluyor. Yaklaşık beş dakika sürüyor. `yeni_deneyler` klasörü zaten varsa duruyor |
| `make clean` | Sadece derlenen programları siliyor |

Python komutu sisteminizde `python` ise `make PYTHON=python test` veya Windows'ta `mingw32-make PYTHON=python test` kullanabilirsiniz. Kayıtları doğrudan kontrol etmek için `python3 tests/test.py --verify docs/deneyler` yeterli.
