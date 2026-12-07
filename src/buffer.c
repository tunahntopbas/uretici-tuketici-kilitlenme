/*
 * buffer.c
 * Sınırlı tampon işlemleri.
 *
 * Senkronizasyon klasik üretici-tüketici çözümüyle yapılıyor:
 *   bos_yer  semaforu : başlangıç = boyut, üretici eklemeden önce azaltır
 *   dolu_yer semaforu : başlangıç = 0,     tüketici almadan önce azaltır
 *   kilit (mutex)     : dizi ve sayaçlar üzerinde aynı anda tek iş parçacığı
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "sistem.h"
#include "deadlock.h"
#include "common/utils.h"

void tampon_olustur(Tampon *t, const char *ad, int boyut, int no)
{
    memset(t, 0, sizeof(*t));
    strncpy(t->ad, ad, sizeof(t->ad) - 1);
    t->no = no;
    t->boyut = boyut;
    t->dizi = malloc(sizeof(Oge) * boyut);
    if (t->dizi == NULL) {
        perror("malloc");
        exit(1);
    }
    /* pthread_mutex_init hata kodunu doğrudan döner; sem_init ise -1 döner ve
       hatayı errno'ya yazar. Kilit veya semafor oluşamazsa program devam edemez. */
    int hata = pthread_mutex_init(&t->kilit, NULL);
    if (hata != 0) {
        fprintf(stderr, "HATA: %s tamponunun kilidi olusturulamadi: %s\n", ad, strerror(hata));
        exit(1);
    }
    if (sem_init(&t->bos_yer, 0, boyut) != 0 || sem_init(&t->dolu_yer, 0, 0) != 0) {
        fprintf(stderr, "HATA: %s tamponunun semaforlari olusturulamadi: %s\n", ad, strerror(errno));
        exit(1);
    }
}

void tampon_yok_et(Tampon *t)
{
    free(t->dizi);
    pthread_mutex_destroy(&t->kilit);
    sem_destroy(&t->bos_yer);
    sem_destroy(&t->dolu_yer);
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
    /* Semaforlar doğru kullanıldıysa buraya hiç dolu tamponla gelinmemeli */
    if (tampon_dolu_mu(t)) {
        t->hata++;
        return t->adet;
    }
    t->dizi[t->son].deger = deger;
    t->dizi[t->son].eklenme_zamani = gecen_sure();
    t->son = (t->son + 1) % t->boyut;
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
    Oge o = t->dizi[t->bas];
    t->bas = (t->bas + 1) % t->boyut;
    t->adet--;
    t->toplam_cikarilan++;
    t->toplam_bekleme += gecen_sure() - o.eklenme_zamani;
    return o.deger;
}

int tampon_bekle(IsParcacigi *ip, Tampon *t, int ne_bekleniyor)
{
    sem_t *s = (ne_bekleniyor == BOS_YER_BEKLE) ? &t->bos_yer : &t->dolu_yer;

    /* Önce beklemeden almayı dene */
    if (sem_trywait(s) == 0)
        return 0;

    /* Tampon dolu (veya boş), beklememiz gerekiyor */
    log_yaz("%s, %s tamponu %s, bekliyor", ip->ad, t->ad,
            ne_bekleniyor == BOS_YER_BEKLE ? "DOLU" : "BOS");
    bekleme_basladi(ip->no, t->no, ne_bekleniyor);
    double bas = gecen_sure();
    int sonuc = -1;

    /* Süreli bekleme: program bittiğinde (calisiyor=0) sonsuza kadar takılmamak için */
    while (calisiyor) {
        struct timespec ts;
        zaman_ekle(&ts, 100);
        if (sem_timedwait(s, &ts) == 0) {
            sonuc = 0;
            break;
        }
        /* ETIMEDOUT veya EINTR: döngü başa döner, calisiyor tekrar kontrol edilir */
    }

    bekleme_bitti(ip->no);
    ip->bloke_sure += gecen_sure() - bas;
    ip->bloke_sayisi++;
    return sonuc;
}
