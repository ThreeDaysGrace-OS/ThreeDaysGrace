#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "deadlock.h"
#include <inttypes.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* burada sadece takip tablosunu kilitliyoruz
   tampon kendi kilidini alıp bırakınca bize haber veriyor */
typedef enum { DL_RUNNING, DL_MUTEX, DL_EMPTY, DL_FULL } DLWait;
typedef struct {
    char threadAdi[32];
    DLWait beklemeTipi;
    int beklenenTampon;
    int giris, cikis;
    uint64_t beklemeSayisi;
    double beklemeBaslangiciMs, toplamBeklemeMs;
} ThreadInfo;

static pthread_mutex_t takipKilidi = PTHREAD_MUTEX_INITIALIZER;
static ThreadInfo threadListesi[DL_MAX_THREADS];
static int kilitSahibi[DL_MAX_RESOURCES], threadSayisi;
static bool kullanilanTampon[DL_MAX_RESOURCES];
static unsigned kilitlenmeSayisi, mutexDonguleri;
static DLWait tamponDurumu[DL_MAX_RESOURCES];
static bool bildirildi[DL_MAX_RESOURCES];
static int oncekiDongu[DL_MAX_THREADS];

static void enter(void)
{
    if (pthread_mutex_lock(&takipKilidi) != 0) abort();
}

static void leave(void)
{
    if (pthread_mutex_unlock(&takipKilidi) != 0) abort();
}

static double now_ms(void)
{
    struct timespec saatBilgisi;
    if (clock_gettime(CLOCK_MONOTONIC, &saatBilgisi) != 0) abort();
    return saatBilgisi.tv_sec * 1000.0 + saatBilgisi.tv_nsec / 1000000.0;
}

static void validate(int threadNo, int tamponNo)
{
    if (threadNo < 0 || threadNo >= threadSayisi || tamponNo < 0 || tamponNo >= DL_MAX_RESOURCES)
        abort();
    kullanilanTampon[tamponNo] = true;
}

void dl_init(void)
{
    enter();
    memset(threadListesi, 0, sizeof threadListesi);
    memset(kullanilanTampon, 0, sizeof kullanilanTampon);
    threadSayisi = 0;
    kilitlenmeSayisi = 0;
    mutexDonguleri = 0;
    for (int i = 0; i < DL_MAX_RESOURCES; i++) {
        kilitSahibi[i] = -1;
        tamponDurumu[i] = DL_EMPTY;
        bildirildi[i] = false;
    }
    for (int i = 0; i < DL_MAX_THREADS; i++) oncekiDongu[i] = -1;
    leave();
}

int dl_register_thread(const char *threadAdi, char giris, char cikis)
{
    enter();
    int kimlik = -1;
    if ((!giris || (giris >= 'A' && giris <= 'Z')) &&
        (!cikis || (cikis >= 'A' && cikis <= 'Z')) &&
        threadAdi && *threadAdi && threadSayisi < DL_MAX_THREADS &&
        strlen(threadAdi) < sizeof threadListesi[0].threadAdi) {
        kimlik = threadSayisi++;
        strcpy(threadListesi[kimlik].threadAdi, threadAdi);
        threadListesi[kimlik].beklenenTampon = -1;
        threadListesi[kimlik].giris = giris ? giris - 'A' : -1;
        threadListesi[kimlik].cikis = cikis ? cikis - 'A' : -1;
    }
    leave();
    return kimlik;
}

static void begin_wait(int threadNo, DLWait beklemeNedeni, int tamponNo)
{
    ThreadInfo *siradaki = &threadListesi[threadNo];
    if (siradaki->beklemeTipi != DL_RUNNING) abort();
    siradaki->beklemeTipi = beklemeNedeni;
    siradaki->beklenenTampon = tamponNo;
    siradaki->beklemeBaslangiciMs = now_ms();
    siradaki->beklemeSayisi++;
}

static void end_wait(int threadNo)
{
    ThreadInfo *siradaki = &threadListesi[threadNo];
    if (siradaki->beklemeTipi == DL_RUNNING) return;
    siradaki->toplamBeklemeMs += now_ms() - siradaki->beklemeBaslangiciMs;
    siradaki->beklemeTipi = DL_RUNNING;
    siradaki->beklenenTampon = -1;
    /* eski bağlantıyı hemen siliyoruz ki aynı döngü tekrar oluşursa sayabilelim */
    oncekiDongu[threadNo] = -1;
}

