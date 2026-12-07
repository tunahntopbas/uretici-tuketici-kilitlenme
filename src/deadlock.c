/*
 * deadlock.c
 * Kilitlenme tespiti: döngüsel bekleme, bloke iş parçacıkları ve kaynak çekişmesi.
 *
 * Tuttuğumuz bilgiler (hepsi graf_kilidi ile korunuyor):
 *   sahip[r]          : r kilidini tutan iş parçacığı (-1: boşta)
 *   bekleme_turu[i]   : i neyi bekliyor (hiçbir şey / tampon dolu / tampon boş / kilit)
 *   bekleme_kaynak[i] : beklediği tampon ya da kilit numarası
 *
 * Bekleme grafiği: i, r kilidini bekliyorsa ve r'yi j tutuyorsa  i -> j  kenarı var.
 * Bu grafikte döngü varsa döngüdeki iş parçacıklarının hiçbiri ilerleyemez,
 * yani kilitlenme olmuştur.
 *
 * Kurtarma: döngüden bir "kurban" seçilir. Kurban beklediği kilitten vazgeçer,
 * tuttuğu kilitleri bırakır, kısa bir süre bekleyip işlemi baştan dener.
 */
#include <stdio.h>
#include <string.h>
#include "deadlock.h"
#include "common/utils.h"

#define BEKLEMIYOR      0
#define TAMPON_DOLU     1   /* boş yer bekliyor */
#define TAMPON_BOS      2   /* veri bekliyor    */
#define KILIT_BEKLIYOR  3

#define KONTROL_ARALIGI_MS  100   /* izleyici kaç ms'de bir kontrol eder */
#define BLOKE_ESIGI_SN      2.0   /* bu süreden uzun bekleyen "bloke" sayılır */

static pthread_mutex_t graf_kilidi = PTHREAD_MUTEX_INITIALIZER;

static int sahip[MAX_TAMPON];
static int bekleme_turu[MAX_IS];
static int bekleme_kaynak[MAX_IS];
static double bekleme_bas[MAX_IS];
static int kurban[MAX_IS];
static long kurban_secilme[MAX_IS];   /* her iş parçacığı kaç kez kurban seçildi */

/* kaynak çekişmesi istatistikleri */
static long kilit_istegi[MAX_TAMPON];
static long kilit_cekismesi[MAX_TAMPON];   /* kilit doluyken gelen istek sayısı */

static int kilitlenme_sayisi = 0;

void kd_baslat(void)
{
    for (int r = 0; r < MAX_TAMPON; r++) {
        sahip[r] = -1;
        kilit_istegi[r] = 0;
        kilit_cekismesi[r] = 0;
    }
    for (int i = 0; i < MAX_IS; i++) {
        bekleme_turu[i] = BEKLEMIYOR;
        bekleme_kaynak[i] = -1;
        kurban[i] = 0;
        kurban_secilme[i] = 0;
    }
}

int kilitlenme_sayisi_al(void)
{
    return kilitlenme_sayisi;
}

/* ---------------- kilit alma / bırakma ---------------- */

