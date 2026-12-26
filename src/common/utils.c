/*
 * utils.c
 * Zaman ölçme, bekleme ve iş parçacığı güvenli (thread-safe) loglama.
 */
#include <stdio.h>
#include <stdarg.h>
#include <unistd.h>
#include <pthread.h>
#include "common/utils.h"

/* Program başlangıcı. İş parçacıkları başlamadan önce bir kez yazılır,
   sonra sadece okunur; bu yüzden kilit gerekmez */
static struct timespec baslangic;

/* Log dosyasını ve ekran çıktısını korur, satırlar birbirine karışmaz.
   Bu kilit tutulurken başka hiçbir kilit alınmaz */
static pthread_mutex_t log_kilidi = PTHREAD_MUTEX_INITIALIZER;
static FILE *log_dosyasi = NULL;
static int ekrana_da_bas = 0;

/* ---------- Zaman ---------- */

/* CLOCK_MONOTONIC sistem saati değişse bile geri gitmez, süre ölçmek için uygundur */
void zaman_baslat(void)
{
    clock_gettime(CLOCK_MONOTONIC, &baslangic);
}

double gecen_sure(void)
{
    struct timespec simdi;
    clock_gettime(CLOCK_MONOTONIC, &simdi);
    return (simdi.tv_sec - baslangic.tv_sec) +
           (simdi.tv_nsec - baslangic.tv_nsec) / 1e9;
}

void ms_bekle(int ms)
{
    if (ms > 0)
        usleep((useconds_t)ms * 1000);
}

/* sem_timedwait ve pthread_mutex_timedlock süre değil, CLOCK_REALTIME'a göre
   mutlak bir bitiş zamanı bekler */
void zaman_ekle(struct timespec *ts, int ms)
{
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_sec += ms / 1000;
    ts->tv_nsec += (ms % 1000) * 1000000L;
    /* tv_nsec 1 saniyeyi geçerse fazlası saniyeye aktarılır, yoksa EINVAL alınır */
    if (ts->tv_nsec >= 1000000000L) {
        ts->tv_sec++;
        ts->tv_nsec -= 1000000000L;
    }
}

/* ---------- Loglama ---------- */

/* Başarılıysa 0, dosya açılamazsa -1 döner */
int log_baslat(const char *dosya_adi, int ayrintili)
{
    FILE *f = fopen(dosya_adi, "w");
    if (f == NULL) {
        perror(dosya_adi);
        return -1;
    }

    pthread_mutex_lock(&log_kilidi);
    log_dosyasi = f;
    ekrana_da_bas = ayrintili;
    pthread_mutex_unlock(&log_kilidi);
    return 0;
}

void log_kapat(void)
{
    pthread_mutex_lock(&log_kilidi);
    if (log_dosyasi != NULL) {
        fclose(log_dosyasi);
        log_dosyasi = NULL;
    }
    pthread_mutex_unlock(&log_kilidi);
}

/* Tek bir log satırını verilen yere yazar. log_kilidi tutulurken çağrılır */
static void satir_yaz(FILE *f, double zaman, const char *format, va_list arg)
{
    fprintf(f, "[%9.3f] ", zaman);
    vfprintf(f, format, arg);
    fputc('\n', f);
}

void log_yaz(const char *format, ...)
{
    va_list arg;

    pthread_mutex_lock(&log_kilidi);
    /* Zaman kilit alındıktan sonra okunur, böylece satırlar zaman sırasında olur */
    double zaman = gecen_sure();

    /* va_list bir kez kullanılınca tükenir, her yazma için yeniden başlatılır */
    if (log_dosyasi != NULL) {
        va_start(arg, format);
        satir_yaz(log_dosyasi, zaman, format, arg);
        va_end(arg);
    }
    if (ekrana_da_bas) {
        va_start(arg, format);
        satir_yaz(stdout, zaman, format, arg);
        va_end(arg);
    }
    pthread_mutex_unlock(&log_kilidi);
}

void ekrana_yaz(const char *format, ...)
{
    va_list arg;

    pthread_mutex_lock(&log_kilidi);
    va_start(arg, format);
    vprintf(format, arg);
    va_end(arg);
    fflush(stdout);   /* çıktı tee'ye yönlendirilse de hemen görünsün */

    if (log_dosyasi != NULL) {
        va_start(arg, format);
        vfprintf(log_dosyasi, format, arg);
        va_end(arg);
        fflush(log_dosyasi);
    }
    pthread_mutex_unlock(&log_kilidi);
}
