/*
 * deadlock.h
 * Kilitlenme (deadlock) tespit modülü.
 *
 * Tamponların kilitleri "kaynak" olarak düşünülür. Her kilit alma/bırakma
 * işlemi bu modül üzerinden yapılır, böylece hangi iş parçacığının hangi
 * kilidi tuttuğu ve hangisini beklediği her an bilinir (kaynak tahsis tablosu).
 * Ayrı bir izleyici iş parçacığı bu tablodan bekleme grafiğini (wait-for graph)
 * kurar ve içinde döngü arar.
 */
#ifndef DEADLOCK_H
#define DEADLOCK_H

#include "sistem.h"

void kd_baslat(void);

/* Tamponun kilidini alır. 0: alındı, -1: kurban seçildi ya da program bitiyor */
int kilit_al(IsParcacigi *ip, Tampon *t);
void kilit_birak(IsParcacigi *ip, Tampon *t);

/* Semafor beklemelerini de kaydediyoruz (bloke iş parçacığı tespiti için) */
void bekleme_basladi(int is_no, int tampon_no, int ne_bekleniyor);
void bekleme_bitti(int is_no);

/* İzleyici iş parçacığının fonksiyonu */
void *kilitlenme_izleyici(void *arg);

int kilitlenme_sayisi_al(void);

/* Program sonunda kaynak çekişmesi tablosunu basar */
void cekisme_raporu(void);

#endif
