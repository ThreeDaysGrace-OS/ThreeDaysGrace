#include "buffer.h"
#include "config.h"

#include <errno.h>
#include <limits.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "HATA | %s:%d | %s\n", __FILE__, __LINE__, #x); \
    exit(EXIT_FAILURE); \
} } while (0)

static BufferStats snapshot(Buffer *tampon) {
    BufferStats sonDurum;
    CHECK(buffer_snapshot(tampon, &sonDurum));
    CHECK(sonDurum.elemanSayisi <= sonDurum.tamponBoyutu &&
        sonDurum.eklenenSayisi - sonDurum.alinanSayisi == sonDurum.elemanSayisi);
    return sonDurum;
}

static void test_fifo(void) {
    Buffer ilkTampon, tampon;
    int64_t okunanSayi;
    CHECK(!buffer_init(&ilkTampon, 'A', 0));
    CHECK(!buffer_init(&ilkTampon, 'A', SIZE_MAX));
    CHECK(buffer_init(&ilkTampon, 'A', 3));
    CHECK(buffer_init(&tampon, 'B', 1));
    CHECK(!buffer_pop(&ilkTampon, NULL));
    CHECK(buffer_push(&tampon, INT_MIN));
    CHECK(buffer_push(&ilkTampon, 0));
    CHECK(buffer_push(&ilkTampon, -7));
    CHECK(buffer_push(&ilkTampon, 30));
    CHECK(buffer_pop(&ilkTampon, &okunanSayi) && okunanSayi == 0);
    CHECK(buffer_push(&ilkTampon, INT_MAX));
    CHECK(buffer_pop(&ilkTampon, &okunanSayi) && okunanSayi == -7);
    CHECK(buffer_pop(&ilkTampon, &okunanSayi) && okunanSayi == 30);
    CHECK(buffer_pop(&ilkTampon, &okunanSayi) && okunanSayi == INT_MAX);
    CHECK(buffer_pop(&tampon, &okunanSayi) && okunanSayi == INT_MIN);
    CHECK(snapshot(&ilkTampon).elemanSayisi == 0 && snapshot(&tampon).elemanSayisi == 0);
    CHECK(buffer_close(&ilkTampon) && buffer_close(&tampon));
    buffer_destroy(&ilkTampon);
    buffer_destroy(&tampon);
    puts("OK  Dairesel FIFO, iki bağımsız tampon, tek hücre ve sınır değerleri");
}

/* olayların sırasını her işçi için ayrı kontrol ediyoruz */
enum Phase { IDLE, REQUESTED, OWNER, FULL, EMPTY };
static _Thread_local enum Phase asama;
static atomic_int olaySayilari[BUF_CLOSE + 1];

static void observe(char tamponAdi, BufferEvent olay, int64_t alinanSayi, uint64_t gecenSureNs,
    void *ekBilgi) {
    (void)alinanSayi;
    (void)gecenSureNs;
    CHECK(tamponAdi == 'A' && ekBilgi == olaySayilari);
    switch (olay) {
        case BUF_LOCK_REQUEST:  CHECK(asama == IDLE);      asama = REQUESTED; break;
        case BUF_BUSY:          CHECK(asama == REQUESTED); break;
        case BUF_LOCK_ACQUIRED: CHECK(asama == REQUESTED); asama = OWNER; break;
        case BUF_LOCK_RELEASE:  CHECK(asama == OWNER);     asama = IDLE; break;
        case BUF_WAIT_FULL:     CHECK(asama == OWNER);     asama = FULL; break;
        case BUF_WAIT_EMPTY:    CHECK(asama == OWNER);     asama = EMPTY; break;
        case BUF_WAKE_FULL:     CHECK(asama == FULL);      asama = OWNER; break;
        case BUF_WAKE_EMPTY:    CHECK(asama == EMPTY);     asama = OWNER; break;
        default:                CHECK(asama == OWNER); break;
    }
    atomic_fetch_add(&olaySayilari[olay], 1);
}

typedef struct {
    Buffer *tampon;
    bool eklemeMi, basariliMi;
    int64_t sayi;
    int hataKodu;
} Operation;

static void *one_operation(void *gelenBilgi) {
    Operation *islem = gelenBilgi;
    islem->basariliMi = islem->eklemeMi ? buffer_push(islem->tampon, islem->sayi)
                      : buffer_pop(islem->tampon, &islem->sayi);
    islem->hataKodu = errno;
    CHECK(asama == IDLE);
    return NULL;
}