int kilit_al(IsParcacigi *ip, Tampon *t)
{
    int i = ip->no;
    int r = t->no;

    pthread_mutex_lock(&graf_kilidi);
    kilit_istegi[r]++;
    pthread_mutex_unlock(&graf_kilidi);

    if (pthread_mutex_trylock(&t->kilit) != 0) {
        /* Kilit başkasında: bekleyeceğiz. Önce tabloya yaz ki izleyici görsün */
        pthread_mutex_lock(&graf_kilidi);
        kilit_cekismesi[r]++;
        bekleme_turu[i] = KILIT_BEKLIYOR;
        bekleme_kaynak[i] = r;
        bekleme_bas[i] = gecen_sure();
        int sahibi = sahip[r];
        pthread_mutex_unlock(&graf_kilidi);

        log_yaz("%s, %s kilidini bekliyor (kilit sahibi: %s)", ip->ad, t->ad,
                sahibi >= 0 ? isler[sahibi].ad : "-");

        double bas = gecen_sure();
        while (1) {
            /* 50 ms'lik parçalar halinde bekle, arada kurban mıyız diye bak */
            struct timespec ts;
            zaman_ekle(&ts, 50);
            if (pthread_mutex_timedlock(&t->kilit, &ts) == 0)
                break;

            pthread_mutex_lock(&graf_kilidi);
            int vazgec = (!calisiyor || kurban[i]);
            if (vazgec) {
                bekleme_turu[i] = BEKLEMIYOR;
                bekleme_kaynak[i] = -1;
                kurban[i] = 0;
            }
            pthread_mutex_unlock(&graf_kilidi);

            if (vazgec) {
                ip->bloke_sure += gecen_sure() - bas;
                ip->bloke_sayisi++;
                if (calisiyor)
                    log_yaz("%s, %s kilidini beklemekten vazgecti (kurban)", ip->ad, t->ad);
                return -1;
            }
        }
        ip->bloke_sure += gecen_sure() - bas;
        ip->bloke_sayisi++;
    }

    /* Kilit artık bizde */
    pthread_mutex_lock(&graf_kilidi);
    sahip[r] = i;
    bekleme_turu[i] = BEKLEMIYOR;
    bekleme_kaynak[i] = -1;
    kurban[i] = 0;
    pthread_mutex_unlock(&graf_kilidi);

    log_yaz("%s, %s kilidini aldi", ip->ad, t->ad);
    return 0;
}

void kilit_birak(IsParcacigi *ip, Tampon *t)
{
    pthread_mutex_lock(&graf_kilidi);
    sahip[t->no] = -1;
    pthread_mutex_unlock(&graf_kilidi);

    /* log'u kilidi bırakmadan önce yazıyoruz ki sıralama doğru görünsün */
    log_yaz("%s, %s kilidini birakti", ip->ad, t->ad);
    pthread_mutex_unlock(&t->kilit);
}

void bekleme_basladi(int is_no, int tampon_no, int ne_bekleniyor)
{
    pthread_mutex_lock(&graf_kilidi);
    bekleme_turu[is_no] = (ne_bekleniyor == BOS_YER_BEKLE) ? TAMPON_DOLU : TAMPON_BOS;
    bekleme_kaynak[is_no] = tampon_no;
    bekleme_bas[is_no] = gecen_sure();
    pthread_mutex_unlock(&graf_kilidi);
}

void bekleme_bitti(int is_no)
{
    pthread_mutex_lock(&graf_kilidi);
    bekleme_turu[is_no] = BEKLEMIYOR;
    bekleme_kaynak[is_no] = -1;
    pthread_mutex_unlock(&graf_kilidi);
}

/* ---------------- döngü arama ---------------- */

/*
 * sonraki[i] : bekleme grafiğinde i'nin beklediği iş parçacığı (-1: kimseyi beklemiyor)
 * Bir iş parçacığı aynı anda en fazla bir kilit bekleyebildiği için her düğümün
 * en fazla bir çıkan kenarı vardır. Bu yüzden her düğümden başlayıp okları takip
 * etmek yeterli: aynı yol üzerinde bir düğüme tekrar gelirsek döngü vardır.
 * Bulunan döngü dongu[] dizisine yazılır, uzunluğu döner (0: döngü yok).
 */
static int dongu_bul(const int sonraki[], int n, int dongu[])
{
    int yoldaki_sira[MAX_IS];
    int yol[MAX_IS];

    for (int bas = 0; bas < n; bas++) {
        for (int k = 0; k < n; k++)
            yoldaki_sira[k] = -1;

        int uzunluk = 0;
        int d = bas;
        while (d != -1 && yoldaki_sira[d] == -1) {
            yoldaki_sira[d] = uzunluk;
            yol[uzunluk++] = d;
            d = sonraki[d];
        }

        if (d != -1) {
            /* d bu yolda daha önce görüldü: d'den sona kadar olan kısım döngü */
            int k = 0;
            for (int j = yoldaki_sira[d]; j < uzunluk; j++)
                dongu[k++] = yol[j];
            return k;
        }
    }
    return 0;
}

/* i iş parçacığının tuttuğu kilitleri "A,B" gibi yazar.
   snprintf hiçbir zaman buf'ın dışına taşmaz ve her zaman '\0' ile bitirir;
   strncat ile yapılan eski sürüm derleyicide kesilme uyarısı veriyordu. */
