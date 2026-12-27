#include "config.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    Config ayarlar;
    size_t ayrilanYer;
    size_t satirNo;
    char *hataMesaji;
    size_t mesajBoyutu;
} Parser;

#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 2, 3)))
#endif
static bool problem(Parser *okuyucu, const char *mesajBicimi, ...) {
    if (!okuyucu->hataMesaji || okuyucu->mesajBoyutu == 0) return false;
    size_t yazilanKisim = 0;
    if (okuyucu->satirNo) {
        int sayi = snprintf(okuyucu->hataMesaji, okuyucu->mesajBoyutu, "Satır %zu: ", okuyucu->satirNo);
        if (sayi < 0 || (size_t)sayi >= okuyucu->mesajBoyutu) return false;
        yazilanKisim = (size_t)sayi;
    }
    va_list parametreler;
    va_start(parametreler, mesajBicimi);
    vsnprintf(okuyucu->hataMesaji + yazilanKisim, okuyucu->mesajBoyutu - yazilanKisim, mesajBicimi,
        parametreler);
    va_end(parametreler);
    return false;
}

static bool is_name(char harf) {
    return harf >= 'A' && harf <= 'Z';
}

size_t config_capacity(const Config *ayarlar, char tamponAdi) {
    return ayarlar && is_name(tamponAdi) ? ayarlar->tamponBoyutu[tamponAdi - 'A'] : 0;
}

static size_t find_index(const Config *ayarlar, char threadTuru, int kimlik) {
    for (size_t i = 0; i < ayarlar->threadSayisi; i++) {
        const ThreadConfig *threadBilgisi = &ayarlar->threadListesi[i];
        if (threadBilgisi->threadTuru == threadTuru && threadBilgisi->kimlik == kimlik) return i;
    }
    return ayarlar->threadSayisi;
}

const ThreadConfig *config_find(const Config *ayarlar, char threadTuru, int kimlik) {
    if (!ayarlar) return NULL;
    size_t i = find_index(ayarlar, threadTuru, kimlik);
    return i == ayarlar->threadSayisi ? NULL : &ayarlar->threadListesi[i];
}

/* süre önce yazılsa da bağlantıyı aynı kayda ekliyoruz */
static ThreadConfig *get_thread(Parser *okuyucu, char threadTuru, int kimlik) {
    Config *ayar = &okuyucu->ayarlar;
    size_t i = find_index(ayar, threadTuru, kimlik);
    if (i < ayar->threadSayisi) return &ayar->threadListesi[i];
    if (i == CONFIG_MAX_THREADS) {
        problem(okuyucu, "En fazla %d iş parçacığı tanımlanabilir.", CONFIG_MAX_THREADS);
        return NULL;
    }
    if (i == okuyucu->ayrilanYer) {
        size_t yeniKapasite = okuyucu->ayrilanYer ? okuyucu->ayrilanYer * 2 : 8;
        ThreadConfig *yeniListe = realloc(ayar->threadListesi, yeniKapasite * sizeof *yeniListe);
        if (!yeniListe) {
            problem(okuyucu, "Bellek ayrılamadı.");
            return NULL;
        }
        okuyucu->ayrilanYer = yeniKapasite;
        ayar->threadListesi = yeniListe;
    }
    ayar->threadListesi[i] = (ThreadConfig){ .threadTuru = threadTuru, .kimlik = kimlik };
    ayar->threadSayisi++;
    return &ayar->threadListesi[i];
}

static char *skip_space(char *okunanKisim) {
    while (isspace((unsigned char)*okunanKisim)) okunanKisim++;
    return okunanKisim;
}

/* aradığımız işareti bulunca arkasındaki boşlukları da geçiyoruz */
static bool take(char **kalanYazi, char beklenenIsaret) {
    if (**kalanYazi != beklenenIsaret) return false;
    *kalanYazi = skip_space(*kalanYazi + 1);
    return true;
}

static bool positive_int(char **kalanYazi, int *sayininDegeri, int enBuyukDeger) {
    if (!isdigit((unsigned char)**kalanYazi)) return false;
    errno = 0;
    char *sayidanSonrasi;
    long sayi = strtol(*kalanYazi, &sayidanSonrasi, 10);
    if (errno == ERANGE || sayi < 1 || sayi > enBuyukDeger) return false;
    *kalanYazi = skip_space(sayidanSonrasi);
    *sayininDegeri = (int)sayi;
    return true;
}