/* herkesin beklemeye geçtiğini sayaçtan kontrol ediyoruz */
static void wait_until_blocked(Buffer *tampon, bool eklemeMi, size_t beklenenAdet) {
    for (int i = 0; i < 3000; i++) {
        BufferStats sonDurum = snapshot(tampon);
        if ((eklemeMi ? sonDurum.yerBekleyenSayisi : sonDurum.veriBekleyenSayisi) == beklenenAdet) return;
        nanosleep(&(struct timespec){ .tv_nsec = 1000000 }, NULL);
    }
    CHECK(false);
}

static void test_signal(void) {
    Buffer tampon;
    CHECK(buffer_init(&tampon, 'A', 1));
    buffer_set_observer(&tampon, observe, olaySayilari);
    CHECK(buffer_push(&tampon, 10));
    pthread_t denemeThreadi;
    Operation ureten = { .tampon = &tampon, .eklemeMi = true, .sayi = 20 };
    CHECK(pthread_create(&denemeThreadi, NULL, one_operation, &ureten) == 0);
    wait_until_blocked(&tampon, true, 1);
    int64_t okunanSayi;
    CHECK(buffer_pop(&tampon, &okunanSayi) && okunanSayi == 10);
    CHECK(pthread_join(denemeThreadi, NULL) == 0 && ureten.basariliMi);
    CHECK(buffer_pop(&tampon, &okunanSayi) && okunanSayi == 20);
    Operation tuketen = { .tampon = &tampon };
    CHECK(pthread_create(&denemeThreadi, NULL, one_operation, &tuketen) == 0);
    wait_until_blocked(&tampon, false, 1);
    CHECK(buffer_push(&tampon, 42));
    CHECK(pthread_join(denemeThreadi, NULL) == 0 && tuketen.basariliMi && tuketen.sayi == 42);
    BufferStats sonDurum = snapshot(&tampon);
    CHECK(sonDurum.doluBeklemeSayisi && sonDurum.bosBeklemeSayisi);
    CHECK(!sonDurum.veriBekleyenSayisi && !sonDurum.yerBekleyenSayisi && !sonDurum.elemanSayisi);
    CHECK(buffer_close(&tampon));
    buffer_destroy(&tampon);
    puts("OK  Dolu ve boş tampondaki iş parçacıkları doğru işlemle uyandı");
}

static void test_close(bool eklemeMi) {
    enum { N = 8 };
    pthread_t threadListesi[N];
    Operation islemler[N];
    Buffer tampon;
    CHECK(buffer_init(&tampon, 'A', 1));
    buffer_set_observer(&tampon, observe, olaySayilari);
    if (eklemeMi) CHECK(buffer_push(&tampon, 11));
    for (int i = 0; i < N; i++) {
        islemler[i] = (Operation){ .tampon = &tampon, .eklemeMi = eklemeMi, .sayi = -1 };
        CHECK(pthread_create(&threadListesi[i], NULL, one_operation, &islemler[i]) == 0);
    }
    wait_until_blocked(&tampon, eklemeMi, N);
    CHECK(buffer_close(&tampon) && buffer_close(&tampon));
    for (int i = 0; i < N; i++) {
        CHECK(pthread_join(threadListesi[i], NULL) == 0);
        CHECK(!islemler[i].basariliMi && islemler[i].hataKodu == ECANCELED && islemler[i].sayi == -1);
    }
    int64_t okunanSayi = 123;
    CHECK(!buffer_pop(&tampon, &okunanSayi) && okunanSayi == 123 && errno == ECANCELED);
    CHECK(!buffer_push(&tampon, 9) && errno == ECANCELED);
    BufferStats sonDurum = snapshot(&tampon);
    CHECK(sonDurum.tamponKapandiMi && !sonDurum.veriBekleyenSayisi && !sonDurum.yerBekleyenSayisi);
    CHECK(sonDurum.elemanSayisi == (eklemeMi ? 1u : 0u));
    buffer_destroy(&tampon);
    puts(eklemeMi ? "OK  Kapanışta 8 üretici uyandı" : "OK  Kapanışta 8 tüketici uyandı");
}

