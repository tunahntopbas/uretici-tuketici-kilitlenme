/*
 * consumer.c
 * Tüketici (A>C1) ve dönüştürücü (B>C3>A) iş parçacıkları.
 * Dönüştürücü bir tampondan aldığı değeri işleyip diğer tampona ekler.
 */
#include <stdlib.h>
#include "sistem.h"
#include "deadlock.h"
#include "common/utils.h"

/* Dönüştürücünün yaptığı işlem. Mod alındığı için değer, tamponlar arasında
   sürekli dolaşsa bile büyüyüp taşmaz */
static int deger_isle(int deger)
{
    return (deger * 2 + 1) % 1000;
}

/* Tampondan çıkarır, sayacı günceller ve loglar. t'nin kilidi tutulurken çağrılır */
static int cikar_logla(IsParcacigi *ip, Tampon *t)
{
    int deger = tampon_cikar(t);
    ip->tuketilen++;
    log_yaz("%s tuketti: %d <- %s (%d/%d)", ip->ad, deger, t->ad, t->adet, t->boyut);
    return deger;
}

/* Tampona ekler, sayacı günceller ve loglar. t'nin kilidi tutulurken çağrılır */
static void ekle_logla(IsParcacigi *ip, Tampon *t, int deger)
{
    int adet = tampon_ekle(t, deger);
    ip->uretilen++;
    log_yaz("%s uretti: %d -> %s (%d/%d)", ip->ad, deger, t->ad, adet, t->boyut);
}

/* Tampondan bir değer alır. 0: alındı, -1: program bitiyor */
static int tampondan_al(IsParcacigi *ip, Tampon *t, int *deger)
{
    while (calisiyor) {
        if (tampon_bekle(ip, t, DOLU_YER_BEKLE) != 0)
            return -1;
        if (kilit_al(ip, t) != 0) {
            sem_post(&t->dolu_yer);   /* veri alınmadı, hakkı geri ver */
            continue;
        }
        *deger = cikar_logla(ip, t);
        kilit_birak(ip, t);
        sem_post(&t->bos_yer);        /* bir yer açıldı */
        return 0;
    }
    return -1;
}

/* Tampona bir değer koyar. 0: kondu, -1: program bitiyor */
static int tampona_koy(IsParcacigi *ip, Tampon *t, int deger)
{
    while (calisiyor) {
        if (tampon_bekle(ip, t, BOS_YER_BEKLE) != 0)
            return -1;
        if (kilit_al(ip, t) != 0) {
            sem_post(&t->bos_yer);
            continue;
        }
        ekle_logla(ip, t, deger);
        kilit_birak(ip, t);
        sem_post(&t->dolu_yer);
        return 0;
    }
    return -1;
}

/* Güvenli mod: giriş kilidi bırakıldıktan sonra çıkış kilidi istenir.
   Aynı anda tek kilit tutulduğu için kilitler arasında döngü oluşamaz */
static void guvenli_donustur(IsParcacigi *ip, Tampon *giris, Tampon *cikis)
{
    int deger;

    if (tampondan_al(ip, giris, &deger) != 0)
        return;
    ms_bekle(ip->periyot_ms);         /* işleme süresi, hiç kilit tutulmuyor */
    tampona_koy(ip, cikis, deger_isle(deger));
}

/* Kilitlenme modu: giriş kilidi tutulurken çıkış kilidi istenir (tut ve bekle).
   A>C1>B ile B>C2>A kilitleri zıt sırada aldığı için kilitlenme oluşabilir */
static void kilitlenmeli_donustur(IsParcacigi *ip, Tampon *giris, Tampon *cikis)
{
    /* Semaforların ikisi de kilitlerden önce alınır */
    if (tampon_bekle(ip, giris, DOLU_YER_BEKLE) != 0)
        return;
    if (tampon_bekle(ip, cikis, BOS_YER_BEKLE) != 0) {
        sem_post(&giris->dolu_yer);
        return;
    }

    int iki_kilit_alindi = 0;
    if (kilit_al(ip, giris) == 0) {
        ms_bekle(ip->periyot_ms);     /* giriş kilidi tutulurken işlem yapılıyor */
        if (kilit_al(ip, cikis) == 0)
            iki_kilit_alindi = 1;
        else
            kilit_birak(ip, giris);   /* kurban seçildi: döngüyü kırmak için bırak */
    }

    if (!iki_kilit_alindi) {
        /* Tampona dokunulmadı, semaforları eski haline getir */
        sem_post(&giris->dolu_yer);
        sem_post(&cikis->bos_yer);
        if (calisiyor) {
            ip->geri_alma++;
            log_yaz("%s geri adim atti, tekrar deneyecek (%s -> %s)",
                    ip->ad, giris->ad, cikis->ad);
            /* Rastgele süre: aynı iş parçacıkları hemen yeniden kilitlenmesin */
            ms_bekle(1 + rand_r(&ip->tohum) % 20);
        }
        return;                       /* tuketici_calis döngüsü yeniden dener */
    }

    int deger = cikar_logla(ip, giris);
    ekle_logla(ip, cikis, deger_isle(deger));

    kilit_birak(ip, cikis);
    kilit_birak(ip, giris);
    sem_post(&giris->bos_yer);
    sem_post(&cikis->dolu_yer);
}

void *tuketici_calis(void *arg)
{
    IsParcacigi *ip = arg;
    Tampon *giris = &tamponlar[ip->giris];

    while (calisiyor) {
        if (ip->tur == TUKETICI) {
            int deger;
            if (tampondan_al(ip, giris, &deger) == 0)
                ms_bekle(ip->periyot_ms);   /* tüketilen veriyi işleme süresi */
        } else if (kilitlenme_modu) {
            kilitlenmeli_donustur(ip, giris, &tamponlar[ip->cikis]);
        } else {
            guvenli_donustur(ip, giris, &tamponlar[ip->cikis]);
        }
    }
    return NULL;
}