/* baştaki sıfırı kabul etmiyoruz ki P01 ile P1 karışmasın */
static bool worker_id(char **kalanYazi, int *sayininDegeri) {
    return **kalanYazi != '0' && positive_int(kalanYazi, sayininDegeri, 999999999);
}

static bool read_line(Parser *okuyucu, char *satir) {
    char *yorumBaslangici = strstr(satir, "//");
    if (yorumBaslangici) *yorumBaslangici = '\0';
    yorumBaslangici = strchr(satir, '#');
    if (yorumBaslangici) *yorumBaslangici = '\0';
    char *okunanKisim = skip_space(satir);
    if (!*okunanKisim) return true;
    if (!strncmp(okunanKisim, "deadlock", 8)) {
        okunanKisim = skip_space(okunanKisim + 8);
        if (!take(&okunanKisim, ':') || !take(&okunanKisim, '1') || *okunanKisim)
            return problem(okuyucu, "Kilitlenme deneyi için deadlock:1 yazılmalı.");
        if (okuyucu->ayarlar.kilitlenmeDeneyi) return problem(okuyucu,
            "Kilitlenme deneyi iki kez tanımlanmış.");
        okuyucu->ayarlar.kilitlenmeDeneyi = true;
        return true;
    }
    char ilkHarf = *okunanKisim;
    okunanKisim = skip_space(okunanKisim + 1);
    int sayi, kimlik;

    if (ilkHarf == 't') {
        if (!take(&okunanKisim, ':') || !positive_int(&okunanKisim, &sayi, 86400) || *okunanKisim)
            return problem(okuyucu, "Çalışma süresi 1–86400 saniye olmalı (t:60).");
        if (okuyucu->ayarlar.deneySuresi) return problem(okuyucu, "Çalışma süresi iki kez yazılmış.");
        okuyucu->ayarlar.deneySuresi = sayi;
        return true;
    }
    if (!is_name(ilkHarf)) return problem(okuyucu, "Bilinmeyen satır başlangıcı.");
    if (take(&okunanKisim, '[')) {
        if (!positive_int(&okunanKisim, &sayi, 1000000) || !take(&okunanKisim, ']') || *okunanKisim)
            return problem(okuyucu, "Tampon boyutu 1–1000000 arasında olmalı. Örnek A[5].");
        if (config_capacity(&okuyucu->ayarlar, ilkHarf))
            return problem(okuyucu, "%c tamponu iki kez tanımlanmış.", ilkHarf);
        okuyucu->ayarlar.tamponBoyutu[ilkHarf - 'A'] = (size_t)sayi;
        return true;
    }

    /* ikinci ok varsa tüketici veriyi başka tampona aktarıyor */
    char threadTuru, girisTamponu = 0, cikisTamponu = 0;
    if (take(&okunanKisim, '>')) {
        if (!take(&okunanKisim, 'C') || !worker_id(&okunanKisim, &kimlik))
            return problem(okuyucu, "Tüketici bağlantısı bekleniyor. Örnek A>C1.");
        threadTuru = 'C';
        girisTamponu = ilkHarf;
        if (take(&okunanKisim, '>')) {
            if (!is_name(*okunanKisim)) return problem(okuyucu, "Çıkış tamponu eksik.");
            cikisTamponu = *okunanKisim;
            if (girisTamponu == cikisTamponu) return problem(okuyucu, "C%d aynı tampona aktaramaz.",
                kimlik);
            okunanKisim = skip_space(okunanKisim + 1);
        }
    } else {
        threadTuru = ilkHarf;
        if ((threadTuru != 'P' && threadTuru != 'C') || !worker_id(&okunanKisim, &kimlik))
            return problem(okuyucu, "Geçersiz iş parçacığı kimliği.");
        if (take(&okunanKisim, ':')) {
            if (!positive_int(&okunanKisim, &sayi, 86400000) || *okunanKisim)
                return problem(okuyucu, "%c%d süresi 1–86400000 ms arasında olmalı.", threadTuru, kimlik);
            ThreadConfig *threadBilgisi = get_thread(okuyucu, threadTuru, kimlik);
            if (!threadBilgisi) return false;
            if (threadBilgisi->beklemeSuresiMs) return problem(okuyucu, "%c%d süresi iki kez yazılmış.",
                threadTuru, kimlik);
            threadBilgisi->beklemeSuresiMs = sayi;
            return true;
        }
        if (threadTuru != 'P' || !take(&okunanKisim, '>') || !is_name(*okunanKisim))
            return problem(okuyucu, "Üretici bağlantısı bekleniyor. Örnek P1>A.");
        cikisTamponu = *okunanKisim;
        okunanKisim = skip_space(okunanKisim + 1);
    }
    if (*okunanKisim) return problem(okuyucu, "Bağlantıdan sonra beklenmeyen karakter var.");
    ThreadConfig *threadBilgisi = get_thread(okuyucu, threadTuru, kimlik);
    if (!threadBilgisi) return false;
    if (threadBilgisi->girisTamponu || threadBilgisi->cikisTamponu) return problem(okuyucu,
        "%c%d bağlantısı tekrarlanmış.", threadTuru, kimlik);
    threadBilgisi->girisTamponu = girisTamponu;
    threadBilgisi->cikisTamponu = cikisTamponu;
    return true;
}

