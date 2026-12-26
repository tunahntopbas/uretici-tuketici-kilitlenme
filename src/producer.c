/*
 * producer.c
 * Üretici iş parçacığı (P1>A): periyodu kadar bekler, sayı üretip tampona ekler.
 */
#include <stdlib.h>
#include "sistem.h"
#include "deadlock.h"
#include "common/utils.h"

void *uretici_calis(void *arg)
{
    IsParcacigi *ip = arg;
    Tampon *t = &tamponlar[ip->cikis];

    while (calisiyor) {
        ms_bekle(ip->periyot_ms);
        int deger = rand_r(&ip->tohum) % 1000;

        /* Önce semafor, sonra kilit. Kilit tutarken boş yer beklenseydi tüketici
           kilidi alamaz, yer hiç açılmazdı */
        if (tampon_bekle(ip, t, BOS_YER_BEKLE) != 0)
            break;
        if (kilit_al(ip, t) != 0) {
            sem_post(&t->bos_yer);   /* ekleme yapılmadı, ayrılan yeri geri ver */
            continue;
        }

        int adet = tampon_ekle(t, deger);
        ip->uretilen++;
        log_yaz("%s uretti: %d -> %s (%d/%d)", ip->ad, deger, t->ad, adet, t->boyut);

        kilit_birak(ip, t);
        sem_post(&t->dolu_yer);      /* bekleyen bir tüketici varsa uyandır */
    }
    return NULL;
}
