/*
 * sistem.h
 * Tüm modüllerin ortak kullandığı iş parçacığı yapısı ve global değişkenler.
 */
#ifndef SISTEM_H
#define SISTEM_H

#include <pthread.h>
#include <stdatomic.h>
#include "config.h"
#include "buffer.h"

/* tampon_bekle() için: neyi bekliyoruz? */
#define BOS_YER_BEKLE   1   /* üretici: tamponda boş yer olsun  */
#define DOLU_YER_BEKLE  2   /* tüketici: tamponda veri olsun    */

typedef struct {
    int no;                 /* isler[] dizisindeki indeks */
    char ad[AD_UZUNLUK];    /* P1, C3 ... */
    IsTuru tur;
    int giris;              /* tükettiği tampon (-1: yok) */
    int cikis;              /* ürettiği tampon  (-1: yok) */
    int periyot_ms;
    pthread_t tid;
    unsigned int tohum;     /* rand_r için, her iş parçacığının kendi tohumu */

    /* istatistikler (sadece kendi iş parçacığı yazar) */
    long uretilen;
    long tuketilen;
    double bloke_sure;      /* semafor ve kilit beklerken geçen toplam süre (sn) */
    long bloke_sayisi;      /* kaç kez beklemek zorunda kaldı */
    long geri_alma;         /* kilitlenmede kurban seçilip geri adım attığı sayı */
} IsParcacigi;

extern Tampon tamponlar[MAX_TAMPON];
extern int tampon_sayisi;
extern IsParcacigi isler[MAX_IS];
extern int is_sayisi;

/* 0 olunca tüm iş parçacıkları durur. Ana iş parçacığı yazıp diğerleri okuduğu
   için atomik tanımlandı (yoksa ThreadSanitizer veri yarışı bildiriyor) */
extern atomic_int calisiyor;
extern int kilitlenme_modu;

/* producer.c */
void *uretici_calis(void *arg);

/* consumer.c */
void *tuketici_calis(void *arg);

/* buffer.c: tamponda yer/veri olana kadar semafor üzerinde bekler.
   0: devam, -1: program bitiyor */
int tampon_bekle(IsParcacigi *ip, Tampon *t, int ne_bekleniyor);

#endif
