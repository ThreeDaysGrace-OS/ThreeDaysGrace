/* ayar dosyasındaki bağlantıları ve sınır değerlerini deniyoruz */
#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "HATA | %s:%d | %s\n", __FILE__, __LINE__, #x); \
    exit(EXIT_FAILURE); \
} } while (0)

static char hataMesaji[256];

static bool parse(Config *ayarlar, const char *yazi) {
    return config_parse(yazi, strlen(yazi), ayarlar, hataMesaji, sizeof hataMesaji);
}

static void test_format(void) {
    Config okunanAyar = {0};
    const char *dogruOrnek = "\xEF\xBB\xBF" " # açıklama\r\nC3:9\r\nP12 > Z\n"
        "Z > C3 > A // aktarım\n A>C1\n C1 : 2\nA[ 4 ]\nZ[12]\n t:20\nP12:8";
    CHECK(parse(&okunanAyar, dogruOrnek) && !*hataMesaji);
    CHECK(okunanAyar.threadSayisi == 3 && okunanAyar.deneySuresi == 20 && !okunanAyar.kilitlenmeDeneyi);
    CHECK(config_capacity(&okunanAyar, 'A') == 4 && config_capacity(&okunanAyar, 'Z') == 12);
    CHECK(config_capacity(&okunanAyar, 'B') == 0 && !config_find(&okunanAyar, 'P', 3));
    const ThreadConfig *tuketici = config_find(&okunanAyar, 'C', 3);
    CHECK(tuketici && tuketici->girisTamponu == 'Z' && tuketici->cikisTamponu == 'A' &&
        tuketici->beklemeSuresiMs == 9);
    CHECK(config_find(&okunanAyar, 'P', 12)->beklemeSuresiMs == 8);
    CHECK(config_find(&okunanAyar, 'C', 1)->cikisTamponu == 0);

    /* son satır hatalıysa önceki ayarlar korunmalı */
    const char *ekSatirlar[] = {"P12:4", "P12>A", "C1:5", "A>C1", "t:10", "A[5]",
        "B[0]", "B[5] x", "C4:999999999999999999999", "B[4", "C4:2ms", "A>C4>",
        "P3>AA", "X", "P3:A", "A>P1", "A>C3", "C3>A", "deadlock:0", "deadlock:11"};
    for (size_t i = 0; i < sizeof ekSatirlar / sizeof *ekSatirlar; i++) {
        char yazi[512];
        snprintf(yazi, sizeof yazi, "%s\n%s", dogruOrnek, ekSatirlar[i]);
        CHECK(!parse(&okunanAyar, yazi) && strstr(hataMesaji, "Satır"));
        CHECK(config_find(&okunanAyar, 'C', 3) == tuketici);
    }
    const char *eksikSure = "A[5]\nt:20\nP1>A\nP2>A\nA>C3\nP1:10\nP2:10\n";
    CHECK(!parse(&okunanAyar, eksikSure) && strstr(hataMesaji, "C3"));
    CHECK(!config_load("config/bulunmuyor.txt", &okunanAyar, hataMesaji, sizeof hataMesaji) && *hataMesaji);
    CHECK(config_find(&okunanAyar, 'C', 3) == tuketici);
    config_destroy(&okunanAyar);
    CHECK(!okunanAyar.threadListesi && !okunanAyar.threadSayisi);
    puts("OK  BOM, CRLF, yorumlar, sıra, aktarım ve hatada önceki ayarın korunması");
}

