/*
 * main.c
 * Programın giriş noktası.
 *
 * Kullanım: ./uretici_tuketici <yapilandirma_dosyasi> [-v] [-l log_dosyasi]
 *   -v : tüm olay loglarını ekrana da bas (varsayılan: sadece log dosyasına)
 *   -l : log dosyasının adı (varsayılan: calisma.log)
 *
 * Akış:
 *   1. Yapılandırma dosyasını oku
 *   2. Tamponları ve iş parçacıklarını oluştur, kilitlenme izleyicisini başlat
 *   3. t saniye bekle, sonra calisiyor=0 yapıp herkesin bitmesini bekle
 *   4. Performans ölçümlerini ekrana yaz
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <signal.h>
#include <sys/resource.h>
#include "sistem.h"
#include "deadlock.h"
#include "common/utils.h"

/* sistem.h'de extern olarak bildirilen global değişkenler */
Tampon tamponlar[MAX_TAMPON];
int tampon_sayisi = 0;
IsParcacigi isler[MAX_IS];
int is_sayisi = 0;
atomic_int calisiyor = 1;
int kilitlenme_modu = 0;

/* Ctrl+C basılınca program hemen kapanmasın, sonuçları yazdırıp çıksın */
static void ctrl_c(int sinyal)
{
    (void)sinyal;
    calisiyor = 0;
}

/* Hata durumunda: başlatılmış ilk "adet" iş parçacığını durdurup bitmelerini bekler.
   Tüm bekleme döngüleri calisiyor bayrağını kontrol ettiği için en geç ~100 ms'de biterler. */
static void baslatilanlari_durdur(int adet)
{
    calisiyor = 0;
    for (int k = 0; k < adet; k++)
        pthread_join(isler[k].tid, NULL);
}

static void kullanim(const char *program)
{
    printf("Kullanim: %s <yapilandirma_dosyasi> [-v] [-l log_dosyasi]\n", program);
}

/* Yapılandırmadaki bilgilerle tamponları ve iş parçacığı yapılarını doldurur */
static void sistemi_kur(const Ayarlar *a)
{
    tampon_sayisi = a->tampon_sayisi;
    for (int i = 0; i < tampon_sayisi; i++)
        tampon_olustur(&tamponlar[i], a->tamponlar[i].ad, a->tamponlar[i].boyut, i);

    is_sayisi = a->is_sayisi;
    for (int i = 0; i < is_sayisi; i++) {
        IsParcacigi *ip = &isler[i];
        memset(ip, 0, sizeof(*ip));
        ip->no = i;
        strcpy(ip->ad, a->isler[i].ad);
        ip->tur = a->isler[i].tur;
        ip->giris = a->isler[i].giris;
        ip->cikis = a->isler[i].cikis;
        ip->periyot_ms = a->isler[i].periyot_ms;
        ip->tohum = (unsigned int)time(NULL) + i * 7919;
    }
    kilitlenme_modu = a->kilitlenme_modu;
}

static double cpu_suresi(void)
{
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6 +
           ru.ru_stime.tv_sec + ru.ru_stime.tv_usec / 1e6;
}

