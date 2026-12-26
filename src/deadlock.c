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

/* ---------- Kilitlenme izleyicisi ---------- */

#define IZLEME_ARALIGI_MS   100
#define TAMPON_KILIT_MS     20     /* doluluk okurken kilidi en fazla bu kadar bekle */
#define UZUN_BEKLEME_SN     2.0
#define HERKES_BLOKE_SN     1.0    /* anlık durumları saymamak için */
#define DURUM_ARALIGI_SN    5.0

/* İkisi de tablo_kilidi ile korunur */
static int kilitlenme_sayaci = 0;
static int kurban_sayisi[MAX_IS];   /* kim kaç kez kurban oldu */

int kilitlenme_sayisi_al(void)
{
    pthread_mutex_lock(&tablo_kilidi);
    int sayi = kilitlenme_sayaci;
    pthread_mutex_unlock(&tablo_kilidi);
    return sayi;
}

/* Bekleme grafiği: hedef[x] = y ise x, y'nin tuttuğu kilidi bekliyordur (x -> y).
   Bir iş parçacığı aynı anda tek kilit beklediği için tek hedef yeterli.
   tablo_kilidi tutulurken çağrılır */
static void grafik_kur(int hedef[])
{
    for (int i = 0; i < is_sayisi; i++) {
        hedef[i] = -1;
        /* Kurban zaten vazgeçmek üzere, aynı kilitlenme iki kez sayılmasın */
        if (beklemeler[i].ne == KILIT_BEKLE && !beklemeler[i].kurban)
            hedef[i] = sahip[beklemeler[i].tampon];
    }
}

/* Döngü arar. Bulursa üyelerini dongu[] dizisine yazıp sayısını, yoksa 0 döner.
   Her düğümden okları takip ederiz, bu yürüyüşte geçilen düğüme dönersek döngü vardır */
static int dongu_bul(const int hedef[], int dongu[])
{
    int ziyaret[MAX_IS] = { 0 };   /* 0: gidilmedi, yoksa kaçıncı yürüyüşte gidildiği */

    for (int i = 0; i < is_sayisi; i++) {
        int x = i;
        while (x != -1 && ziyaret[x] == 0) {
            ziyaret[x] = i + 1;
            x = hedef[x];
        }
        if (x != -1 && ziyaret[x] == i + 1) {
            int n = 0, y = x;
            do {
                dongu[n++] = y;
                y = hedef[y];
            } while (y != x);
            return n;
        }
    }
    return 0;
}

/* En az kurban edilmiş olanı seçer (hep aynısı seçilip aç kalmasın),
   eşitlikte en son beklemeye başlayanı. tablo_kilidi tutulurken çağrılır */
static int kurban_sec(const int dongu[], int n)
{
    int k = dongu[0];
    for (int i = 1; i < n; i++) {
        int x = dongu[i];
        if (kurban_sayisi[x] < kurban_sayisi[k] ||
            (kurban_sayisi[x] == kurban_sayisi[k] &&
             beklemeler[x].baslangic > beklemeler[k].baslangic))
            k = x;
    }
    return k;
}

/* Kilitlenme varsa raporlar ve bir kurban seçer. Varsa 1, yoksa 0 döner */
static int kilitlenme_ara(void)
{
    int hedef[MAX_IS], dongu[MAX_IS], tuttugu[MAX_IS], bekledigi[MAX_IS];
    int kurban = -1, sira = 0;

    pthread_mutex_lock(&tablo_kilidi);
    grafik_kur(hedef);
    int n = dongu_bul(hedef, dongu);
    if (n > 0) {
        for (int i = 0; i < n; i++)
            bekledigi[i] = beklemeler[dongu[i]].tampon;
        /* Döngüde bir öncekinin beklediği kilidi sıradaki tutuyor */
        for (int i = 0; i < n; i++)
            tuttugu[i] = bekledigi[(i + n - 1) % n];
        kurban = kurban_sec(dongu, n);
        beklemeler[kurban].kurban = 1;
        kurban_sayisi[kurban]++;
        sira = ++kilitlenme_sayaci;
    }
    pthread_mutex_unlock(&tablo_kilidi);

    if (n == 0)
        return 0;

    /* Gerekenler kopyalandı, yazdırırken tabloyu kilitli tutmuyoruz */
    ekrana_yaz("[%9.3f] *** KILITLENME #%d tespit edildi (%d is parcacigi) ***\n",
               gecen_sure(), sira, n);
    for (int i = 0; i < n; i++)
        ekrana_yaz("    %s: %s kilidini tutuyor, %s kilidini bekliyor (-> %s)\n",
                   isler[dongu[i]].ad, tamponlar[tuttugu[i]].ad,
                   tamponlar[bekledigi[i]].ad, isler[dongu[(i + 1) % n]].ad);
    ekrana_yaz("    Kurban: %s (kilitlerini birakip tekrar deneyecek)\n", isler[kurban].ad);
    return 1;
}

