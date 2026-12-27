#include "runtime.h"
#include "producer.h"
#include "consumer.h"
#include <errno.h>
#include <inttypes.h>

bool running(const Runtime *ortam)
{
    return !atomic_load(&ortam->sureBittiMi) && now_ns() < ortam->bitisNs;
}

bool delay_job(const Worker *isci)
{
    if (!running(isci->ortam))
        return false;
    uint64_t hedefZaman = now_ns() + (uint64_t)isci->isBilgisi->beklemeSuresiMs * NS_PER_MS;
    /* iş uzun sürse de en fazla deney bitene kadar bekliyoruz */
    sleep_until(hedefZaman < isci->ortam->bitisNs ? hedefZaman : isci->ortam->bitisNs);
    return running(isci->ortam);
}

/* her iş parçacığının burada kendi kaydı var
   tampon bir olay bildirdiğinde hangi işçiye ait olduğunu buradan buluyoruz */
static _Thread_local Worker *calisanIsci;

/* zamanlar karışmasın diye önce günlük kilidini alıp sonra saate bakıyoruz */
static void record(Worker *isci, const char *olayAdi, char tamponAdi, int64_t alinanSayi)
{
    Runtime *ortam = isci->ortam;
    double milisaniye = (double)(now_ns() - ortam->baslangicNs) / NS_PER_MS;
    fprintf(ortam->olayDosyasi, "%.3f\t%s\t%s\t%c\t%" PRId64 "\n",
            milisaniye, isci->kimlik, olayAdi, tamponAdi, alinanSayi);
}

void finish_event(Worker *isci, int64_t alinanSayi)
{
    check_thread(pthread_mutex_lock(&isci->ortam->dosyaKilidi), "log lock");
    record(isci, "BITTI", isci->isBilgisi->girisTamponu, alinanSayi);
    check_thread(pthread_mutex_unlock(&isci->ortam->dosyaKilidi), "log unlock");
}

/* olayların sırası grafikte ve günlükte aynı kalsın
   günlük kilidini tutarken tampon kilidi istemiyoruz */
void observe_buffer(char tamponAdi, BufferEvent olayTuru, int64_t alinanSayi, uint64_t gecenSureNs,
    void *ekBilgi)
{
    Worker *isci = calisanIsci;
    Runtime *ortam = ekBilgi;
    if (!isci || olayTuru == BUF_LOCK_REQUEST || olayTuru == BUF_CLOSE)
        return;
    int threadNo = isci->siraNo, tamponNo = tamponAdi - 'A';
    Stats *sayac = &isci->sayaclar;
    check_thread(pthread_mutex_lock(&ortam->dosyaKilidi), "log lock");
    switch (olayTuru) {
    case BUF_BUSY: {
        sayac->kilitBeklemeSayisi++;
        record(isci, "KILIT_BEKLE", tamponAdi, 0);
        unsigned donguNo = dl_wait_mutex(threadNo, tamponNo, stdout);
        if (donguNo)
            record(isci, "DEADLOCK", tamponAdi, donguNo);
        break;
    }
    case BUF_TIMEOUT:
        sayac->kilitBeklemeNs += gecenSureNs;
        dl_timeout(threadNo);
        record(isci, "ZAMAN_ASIMI", tamponAdi, 0);
        break;
    case BUF_LOCK_ACQUIRED:
    case BUF_WAKE_FULL:
    case BUF_WAKE_EMPTY:
        if (olayTuru == BUF_LOCK_ACQUIRED) sayac->kilitBeklemeNs += gecenSureNs;
        else if (olayTuru == BUF_WAKE_FULL) sayac->doluBeklemeNs += gecenSureNs;
        else sayac->bosBeklemeNs += gecenSureNs;
        dl_acquired(threadNo, tamponNo);
        record(isci, "KILIT_AL", tamponAdi, 0);
        break;
    case BUF_LOCK_RELEASE:
        dl_released(threadNo, tamponNo);
        record(isci, "KILIT_BIRAK", tamponAdi, 0);
        break;
    case BUF_WAIT_FULL:
    case BUF_WAIT_EMPTY: {
        bool doluMu = olayTuru == BUF_WAIT_FULL;
        if (doluMu) sayac->doluBeklemeSayisi++;
        else sayac->bosBeklemeSayisi++;
        record(isci, doluMu ? "DOLU_BEKLE" : "BOS_BEKLE", tamponAdi, 0);
        record(isci, "KILIT_BIRAK", tamponAdi, 0);
        unsigned donguNo = dl_wait_buffer(threadNo, tamponNo, doluMu, stdout);
        if (donguNo)
            record(isci, "DEADLOCK", tamponAdi, donguNo);
        break;
    }
    case BUF_PUSH:
    case BUF_POP: {
        /* sadece kilidi elimizde olan tamponun sayacını okuyoruz */
        const BufferStats *durum = &ortam->tamponlar[tamponNo].sayaclar;
        dl_buffer_state(tamponNo, durum->elemanSayisi, durum->tamponBoyutu);
        const char *olay = olayTuru == BUF_POP ? "TUKETIM" :
                           (isci->isBilgisi->girisTamponu ? "AKTARIM" : "URETIM");
        record(isci, olay, tamponAdi, alinanSayi);
        break;
    }
    default:
        break;
    }
    check_thread(pthread_mutex_unlock(&ortam->dosyaKilidi), "log unlock");
}

