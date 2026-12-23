#ifndef EMRE_BUFFER_H
#define EMRE_BUFFER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <pthread.h>

/* izleme açıksa her işçi kendi olaylarını bildiriyor */
typedef enum {
    BUF_LOCK_REQUEST, BUF_BUSY, BUF_TIMEOUT, BUF_LOCK_ACQUIRED, BUF_LOCK_RELEASE,
    BUF_WAIT_FULL, BUF_WAIT_EMPTY, BUF_WAKE_FULL, BUF_WAKE_EMPTY,
    BUF_PUSH, BUF_POP, BUF_CLOSE
} BufferEvent;

typedef void (*BufferObserver)(char tamponAdi, BufferEvent olay, int64_t sayi,
                               uint64_t gecenSureNs, void *ekBilgi);

typedef struct {
    size_t tamponBoyutu, elemanSayisi;
    size_t yerBekleyenSayisi, veriBekleyenSayisi;  /* şu an yer veya veri bekleyenler */
    uint64_t eklenenSayisi, alinanSayisi;  /* başarılı ekleme ve alma sayıları */
    uint64_t doluBeklemeSayisi, bosBeklemeSayisi;  /* kaç kez bekledik */
    uint64_t doluykenBeklemeSuresiNs, boskenBeklemeSuresiNs;  /* toplam bekleme süresi (ns) */
    bool tamponKapandiMi;
} BufferStats;

typedef struct {
    char tamponAdi;
    int64_t *tampondakiSayilar;
    size_t okumaSirasi, yazmaSirasi;  /* sıradaki okuma ve yazma yeri */
    BufferStats sayaclar;
    pthread_mutex_t tamponKilidi;
    pthread_cond_t bosYerVar, veriVar;
    /* sıfırsa biz kapatana kadar tampon açık kalır */
    uint64_t sonZamanNs;
    BufferObserver olayBildirimi;
    void *ekBilgi;
} Buffer;

/* her tamponun kendi kilidi var, kurduktan sonra kopyalamıyoruz */
bool buffer_init(Buffer *tampon, char tamponAdi, size_t tamponBoyutu);
/* izleyiciyi işçiler başlamadan ayarlıyoruz */
void buffer_set_observer(Buffer *tampon, BufferObserver olayBildirimi, void *ekBilgi);

/* kilitlenme deneyinde kilidi alan işçi kendisi bırakıyor */
bool buffer_lock(Buffer *tampon, bool sureliMi);
void buffer_unlock(Buffer *tampon);

/* kapanışta iki işlem de false döner ve errno değeri ECANCELED olur
   veri alınamazsa eski değer değişmez */
bool buffer_push(Buffer *tampon, int64_t sayi);
bool buffer_pop(Buffer *tampon, int64_t *sayi);

/* sayaçlar kilidi bırakır bırakmaz değişebilir */
bool buffer_snapshot(Buffer *tampon, BufferStats *sonDurum);
bool buffer_close(Buffer *tampon);  /* iki kez kapatmak sorun olmaz */
void buffer_destroy(Buffer *tampon);  /* tüm işçiler bitince çağırıyoruz */

#endif
