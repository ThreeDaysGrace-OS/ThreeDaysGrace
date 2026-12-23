#include "consumer.h"
#include <errno.h>

void consumer_run(Worker *isci)
{
    const ThreadConfig *isBilgisi = isci->isBilgisi;
    Buffer *kaynakTampon = &isci->ortam->tamponlar[isBilgisi->girisTamponu - 'A'];
    int64_t alinanSayi;
    while (running(isci->ortam)) {
        /* sayıyı alınca ilk tamponun kilidi bırakılıyor
           işlem sürerken başkası da buradan veri alabilsin */
        if (!buffer_pop(kaynakTampon, &alinanSayi)) {
            if (errno != ECANCELED) check_thread(errno, "tüketim");
            break;
        }
        isci->sayaclar.alinan++;
        if (!delay_job(isci))
            break;
        if (isBilgisi->cikisTamponu) {
            Buffer *hedefTampon = &isci->ortam->tamponlar[isBilgisi->cikisTamponu - 'A'];
            if (!buffer_push(hedefTampon, alinanSayi)) {
                if (errno != ECANCELED) check_thread(errno, "aktarım");
                break;
            }
            isci->sayaclar.aktarilan++;
        } else {
            isci->sayaclar.tamamlanan++;
            finish_event(isci, alinanSayi);
        }
    }
    /* süre tam bu sırada biterse eldeki sayı yarım iş olarak kalıyor */
}