/* üçüncü deneyde iki üretici de ilk kilidini alınca diğerinin kilidini istiyor
   deney takılı kalmasın diye ikinci kilide süre sınırı koyduk */
static void probe(Worker *isci)
{
    Runtime *ortam = isci->ortam;
    int ilkTamponNo = isci->isBilgisi->cikisTamponu - 'A';
    Buffer *ilkTampon = &ortam->tamponlar[ilkTamponNo], *ikinciTampon = &ortam->tamponlar[1 - ilkTamponNo];
    if (!buffer_lock(ilkTampon, false))
        check_thread(errno, "ilk kilit");
    check_thread(pthread_mutex_lock(&ortam->baslamaKilidi), "pair lock");
    ortam->hazirOlanSayisi++;
    check_thread(pthread_cond_broadcast(&ortam->ikiUreticiHazir), "pair broadcast");
    while (ortam->hazirOlanSayisi < 2 && !atomic_load(&ortam->sureBittiMi))
        check_thread(pthread_cond_wait(&ortam->ikiUreticiHazir, &ortam->baslamaKilidi), "pair wait");
    bool ikisiDeHazirMi = ortam->hazirOlanSayisi == 2;
    check_thread(pthread_mutex_unlock(&ortam->baslamaKilidi), "pair unlock");
    if (ikisiDeHazirMi) {
        if (buffer_lock(ikinciTampon, true))
            buffer_unlock(ikinciTampon);
        else if (errno != ETIMEDOUT)
            check_thread(errno, "ikinci kilit");
    }
    buffer_unlock(ilkTampon);
}

void *worker_entry(void *gelenBilgi)
{
    Worker *isci = gelenBilgi;
    Runtime *ortam = isci->ortam;
    check_thread(pthread_mutex_lock(&ortam->baslamaKilidi), "start lock");
    while (!ortam->basladiMi)
        check_thread(pthread_cond_wait(&ortam->baslamaKosulu, &ortam->baslamaKilidi), "start wait");
    check_thread(pthread_mutex_unlock(&ortam->baslamaKilidi), "start unlock");
    if (atomic_load(&ortam->sureBittiMi))
        return NULL;

    calisanIsci = isci;
    timer_open();
    if (isci->tersKilitDenemesi)
        probe(isci);
    if (isci->isBilgisi->threadTuru == 'P')
        producer_run(isci);
    else
        consumer_run(isci);
    timer_close();
    calisanIsci = NULL;
    return NULL;
}