void dl_acquired(int threadNo, int tamponNo)
{
    enter();
    validate(threadNo, tamponNo);
    if (kilitSahibi[tamponNo] != -1 ||
        (threadListesi[threadNo].beklemeTipi != DL_RUNNING &&
            threadListesi[threadNo].beklenenTampon != tamponNo)) abort();
    end_wait(threadNo);
    kilitSahibi[tamponNo] = threadNo;
    leave();
}

void dl_released(int threadNo, int tamponNo)
{
    enter();
    validate(threadNo, tamponNo);
    if (kilitSahibi[tamponNo] != threadNo) abort();
    kilitSahibi[tamponNo] = -1;
    leave();
}

/* haber verilen işçi kilidi henüz geri almamış olabilir.
   Bu yüzden bekleyenlere bakarken tamponun son durumunu da kontrol ediyoruz. */
void dl_buffer_state(int tamponNo, size_t adet, size_t kapasite)
{
    enter();
    if (tamponNo < 0 || tamponNo >= DL_MAX_RESOURCES || adet > kapasite) abort();
    tamponDurumu[tamponNo] = !adet ? DL_EMPTY : (adet == kapasite ? DL_FULL : DL_RUNNING);
    bildirildi[tamponNo] = false;
    leave();
}

void dl_timeout(int threadNo)
{
    enter();
    if (threadNo < 0 || threadNo >= threadSayisi ||
        threadListesi[threadNo].beklemeTipi != DL_MUTEX) abort();
    end_wait(threadNo);
    leave();
}

/* mutex grafiğinde kilit bekleyen işçiden kilidin sahibine ok çiziyoruz */
static int edge(int threadNo)
{
    if (threadListesi[threadNo].beklemeTipi != DL_MUTEX) return -1;
    return kilitSahibi[threadListesi[threadNo].beklenenTampon];
}

/* düğümü henüz görmediysek 0, şu anki yoldaysa 1, işimiz bittiyse 2
   aynı yoldaki bir düğüme geri dönersek döngüyü bulduk */
static void dfs(int threadNo, int *renkler, int *dongudekiSonraki)
{
    renkler[threadNo] = 1;
    int siradakiThread = edge(threadNo);
    if (siradakiThread >= 0) {
        if (renkler[siradakiThread] == 0) dfs(siradakiThread, renkler, dongudekiSonraki);
        else if (renkler[siradakiThread] == 1) {
            int siradaki = siradakiThread;
            do {
                dongudekiSonraki[siradaki] = edge(siradaki);
                siradaki = dongudekiSonraki[siradaki];
            } while (siradaki != siradakiThread);
        }
    }
    renkler[threadNo] = 2;
}

/* burada hâlâ bekleyenlerin süresini de aynı ana kadar hesaplıyoruz
   csv dosyasına ise tamponun kendi ölçtüğü süreler gidiyor */
