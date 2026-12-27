#ifndef DEADLOCK_H
#define DEADLOCK_H

#include <stdbool.h>
#include <stdio.h>

#define DL_MAX_THREADS 256
#define DL_MAX_RESOURCES 26

/* deneye başlamadan önce işçilere sırayla numara veriyoruz
   tamponları da harf sırasına göre 0'dan 25'e kadar numaralıyoruz */
void dl_init(void);
int dl_register_thread(const char *threadAdi, char giris, char cikis);

/* tampon kilidi kimdeyse tabloya onu yazıyoruz */
void dl_acquired(int threadNo, int tamponNo);
void dl_released(int threadNo, int tamponNo);

/* kilidi başkası tutuyorsa döngü var mı diye bakıyoruz
   yeni döngü varsa olay numarası, yoksa sıfır dönüyor */
unsigned dl_wait_mutex(int threadNo, int tamponNo, FILE *raporDosyasi);

/* işçi veri ya da yer beklerken kilidi bırakıyor
   ikinci kilitte süre dolarsa sadece o isteği siliyoruz */
void dl_buffer_state(int tamponNo, size_t adet, size_t kapasite);
unsigned dl_wait_buffer(int threadNo, int tamponNo, bool doluMu, FILE *raporDosyasi);
void dl_timeout(int threadNo);
unsigned dl_deadlock_count(void);
unsigned dl_mutex_count(void);
void dl_report(FILE *raporDosyasi);

#endif
