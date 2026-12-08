/*
 * config.c
 * Yapılandırma dosyası ayrıştırıcısı (parser).
 *
 * Desteklenen satırlar:
 *   A[22]        -> A tamponu, boyutu 22
 *   t:20         -> program 20 saniye çalışır
 *   P1>A         -> P1 üreticisi A tamponuna üretir
 *   A>C1         -> C1 tüketicisi A tamponundan tüketir
 *   B>C3>A       -> C3, B'den tüketir ve A'ya üretir
 *   P1:2         -> P1 her 2 ms'de bir çalışır
 *   kilitlenme:1 -> (ek) kilitler ters sırada alınır, deney 3 için
 *   // ...       -> yorum satırı
 *
 * İş parçacığı adları P veya C harfi + rakam ile başlar (P1, C12 ...).
 * Bunun dışındaki adlar tampon adı kabul edilir (A, B ...).
 */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "config.h"
#include "common/utils.h"

/* Satırdaki tüm boşlukları siler: "P1 > A" -> "P1>A" */
static void bosluklari_sil(char *s)
{
    char *yaz = s;
    for (char *oku = s; *oku; oku++) {
        if (!isspace((unsigned char)*oku))
            *yaz++ = *oku;
    }
    *yaz = '\0';
}

static int is_adi_mi(const char *s)
{
    return (s[0] == 'P' || s[0] == 'C') && isdigit((unsigned char)s[1]);
}

/* Tamponu adına göre bulur, yoksa boyutu 0 olarak ekler. Dizi doluysa -1 */
static int tampon_bul_ekle(Ayarlar *a, const char *ad)
{
    for (int i = 0; i < a->tampon_sayisi; i++)
        if (strcmp(a->tamponlar[i].ad, ad) == 0)
            return i;

    if (a->tampon_sayisi >= MAX_TAMPON)
        return -1;

    int i = a->tampon_sayisi++;
    strncpy(a->tamponlar[i].ad, ad, AD_UZUNLUK - 1);
    a->tamponlar[i].boyut = 0;
    return i;
}

/* İş parçacığını adına göre bulur, yoksa ekler */
static int is_bul_ekle(Ayarlar *a, const char *ad)
{
    for (int i = 0; i < a->is_sayisi; i++)
        if (strcmp(a->isler[i].ad, ad) == 0)
            return i;

    if (a->is_sayisi >= MAX_IS)
        return -1;

    int i = a->is_sayisi++;
    strncpy(a->isler[i].ad, ad, AD_UZUNLUK - 1);
    a->isler[i].tur = TANIMSIZ;
    a->isler[i].giris = -1;
    a->isler[i].cikis = -1;
    a->isler[i].periyot_ms = 0;
    return i;
}

/* "P1>A", "A>C1", "B>C3>A" gibi bağlantı satırlarını işler */
static int baglanti_isle(Ayarlar *a, char *satir)
{
    char p1[AD_UZUNLUK] = "", p2[AD_UZUNLUK] = "", p3[AD_UZUNLUK] = "";
    int n = sscanf(satir, "%15[^>]>%15[^>]>%15s", p1, p2, p3);
    int is_no;

    if (n == 2 && p1[0] == 'P' && is_adi_mi(p1) && !is_adi_mi(p2)) {
        /* Üretici: P1>A */
        is_no = is_bul_ekle(a, p1);
        if (is_no < 0 || a->isler[is_no].tur != TANIMSIZ) return -1;   /* ikinci kez tanımlanamaz */
        a->isler[is_no].tur = URETICI;
        a->isler[is_no].cikis = tampon_bul_ekle(a, p2);
    } else if (n == 2 && !is_adi_mi(p1) && p2[0] == 'C' && is_adi_mi(p2)) {
        /* Tüketici: A>C1 */
        is_no = is_bul_ekle(a, p2);
        if (is_no < 0 || a->isler[is_no].tur != TANIMSIZ) return -1;
        a->isler[is_no].tur = TUKETICI;
        a->isler[is_no].giris = tampon_bul_ekle(a, p1);
    } else if (n == 3 && !is_adi_mi(p1) && p2[0] == 'C' && is_adi_mi(p2) &&
               !is_adi_mi(p3) && strcmp(p1, p3) != 0) {
        /* Hem tüketen hem üreten: B>C3>A (A>C3>A gibi aynı tampon kabul edilmez,
           kilitlenme modunda iş parçacığı kendi tuttuğu kilidi beklerdi) */
        is_no = is_bul_ekle(a, p2);
        if (is_no < 0 || a->isler[is_no].tur != TANIMSIZ) return -1;
        a->isler[is_no].tur = DONUSTURUCU;
        a->isler[is_no].giris = tampon_bul_ekle(a, p1);
        a->isler[is_no].cikis = tampon_bul_ekle(a, p3);
    } else {
        return -1;
    }
    return 0;
}

/* "t:20", "P1:2", "kilitlenme:1" gibi satırları işler */
static int deger_isle(Ayarlar *a, char *satir)
{
    char anahtar[AD_UZUNLUK];
    int deger;

    if (sscanf(satir, "%15[^:]:%d", anahtar, &deger) != 2)
        return -1;

    if (strcmp(anahtar, "t") == 0) {
        a->sure_sn = deger;
    } else if (strcmp(anahtar, "kilitlenme") == 0) {
        a->kilitlenme_modu = deger;
    } else if (is_adi_mi(anahtar)) {
        int is_no = is_bul_ekle(a, anahtar);
        if (is_no < 0) return -1;
        a->isler[is_no].periyot_ms = deger;
    } else {
        return -1;
    }
    return 0;
}