static void test_validation(void) {
    Config okunanAyar = {0};
    const char *kesikOrnek = "A[22]\nB[12]\nt:20\nP1>A\nP2>A\nP3>B\nA>C1\nB>C2\n"
                          "B>C3>A\nP1:2\nP2:3\nP3:2\nC1:2\nC2:3\n";
    CHECK(parse(&okunanAyar, kesikOrnek) && okunanAyar.ornekSuresiEklendiMi);
    CHECK(config_find(&okunanAyar, 'C', 3)->beklemeSuresiMs == 2);
    CHECK(config_load("config/ornek.txt", &okunanAyar, hataMesaji, sizeof hataMesaji) &&
        !okunanAyar.ornekSuresiEklendiMi);
    CHECK(config_find(&okunanAyar, 'C', 3)->beklemeSuresiMs == 2);
    char degisenOrnek[256];
    snprintf(degisenOrnek, sizeof degisenOrnek, "%sZ[1]\n", kesikOrnek);
    CHECK(!parse(&okunanAyar, degisenOrnek) && strstr(hataMesaji, "C3"));
    const char *sinirDegerleri = "deadlock : 1\nA[1000000]\nB[1]\nt:86400\n"
        "P999999999>A\nP999999999:86400000\nP2>B\nP2:1\nA>C1\nC1:1";
    CHECK(parse(&okunanAyar, sinirDegerleri) && okunanAyar.kilitlenmeDeneyi);
    CHECK(config_find(&okunanAyar, 'P', 999999999)->beklemeSuresiMs == 86400000);
    CHECK(okunanAyar.deneySuresi == 86400 && config_capacity(&okunanAyar, 'A') == 1000000);
    /* her örnekte farklı bir kuralı bozuyoruz */
    const char *hataliAyarlar[] = {
        "", "A[1]\nt:1\nP1>A\nP1:1\nA>C1\nC1:1",
        "A[1]\nt:1\nP1>A\nP1:1\nP2>A\nP2:1\nP3>A\nP3:1",
        "A[1]\nt:1\nA>C1\nC1:1\nA>C2\nC2:1\nA>C3\nC3:1",
        "A[1]\nt:1\nP1>A\nP1:1\nA>C1>A\nC1:1\nA>C2\nC2:1",
        "A[1]\nt:1\nP1>A\nP1:1\nA>C1\nC1:1\nB>C2\nC2:1",
        "A[1]\nt:1\nP1>A\nP1:1\nA>C1\nC1:1\nC2:1",
        "A[1]\nt:1\nP1>A\nP1:1\nA>C1\nC1:1\nA>C2\nC2:1\ndeadlock:1",
        "A[1]\nB[1]\nt:1\nP1>B\nP1:1\nB>C1>A\nC1:1\nA>C2\nC2:1\ndeadlock:1",
        "A[1]\nB[1]\nt:1\nP1>A\nP1:1\nP2>B\nP2:1\nA>C1\nC1:1\ndeadlock:1\ndeadlock:1",
        "A[1000001]\nt:1\nP1>A\nP1:1\nA>C1\nC1:1\nA>C2\nC2:1",
        "A[1]\nt:86401\nP1>A\nP1:1\nA>C1\nC1:1\nA>C2\nC2:1",
        "A[1]\nt:1\nP1>A\nP1:86400001\nA>C1\nC1:1\nA>C2\nC2:1",
        "A[1]\nt:1\nP01>A\nP01:1\nA>C1\nC1:1\nA>C2\nC2:1",
        "A[1]\nt:1\nP1>A\nP1:1\nA>C01\nC01:1\nA>C2\nC2:1",
        "A[1]\nt:1\nP1000000000>A\nP1000000000:1\nA>C1\nC1:1\nA>C2\nC2:1"
    };
    for (size_t i = 0; i < sizeof hataliAyarlar / sizeof *hataliAyarlar; i++) {
        CHECK(!parse(&okunanAyar, hataliAyarlar[i]) && *hataMesaji);
        CHECK(okunanAyar.kilitlenmeDeneyi && okunanAyar.deneySuresi == 86400 &&
            okunanAyar.threadSayisi == 3);
    }
    config_destroy(&okunanAyar);
    puts("OK  Üretici ve tüketici, kilitlenme koşulları, kimlik ve zaman sınırları");
}

