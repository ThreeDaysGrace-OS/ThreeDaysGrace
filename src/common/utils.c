#include "utils.h"
#include <stdio.h>
#include <errno.h>

#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
/* her thread kendi zamanlayıcısını kullanıyor */
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
static _Thread_local HANDLE zamanlayici;
#else
#include <sys/resource.h>
#include <unistd.h>
#endif

void check_thread(int hataKodu, const char *yapilanIslem)
{
    if (hataKodu) {
        fprintf(stderr, "%s: %s (%d)\n", yapilanIslem, strerror(hataKodu), hataKodu);
        exit(EXIT_FAILURE);  /* kilit hatası olursa burada çıkıyoruz */
    }
}

uint64_t now_ns(void)
{
    struct timespec zaman;
    if (clock_gettime(CLOCK_MONOTONIC, &zaman) != 0) {
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }
    return (uint64_t)zaman.tv_sec * NS_PER_S + (uint64_t)zaman.tv_nsec;
}

/* işlemcinin bizim program için harcadığı süreyi buluyoruz
   uykuda geçen süre buna dahil değil */
double process_cpu_seconds(void)
{
#ifdef _WIN32
    FILETIME acilis, kapanis, cekirdek, kullanici;
    if (!GetProcessTimes(GetCurrentProcess(), &acilis, &kapanis, &cekirdek, &kullanici))
        return -1.0;
    uint64_t sistemSuresi = ((uint64_t)cekirdek.dwHighDateTime << 32) | cekirdek.dwLowDateTime;
    uint64_t programSuresi = ((uint64_t)kullanici.dwHighDateTime << 32) | kullanici.dwLowDateTime;
    return (double)(sistemSuresi + programSuresi) / 1e7;
#else
    struct rusage kullanimBilgisi;
    if (getrusage(RUSAGE_SELF, &kullanimBilgisi) != 0)
        return -1.0;
    return (double)(kullanimBilgisi.ru_utime.tv_sec + kullanimBilgisi.ru_stime.tv_sec) +
           (double)(kullanimBilgisi.ru_utime.tv_usec + kullanimBilgisi.ru_stime.tv_usec) / 1e6;
#endif
}

/* sleep saniye aldığı için kalan kısmı nanosleep ile bekliyoruz */
void sleep_until(uint64_t sonZamanNs)
{
    for (;;) {
        uint64_t suAn = now_ns();
        if (suAn >= sonZamanNs)
            return;
        uint64_t kalanSureNs = sonZamanNs - suAn;
#ifdef _WIN32
        if (zamanlayici) {
            LARGE_INTEGER beklenecekSure;
            beklenecekSure.QuadPart = -(LONGLONG)((kalanSureNs + 99) / 100);
            if (SetWaitableTimer(zamanlayici, &beklenecekSure, 0, NULL, NULL, FALSE) &&
                WaitForSingleObject(zamanlayici, INFINITE) == WAIT_OBJECT_0)
                continue;
        }
#else
        if (kalanSureNs >= NS_PER_S) {
            sleep((unsigned)(kalanSureNs / NS_PER_S));
            continue;
        }
#endif
        struct timespec zaman = { (time_t)(kalanSureNs / NS_PER_S), (long)(kalanSureNs % NS_PER_S) };
        if (nanosleep(&zaman, NULL) != 0 && errno != EINTR) {
            perror("nanosleep");
            exit(EXIT_FAILURE);
        }
    }
}

/* kilitte ne zamana kadar bekleyeceğimizi sistem saatine göre hesaplıyoruz */
struct timespec realtime_after_ms(unsigned milisaniye)
{
    struct timespec zaman;
    if (clock_gettime(CLOCK_REALTIME, &zaman) != 0) {
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }
    zaman.tv_sec += milisaniye / 1000;
    zaman.tv_nsec += (long)(milisaniye % 1000) * 1000000L;
    if (zaman.tv_nsec >= 1000000000L) {
        zaman.tv_nsec -= 1000000000L;
        zaman.tv_sec++;
    }
    return zaman;
}

void timer_open(void)
{
#ifdef _WIN32
    zamanlayici = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                          TIMER_MODIFY_STATE | SYNCHRONIZE);
#endif
}

void timer_close(void)
{
#ifdef _WIN32
    if (zamanlayici)
        CloseHandle(zamanlayici);
    zamanlayici = NULL;
#endif
}