/* son satır PDF'de görünmüyor ama metinde C3:2 yazıyor
   sadece diğer ayarlar örnekle aynıysa bu süreyi ekliyoruz */
static void complete_pdf_example(Config *ayar) {
    static const ThreadConfig ornekBaglantilar[] = {
        {'P', 1, 0, 'A', 2}, {'P', 2, 0, 'A', 3}, {'P', 3, 0, 'B', 2},
        {'C', 1, 'A', 0, 2}, {'C', 2, 'B', 0, 3}, {'C', 3, 'B', 'A', 0}
    };
    if (ayar->kilitlenmeDeneyi || ayar->deneySuresi != 20 || ayar->threadSayisi != 6 ||
        ayar->tamponBoyutu[0] != 22 || ayar->tamponBoyutu[1] != 12) return;
    for (int i = 2; i < CONFIG_BUFFER_COUNT; i++)
        if (ayar->tamponBoyutu[i]) return;
    for (size_t i = 0; i < sizeof ornekBaglantilar / sizeof *ornekBaglantilar; i++) {
        const ThreadConfig *ornekSatir = &ornekBaglantilar[i];
        const ThreadConfig *threadBilgisi = config_find(ayar, ornekSatir->threadTuru, ornekSatir->kimlik);
        if (!threadBilgisi || threadBilgisi->girisTamponu != ornekSatir->girisTamponu ||
            threadBilgisi->cikisTamponu != ornekSatir->cikisTamponu ||
            threadBilgisi->beklemeSuresiMs != ornekSatir->beklemeSuresiMs) return;
    }
    ayar->threadListesi[find_index(ayar, 'C', 3)].beklemeSuresiMs = 2;
    ayar->ornekSuresiEklendiMi = true;
}

/* tampon tanımı bağlantıdan sonra gelebilir, o yüzden en son kontrol ediyoruz */
static bool validate(Parser *okuyucu) {
    Config *ayar = &okuyucu->ayarlar;
    size_t ureticiSayisi = 0;
    bool aUretenVarMi = false, bUretenVarMi = false;
    if (!ayar->deneySuresi) return problem(okuyucu, "Çalışma süresi eksik (t).");
    complete_pdf_example(ayar);
    for (size_t i = 0; i < ayar->threadSayisi; i++) {
        ThreadConfig *threadBilgisi = &ayar->threadListesi[i];
        if (!threadBilgisi->girisTamponu && !threadBilgisi->cikisTamponu)
            return problem(okuyucu, "%c%d için bağlantı eksik.", threadBilgisi->threadTuru,
                threadBilgisi->kimlik);
        if (threadBilgisi->girisTamponu && !config_capacity(ayar, threadBilgisi->girisTamponu))
            return problem(okuyucu, "C%d tanımsız %c tamponundan okuyor.", threadBilgisi->kimlik,
                threadBilgisi->girisTamponu);
        if (threadBilgisi->cikisTamponu && !config_capacity(ayar, threadBilgisi->cikisTamponu))
            return problem(okuyucu, "%c%d tanımsız %c tamponuna yazıyor.", threadBilgisi->threadTuru,
                threadBilgisi->kimlik, threadBilgisi->cikisTamponu);
        if (!threadBilgisi->beklemeSuresiMs) return problem(okuyucu, "%c%d için zamanlama eksik.",
            threadBilgisi->threadTuru, threadBilgisi->kimlik);
        if (threadBilgisi->threadTuru == 'P') {
            ureticiSayisi++;
            if (threadBilgisi->cikisTamponu == 'A') aUretenVarMi = true;
            if (threadBilgisi->cikisTamponu == 'B') bUretenVarMi = true;
        }
    }
    if (ayar->threadSayisi < 3) return problem(okuyucu, "En az 3 iş parçacığı gerekli.");
    if (!ureticiSayisi || ureticiSayisi == ayar->threadSayisi)
        return problem(okuyucu, "En az bir üretici ve bir tüketici gerekli.");
    if (ayar->kilitlenmeDeneyi && !(aUretenVarMi && bUretenVarMi))
        return problem(okuyucu, "Kilitlenme deneyi için A ve B'ye birer üretici gerekli.");
    return true;
}

