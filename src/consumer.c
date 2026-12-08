/*
 * consumer.c
 * Tüketici iş parçacıkları.
 *
 * İki çeşit tüketici var:
 *   A>C1     : sadece tüketir
 *   B>C3>A   : B'den alır, işler ve sonucu A'ya ekler (dönüştürücü)
 *
 * Dönüştürücü iki şekilde çalışabilir:
 *   Güvenli mod     : aynı anda sadece bir kilit tutar (önce girişi bırakır,
 *                     sonra çıkışı alır). "Tut ve bekle" koşulu olmadığı için
 *                     kilitlenme oluşamaz.
 *   Kilitlenme modu : giriş kilidini tutarken çıkış kilidini ister. A>C>B ve
 *                     B>C>A iş parçacıkları kilitleri ters sırada aldığı için
 *                     döngüsel bekleme oluşabilir (Deney 3).
 */
#include <stdlib.h>
#include "sistem.h"
#include "deadlock.h"
#include "common/utils.h"

/* Dönüştürücünün yaptığı "hesaplama": basit bir işlem yeterli */
static int isle(int deger)
{
    return (deger * 2) % 1000;
}

/* Sadece tüketen iş parçacığı için bir tur */
static void tuket(IsParcacigi *ip)
{
    Tampon *t = &tamponlar[ip->giris];

    /* Tamponda veri olana kadar bekle */
    if (tampon_bekle(ip, t, DOLU_YER_BEKLE) != 0)
        return;

    if (kilit_al(ip, t) != 0) {
        sem_post(&t->dolu_yer);
        return;
    }
    int deger = tampon_cikar(t);
    log_yaz("%s, %s tamponundan %d tuketti (%d/%d)", ip->ad, t->ad, deger, t->adet, t->boyut);
    kilit_birak(ip, t);

    /* Bir yer boşaldı, bekleyen üretici varsa uyansın */
    sem_post(&t->bos_yer);
    ip->tuketilen++;

    /* Hesaplama süresini simüle et */
    ms_bekle(ip->periyot_ms);
}

/* Güvenli mod: önce girişten al, kilidi bırak, işle, sonra çıkışa koy */
static void donustur_guvenli(IsParcacigi *ip)
{
    Tampon *giris = &tamponlar[ip->giris];
    Tampon *cikis = &tamponlar[ip->cikis];

    /* --- girişten al --- */
    if (tampon_bekle(ip, giris, DOLU_YER_BEKLE) != 0)
        return;
    if (kilit_al(ip, giris) != 0) {
        sem_post(&giris->dolu_yer);
        return;
    }
    int deger = tampon_cikar(giris);
    log_yaz("%s, %s tamponundan %d tuketti (%d/%d)", ip->ad, giris->ad, deger,
            giris->adet, giris->boyut);
    kilit_birak(ip, giris);
    sem_post(&giris->bos_yer);
    ip->tuketilen++;

    /* --- işle --- */
    ms_bekle(ip->periyot_ms);
    int yeni = isle(deger);

    /* --- çıkışa koy --- */
    if (tampon_bekle(ip, cikis, BOS_YER_BEKLE) != 0)
        return;     /* program bitti, elimizdeki öğe kayboluyor */
    if (kilit_al(ip, cikis) != 0) {
        sem_post(&cikis->bos_yer);
        return;
    }
    int adet = tampon_ekle(cikis, yeni);
    log_yaz("%s, %d uretti -> %s (%d/%d)", ip->ad, yeni, cikis->ad, adet, cikis->boyut);
    kilit_birak(ip, cikis);
    sem_post(&cikis->dolu_yer);
    ip->uretilen++;
}

/* Kilitlenme modunda kurban seçilince yapılan geri alma işlemi */
static void geri_al(IsParcacigi *ip, Tampon *giris, Tampon *cikis)
{
    /* Aldığımız semaforları geri ver, tampon içeriği hiç değişmedi */
    sem_post(&giris->dolu_yer);
    sem_post(&cikis->bos_yer);
    if (calisiyor) {
        ip->geri_alma++;
        log_yaz("%s, islemi geri aldi, tekrar deneyecek", ip->ad);
        /* Hemen tekrar denersek yine aynı kilitlenmeye girebiliriz, rastgele bekle */
        ms_bekle(1 + rand_r(&ip->tohum) % (ip->periyot_ms + 1));
    }
}

/* Kilitlenme modu: giriş kilidini tutarken çıkış kilidini ister */
static void donustur_kilitli(IsParcacigi *ip)
{
    Tampon *giris = &tamponlar[ip->giris];
    Tampon *cikis = &tamponlar[ip->cikis];

    /* Önce iki semaforu da al (veri var + çıkışta yer var). Bu aşamada kilit tutulmuyor */
    if (tampon_bekle(ip, giris, DOLU_YER_BEKLE) != 0)
        return;
    if (tampon_bekle(ip, cikis, BOS_YER_BEKLE) != 0) {
        sem_post(&giris->dolu_yer);
        return;
    }

    /* 1. kilit: giriş tamponu */
    if (kilit_al(ip, giris) != 0) {
        geri_al(ip, giris, cikis);
        return;
    }

    /* Giriş kilidi tutulurken işlem süresi kadar bekleniyor. Bu bilerek yapılan
       kötü bir tasarım: kilidin uzun tutulması kilitlenme ihtimalini artırıyor */
    ms_bekle(ip->periyot_ms);

    /* 2. kilit: çıkış tamponu. Ters yönde çalışan iş parçacığı bu kilidi
       tutup bizim kilidimizi bekliyorsa burada kilitlenme olur */
    if (kilit_al(ip, cikis) != 0) {
        /* Kurban seçildik: tuttuğumuz kilidi bırakıp geri çekiliyoruz */
        kilit_birak(ip, giris);
        geri_al(ip, giris, cikis);
        return;
    }

    int deger = tampon_cikar(giris);
    int yeni = isle(deger);
    int adet = tampon_ekle(cikis, yeni);
    log_yaz("%s, %s tamponundan %d tuketti, %d uretti -> %s (%d/%d)", ip->ad, giris->ad,
            deger, yeni, cikis->ad, adet, cikis->boyut);

    kilit_birak(ip, cikis);
    kilit_birak(ip, giris);
    sem_post(&giris->bos_yer);
    sem_post(&cikis->dolu_yer);
    ip->tuketilen++;
    ip->uretilen++;
}

void *tuketici_calis(void *arg)
{
    IsParcacigi *ip = (IsParcacigi *)arg;

    while (calisiyor) {
        if (ip->tur == TUKETICI)
            tuket(ip);
        else if (kilitlenme_modu)
            donustur_kilitli(ip);
        else
            donustur_guvenli(ip);
    }
    return NULL;
}