static void test_events(void) {
    CHECK(olaySayilari[BUF_CLOSE] == 3);
    CHECK(olaySayilari[BUF_LOCK_REQUEST] == olaySayilari[BUF_LOCK_ACQUIRED]);
    CHECK(olaySayilari[BUF_LOCK_RELEASE] == olaySayilari[BUF_LOCK_ACQUIRED]);
    CHECK(olaySayilari[BUF_WAIT_FULL] >= 9 && olaySayilari[BUF_WAIT_FULL] == olaySayilari[BUF_WAKE_FULL]);
    CHECK(olaySayilari[BUF_WAIT_EMPTY] >= 9 &&
        olaySayilari[BUF_WAIT_EMPTY] == olaySayilari[BUF_WAKE_EMPTY]);
    CHECK(olaySayilari[BUF_PUSH] == 4 && olaySayilari[BUF_POP] == 3);
    puts("OK  Kilit, koşul bekleme, veri ve kapanış olayları doğru sırayla bildirildi");
}

static void test_independent_shutdown(void) {
    Buffer ilkTampon, tampon;
    CHECK(buffer_init(&ilkTampon, 'A', 1) && buffer_init(&tampon, 'B', 1));
    CHECK(buffer_push(&ilkTampon, 1));
    Operation ureten = { .tampon = &ilkTampon, .eklemeMi = true, .sayi = 2 };
    Operation tuketen = { .tampon = &tampon };
    pthread_t uretici, tuketici;
    CHECK(pthread_create(&uretici, NULL, one_operation, &ureten) == 0);
    CHECK(pthread_create(&tuketici, NULL, one_operation, &tuketen) == 0);
    wait_until_blocked(&ilkTampon, true, 1);
    wait_until_blocked(&tampon, false, 1);
    CHECK(buffer_close(&ilkTampon));
    CHECK(!snapshot(&tampon).tamponKapandiMi);
    CHECK(buffer_close(&tampon));
    CHECK(pthread_join(uretici, NULL) == 0 && !ureten.basariliMi && ureten.hataKodu == ECANCELED);
    CHECK(pthread_join(tuketici, NULL) == 0 && !tuketen.basariliMi && tuketen.hataKodu == ECANCELED);
    buffer_destroy(&ilkTampon);
    buffer_destroy(&tampon);
    puts("OK  A dolu ve B boşken iki tampon birbirinden bağımsız kapanabildi");
}

enum { WORKERS = 10, ITEMS = 2000, TOTAL = WORKERS * ITEMS };
static atomic_int gorulduMu[TOTAL];
typedef struct { Buffer *tampon; int siraNo; } Job;

static void *produce(void *gelenBilgi) {
    Job *isBilgisi = gelenBilgi;
    for (int i = 0; i < ITEMS; i++)
        CHECK(buffer_push(isBilgisi->tampon, ITEMS * isBilgisi->siraNo + i));
    return NULL;
}

static void *consume(void *gelenBilgi) {
    Buffer *tampon = gelenBilgi;
    for (int i = 0; i < ITEMS; i++) {
        int64_t alinanSayi;
        CHECK(buffer_pop(tampon, &alinanSayi));
        CHECK(alinanSayi >= 0 && alinanSayi < TOTAL);
        /* sayıyı ilk kez alıyorsak sayaç hâlâ sıfır olmalı */
        CHECK(atomic_fetch_add(&gorulduMu[alinanSayi], 1) == 0);
    }
    return NULL;
}

static void test_load(void) {
    Buffer tampon;
    CHECK(buffer_init(&tampon, 'A', 7));
    Job yapilacakIsler[WORKERS];
    pthread_t ureten[WORKERS], tuketen[WORKERS];
    for (int i = 0; i < WORKERS; i++) {
        yapilacakIsler[i] = (Job){ .tampon = &tampon, .siraNo = i };
        CHECK(pthread_create(&ureten[i], NULL, produce, &yapilacakIsler[i]) == 0);
        CHECK(pthread_create(&tuketen[i], NULL, consume, &tampon) == 0);
    }
    for (int i = 0; i < WORKERS; i++) {
        CHECK(pthread_join(ureten[i], NULL) == 0);
        CHECK(pthread_join(tuketen[i], NULL) == 0);
    }
    BufferStats sonDurum = snapshot(&tampon);
    CHECK(sonDurum.eklenenSayisi == TOTAL && sonDurum.alinanSayisi == TOTAL && !sonDurum.elemanSayisi);
    for (int i = 0; i < TOTAL; i++) CHECK(gorulduMu[i] == 1);
    CHECK(buffer_close(&tampon));
    buffer_destroy(&tampon);
    printf("OK  %d üretici ve %d tüketici, %d benzersiz sayı tam bir kez alındı\n",
           WORKERS, WORKERS, TOTAL);
}

int main(void) {
    test_fifo();
    test_signal();
    test_close(true);
    test_close(false);
    test_events();
    test_independent_shutdown();
    test_load();
    return 0;
}
