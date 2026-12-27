#include "buffer.h"

#include <errno.h>
#include <stdlib.h>
#include <time.h>

#include "common/utils.h"

static void notify(Buffer *tampon, BufferEvent olay, int64_t sayi, uint64_t gecenSureNs) {
    if (tampon->olayBildirimi) tampon->olayBildirimi(tampon->tamponAdi, olay, sayi, gecenSureNs,
        tampon->ekBilgi);
}

static bool fail(int hataKodu) {
    errno = hataKodu;
    return false;
}

bool buffer_init(Buffer *tampon, char tamponAdi, size_t tamponBoyutu) {
    if (!tampon || tamponBoyutu == 0 || tamponBoyutu > SIZE_MAX / sizeof(int64_t)) return fail(EINVAL);
    *tampon = (Buffer){ .tamponAdi = tamponAdi, .sayaclar.tamponBoyutu = tamponBoyutu };
    tampon->tampondakiSayilar = calloc(tamponBoyutu, sizeof *tampon->tampondakiSayilar);
    if (!tampon->tampondakiSayilar) return fail(ENOMEM);

    /* bir adım başarısız olursa önceki adımları sondan başa geri alıyoruz */
    int donusDegeri = pthread_mutex_init(&tampon->tamponKilidi, NULL);
    if (donusDegeri != 0) goto free_data;
    donusDegeri = pthread_cond_init(&tampon->bosYerVar, NULL);
    if (donusDegeri != 0) goto free_mutex;
    donusDegeri = pthread_cond_init(&tampon->veriVar, NULL);
    if (donusDegeri != 0) goto free_full;
    return true;

free_full:
    pthread_cond_destroy(&tampon->bosYerVar);
free_mutex:
    pthread_mutex_destroy(&tampon->tamponKilidi);
free_data:
    free(tampon->tampondakiSayilar);
    tampon->tampondakiSayilar = NULL;
    return fail(donusDegeri);
}

void buffer_set_observer(Buffer *tampon, BufferObserver olayBildirimi, void *ekBilgi) {
    tampon->olayBildirimi = olayBildirimi;
    tampon->ekBilgi = ekBilgi;
}

bool buffer_lock(Buffer *tampon, bool sureliMi) {
    if (!tampon || !tampon->tampondakiSayilar) return fail(EINVAL);
    notify(tampon, BUF_LOCK_REQUEST, 0, 0);
    /* kilit başkasındaysa beklemeyi grafiğe ekliyoruz */
    int donusDegeri = pthread_mutex_trylock(&tampon->tamponKilidi);
    uint64_t gecenSureNs = 0;
    if (donusDegeri == EBUSY) {
        notify(tampon, BUF_BUSY, 0, 0);
        uint64_t beklemeyeBasladigiAn = now_ns();
        if (sureliMi) {
#ifdef __APPLE__
            /* macOS'ta pthread_mutex_timedlock yok, birer ms arayla tekrar deniyoruz */
            uint64_t sinir = beklemeyeBasladigiAn + 250 * NS_PER_MS;
            while (donusDegeri == EBUSY) {
                uint64_t simdi = now_ns();
                if (simdi >= sinir) {
                    donusDegeri = ETIMEDOUT;
                    break;
                }
                uint64_t sonraki = simdi + NS_PER_MS;
                sleep_until(sonraki < sinir ? sonraki : sinir);
                if (now_ns() < sinir)
                    donusDegeri = pthread_mutex_trylock(&tampon->tamponKilidi);
            }
#else
            struct timespec beklemeSiniri = realtime_after_ms(250);
            donusDegeri = pthread_mutex_timedlock(&tampon->tamponKilidi, &beklemeSiniri);
#endif
        } else {
            donusDegeri = pthread_mutex_lock(&tampon->tamponKilidi);
        }
        gecenSureNs = now_ns() - beklemeyeBasladigiAn;
        if (donusDegeri == ETIMEDOUT) {
            notify(tampon, BUF_TIMEOUT, 0, gecenSureNs);
            return fail(donusDegeri);
        }
    }
    if (donusDegeri != 0) return fail(donusDegeri);
    notify(tampon, BUF_LOCK_ACQUIRED, 0, gecenSureNs);
    return true;
}

void buffer_unlock(Buffer *tampon) {
    /* günlükte sıra karışmasın diye kilidi bırakmadan yazıyoruz */
    notify(tampon, BUF_LOCK_RELEASE, 0, 0);
    check_thread(pthread_mutex_unlock(&tampon->tamponKilidi), "tampon kilidini bırakma");
}

