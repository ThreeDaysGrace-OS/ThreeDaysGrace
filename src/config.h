#ifndef EMRE_CONFIG_H
#define EMRE_CONFIG_H

#include <stdbool.h>
#include <stddef.h>

#define CONFIG_BUFFER_COUNT 26  /* her büyük harf bir tampon */
#define CONFIG_MAX_THREADS 256
#define CONFIG_MAX_LINE 511  /* bayt sayısına BOM ve satır sonu dahil değil */

typedef struct {
    char threadTuru;  /* üretici için P, tüketici için C */
    int kimlik;  /* numaraları aynı olsa da P1 ve C1 ayrı işçiler */
    char girisTamponu;  /* üreticide 0 */
    char cikisTamponu;  /* başka tampona aktarmıyorsa 0 */
    int beklemeSuresiMs;  /* üretim aralığı veya işleme süresi */
} ThreadConfig;

typedef struct {
    int deneySuresi;  /* deney süresi saniye cinsinden */
    size_t tamponBoyutu[CONFIG_BUFFER_COUNT];  /* tanımsız tamponun kapasitesi 0 */
    ThreadConfig *threadListesi;
    size_t threadSayisi;
    bool kilitlenmeDeneyi;  /* kilitlenme deneyi açık mı */
    bool ornekSuresiEklendiMi;  /* örnekteki eksik C3 süresini biz mi ekledik */
} Config;

/* ilk okumadan önce ayarları sıfırlıyoruz
   okuma başarısız olursa eski ayarlar kalıyor */
bool config_load(const char *dosyaYolu, Config *ayarlar, char *hataMesaji, size_t mesajBoyutu);
/* metnin sonundaki NUL karakterini uzunluğa katmıyoruz */
bool config_parse(const char *yazi, size_t uzunluk, Config *ayarlar, char *hataMesaji, size_t mesajBoyutu);
size_t config_capacity(const Config *ayarlar, char tamponAdi);
const ThreadConfig *config_find(const Config *ayarlar, char threadTuru, int kimlik);
void config_destroy(Config *ayarlar);

#endif
