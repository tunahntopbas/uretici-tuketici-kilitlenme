/*
 * config.h
 * Yapılandırma dosyasından okunan ayarların tutulduğu yapılar.
 */
#ifndef CONFIG_H
#define CONFIG_H

#define MAX_TAMPON   8     /* en fazla kaç tampon olabilir   */
#define MAX_IS       64    /* en fazla kaç iş parçacığı olabilir */
#define AD_UZUNLUK   16

/* İş parçacığı türleri */
typedef enum {
    TANIMSIZ = -1,
    URETICI = 0,      /* P1>A     : sadece üretir                  */
    TUKETICI,         /* A>C1     : sadece tüketir                 */
    DONUSTURUCU       /* B>C3>A   : B'den tüketir, A'ya üretir     */
} IsTuru;

typedef struct {
    char ad[AD_UZUNLUK];
    int boyut;
} TamponAyari;

typedef struct {
    char ad[AD_UZUNLUK];
    IsTuru tur;
    int giris;          /* tükettiği tamponun indeksi (-1: yok) */
    int cikis;          /* ürettiği tamponun indeksi  (-1: yok) */
    int periyot_ms;     /* üretim aralığı / tüketim süresi       */
} IsAyari;

typedef struct {
    TamponAyari tamponlar[MAX_TAMPON];
    int tampon_sayisi;
    IsAyari isler[MAX_IS];
    int is_sayisi;
    int sure_sn;            /* t:20  -> çalışma süresi           */
    int kilitlenme_modu;    /* kilitlenme:1 -> kilitler ters sırada alınır */
} Ayarlar;

/* Dosyayı okur, başarılıysa 0 döner. Hata varsa mesaj basıp -1 döner. */
int ayar_oku(const char *dosya_adi, Ayarlar *a);

/* Okunan ayarları ekrana yazar (parser'ın doğru çalıştığını göstermek için) */
void ayar_yazdir(const Ayarlar *a);

#endif
