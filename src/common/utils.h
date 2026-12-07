/*
 * utils.h
 * Zaman ölçme, bekleme ve loglama için yardımcı fonksiyonlar.
 */
#ifndef UTILS_H
#define UTILS_H

#include <time.h>

/* Programın başlangıç zamanını kaydeder (main içinde bir kez çağrılır) */
void zaman_baslat(void);

/* Program başından beri geçen süre (saniye, ondalıklı) */
double gecen_sure(void);

/* ms milisaniye bekler. sleep() saniye cinsinden çalıştığı için nanosleep kullanıldı */
void ms_bekle(int ms);

/* Şu anki zamana ms ekleyip ts'ye yazar (sem_timedwait / mutex_timedlock için) */
void zaman_ekle(struct timespec *ts, int ms);

/* Log dosyasını açar. ayrintili=1 ise loglar ekrana da basılır */
int log_baslat(const char *dosya_adi, int ayrintili);
void log_kapat(void);

/* Zaman damgalı log satırı yazar (log dosyasına, -v verilmişse ekrana da) */
void log_yaz(const char *format, ...);

/* Hem ekrana hem log dosyasına yazar (özet, uyarı, kilitlenme raporu vb.) */
void ekrana_yaz(const char *format, ...);

#endif
