#include "runtime.h"
#include "common/output.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

_Static_assert(CONFIG_MAX_THREADS <= DL_MAX_THREADS, "İşçi tablosu küçük");
_Static_assert(CONFIG_BUFFER_COUNT <= DL_MAX_RESOURCES, "Kaynak tablosu küçük");

/* her thread için ayrı bilgi tuttuk
   bu şekilde hepsine döngüdeki i değişkenini vermemiş oluyoruz */
static bool execute(const Config *ayarlar, Runtime *ortam, FILE *olcumDosyasi)
{
    Worker isciler[CONFIG_MAX_THREADS] = {0};
    pthread_t acilanThreadler[CONFIG_MAX_THREADS];
    bool ureticiSecildiMi[2] = {false, false};
    size_t acilanThreadSayisi = 0;
    dl_init();
    for (size_t i = 0; i < ayarlar->threadSayisi; i++) {
        const ThreadConfig *isBilgisi = &ayarlar->threadListesi[i];
        Worker *isci = &isciler[i];
        isci->isBilgisi = isBilgisi;
        isci->ortam = ortam;
        snprintf(isci->kimlik, sizeof isci->kimlik, "%c%d", isBilgisi->threadTuru, isBilgisi->kimlik);
        isci->siraNo = dl_register_thread(isci->kimlik, isBilgisi->girisTamponu, isBilgisi->cikisTamponu);
        if (isci->siraNo < 0) {
            fprintf(stderr, "İzleyici kaydı başarısız.\n");
            break;
        }
        if (ayarlar->kilitlenmeDeneyi && isBilgisi->threadTuru == 'P' && isBilgisi->cikisTamponu <= 'B') {
            int hedefNo = isBilgisi->cikisTamponu - 'A';
            isci->tersKilitDenemesi = !ureticiSecildiMi[hedefNo];
            ureticiSecildiMi[hedefNo] = true;
        }
        int donusDegeri = pthread_create(&acilanThreadler[i], NULL, worker_entry, isci);
        if (donusDegeri) {
            fprintf(stderr, "%s oluşturulamadı: %s\n", isci->kimlik, strerror(donusDegeri));
            break;
        }
        acilanThreadSayisi++;
    }

    bool hepsiAcildiMi = acilanThreadSayisi == ayarlar->threadSayisi;
    check_thread(pthread_mutex_lock(&ortam->baslamaKilidi), "start lock");
    double cpuBaslangic = process_cpu_seconds();
    ortam->baslangicNs = now_ns();
    ortam->bitisNs = ortam->baslangicNs + (uint64_t)ayarlar->deneySuresi * NS_PER_S;
    for (int i = 0; i < CONFIG_BUFFER_COUNT; i++)
        ortam->tamponlar[i].sonZamanNs = ortam->bitisNs;
    /* threadlerden biri açılamazsa diğerleri de boşuna beklemesin */
    atomic_store(&ortam->sureBittiMi, !hepsiAcildiMi);
    ortam->basladiMi = true;
    check_thread(pthread_cond_broadcast(&ortam->baslamaKosulu), "start broadcast");
    check_thread(pthread_mutex_unlock(&ortam->baslamaKilidi), "start unlock");

    if (hepsiAcildiMi)
        sleep_until(ortam->bitisNs);
    /* önce ikinci üreticiyi bekleyen varsa onu uyandırıyoruz
       yoksa ilk kilit onda kalınca tamponu kapatırken biz de bekleriz */
    check_thread(pthread_mutex_lock(&ortam->baslamaKilidi), "stop lock");
    atomic_store(&ortam->sureBittiMi, true);
    check_thread(pthread_cond_broadcast(&ortam->ikiUreticiHazir), "stop pair");
    check_thread(pthread_mutex_unlock(&ortam->baslamaKilidi), "stop unlock");
    for (int i = 0; i < CONFIG_BUFFER_COUNT; i++)
        if (ayarlar->tamponBoyutu[i] && !buffer_close(&ortam->tamponlar[i]))
            check_thread(errno, "tampon kapatma");
    for (size_t i = 0; i < acilanThreadSayisi; i++)
        check_thread(pthread_join(acilanThreadler[i], NULL), "join");

    double gecenSaniye = (double)(now_ns() - ortam->baslangicNs) / NS_PER_S;
    double cpuBitis = process_cpu_seconds();
    if (hepsiAcildiMi && cpuBaslangic >= 0 && cpuBitis >= cpuBaslangic && gecenSaniye > 0) {
        double harcananCpuSuresi = cpuBitis - cpuBaslangic;
        printf("CPU_s=%.6f CPU_yuzde=%.6f\n", harcananCpuSuresi, 100.0 * harcananCpuSuresi / gecenSaniye);
    }
    return hepsiAcildiMi && report_results(ayarlar, isciler, ortam, gecenSaniye, olcumDosyasi);
}

