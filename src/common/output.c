#include "output.h"
#include <errno.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

/* aynı dosyayı iki farklı yolla yazmış olabiliriz
   sadece isimlerine baksak bunu anlayamayız */
static bool different(FILE *ilkDosya, FILE *ikinciDosya)
{
#ifdef _WIN32
    BY_HANDLE_FILE_INFORMATION ilkBilgi, ikinciBilgi;
    HANDLE ilkDosyaKolu = (HANDLE)_get_osfhandle(_fileno(ilkDosya));
    HANDLE ikinciDosyaKolu = (HANDLE)_get_osfhandle(_fileno(ikinciDosya));
    if (!GetFileInformationByHandle(ilkDosyaKolu, &ilkBilgi) ||
        !GetFileInformationByHandle(ikinciDosyaKolu, &ikinciBilgi))
        return false;
    return ilkBilgi.dwVolumeSerialNumber != ikinciBilgi.dwVolumeSerialNumber ||
           ilkBilgi.nFileIndexHigh != ikinciBilgi.nFileIndexHigh ||
               ilkBilgi.nFileIndexLow != ikinciBilgi.nFileIndexLow;
#else
    struct stat ilkBilgi, ikinciBilgi;
    if (fstat(fileno(ilkDosya), &ilkBilgi) || fstat(fileno(ikinciDosya), &ikinciBilgi))
        return false;
    return S_ISREG(ilkBilgi.st_mode) && S_ISREG(ikinciBilgi.st_mode) &&
           (ilkBilgi.st_dev != ikinciBilgi.st_dev || ilkBilgi.st_ino != ikinciBilgi.st_ino);
#endif
}

static bool truncate_output(FILE *dosya)
{
#ifdef _WIN32
    int donusDegeri = _chsize_s(_fileno(dosya), 0);
    if (donusDegeri) errno = donusDegeri;
#else
    int donusDegeri = ftruncate(fileno(dosya), 0);
#endif
    return !donusDegeri && fseek(dosya, 0, SEEK_SET) == 0;
}

bool open_outputs(const char *ayarDosyaAdi, const char *olayDosyaAdi, const char *olcumDosyaAdi,
                  FILE **olayDosyasi, FILE **olcumDosyasi)
{
    FILE *ayarDosyasi = fopen(ayarDosyaAdi, "rb");
    if (!ayarDosyasi) {
        perror(ayarDosyaAdi);
        return false;
    }
    /* baştan yazma modunda açarsak kontrol etmeden içini silmiş oluruz */
    *olayDosyasi = fopen(olayDosyaAdi, "ab");
    *olcumDosyasi = *olayDosyasi ? fopen(olcumDosyaAdi, "ab") : NULL;
    bool basariliMi = false;
    if (!*olayDosyasi || !*olcumDosyasi)
        perror(*olayDosyasi ? olcumDosyaAdi : olayDosyaAdi);
    else if (!different(ayarDosyasi, *olayDosyasi) || !different(ayarDosyasi, *olcumDosyasi) ||
        !different(*olayDosyasi, *olcumDosyasi))
        fprintf(stderr, "Girdi ve iki çıktı farklı normal dosyalar olmalı.\n");
    else if (!truncate_output(*olayDosyasi) || !truncate_output(*olcumDosyasi))
        perror("Çıktı hazırlanamadı");
    else
        basariliMi = true;
    fclose(ayarDosyasi);
    if (!basariliMi) {
        if (*olayDosyasi) fclose(*olayDosyasi);
        if (*olcumDosyasi) fclose(*olcumDosyasi);
    }
    return basariliMi;
}