static void tutulanlari_yaz(int i, char *buf, int boyut)
{
    int n = 0;   /* buf'a şimdiye kadar yazılan karakter sayısı */

    buf[0] = '\0';
    for (int r = 0; r < tampon_sayisi && n < boyut; r++) {
        if (sahip[r] == i)
            n += snprintf(buf + n, boyut - n, "%s%s", n > 0 ? "," : "", tamponlar[r].ad);
    }
    if (n == 0)
        snprintf(buf, boyut, "-");   /* hiç kilit tutmuyor */
}

static void kilitlenme_kontrol(void)
{
    int sonraki[MAX_IS];
    int dongu[MAX_IS];

    pthread_mutex_lock(&graf_kilidi);

    /* 1) Bekleme grafiğini kur */
    for (int i = 0; i < is_sayisi; i++) {
        sonraki[i] = -1;
        if (bekleme_turu[i] == KILIT_BEKLIYOR) {
            int s = sahip[bekleme_kaynak[i]];
            if (s >= 0 && s != i)
                sonraki[i] = s;
        }
    }

    /* 2) Döngü ara */
    int uzunluk = dongu_bul(sonraki, is_sayisi, dongu);
    if (uzunluk == 0) {
        pthread_mutex_unlock(&graf_kilidi);
        return;
    }

    /* Bu döngü için zaten kurban seçildiyse, kurban daha geri çekilmemiştir; tekrar sayma */
    for (int k = 0; k < uzunluk; k++) {
        if (kurban[dongu[k]]) {
            pthread_mutex_unlock(&graf_kilidi);
            return;
        }
    }

    kilitlenme_sayisi++;

    /* 3) Kurban seç: şimdiye kadar en az kurban seçilmiş olanı seç (hep aynısı olmasın) */
    int secilen = dongu[0];
    for (int k = 1; k < uzunluk; k++)
        if (kurban_secilme[dongu[k]] < kurban_secilme[secilen])
            secilen = dongu[k];
    kurban[secilen] = 1;
    kurban_secilme[secilen]++;

    /* 4) Kullanıcıya göster */
    char yol[256] = "";
    for (int k = 0; k < uzunluk; k++) {
        strncat(yol, isler[dongu[k]].ad, sizeof(yol) - strlen(yol) - 1);
        strncat(yol, " -> ", sizeof(yol) - strlen(yol) - 1);
    }
    strncat(yol, isler[dongu[0]].ad, sizeof(yol) - strlen(yol) - 1);

    ekrana_yaz("[%9.3f] *** KILITLENME TESPIT EDILDI (#%d) ***\n", gecen_sure(), kilitlenme_sayisi);
    ekrana_yaz("            Dongusel bekleme (wait-for): %s\n", yol);
    for (int k = 0; k < uzunluk; k++) {
        int i = dongu[k];
        int r = bekleme_kaynak[i];
        char tutulan[64];
        tutulanlari_yaz(i, tutulan, sizeof(tutulan));
        ekrana_yaz("            %-4s tutuyor: %-5s bekliyor: %s kilidi (sahibi %s)\n",
                   isler[i].ad, tutulan, tamponlar[r].ad, isler[sahip[r]].ad);
    }
    ekrana_yaz("            Cozum: %s kurban secildi, kilitlerini birakip tekrar deneyecek\n",
               isler[secilen].ad);

    pthread_mutex_unlock(&graf_kilidi);
}