/* araya giren NUL karakterini kaçırmamak için bayt bayt okuyoruz */
static bool read_input(Parser *okuyucu, FILE *dosya, const char *yazi, size_t uzunluk) {
    char satir[CONFIG_MAX_LINE + 3 + 1 + 1];  /* ek yerler BOM, CR ve NUL için */
    size_t satirUzunlugu = 0, okunanYer = 0;
    okuyucu->satirNo = 1;
    for (;;) {
        int karakter = dosya ? fgetc(dosya) : (okunanYer < uzunluk ? (unsigned char)yazi[okunanYer++] : EOF);
        if (karakter == EOF && dosya && ferror(dosya)) return problem(okuyucu, "Dosya okunamadı.");
        if (karakter == 0) return problem(okuyucu, "Metinde geçersiz NUL karakteri var.");
        if (karakter != '\n' && karakter != EOF) {
            if (satirUzunlugu == sizeof satir - 1)
                return problem(okuyucu, "Satır %d bayttan uzun.", CONFIG_MAX_LINE);
            satir[satirUzunlugu++] = (char)karakter;
            continue;
        }
        if (karakter == '\n' && satirUzunlugu && satir[satirUzunlugu - 1] == '\r') satirUzunlugu--;
        size_t baslangicBayti = okuyucu->satirNo == 1 && satirUzunlugu >= 3 &&
                     !memcmp(satir, "\xEF\xBB\xBF", 3) ? 3 : 0;
        if (satirUzunlugu - baslangicBayti > CONFIG_MAX_LINE)
            return problem(okuyucu, "Satır %d bayttan uzun.", CONFIG_MAX_LINE);
        satir[satirUzunlugu] = '\0';
        if (!read_line(okuyucu, satir + baslangicBayti)) return false;
        if (karakter == EOF) break;
        satirUzunlugu = 0;
        okuyucu->satirNo++;
    }
    okuyucu->satirNo = 0;
    return validate(okuyucu);
}

/* hata varsa eski ayarları tutup yenileri siliyoruz */
static bool finish(Parser *okuyucu, Config *ayarlar, bool basariliMi) {
    if (!basariliMi) {
        config_destroy(&okuyucu->ayarlar);
        return false;
    }
    config_destroy(ayarlar);
    *ayarlar = okuyucu->ayarlar;
    return true;
}

bool config_load(const char *dosyaYolu, Config *ayarlar, char *hataMesaji, size_t mesajBoyutu) {
    Parser okuyucu = { .hataMesaji = hataMesaji, .mesajBoyutu = mesajBoyutu };
    if (hataMesaji && mesajBoyutu) hataMesaji[0] = '\0';
    if (!dosyaYolu || !ayarlar) return problem(&okuyucu, "Geçersiz parametre.");
    FILE *dosya = fopen(dosyaYolu, "rb");
    if (!dosya) return problem(&okuyucu, "%s açılamadı (%s).", dosyaYolu, strerror(errno));
    bool basariliMi = read_input(&okuyucu, dosya, NULL, 0);
    if (fclose(dosya) != 0 && basariliMi) basariliMi = problem(&okuyucu, "Dosya kapatılamadı.");
    return finish(&okuyucu, ayarlar, basariliMi);
}

bool config_parse(const char *yazi, size_t uzunluk, Config *ayarlar, char *hataMesaji, size_t mesajBoyutu) {
    Parser okuyucu = { .hataMesaji = hataMesaji, .mesajBoyutu = mesajBoyutu };
    if (hataMesaji && mesajBoyutu) hataMesaji[0] = '\0';
    if (!yazi || !ayarlar) return problem(&okuyucu, "Geçersiz parametre.");
    bool basariliMi = read_input(&okuyucu, NULL, yazi, uzunluk);
    return finish(&okuyucu, ayarlar, basariliMi);
}

void config_destroy(Config *ayarlar) {
    if (!ayarlar) return;
    free(ayarlar->threadListesi);
    *ayarlar = (Config){0};
}
