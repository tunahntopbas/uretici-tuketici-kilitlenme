/*
 * utils.c
 * Zaman ve loglama fonksiyonları.
 * Birden fazla iş parçacığı aynı anda log yazabileceği için
 * log dosyasına yazma işlemi ayrı bir mutex ile korunuyor.
 */
#include <stdio.h>
#include <stdarg.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include "utils.h"

static struct timespec baslangic;
static FILE *log_dosyasi = NULL;
static int ekrana_da_yaz = 0;
static pthread_mutex_t log_kilidi = PTHREAD_MUTEX_INITIALIZER;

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

/*
 * ms milisaniye bekler.
 * Yönergedeki sleep() saniye hassasiyetinde çalıştığı için milisaniyelik
 * beklemelerde POSIX nanosleep kullanılıyor (usleep artık eskimiş kabul ediliyor).
 * Bekleme bir sinyalle (örn. Ctrl+C) yarıda kesilirse nanosleep -1 döner ve
 * errno = EINTR olur; bu durumda kalan süre kadar tekrar beklenir.
 */
void ms_bekle(int ms)
{
    struct timespec istek, kalan;

    if (ms <= 0)
        return;
    istek.tv_sec = ms / 1000;
    istek.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&istek, &kalan) == -1 && errno == EINTR)
        istek = kalan;
}

void zaman_ekle(struct timespec *ts, int ms)
{
    /* timedwait fonksiyonları mutlak zaman (CLOCK_REALTIME) istiyor */
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_nsec += (long)ms * 1000000L;
    while (ts->tv_nsec >= 1000000000L) {
        ts->tv_sec++;
        ts->tv_nsec -= 1000000000L;
    }
}

int log_baslat(const char *dosya_adi, int ayrintili)
{
    log_dosyasi = fopen(dosya_adi, "w");
    if (log_dosyasi == NULL) {
        perror("log dosyasi acilamadi");
        return -1;
    }
    ekrana_da_yaz = ayrintili;
    return 0;
}

void log_kapat(void)
{
    if (log_dosyasi != NULL) {
        fclose(log_dosyasi);
        log_dosyasi = NULL;
    }
}

void log_yaz(const char *format, ...)
{
    va_list args;
    double t = gecen_sure();

    pthread_mutex_lock(&log_kilidi);

    if (log_dosyasi != NULL) {
        fprintf(log_dosyasi, "[%9.3f] ", t);
        va_start(args, format);
        vfprintf(log_dosyasi, format, args);
        va_end(args);
        fprintf(log_dosyasi, "\n");
    }
    if (ekrana_da_yaz) {
        printf("[%9.3f] ", t);
        va_start(args, format);
        vprintf(format, args);
        va_end(args);
        printf("\n");
    }

    pthread_mutex_unlock(&log_kilidi);
}

void ekrana_yaz(const char *format, ...)
{
    va_list args;

    pthread_mutex_lock(&log_kilidi);

    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    fflush(stdout);

    if (log_dosyasi != NULL) {
        va_start(args, format);
        vfprintf(log_dosyasi, format, args);
        va_end(args);
    }

    pthread_mutex_unlock(&log_kilidi);
}
