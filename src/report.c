#include "runtime.h"
#include <inttypes.h>

/* her thread için ayrı satır yazdık
   en altta da hepsinin toplamı var */
static uint64_t blocked(const Stats *bilgi)
{
    return bilgi->kilitBeklemeNs + bilgi->doluBeklemeNs + bilgi->bosBeklemeNs;
}

static uint64_t waits(const Stats *bilgi)
{
    return bilgi->kilitBeklemeSayisi + bilgi->doluBeklemeSayisi + bilgi->bosBeklemeSayisi;
}

static double mean_ms(const Stats *bilgi)
{
    return waits(bilgi) ? (double)blocked(bilgi) / NS_PER_MS / (double)waits(bilgi) : 0.0;
}

static uint64_t pending(const Stats *bilgi)
{
    return bilgi->alinan - bilgi->aktarilan - bilgi->tamamlanan;
}

static void csv_row(FILE *olcumDosyasi, const char *kimlik, const Stats *bilgi)
{
    fprintf(olcumDosyasi, "%s,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
            ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%.6f,%.6f,%.6f,%.6f,%.6f\n",
            kimlik, bilgi->uretilen, bilgi->alinan, bilgi->aktarilan, bilgi->tamamlanan, pending(bilgi),
            bilgi->kilitBeklemeSayisi, bilgi->doluBeklemeSayisi, bilgi->bosBeklemeSayisi,
            (double)bilgi->kilitBeklemeNs / NS_PER_MS, (double)bilgi->doluBeklemeNs / NS_PER_MS,
            (double)bilgi->bosBeklemeNs / NS_PER_MS, (double)blocked(bilgi) / NS_PER_MS,
            mean_ms(bilgi));
}

bool report_results(const Config *ayarlar, const Worker *isciler, Runtime *ortam,
                    double gecenSaniye, FILE *olcumDosyasi)
{
    Stats toplam = {0};
    fprintf(olcumDosyasi, "id,uretim,alim,aktarim,biten,yarim,kilit_adet,dolu_adet,bos_adet,"
                 "kilit_ms,dolu_ms,bos_ms,bloke_ms,ortalama_ms\n");
    bool dogruMu = true;
    for (size_t i = 0; i < ayarlar->threadSayisi; i++) {
        const Stats *bilgi = &isciler[i].sayaclar;
        csv_row(olcumDosyasi, isciler[i].kimlik, bilgi);
        if (bilgi->alinan < bilgi->aktarilan + bilgi->tamamlanan || pending(bilgi) > 1)
            dogruMu = false;
        toplam.uretilen += bilgi->uretilen;
        toplam.alinan += bilgi->alinan;
        toplam.aktarilan += bilgi->aktarilan;
        toplam.tamamlanan += bilgi->tamamlanan;
        toplam.kilitBeklemeSayisi += bilgi->kilitBeklemeSayisi;
        toplam.doluBeklemeSayisi += bilgi->doluBeklemeSayisi;
        toplam.bosBeklemeSayisi += bilgi->bosBeklemeSayisi;
        toplam.kilitBeklemeNs += bilgi->kilitBeklemeNs;
        toplam.doluBeklemeNs += bilgi->doluBeklemeNs;
        toplam.bosBeklemeNs += bilgi->bosBeklemeNs;
    }
    csv_row(olcumDosyasi, "TOPLAM", &toplam);
    /* bir de tamponun kendi tuttuğu sayılarla karşılaştırıyoruz */
    size_t kuyruktaKalan[CONFIG_BUFFER_COUNT] = {0};
    uint64_t toplamKalan = 0, eklenenSayisi = 0, alinanSayisi = 0;
    for (int i = 0; i < CONFIG_BUFFER_COUNT; i++) {
        if (!ayarlar->tamponBoyutu[i]) continue;
        BufferStats tamponBilgisi;
        if (!buffer_snapshot(&ortam->tamponlar[i], &tamponBilgisi))
            return false;
        if (!tamponBilgisi.tamponKapandiMi || tamponBilgisi.yerBekleyenSayisi ||
            tamponBilgisi.veriBekleyenSayisi || tamponBilgisi.elemanSayisi > tamponBilgisi.tamponBoyutu ||
            tamponBilgisi.eklenenSayisi != tamponBilgisi.alinanSayisi + tamponBilgisi.elemanSayisi)
            dogruMu = false;
        kuyruktaKalan[i] = tamponBilgisi.elemanSayisi;
        toplamKalan += tamponBilgisi.elemanSayisi;
        eklenenSayisi += tamponBilgisi.eklenenSayisi;
        alinanSayisi += tamponBilgisi.alinanSayisi;
    }
    bool dengeSaglandiMi = dogruMu && eklenenSayisi == toplam.uretilen + toplam.aktarilan &&
                    alinanSayisi == toplam.alinan &&
                        toplam.uretilen == toplam.tamamlanan + pending(&toplam) + toplamKalan;
    unsigned donguSayisi = dl_deadlock_count();
    /* aynı sayı birkaç kez alınabilir o yüzden biten işleri ayrı saydık */
    printf("Sure_s=%d Gecen_s=%.6f Baslayan=%zu Katilan=%zu\n",
           ayarlar->deneySuresi, gecenSaniye, ayarlar->threadSayisi, ayarlar->threadSayisi);
    printf("Uretim=%" PRIu64 " Alim=%" PRIu64 " Aktarim=%" PRIu64
           " Biten=%" PRIu64 " Yarim=%" PRIu64,
           toplam.uretilen, toplam.alinan, toplam.aktarilan, toplam.tamamlanan, pending(&toplam));
    for (int i = 0; i < CONFIG_BUFFER_COUNT; i++)
        if (i < 2 || ayarlar->tamponBoyutu[i])
            printf(" %c_kalan=%zu", 'A' + i, kuyruktaKalan[i]);
    putchar('\n');
    printf("Verim_alim_s=%.6f Nihai_is_s=%.6f Bekleme_adedi=%" PRIu64
           " Ort_bekleme_ms=%.6f Bloke_toplam_ms=%.6f\n",
           (double)toplam.alinan / ayarlar->deneySuresi, (double)toplam.tamamlanan / ayarlar->deneySuresi,
           waits(&toplam), mean_ms(&toplam), (double)blocked(&toplam) / NS_PER_MS);
    printf("Kilit_cekismesi=%" PRIu64 " Dolu_bekleme=%" PRIu64 " Bos_bekleme=%" PRIu64
           " Deadlock=%u Deadlock_dk=%.6f Denge=%s\n",
           toplam.kilitBeklemeSayisi, toplam.doluBeklemeSayisi, toplam.bosBeklemeSayisi, donguSayisi,
           donguSayisi * 60.0 / ayarlar->deneySuresi, dengeSaglandiMi ? "OK" : "HATA");
    /* deadlock:1 sadece ters kilit denemesini açıyor */
    if (dl_mutex_count() != (unsigned)ayarlar->kilitlenmeDeneyi) {
        fprintf(stderr, "Beklenen ve gözlenen mutex çevrimi sayıları farklı.\n");
        return false;
    }
    return dengeSaglandiMi;
}