static void report_locked(FILE *raporDosyasi)
{
    int kilitBekleyen = 0, bosBekleyen = 0, doluBekleyen = 0, kilitBekleyenler[DL_MAX_RESOURCES] = {0};
    uint64_t toplamBeklemeSayisi = 0;
    double toplamSure = 0, suAn = now_ms();
    const char *const durumYazilari[] = {"bloke degil", "mutex bekliyor", "tampon bos", "tampon dolu"};
    fprintf(raporDosyasi, "--- Kaynak ve bekleme raporu ---\n");
    for (int i = 0; i < threadSayisi; i++) {
        const ThreadInfo *siradaki = &threadListesi[i];
        double beklenenSureMs = siradaki->toplamBeklemeMs;
        if (siradaki->beklemeTipi == DL_MUTEX) {
            kilitBekleyen++;
            kilitBekleyenler[siradaki->beklenenTampon]++;
        } else if (siradaki->beklemeTipi == DL_EMPTY) bosBekleyen++;
        else if (siradaki->beklemeTipi == DL_FULL) doluBekleyen++;
        fprintf(raporDosyasi, "%s: %s", siradaki->threadAdi, durumYazilari[siradaki->beklemeTipi]);
        if (siradaki->beklemeTipi != DL_RUNNING) {
            beklenenSureMs += suAn - siradaki->beklemeBaslangiciMs;
            fprintf(raporDosyasi, " (%c)", 'A' + siradaki->beklenenTampon);
        }
        fprintf(raporDosyasi, " | bekleme=%" PRIu64 " toplam_ms=%.3f", siradaki->beklemeSayisi,
            beklenenSureMs);
        int siradakiThread = edge(i);
        if (siradakiThread >= 0) fprintf(raporDosyasi, " | WFG: %s -> %s", siradaki->threadAdi,
            threadListesi[siradakiThread].threadAdi);
        fputc('\n', raporDosyasi);
        toplamSure += beklenenSureMs;
        toplamBeklemeSayisi += siradaki->beklemeSayisi;
    }
    for (int tamponNo = 0; tamponNo < DL_MAX_RESOURCES; tamponNo++) {
        if (!kullanilanTampon[tamponNo]) continue;
        fprintf(raporDosyasi, "%c sahibi=%s mutex_bekleyen=%d\n", 'A' + tamponNo,
                kilitSahibi[tamponNo] < 0 ? "yok" : threadListesi[kilitSahibi[tamponNo]].threadAdi,
                    kilitBekleyenler[tamponNo]);
    }
    fprintf(raporDosyasi, "Bloke_isci=%d Mutex_bekleyen=%d Bos_bekleyen=%d Dolu_bekleyen=%d\n",
            kilitBekleyen + bosBekleyen + doluBekleyen, kilitBekleyen, bosBekleyen, doluBekleyen);
    fprintf(raporDosyasi, "Anlik_toplam_ms=%.3f Ortalama_ms=%.3f Cevrim_sayisi=%u\n",
            toplamSure, toplamBeklemeSayisi ? toplamSure / (double)toplamBeklemeSayisi : 0.0,
                kilitlenmeSayisi);
}

/* A'dan B'ye aktaran işçi B'de yer bekliyorsa A'yı boşaltamaz.
   Veri beklerken de tersine, A'dan alamadığı için B'yi dolduramaz. */
static unsigned check_buffers(DLWait tur, FILE *raporDosyasi)
{
    bool aday[DL_MAX_RESOURCES];
    bool yol[DL_MAX_RESOURCES][DL_MAX_RESOURCES] = {0};
    for (int i = 0; i < DL_MAX_RESOURCES; i++)
        aday[i] = tamponDurumu[i] == tur;

    for (int i = 0; i < threadSayisi; i++) {
        const ThreadInfo *isci = &threadListesi[i];
        int kaynak = tur == DL_FULL ? isci->giris : isci->cikis;
        if (kaynak < 0) continue;
        if (isci->beklemeTipi == tur)
            yol[kaynak][isci->beklenenTampon] = true;
        else
            aday[kaynak] = false;
    }

    /* Dışarıdan bir işçi ilerleyebiliyorsa onun açabileceği yolu da eliyoruz. */
    bool degisti;
    do {
        degisti = false;
        for (int i = 0; i < DL_MAX_RESOURCES; i++) {
            if (!aday[i]) continue;
            for (int j = 0; j < DL_MAX_RESOURCES; j++) {
                if (yol[i][j] && !aday[j]) {
                    aday[i] = false;
                    degisti = true;
                    break;
                }
            }
        }
    } while (degisti);

    /* Kalan tamponlar arasında dolaylı yolları da buluyoruz.
       Kendine dönen yol yoksa tek başına dolu ya da boş olmak kilitlenme sayılmıyor. */
    for (int k = 0; k < DL_MAX_RESOURCES; k++) {
        if (!aday[k]) continue;
        for (int i = 0; i < DL_MAX_RESOURCES; i++) {
            if (!aday[i] || !yol[i][k]) continue;
            for (int j = 0; j < DL_MAX_RESOURCES; j++)
                if (yol[k][j]) yol[i][j] = true;
        }
    }
    unsigned olayNo = 0;
    for (int i = 0; i < DL_MAX_RESOURCES; i++) {
        if (!aday[i] || !yol[i][i] || bildirildi[i]) continue;
        if (!olayNo) {
            olayNo = ++kilitlenmeSayisi;
            if (raporDosyasi)
                fprintf(raporDosyasi, "DEADLOCK: %s tamponlar arasinda cevrim:",
                        tur == DL_FULL ? "dolu" : "bos");
        }
        bildirildi[i] = true;
        if (raporDosyasi) fprintf(raporDosyasi, " %c", 'A' + i);
    }
    if (olayNo && raporDosyasi) {
        fputc('\n', raporDosyasi);
        report_locked(raporDosyasi);
        fflush(raporDosyasi);
    }
    return olayNo;
}

