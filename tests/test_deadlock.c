#include "../src/deadlock.h"
#include <stdlib.h>
#include <string.h>

/* test her seferinde aynı sırayla ilerlesin diye kilit olaylarını kendimiz veriyoruz */
static void check(bool basariliMi, int satir)
{
    if (basariliMi) return;
    fprintf(stderr, "Kilitlenme testi basarisiz, satir %d\n", satir);
    exit(EXIT_FAILURE);
}
#define CHECK(x) check((x), __LINE__)

static void test_cycles(FILE *raporDosyasi)
{
    dl_init();
    const char *const threadAdlari[] = {"P1", "P2", "P3", "C1", "C2", "C3"};
    for (int i = 0; i < 6; i++)
        CHECK(dl_register_thread(threadAdlari[i]) == i);
    for (int i = 0; i < 5; i++) dl_acquired(i, i);

    /* son üretici de ilk üreticinin kilidini isteyince döngü tamamlanıyor */
    CHECK(dl_wait_mutex(0, 1, raporDosyasi) == 0);
    CHECK(dl_wait_mutex(1, 2, raporDosyasi) == 0);
    CHECK(dl_wait_mutex(2, 0, raporDosyasi) == 1);
    CHECK(dl_wait_mutex(2, 0, raporDosyasi) == 0);
    CHECK(dl_wait_mutex(5, 0, raporDosyasi) == 0);  /* bu tüketici bekliyor ama döngünün dışında */
    CHECK(dl_deadlock_count() == 1);

    /* ilk döngüyü bozmadan iki tüketiciyle ayrı bir döngü kuruyoruz */
    CHECK(dl_wait_mutex(3, 4, raporDosyasi) == 0);
    CHECK(dl_wait_mutex(4, 3, raporDosyasi) == 2);
    CHECK(dl_wait_mutex(0, 1, raporDosyasi) == 0);
    CHECK(dl_deadlock_count() == 2);

    /* süre dolup aynı döngü hemen tekrar oluşursa sayaç bir artmalı */
    dl_timeout(2);
    CHECK(dl_wait_mutex(2, 0, raporDosyasi) == 3);
    CHECK(dl_deadlock_count() == 3);
    for (int i = 0; i < 6; i++) dl_timeout(i);
    for (int i = 0; i < 5; i++) dl_released(i, i);
    dl_report(raporDosyasi);
}

static void test_conditions(FILE *raporDosyasi)
{
    dl_init();
    CHECK(dl_deadlock_count() == 0);
    CHECK(dl_register_thread("C1") == 0);
    CHECK(dl_register_thread("P1") == 1);
    CHECK(dl_register_thread("C2") == 2);
    dl_acquired(0, 0);
    dl_wait_buffer(0, 0, false);
    dl_acquired(1, 25);
    dl_wait_buffer(1, 25, true);
    /* ilk tüketici veri beklerken kilidi bıraktığı için diğeri alabilmeli */
    dl_acquired(2, 0);
    dl_report(raporDosyasi);
    dl_released(2, 0);
    dl_acquired(0, 0);
    dl_acquired(1, 25);
    CHECK(dl_wait_mutex(2, 0, raporDosyasi) == 0);
    dl_released(0, 0);
    dl_acquired(2, 0);
    dl_released(2, 0);
    dl_released(1, 25);
    CHECK(dl_deadlock_count() == 0);
    dl_report(raporDosyasi);
}

static void test_report(FILE *denemeDosyasi)
{
    char yazi[8192];
    rewind(denemeDosyasi);
    size_t uzunluk = fread(yazi, 1, sizeof yazi - 1, denemeDosyasi);
    CHECK(!ferror(denemeDosyasi) && feof(denemeDosyasi));
    yazi[uzunluk] = '\0';
    CHECK(strstr(yazi, "DEADLOCK: P1 -> B -> P2 -> C -> P3 -> A -> P1") != NULL);
    CHECK(strstr(yazi, "DEADLOCK: C1 -> E -> C2 -> D -> C1") != NULL);
    CHECK(strstr(yazi, "A sahibi=P1 mutex_bekleyen=2") != NULL);
    CHECK(strstr(yazi, "Bloke_isci=2 Mutex_bekleyen=0 Bos_bekleyen=1 Dolu_bekleyen=1") != NULL);
    CHECK(strstr(yazi, "Z sahibi=yok") != NULL);
    CHECK(strstr(yazi, "Bloke_isci=0 Mutex_bekleyen=0 Bos_bekleyen=0 Dolu_bekleyen=0") != NULL);
    int yazilanDonguSayisi = 0;
    for (const char *kalanYazi = yazi; (kalanYazi = strstr(kalanYazi, "DEADLOCK: ")) != NULL; kalanYazi++)
        yazilanDonguSayisi++;
    CHECK(yazilanDonguSayisi == 3);
}

int main(void)
{
    /* geçici dosya açılamazsa raporu ekrana yazıp grafik testlerine devam ediyoruz */
    FILE *dosya = tmpfile();
    FILE *raporDosyasi = dosya ? dosya : stdout;
    test_cycles(raporDosyasi);
    test_conditions(raporDosyasi);
    if (dosya) {
        test_report(dosya);
        CHECK(fclose(dosya) == 0);
    }
    dl_init();
    for (int i = 0; i < DL_MAX_THREADS; i++) {
        char threadAdi[16];
        snprintf(threadAdi, sizeof threadAdi, "P%d", i + 1);
        CHECK(dl_register_thread(threadAdi) == i);
    }
    CHECK(dl_register_thread("P257") == -1);
    puts("OK: DFS, iki bagimsiz cevrim, tekrar, kosul beklemeleri ve isci siniri");
    return EXIT_SUCCESS;
}