/* Uzun süredir bekleyen (bloke) iş parçacıklarını bulur */
static void bloke_kontrol(void)
{
    static const char *neden[] = { "", "tampon dolu", "tampon bos", "kilit" };
    char liste[1024] = "";
    int bloke = 0;
    double simdi = gecen_sure();

    pthread_mutex_lock(&graf_kilidi);
    for (int i = 0; i < is_sayisi; i++) {
        if (bekleme_turu[i] != BEKLEMIYOR && simdi - bekleme_bas[i] > BLOKE_ESIGI_SN) {
            char tek[64];
            snprintf(tek, sizeof(tek), " %s(%s %s, %.1f sn)", isler[i].ad,
                     tamponlar[bekleme_kaynak[i]].ad, neden[bekleme_turu[i]],
                     simdi - bekleme_bas[i]);
            strncat(liste, tek, sizeof(liste) - strlen(liste) - 1);
            bloke++;
        }
    }
    pthread_mutex_unlock(&graf_kilidi);

    if (bloke > 0) {
        ekrana_yaz("[%9.3f] UYARI: %d is parcacigi %.0f sn'den uzun suredir bloke:%s\n",
                   simdi, bloke, BLOKE_ESIGI_SN, liste);
        if (bloke == is_sayisi)
            ekrana_yaz("            TUM is parcaciklari bloke! Sistem ilerleyemiyor: tamponlar uzerinden "
                       "dongusel bekleme (kilitlenme) var.\n");
    }
}

/* Her 5 saniyede bir genel durum: tampon doluluğu, bekleyenler (kaynak çekişmesi) */
static void durum_yazdir(void)
{
    char satir[512];
    int n = 0;
    int kilit_bekleyen[MAX_TAMPON] = {0};
    int bloke_sayisi = 0;

    pthread_mutex_lock(&graf_kilidi);
    for (int i = 0; i < is_sayisi; i++) {
        if (bekleme_turu[i] != BEKLEMIYOR)
            bloke_sayisi++;
        if (bekleme_turu[i] == KILIT_BEKLIYOR)
            kilit_bekleyen[bekleme_kaynak[i]]++;
    }
    pthread_mutex_unlock(&graf_kilidi);

    n += snprintf(satir + n, sizeof(satir) - n, "[%9.3f] DURUM:", gecen_sure());
    for (int r = 0; r < tampon_sayisi; r++) {
        /* Tampon sayaçlarını tamponun kendi kilidiyle okuyoruz. Kilidi en fazla 20 ms
           bekliyoruz: kilit kilitlenmiş iki iş parçacığından birindeyse izleyici
           burada takılırsa kimse kurban seçemez ve program sonsuza kadar durur */
        Tampon *t = &tamponlar[r];
        struct timespec ts;
        zaman_ekle(&ts, 20);
        if (pthread_mutex_timedlock(&t->kilit, &ts) == 0) {
            int adet = t->adet;
            long eklenen = t->toplam_eklenen;
            long cikarilan = t->toplam_cikarilan;
            pthread_mutex_unlock(&t->kilit);
            n += snprintf(satir + n, sizeof(satir) - n,
                          " %s %d/%d (eklenen %ld, alinan %ld, kilit bekleyen %d) |",
                          t->ad, adet, t->boyut, eklenen, cikarilan, kilit_bekleyen[r]);
        } else {
            n += snprintf(satir + n, sizeof(satir) - n, " %s ?/%d (kilit mesgul, bekleyen %d) |",
                          t->ad, t->boyut, kilit_bekleyen[r]);
        }
    }
    snprintf(satir + n, sizeof(satir) - n, " bekleyen is parcacigi=%d, kilitlenme=%d\n",
             bloke_sayisi, kilitlenme_sayisi);
    ekrana_yaz("%s", satir);
}

void *kilitlenme_izleyici(void *arg)
{
    (void)arg;
    int tur = 0;

    while (calisiyor) {
        ms_bekle(KONTROL_ARALIGI_MS);
        tur++;

        kilitlenme_kontrol();               /* her 100 ms */
        if (tur % 10 == 0) bloke_kontrol(); /* her 1 sn   */
        if (tur % 50 == 0) durum_yazdir();  /* her 5 sn   */
    }
    return NULL;
}

void cekisme_raporu(void)
{
    ekrana_yaz("\nKaynak cekismesi (kilit istekleri):\n");
    ekrana_yaz("  Kilit   Istek     Beklemeli   Oran\n");
    for (int r = 0; r < tampon_sayisi; r++) {
        double oran = kilit_istegi[r] ? 100.0 * kilit_cekismesi[r] / kilit_istegi[r] : 0;
        ekrana_yaz("  %-6s  %-8ld  %-10ld  %%%.1f\n", tamponlar[r].ad,
                   kilit_istegi[r], kilit_cekismesi[r], oran);
    }
}
