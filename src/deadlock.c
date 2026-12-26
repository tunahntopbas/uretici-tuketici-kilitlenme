/*
 * deadlock.c
 * Kilit takibi, bekleme grafiği ile kilitlenme tespiti ve çekişme ölçümü.
 *
 * Kilit sırası: tablo_kilidi tutulurken tampon kilidi beklenmez ve log yazılmaz.
 * Böylece bu modülün kendisi yeni bir kilitlenmeye yol açamaz.
 */
#include <stdio.h>
#include <pthread.h>
#include "deadlock.h"
#include "common/utils.h"

/* Bir iş parçacığının ne beklediği (BOS_YER_BEKLE ve DOLU_YER_BEKLE sistem.h'de) */
#define BEKLEMIYOR    0
#define KILIT_BEKLE   3

#define KILIT_DENEME_MS  50    /* kilit beklerken bu aralıkla kurban/bitiş kontrolü */

typedef struct {
    int ne;             /* BEKLEMIYOR, BOS_YER_BEKLE, DOLU_YER_BEKLE, KILIT_BEKLE */
    int tampon;         /* beklenen tamponun numarası */
    double baslangic;   /* beklemenin başladığı an    */
    int kurban;         /* 1: izleyici bu iş parçacığını kurban seçti */
    int uyarildi;       /* bu bekleme için uzun bekleme uyarısı verildi mi */
} Bekleme;

/* Kaynak tahsis tablosu. Tamamı tablo_kilidi ile korunur */
static pthread_mutex_t tablo_kilidi = PTHREAD_MUTEX_INITIALIZER;
static int sahip[MAX_TAMPON];              /* kilidi tutan iş parçacığı (-1: boşta) */
static Bekleme beklemeler[MAX_IS];
static long istek_sayisi[MAX_TAMPON];      /* toplam kilit isteği */
static long beklemeli_istek[MAX_TAMPON];   /* hemen alınamayan istekler */

void kd_baslat(void)
{
    pthread_mutex_lock(&tablo_kilidi);
    for (int r = 0; r < MAX_TAMPON; r++) {
        sahip[r] = -1;
        istek_sayisi[r] = 0;
        beklemeli_istek[r] = 0;
    }
    for (int i = 0; i < MAX_IS; i++)
        beklemeler[i] = (Bekleme){ .ne = BEKLEMIYOR, .tampon = -1 };
    pthread_mutex_unlock(&tablo_kilidi);
}

/* ---------- Bekleme kaydı ---------- */

void bekleme_basladi(int is_no, int tampon_no, int ne_bekleniyor)
{
    pthread_mutex_lock(&tablo_kilidi);
    beklemeler[is_no] = (Bekleme){ .ne = ne_bekleniyor, .tampon = tampon_no,
                                   .baslangic = gecen_sure() };
    pthread_mutex_unlock(&tablo_kilidi);
}

/* Kurban işareti de silinir, bir sonraki beklemeye taşınmaz */
void bekleme_bitti(int is_no)
{
    pthread_mutex_lock(&tablo_kilidi);
    beklemeler[is_no] = (Bekleme){ .ne = BEKLEMIYOR, .tampon = -1 };
    pthread_mutex_unlock(&tablo_kilidi);
}

/* ---------- Kilit alma / bırakma ---------- */

/* Kilit alındıktan sonra tabloyu günceller: sahibi yaz, beklemeyi sil */
static void sahip_yaz(int is_no, int tampon_no)
{
    pthread_mutex_lock(&tablo_kilidi);
    sahip[tampon_no] = is_no;
    beklemeler[is_no] = (Bekleme){ .ne = BEKLEMIYOR, .tampon = -1 };
    pthread_mutex_unlock(&tablo_kilidi);
}

static int kurban_mi(int is_no)
{
    pthread_mutex_lock(&tablo_kilidi);
    int k = beklemeler[is_no].kurban;
    pthread_mutex_unlock(&tablo_kilidi);
    return k;
}

int kilit_al(IsParcacigi *ip, Tampon *t)
{
    int alindi = (pthread_mutex_trylock(&t->kilit) == 0);

    pthread_mutex_lock(&tablo_kilidi);
    istek_sayisi[t->no]++;
    if (!alindi)
        beklemeli_istek[t->no]++;
    pthread_mutex_unlock(&tablo_kilidi);

    if (alindi) {
        sahip_yaz(ip->no, t->no);
        log_yaz("%s, %s kilidini aldi", ip->ad, t->ad);
        return 0;
    }

    /* Kilit başkasında: beklemeyi tabloya yaz ki izleyici görebilsin */
    double baslangic = gecen_sure();
    bekleme_basladi(ip->no, t->no, KILIT_BEKLE);
    log_yaz("%s, %s kilidini bekliyor", ip->ad, t->ad);

    /* Süresiz beklemiyoruz, yoksa kurban seçildiğimizi hiç öğrenemezdik */
    int kurban = 0;
    while (!alindi && !kurban && calisiyor) {
        struct timespec bitis;
        zaman_ekle(&bitis, KILIT_DENEME_MS);
        alindi = (pthread_mutex_timedlock(&t->kilit, &bitis) == 0);
        if (!alindi)
            kurban = kurban_mi(ip->no);
    }

    double sure = gecen_sure() - baslangic;
    ip->bloke_sure += sure;
    ip->bloke_sayisi++;

    if (alindi) {
        sahip_yaz(ip->no, t->no);
        log_yaz("%s, %s kilidini aldi (%.1f ms bekledi)", ip->ad, t->ad, sure * 1000);
        return 0;
    }

    bekleme_bitti(ip->no);
    log_yaz("%s, %s kilidini almaktan vazgecti (%s)", ip->ad, t->ad,
            kurban ? "kurban secildi" : "program bitiyor");
    return -1;
}

void kilit_birak(IsParcacigi *ip, Tampon *t)
{
    /* Tablo, kilit gerçekten bırakılmadan önce güncellenir. Tersi olsaydı kilidi
       hemen alan başka bir iş parçacığının sahiplik kaydını silebilirdik */
    pthread_mutex_lock(&tablo_kilidi);
    sahip[t->no] = -1;
    pthread_mutex_unlock(&tablo_kilidi);

    log_yaz("%s, %s kilidini birakti", ip->ad, t->ad);
    pthread_mutex_unlock(&t->kilit);
}

/* ---------- Kaynak çekişmesi ---------- */

void cekisme_raporu(void)
{
    ekrana_yaz("\nKaynak cekismesi (kilitler):\n");
    ekrana_yaz("  Kilit  Toplam istek  Beklemeli istek  Oran\n");
    for (int r = 0; r < tampon_sayisi; r++) {
        pthread_mutex_lock(&tablo_kilidi);
        long istek = istek_sayisi[r];
        long beklemeli = beklemeli_istek[r];
        pthread_mutex_unlock(&tablo_kilidi);

        double oran = istek ? 100.0 * beklemeli / istek : 0;
        ekrana_yaz("  %-6s %-13ld %-16ld %%%.1f\n", tamponlar[r].ad, istek, beklemeli, oran);
    }
}
