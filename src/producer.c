/*
 * producer.c
 * Üretici iş parçacığı: belirli aralıklarla tamsayı üretip tampona ekler.
 */
#include <stdlib.h>
#include "sistem.h"
#include "deadlock.h"
#include "common/utils.h"

void *uretici_calis(void *arg)
{
    IsParcacigi *ip = (IsParcacigi *)arg;
    Tampon *t = &tamponlar[ip->cikis];

    while (calisiyor) {
        /* Üretim aralığı kadar bekle */
        ms_bekle(ip->periyot_ms);

        int deger = rand_r(&ip->tohum) % 1000;

        /* 1) Tamponda boş yer olana kadar bekle (tampon doluysa burada bloke olur) */
        if (tampon_bekle(ip, t, BOS_YER_BEKLE) != 0)
            break;  /* süre doldu */

        /* 2) Kritik bölge: tampona ekleme */
        if (kilit_al(ip, t) != 0) {
            /* Üretici aynı anda tek kilit tuttuğu için ancak program bitince buraya gelir */
            sem_post(&t->bos_yer);
            break;
        }
        int adet = tampon_ekle(t, deger);
        log_yaz("%s, %d uretti -> %s (%d/%d)", ip->ad, deger, t->ad, adet, t->boyut);
        kilit_birak(ip, t);

        /* 3) Tüketicilere "veri var" sinyali */
        sem_post(&t->dolu_yer);
        ip->uretilen++;
    }

    return NULL;
}
