#include "producer.h"
#include <errno.h>

void producer_run(Worker *isci)
{
    Buffer *hedefTampon = &isci->ortam->tamponlar[isci->isBilgisi->cikisTamponu - 'A'];
    /* ilk sayıyı da süre dolunca üretiyoruz
       iki üreticiye aynı sayı gitmesin diye ortak sayaç kullandık */
    while (delay_job(isci)) {
        int64_t uretilenSayi = (int64_t)atomic_fetch_add(&isci->ortam->siradakiSayi, 1);
        if (!buffer_push(hedefTampon, uretilenSayi)) {
            if (errno != ECANCELED) check_thread(errno, "üretim");
            break;
        }
        isci->sayaclar.uretilen++;
    }
}