/* Çalışma bittikten sonra ölçümleri yazdırır */
static void sonuclari_yazdir(double sure)
{
    static const char *tur_adlari[] = { "uretici", "tuketici", "donusturucu" };
    long toplam_uretilen = 0, toplam_tuketilen = 0;
    double toplam_bloke = 0;

    ekrana_yaz("\n==================== SONUCLAR ====================\n");
    ekrana_yaz("Gercek calisma suresi: %.2f sn\n\n", sure);

    ekrana_yaz("Is parcaciklari:\n");
    ekrana_yaz("  Ad    Tur          Uretilen  Tuketilen  Bloke(sn)  Bloke%%   Ort.bekleme(ms)  GeriAlma\n");
    for (int i = 0; i < is_sayisi; i++) {
        IsParcacigi *ip = &isler[i];
        double ort = ip->bloke_sayisi ? ip->bloke_sure * 1000.0 / ip->bloke_sayisi : 0;
        ekrana_yaz("  %-5s %-12s %-9ld %-10ld %-10.2f %-8.1f %-16.2f %ld\n",
                   ip->ad, tur_adlari[ip->tur], ip->uretilen, ip->tuketilen,
                   ip->bloke_sure, 100.0 * ip->bloke_sure / sure, ort, ip->geri_alma);
        toplam_uretilen += ip->uretilen;
        toplam_tuketilen += ip->tuketilen;
        toplam_bloke += ip->bloke_sure;
    }

    ekrana_yaz("\nTamponlar:\n");
    ekrana_yaz("  Ad    Boyut  Eklenen   Cikarilan  Kalan  Ort.ogede bekleme(ms)  Hata\n");
    int dogru = 1;
    for (int r = 0; r < tampon_sayisi; r++) {
        Tampon *t = &tamponlar[r];
        double ort = t->toplam_cikarilan ? t->toplam_bekleme * 1000.0 / t->toplam_cikarilan : 0;
        ekrana_yaz("  %-5s %-6d %-9ld %-10ld %-6d %-22.2f %d\n", t->ad, t->boyut,
                   t->toplam_eklenen, t->toplam_cikarilan, t->adet, ort, t->hata);
        /* Senkronizasyon doğruluğu: eklenen - çıkarılan = kalan olmalı, taşma olmamalı */
        if (t->toplam_eklenen - t->toplam_cikarilan != t->adet || t->hata != 0 ||
            t->adet < 0 || t->adet > t->boyut)
            dogru = 0;
    }

    cekisme_raporu();

    double cpu = cpu_suresi();
    int kd = kilitlenme_sayisi_al();

    ekrana_yaz("\nPerformans ozeti:\n");
    ekrana_yaz("  Verim (throughput)          : %.1f tuketim/sn  (%.1f uretim/sn)\n",
               toplam_tuketilen / sure, toplam_uretilen / sure);
    ekrana_yaz("  Ort. bloke suresi / is parc.: %.2f sn  (calisma suresinin %%%.1f'i)\n",
               toplam_bloke / is_sayisi, 100.0 * toplam_bloke / is_sayisi / sure);
    ekrana_yaz("  CPU kullanimi               : %.2f sn CPU, %%%.1f (1 cekirdek = %%100)\n",
               cpu, 100.0 * cpu / sure);
    ekrana_yaz("  Kilitlenme sayisi           : %d  (dakikada %.1f)\n", kd, kd * 60.0 / sure);
    ekrana_yaz("  Senkronizasyon kontrolu     : %s\n", dogru ?
               "BASARILI (tum tamponlarda eklenen - cikarilan = kalan, tasma yok)" :
               "HATA! tampon sayaclari tutarsiz");
    ekrana_yaz("==================================================\n");
}

int main(int argc, char *argv[])
{
    const char *ayar_dosyasi = NULL;
    const char *log_dosyasi = "calisma.log";
    int ayrintili = 0;
    Ayarlar ayar;

    /* Komut satırı argümanları */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-v") == 0)
            ayrintili = 1;
        else if (strcmp(argv[i], "-l") == 0 && i + 1 < argc)
            log_dosyasi = argv[++i];
        else if (ayar_dosyasi == NULL)
            ayar_dosyasi = argv[i];
        else {
            kullanim(argv[0]);
            return 1;
        }
    }
    if (ayar_dosyasi == NULL) {
        kullanim(argv[0]);
        return 1;
    }

    if (ayar_oku(ayar_dosyasi, &ayar) != 0)
        return 1;

    zaman_baslat();
    if (log_baslat(log_dosyasi, ayrintili) != 0)
        return 1;

    ayar_yazdir(&ayar);
    sistemi_kur(&ayar);
    kd_baslat();

    ekrana_yaz("Basladi. Olay loglari: %s\n", log_dosyasi);

    /* İş parçacıklarını başlat */
    for (int i = 0; i < is_sayisi; i++) {
        void *(*fonksiyon)(void *) = (isler[i].tur == URETICI) ? uretici_calis : tuketici_calis;
        /* pthread_create errno kullanmaz, hata kodunu doğrudan döner (perror yanlış mesaj verir) */
        int hata = pthread_create(&isler[i].tid, NULL, fonksiyon, &isler[i]);
        if (hata != 0) {
            fprintf(stderr, "HATA: %s is parcacigi olusturulamadi: %s\n", isler[i].ad, strerror(hata));
            baslatilanlari_durdur(i);
            log_kapat();
            return 1;
        }
    }
    pthread_t izleyici;
    int hata = pthread_create(&izleyici, NULL, kilitlenme_izleyici, NULL);
    if (hata != 0) {
        fprintf(stderr, "HATA: kilitlenme izleyicisi olusturulamadi: %s\n", strerror(hata));
        baslatilanlari_durdur(is_sayisi);
        log_kapat();
        return 1;
    }


    /* Ana iş parçacığı sadece süreyi bekler (Ctrl+C ile erken bitirilebilir) */
    signal(SIGINT, ctrl_c);
    for (int s = 0; s < ayar.sure_sn && calisiyor; s++)
        sleep(1);
    calisiyor = 0;

    ekrana_yaz("[%9.3f] Sure doldu, is parcaciklari durduruluyor...\n", gecen_sure());
    for (int i = 0; i < is_sayisi; i++)
        pthread_join(isler[i].tid, NULL);
    pthread_join(izleyici, NULL);

    /* Ölçümler için tüm iş parçacıkları durduktan sonraki süreyi kullanıyoruz */
    double sure = gecen_sure();

    sonuclari_yazdir(sure);

    for (int r = 0; r < tampon_sayisi; r++)
        tampon_yok_et(&tamponlar[r]);
    log_kapat();
    return 0;
}
