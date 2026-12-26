/*
 * buffer.c
 * Sınırlı dairesel tampon ve tampon semaforları üzerinde bekleme.
 */
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include "sistem.h"
#include "deadlock.h"
#include "common/utils.h"

#define BEKLEME_ADIMI_MS 100   /* beklerken calisiyor bayrağına bakma aralığı */

void tampon_olustur(Tampon *t, const char *ad, int boyut, int no)
{
    snprintf(t->ad, sizeof(t->ad), "%s", ad);
    t->no = no;

    t->dizi = malloc(boyut * sizeof(Oge));
    if (t->dizi == NULL) {
        perror("malloc");
        exit(1);
    }
    t->boyut = boyut;
    t->bas = 0;
    t->son = 0;
    t->adet = 0;

    t->toplam_eklenen = 0;
    t->toplam_cikarilan = 0;
    t->toplam_bekleme = 0;
    t->hata = 0;

    pthread_mutex_init(&t->kilit, NULL);
    /* Başlangıçta tampon boş: bütün yerler boş, hiç dolu yer yok */
    sem_init(&t->bos_yer, 0, boyut);
    sem_init(&t->dolu_yer, 0, 0);
}

void tampon_yok_et(Tampon *t)
{
    pthread_mutex_destroy(&t->kilit);
    sem_destroy(&t->bos_yer);
    sem_destroy(&t->dolu_yer);
    free(t->dizi);
    t->dizi = NULL;
}

int tampon_dolu_mu(const Tampon *t)
{
    return t->adet == t->boyut;
}

int tampon_bos_mu(const Tampon *t)
{
    return t->adet == 0;
}

int tampon_ekle(Tampon *t, int deger)
{
    /* Semaforlar doğru çalışıyorsa buraya hiç girilmez */
    if (tampon_dolu_mu(t)) {
        t->hata++;
        return t->adet;
    }

    t->dizi[t->son].deger = deger;
    t->dizi[t->son].eklenme_zamani = gecen_sure();
    t->son = (t->son + 1) % t->boyut;   /* dizinin sonuna gelince başa dön */
    t->adet++;
    t->toplam_eklenen++;
    return t->adet;
}

int tampon_cikar(Tampon *t)
{
    if (tampon_bos_mu(t)) {
        t->hata++;
        return -1;
    }

    Oge oge = t->dizi[t->bas];
    t->bas = (t->bas + 1) % t->boyut;
    t->adet--;
    t->toplam_cikarilan++;
    t->toplam_bekleme += gecen_sure() - oge.eklenme_zamani;
    return oge.deger;
}

int tampon_bekle(IsParcacigi *ip, Tampon *t, int ne_bekleniyor)
{
    sem_t *sem = (ne_bekleniyor == BOS_YER_BEKLE) ? &t->bos_yer : &t->dolu_yer;

    /* Yer/veri hazırsa hiç beklemeden devam et */
    if (sem_trywait(sem) == 0)
        return 0;

    int sonuc = -1;
    double baslangic = gecen_sure();
    bekleme_basladi(ip->no, t->no, ne_bekleniyor);

    /* sem_wait kullanılsaydı program biterken burada sonsuza kadar kalınabilirdi.
       Bu yüzden kısa sürelerle beklenip her seferinde calisiyor kontrol edilir */
    while (calisiyor) {
        struct timespec bitis;
        zaman_ekle(&bitis, BEKLEME_ADIMI_MS);
        if (sem_timedwait(sem, &bitis) == 0) {
            sonuc = 0;
            break;
        }
        /* ETIMEDOUT: süre doldu, EINTR: sinyal geldi (Ctrl+C); ikisinde de tekrar dene */
        if (errno != ETIMEDOUT && errno != EINTR) {
            perror("sem_timedwait");
            break;
        }
    }

    bekleme_bitti(ip->no);
    ip->bloke_sure += gecen_sure() - baslangic;
    ip->bloke_sayisi++;
    return sonuc;
}