unsigned dl_wait_buffer(int threadNo, int tamponNo, bool doluMu, FILE *raporDosyasi)
{
    enter();
    validate(threadNo, tamponNo);
    if (kilitSahibi[tamponNo] != threadNo) abort();
    kilitSahibi[tamponNo] = -1;
    DLWait tur = doluMu ? DL_FULL : DL_EMPTY;
    begin_wait(threadNo, tur, tamponNo);
    unsigned olayNo = 0;
    if (threadListesi[threadNo].giris >= 0 && threadListesi[threadNo].cikis >= 0)
        olayNo = check_buffers(tur, raporDosyasi);
    leave();
    return olayNo;
}

/* bir döngü sürerken başka bir döngü de oluşabilir
   aynı döngüyü iki kez saymamak için önceki bağlantılara bakıyoruz */
static unsigned check_cycles(FILE *raporDosyasi)
{
    int renkler[DL_MAX_THREADS] = {0}, dongudekiSonraki[DL_MAX_THREADS];
    bool bakildiMi[DL_MAX_THREADS] = {false};
    unsigned olayNo = 0;
    for (int i = 0; i < threadSayisi; i++) dongudekiSonraki[i] = -1;
    for (int i = 0; i < threadSayisi; i++)
        if (!renkler[i]) dfs(i, renkler, dongudekiSonraki);
    for (int i = 0; i < threadSayisi; i++) {
        if (dongudekiSonraki[i] < 0 || bakildiMi[i]) continue;
        int siradaki = i;
        bool yeniDonguMu = false;
        do {
            bakildiMi[siradaki] = true;
            if (oncekiDongu[siradaki] != dongudekiSonraki[siradaki]) yeniDonguMu = true;
            siradaki = dongudekiSonraki[siradaki];
        } while (siradaki != i);
        if (!yeniDonguMu) continue;
        olayNo = ++kilitlenmeSayisi;
        mutexDonguleri++;
        if (raporDosyasi) {
            fputs("DEADLOCK: ", raporDosyasi);
            do {
                fprintf(raporDosyasi, "%s -> %c -> ", threadListesi[siradaki].threadAdi,
                    'A' + threadListesi[siradaki].beklenenTampon);
                siradaki = dongudekiSonraki[siradaki];
            } while (siradaki != i);
            fprintf(raporDosyasi, "%s\n", threadListesi[i].threadAdi);
            report_locked(raporDosyasi);
            fflush(raporDosyasi);
        }
    }
    memcpy(oncekiDongu, dongudekiSonraki, (size_t)threadSayisi * sizeof dongudekiSonraki[0]);
    return olayNo;
}

unsigned dl_wait_mutex(int threadNo, int tamponNo, FILE *raporDosyasi)
{
    enter();
    validate(threadNo, tamponNo);
    /* aynı istek tekrar gelirse beklemeyi ikinci kez saymıyoruz */
    if (threadListesi[threadNo].beklemeTipi != DL_MUTEX ||
        threadListesi[threadNo].beklenenTampon != tamponNo)
        begin_wait(threadNo, DL_MUTEX, tamponNo);
    unsigned olayNo = check_cycles(raporDosyasi);
    leave();
    return olayNo;
}

unsigned dl_deadlock_count(void)
{
    enter();
    unsigned toplamKilitlenme = kilitlenmeSayisi;
    leave();
    return toplamKilitlenme;
}

unsigned dl_mutex_count(void)
{
    enter();
    unsigned sayi = mutexDonguleri;
    leave();
    return sayi;
}

void dl_report(FILE *raporDosyasi)
{
    if (!raporDosyasi) return;
    enter();
    report_locked(raporDosyasi);
    leave();
}
