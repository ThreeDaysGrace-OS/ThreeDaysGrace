#ifndef OUTPUT_H
#define OUTPUT_H

#include <stdbool.h>
#include <stdio.h>

/* ayar dosyası ile çıktı dosyaları birbirine karışmasın */
bool open_outputs(const char *ayarDosyaAdi, const char *olayDosyaAdi, const char *olcumDosyaAdi,
                  FILE **olayDosyasi, FILE **olcumDosyasi);
#endif