static const char *bekleme_adi(int ne)
{
    if (ne == BOS_YER_BEKLE)
        return "bos yer";
    if (ne == DOLU_YER_BEKLE)
        return "veri";
    return "kilit";
}

/* 2 saniyeden uzun bekleyenleri, her bekleme için bir kez bildirir */
static void uzun_bekleyenleri_bildir(void)
{
    for (int i = 0; i < is_sayisi; i++) {
        pthread_mutex_lock(&tablo_kilidi);
        Bekleme b = beklemeler[i];
        double sure = gecen_sure() - b.baslangic;
        int bildir = (b.ne != BEKLEMIYOR && !b.uyarildi && sure > UZUN_BEKLEME_SN);
        if (bildir)
            beklemeler[i].uyarildi = 1;
        pthread_mutex_unlock(&tablo_kilidi);

        if (bildir)
            ekrana_yaz("[%9.3f] UYARI: %s %.1f sn'dir bloke (%s tamponunda %s bekliyor)\n",
                       gecen_sure(), isler[i].ad, sure, tamponlar[b.tampon].ad,
                       bekleme_adi(b.ne));
    }
}

/* Tüm iş parçacıkları en az HERKES_BLOKE_SN süredir bekliyorsa 1 döner.
   Bu durum kilitlerde döngü olmadan, tamponlar üzerinden de oluşabilir */
static int herkes_bloke_mi(void)
{
    int bloke = 1;

    pthread_mutex_lock(&tablo_kilidi);
    double simdi = gecen_sure();
    for (int i = 0; i < is_sayisi; i++)
        if (beklemeler[i].ne == BEKLEMIYOR || simdi - beklemeler[i].baslangic < HERKES_BLOKE_SN)
            bloke = 0;
    pthread_mutex_unlock(&tablo_kilidi);
    return bloke;
}

/* Tamponların doluluğunu tek satırda yazar. Kilit alınamazsa o tampon atlanır,
   süresiz bekleseydik kilitlenme anında izleyici de donardı */
static void durum_yaz(void)
{
    char satir[MAX_TAMPON * 48];
    int uzunluk = 0;

    for (int r = 0; r < tampon_sayisi; r++) {
        Tampon *t = &tamponlar[r];
        struct timespec bitis;
        zaman_ekle(&bitis, TAMPON_KILIT_MS);

        if (pthread_mutex_timedlock(&t->kilit, &bitis) == 0) {
            int adet = t->adet;
            pthread_mutex_unlock(&t->kilit);
            uzunluk += snprintf(satir + uzunluk, sizeof(satir) - uzunluk,
                                "  %s: %d/%d", t->ad, adet, t->boyut);
        } else {
            uzunluk += snprintf(satir + uzunluk, sizeof(satir) - uzunluk,
                                "  %s: ?/%d", t->ad, t->boyut);
        }
    }
    ekrana_yaz("[%9.3f] Durum:%s  (kilitlenme: %d)\n", gecen_sure(), satir,
               kilitlenme_sayisi_al());
}

void *kilitlenme_izleyici(void *arg)
{
    (void)arg;
    double son_durum = gecen_sure();
    int herkes_bildirildi = 0;

    while (calisiyor) {
        ms_bekle(IZLEME_ARALIGI_MS);

        /* Aynı anda birbirinden bağımsız birden fazla döngü olabilir */
        while (kilitlenme_ara())
            ;
        uzun_bekleyenleri_bildir();

        /* Durum sürdükçe tekrar tekrar yazmayalım, bir kez bildirmek yeterli */
        int bloke = herkes_bloke_mi();
        if (bloke && !herkes_bildirildi)
            ekrana_yaz("[%9.3f] UYARI: tum is parcaciklari bloke, sistem ilerlemiyor!\n",
                       gecen_sure());
        herkes_bildirildi = bloke;

        if (gecen_sure() - son_durum >= DURUM_ARALIGI_SN) {
            durum_yaz();
            son_durum = gecen_sure();
        }
    }
    return NULL;
}