static void test_limits(void) {
    Config okunanAyar = {0};
    const char *gecerliAyar = "A[1]\nt:1\nP1>A\nP1:1\nA>C1\nC1:1\nA>C2\nC2:1";
    char yazi[8192];
    for (int satirUzunlugu = 511; satirUzunlugu <= 512; satirUzunlugu++) {
        snprintf(yazi, sizeof yazi, "\xEF\xBB\xBF#%*s\r\n%s", satirUzunlugu - 1, "", gecerliAyar);
        CHECK(parse(&okunanAyar, yazi) == (satirUzunlugu == 511));
    }
    /* araya NUL koyunca okuyucu dosya bitti sanmasın */
    size_t yazininSonu = strlen(gecerliAyar);
    memcpy(yazi, gecerliAyar, yazininSonu + 1);
    yazi[yazininSonu + 1] = 'X';
    CHECK(!config_parse(yazi, yazininSonu + 2, &okunanAyar, hataMesaji, sizeof hataMesaji) &&
        strstr(hataMesaji, "NUL"));

    size_t uzunluk = (size_t)snprintf(yazi, sizeof yazi, "A[1]\nt:1\nP1>A\nP1:1\n");
    for (int i = 1; i <= 256; i++) {
        int yazilanAdet = snprintf(yazi + uzunluk, sizeof yazi - uzunluk, "A>C%d\nC%d:1\n", i, i);
        CHECK(yazilanAdet > 0 && (size_t)yazilanAdet < sizeof yazi - uzunluk);
        uzunluk += (size_t)yazilanAdet;
        if (i == 255) CHECK(parse(&okunanAyar, yazi) && okunanAyar.threadSayisi == 256);
    }
    CHECK(!parse(&okunanAyar, yazi) && strstr(hataMesaji, "256") && okunanAyar.threadSayisi == 256);
    config_destroy(&okunanAyar);
    puts("OK  511/512 bayt, gömülü NUL ve 256/257 iş parçacığı");
}

static void test_experiments(void) {
    const int ureticiSayilari[] = {2, 10, 4, 4, 2};
    const int tuketiciSayilari[] = {2, 10, 5, 10, 10};
    const int uretimAraliklari[] = {10, 10, 10, 50, 100};
    const size_t beklenenBoyutlar[] = {6, 20, 5, 5, 5};
    Config okunanAyar = {0};
    char dosya[64];
    for (int i = 0; i < 5; i++) {
        snprintf(dosya, sizeof dosya, "config/deney%d.txt", i + 1);
        CHECK(config_load(dosya, &okunanAyar, hataMesaji, sizeof hataMesaji));
        CHECK(okunanAyar.deneySuresi == 60 && okunanAyar.kilitlenmeDeneyi == (i == 2));
        CHECK(config_capacity(&okunanAyar, 'A') == beklenenBoyutlar[i]);
        CHECK(config_capacity(&okunanAyar, 'B') == (i == 2 || i == 4 ? 5u : 0u));
        for (char tamponHarfi = 'C'; tamponHarfi <= 'Z'; tamponHarfi++) CHECK(!config_capacity(&okunanAyar, tamponHarfi));
        CHECK(okunanAyar.threadSayisi == (size_t)(ureticiSayilari[i] + tuketiciSayilari[i]));
        for (int j = 1; j <= ureticiSayilari[i]; j++) {
            const ThreadConfig *uretici = config_find(&okunanAyar, 'P', j);
            CHECK(uretici && !uretici->girisTamponu && uretici->beklemeSuresiMs == uretimAraliklari[i]);
            CHECK(uretici->cikisTamponu == (i == 2 && j % 2 == 0 ? 'B' : 'A'));
        }
        for (int j = 1; j <= tuketiciSayilari[i]; j++) {
            const ThreadConfig *tuketici = config_find(&okunanAyar, 'C', j);
            CHECK(tuketici && tuketici->beklemeSuresiMs == 10);
            if (i == 4) {
                CHECK(tuketici->girisTamponu == (j > 2 && j <= 8 ? 'B' : 'A'));
                CHECK(tuketici->cikisTamponu == (j <= 2 ? 'B' : j <= 8 ? 'A' : 0));
            } else {
                CHECK(tuketici->girisTamponu == (i == 2 && j % 2 == 0 ? 'B' : 'A'));
                CHECK(!tuketici->cikisTamponu);
            }
        }
    }
    config_destroy(&okunanAyar);
    puts("OK  Beş deneyin süreleri, kapasiteleri, bağlantıları ve kilitlenme seçimi");
}

int main(void) {
    test_format();
    test_validation();
    test_limits();
    test_experiments();
    puts("Bütün yapılandırma testleri geçti.");
    return 0;
}
