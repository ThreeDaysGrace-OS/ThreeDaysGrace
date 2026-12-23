#ifndef RUNTIME_H
#define RUNTIME_H

#include "config.h"
#include "buffer.h"
#include "deadlock.h"
#include "common/utils.h"
#include <stdatomic.h>
#include <stdio.h>

/* her işçinin sayacı ayrı, hepsi bitince sonuçları topluyoruz */
typedef struct {
    uint64_t uretilen, alinan, aktarilan, tamamlanan;
    uint64_t kilitBeklemeSayisi, doluBeklemeSayisi, bosBeklemeSayisi;
    uint64_t kilitBeklemeNs, doluBeklemeNs, bosBeklemeNs;
} Stats;

typedef struct {
    Buffer tamponlar[CONFIG_BUFFER_COUNT];
    pthread_mutex_t baslamaKilidi, dosyaKilidi;
    pthread_cond_t baslamaKosulu, ikiUreticiHazir;
    bool basladiMi;
    unsigned hazirOlanSayisi;
    atomic_bool sureBittiMi;
    atomic_uint_fast64_t siradakiSayi;
    uint64_t baslangicNs, bitisNs;
    FILE *olayDosyasi;
} Runtime;

typedef struct Worker {
    const ThreadConfig *isBilgisi;
    char kimlik[16];
    Runtime *ortam;
    int siraNo;
    bool tersKilitDenemesi;
    Stats sayaclar;
} Worker;

bool running(const Runtime *ortam);
bool delay_job(const Worker *isci);
void observe_buffer(char tamponAdi, BufferEvent olayTuru, int64_t alinanSayi, uint64_t gecenSureNs,
    void *ekBilgi);
void finish_event(Worker *isci, int64_t alinanSayi);
void *worker_entry(void *gelenBilgi);
bool report_results(const Config *ayarlar, const Worker *isciler, Runtime *ortam,
                    double gecenSaniye, FILE *olcumDosyasi);
#endif
