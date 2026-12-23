#ifndef UTILS_H
#define UTILS_H

#include <stdint.h>
#include <time.h>

#define NS_PER_MS UINT64_C(1000000)
#define NS_PER_S  UINT64_C(1000000000)

void check_thread(int hataKodu, const char *yapilanIslem);
uint64_t now_ns(void);
double process_cpu_seconds(void);
struct timespec realtime_after_ms(unsigned milisaniye);
void timer_open(void);
void sleep_until(uint64_t sonZamanNs);
void timer_close(void);

#endif