/* cond_wait beklerken kilidi bırakır, dönerken tekrar alır */
static int wait_for_change(Buffer *tampon, bool ureticininIslemi) {
    BufferStats *bilgi = &tampon->sayaclar;
    size_t *bekleyenSayisi = ureticininIslemi ? &bilgi->yerBekleyenSayisi : &bilgi->veriBekleyenSayisi;
    pthread_cond_t *beklenenKosul = ureticininIslemi ? &tampon->bosYerVar : &tampon->veriVar;
    (*bekleyenSayisi)++;
    if (ureticininIslemi) bilgi->doluBeklemeSayisi++;
    else bilgi->bosBeklemeSayisi++;
    notify(tampon, ureticininIslemi ? BUF_WAIT_FULL : BUF_WAIT_EMPTY, 0, 0);
    uint64_t beklemeyeBasladigiAn = now_ns();
    int donusDegeri = pthread_cond_wait(beklenenKosul, &tampon->tamponKilidi);
    uint64_t gecenSureNs = now_ns() - beklemeyeBasladigiAn;
    (*bekleyenSayisi)--;
    if (ureticininIslemi) bilgi->doluykenBeklemeSuresiNs += gecenSureNs;
    else bilgi->boskenBeklemeSuresiNs += gecenSureNs;
    notify(tampon, ureticininIslemi ? BUF_WAKE_FULL : BUF_WAKE_EMPTY, 0, gecenSureNs);
    return donusDegeri;
}

static bool accepting(const Buffer *tampon) {
    return !tampon->sayaclar.tamponKapandiMi && (!tampon->sonZamanNs || now_ns() < tampon->sonZamanNs);
}

bool buffer_push(Buffer *tampon, int64_t sayi) {
    if (!buffer_lock(tampon, false)) return false;
    BufferStats *bilgi = &tampon->sayaclar;
    /* biz uyanana kadar başka bir üretici boş yeri doldurabilir */
    while (accepting(tampon) && bilgi->elemanSayisi == bilgi->tamponBoyutu) {
        int donusDegeri = wait_for_change(tampon, true);
        if (donusDegeri != 0) {
            buffer_unlock(tampon);
            return fail(donusDegeri);
        }
    }
    if (!accepting(tampon)) {
        buffer_unlock(tampon);
        return fail(ECANCELED);
    }
    tampon->tampondakiSayilar[tampon->yazmaSirasi] = sayi;
    tampon->yazmaSirasi = (tampon->yazmaSirasi + 1) % bilgi->tamponBoyutu;
    bilgi->elemanSayisi++;
    bilgi->eklenenSayisi++;
    notify(tampon, BUF_PUSH, sayi, 0);
    check_thread(pthread_cond_signal(&tampon->veriVar), "tampon bildirimi");
    buffer_unlock(tampon);
    return true;
}

bool buffer_pop(Buffer *tampon, int64_t *sayi) {
    if (!sayi) return fail(EINVAL);
    if (!buffer_lock(tampon, false)) return false;
    BufferStats *bilgi = &tampon->sayaclar;
    while (accepting(tampon) && bilgi->elemanSayisi == 0) {
        int donusDegeri = wait_for_change(tampon, false);
        if (donusDegeri != 0) {
            buffer_unlock(tampon);
            return fail(donusDegeri);
        }
    }
    /* süre dolunca kalan veriyi kuyrukta bırakıyoruz */
    if (!accepting(tampon)) {
        buffer_unlock(tampon);
        return fail(ECANCELED);
    }
    *sayi = tampon->tampondakiSayilar[tampon->okumaSirasi];
    tampon->okumaSirasi = (tampon->okumaSirasi + 1) % bilgi->tamponBoyutu;
    bilgi->elemanSayisi--;
    bilgi->alinanSayisi++;
    notify(tampon, BUF_POP, *sayi, 0);
    check_thread(pthread_cond_signal(&tampon->bosYerVar), "tampon bildirimi");
    buffer_unlock(tampon);
    return true;
}

bool buffer_snapshot(Buffer *tampon, BufferStats *sonDurum) {
    if (!sonDurum) return fail(EINVAL);
    if (!buffer_lock(tampon, false)) return false;
    *sonDurum = tampon->sayaclar;
    buffer_unlock(tampon);
    return true;
}

bool buffer_close(Buffer *tampon) {
    if (!buffer_lock(tampon, false)) return false;
    if (!tampon->sayaclar.tamponKapandiMi) {
        tampon->sayaclar.tamponKapandiMi = true;
        notify(tampon, BUF_CLOSE, 0, 0);
        /* hem yer hem veri bekleyenleri uyandırıyoruz */
        check_thread(pthread_cond_broadcast(&tampon->bosYerVar), "tampon bildirimi");
        check_thread(pthread_cond_broadcast(&tampon->veriVar), "tampon bildirimi");
    }
    buffer_unlock(tampon);
    return true;
}

void buffer_destroy(Buffer *tampon) {
    if (!tampon || !tampon->tampondakiSayilar) return;
    pthread_cond_destroy(&tampon->veriVar);
    pthread_cond_destroy(&tampon->bosYerVar);
    pthread_mutex_destroy(&tampon->tamponKilidi);
    free(tampon->tampondakiSayilar);
    tampon->tampondakiSayilar = NULL;
}