/* Okuma bittikten sonra eksik/yanlış ayar var mı diye bakar */
static int ayarlari_kontrol_et(const Ayarlar *a)
{
    int hata = 0;

    if (a->sure_sn <= 0) {
        printf("HATA: calisma suresi (t:...) verilmemis\n");
        hata = 1;
    }
    for (int i = 0; i < a->tampon_sayisi; i++) {
        if (a->tamponlar[i].boyut <= 0) {
            printf("HATA: %s tamponunun boyutu tanimlanmamis (ornek: %s[10])\n",
                   a->tamponlar[i].ad, a->tamponlar[i].ad);
            hata = 1;
        }
    }
    for (int i = 0; i < a->is_sayisi; i++) {
        const IsAyari *is = &a->isler[i];
        if (is->tur == TANIMSIZ) {
            printf("HATA: %s icin baglanti tanimlanmamis (ornek: %s>A)\n", is->ad, is->ad);
            hata = 1;
        }
        if (is->periyot_ms <= 0) {
            printf("HATA: %s icin sure tanimlanmamis (ornek: %s:10)\n", is->ad, is->ad);
            hata = 1;
        }
        if ((is->tur != TANIMSIZ && is->tur != TUKETICI && is->cikis < 0) ||
            (is->tur != TANIMSIZ && is->tur != URETICI && is->giris < 0)) {
            printf("HATA: %s icin tampon sayisi siniri asildi\n", is->ad);
            hata = 1;
        }
    }
    if (a->is_sayisi < 3) {
        printf("HATA: en az 3 is parcacigi olmali (su an %d)\n", a->is_sayisi);
        hata = 1;
    }
    return hata ? -1 : 0;
}

int ayar_oku(const char *dosya_adi, Ayarlar *a)
{
    FILE *f = fopen(dosya_adi, "r");
    char satir[256];
    int satir_no = 0;

    if (f == NULL) {
        perror(dosya_adi);
        return -1;
    }

    memset(a, 0, sizeof(*a));

    while (fgets(satir, sizeof(satir), f) != NULL) {
        satir_no++;

        /* "//" ile başlayan yorum kısmını at */
        char *yorum = strstr(satir, "//");
        if (yorum != NULL)
            *yorum = '\0';

        bosluklari_sil(satir);
        if (satir[0] == '\0')
            continue;   /* boş satır */

        int sonuc;
        if (strchr(satir, '[') != NULL) {
            /* Tampon tanımı: A[22] */
            char ad[AD_UZUNLUK];
            int boyut;
            sonuc = -1;
            if (sscanf(satir, "%15[^[][%d]", ad, &boyut) == 2 && boyut > 0) {
                int t = tampon_bul_ekle(a, ad);
                if (t >= 0) {
                    a->tamponlar[t].boyut = boyut;
                    sonuc = 0;
                }
            }
        } else if (strchr(satir, '>') != NULL) {
            sonuc = baglanti_isle(a, satir);
        } else if (strchr(satir, ':') != NULL) {
            sonuc = deger_isle(a, satir);
        } else {
            sonuc = -1;
        }

        if (sonuc != 0) {
            printf("HATA: %s dosyasi %d. satir anlasilamadi: \"%s\"\n",
                   dosya_adi, satir_no, satir);
            fclose(f);
            return -1;
        }
    }
    fclose(f);

    return ayarlari_kontrol_et(a);
}

void ayar_yazdir(const Ayarlar *a)
{
    static const char *tur_adlari[] = { "uretici", "tuketici", "tuketici+uretici" };

    ekrana_yaz("---------------- YAPILANDIRMA ----------------\n");
    ekrana_yaz("Calisma suresi : %d sn\n", a->sure_sn);
    ekrana_yaz("Kilit modu     : %s\n", a->kilitlenme_modu ?
           "KILITLENMELI (kilitler ters sirada aliniyor)" : "guvenli (ayni anda tek kilit)");
    for (int i = 0; i < a->tampon_sayisi; i++)
        ekrana_yaz("Tampon %-8s: boyut %d\n", a->tamponlar[i].ad, a->tamponlar[i].boyut);

    for (int i = 0; i < a->is_sayisi; i++) {
        const IsAyari *is = &a->isler[i];
        char baglanti[64];
        if (is->tur == URETICI)
            snprintf(baglanti, sizeof(baglanti), "-> %s", a->tamponlar[is->cikis].ad);
        else if (is->tur == TUKETICI)
            snprintf(baglanti, sizeof(baglanti), "%s ->", a->tamponlar[is->giris].ad);
        else
            snprintf(baglanti, sizeof(baglanti), "%s -> %s",
                     a->tamponlar[is->giris].ad, a->tamponlar[is->cikis].ad);

        ekrana_yaz("%-5s %-17s %-10s her %d ms\n", is->ad, tur_adlari[is->tur],
               baglanti, is->periyot_ms);
    }
    ekrana_yaz("----------------------------------------------\n");
}
