/*
 * buffer.h
 * Sınırlı (bounded) dairesel tampon.
 */
#ifndef BUFFER_H
#define BUFFER_H

#include <pthread.h>
#include <semaphore.h>

/* Tampondaki her eleman: değer + tampona girdiği an (bekleme süresi ölçümü için) */
typedef struct {
    int deger;
    double eklenme_zamani;
} Oge;

typedef struct {
    char ad[16];
    int no;                 /* tampon indeksi, aynı zamanda kaynak numarası */

    Oge *dizi;              /* dairesel dizi */
    int boyut;
    int bas;                /* bir sonraki çıkarılacak eleman */
    int son;                /* bir sonraki eklenecek yer      */
    int adet;               /* şu anki eleman sayısı          */

    pthread_mutex_t kilit;  /* kritik bölgeyi korur (karşılıklı dışlama) */
    sem_t bos_yer;          /* boş yer sayısı  -> üretici bekler   */
    sem_t dolu_yer;         /* dolu yer sayısı -> tüketici bekler  */

    /* istatistikler (kilit tutulurken güncellenir) */
    long toplam_eklenen;
    long toplam_cikarilan;
    double toplam_bekleme;  /* öğelerin tamponda bekledikleri toplam süre */
    int hata;               /* dolu tampona ekleme / boş tampondan çıkarma sayısı */
} Tampon;

void tampon_olustur(Tampon *t, const char *ad, int boyut, int no);
void tampon_yok_et(Tampon *t);

/* Aşağıdaki fonksiyonlar t->kilit tutulurken çağrılmalıdır */
int tampon_dolu_mu(const Tampon *t);
int tampon_bos_mu(const Tampon *t);
int tampon_ekle(Tampon *t, int deger);   /* ekleme sonrası eleman sayısını döner */
int tampon_cikar(Tampon *t);             /* çıkarılan değeri döner */

#endif