static bool simulate(const Config *ayarlar, FILE *olayDosyasi, FILE *olcumDosyasi)
{
    Runtime ortam = {0};
    ortam.olayDosyasi = olayDosyasi;
    atomic_init(&ortam.sureBittiMi, false);
    atomic_init(&ortam.siradakiSayi, 1);
    for (int i = 0; i < CONFIG_BUFFER_COUNT; i++) {
        if (!ayarlar->tamponBoyutu[i])
            continue;
        if (!buffer_init(&ortam.tamponlar[i], (char)('A' + i), ayarlar->tamponBoyutu[i])) {
            perror("Tampon oluşturulamadı");
            for (int j = 0; j < i; j++)
                buffer_destroy(&ortam.tamponlar[j]);
            return false;
        }
        buffer_set_observer(&ortam.tamponlar[i], observe_buffer, &ortam);
    }
    check_thread(pthread_mutex_init(&ortam.baslamaKilidi, NULL), "gate init");
    check_thread(pthread_mutex_init(&ortam.dosyaKilidi, NULL), "log init");
    check_thread(pthread_cond_init(&ortam.baslamaKosulu, NULL), "start init");
    check_thread(pthread_cond_init(&ortam.ikiUreticiHazir, NULL), "pair init");
    fprintf(olayDosyasi, "zaman_ms\tis_parcacigi\tolay\ttampon\tdeger\n");
    printf("Is parcacigi=%zu ", ayarlar->threadSayisi);
    for (int i = 0; i < CONFIG_BUFFER_COUNT; i++)
        if (ayarlar->tamponBoyutu[i]) printf("%c[%zu] ", 'A' + i, ayarlar->tamponBoyutu[i]);
    printf("Hedef=%d sn Yapay_kilitlenme=%s\n", ayarlar->deneySuresi,
        ayarlar->kilitlenmeDeneyi ? "acik" : "kapali");
    fflush(stdout);
    bool basariliMi = execute(ayarlar, &ortam, olcumDosyasi);
    for (int i = 0; i < CONFIG_BUFFER_COUNT; i++)
        buffer_destroy(&ortam.tamponlar[i]);
    check_thread(pthread_cond_destroy(&ortam.ikiUreticiHazir), "pair destroy");
    check_thread(pthread_cond_destroy(&ortam.baslamaKosulu), "start destroy");
    check_thread(pthread_mutex_destroy(&ortam.baslamaKilidi), "gate destroy");
    check_thread(pthread_mutex_destroy(&ortam.dosyaKilidi), "log destroy");
    return basariliMi;
}

int main(int argc, char **argv)
{
    if (argc < 2 || argc > 4) {
        fprintf(stderr, "Kullanım: %s ayar.txt [olaylar.log [olcum.csv]]\n", argv[0]);
        return EXIT_FAILURE;
    }
    Config okunanAyarlar = {0};
    char hataMesaji[512];
    if (!config_load(argv[1], &okunanAyarlar, hataMesaji, sizeof hataMesaji)) {
        fprintf(stderr, "%s | %s\n", argv[1], hataMesaji);
        return EXIT_FAILURE;
    }
    if (okunanAyarlar.ornekSuresiEklendiMi)
        fprintf(stderr, "Uyarı: PDF örneğinde eksik C3 süresi metin katmanına göre 2 ms alındı.\n");
    const char *olayDosyaAdi = argc >= 3 ? argv[2] : "olaylar.log";
    const char *olcumDosyaAdi = argc >= 4 ? argv[3] : "olcum.csv";
    FILE *olayDosyasi, *olcumDosyasi;
    if (!open_outputs(argv[1], olayDosyaAdi, olcumDosyaAdi, &olayDosyasi, &olcumDosyasi)) {
        config_destroy(&okunanAyarlar);
        return EXIT_FAILURE;
    }
#ifdef _WIN32
    /* windows kısa beklemeleri bazen 15 16 ms kadar uzatıyor */
    bool hassasSaatAcik = timeBeginPeriod(1) == TIMERR_NOERROR;
#endif
    bool basariliMi = simulate(&okunanAyarlar, olayDosyasi, olcumDosyasi);
#ifdef _WIN32
    if (hassasSaatAcik)
        timeEndPeriod(1);
#endif
    config_destroy(&okunanAyarlar);
    bool yazmaHatasi = ferror(olayDosyasi) || ferror(olcumDosyasi);
    if (fclose(olayDosyasi) != 0)
        yazmaHatasi = true;
    if (fclose(olcumDosyasi) != 0)
        yazmaHatasi = true;
    if (yazmaHatasi) {
        fprintf(stderr, "Gunluk veya olcum dosyasi yazilamadi.\n");
        return EXIT_FAILURE;
    }
    printf("Gunluk=%s Olcum=%s\n", olayDosyaAdi, olcumDosyaAdi);
    return basariliMi ? EXIT_SUCCESS : EXIT_FAILURE;
}
