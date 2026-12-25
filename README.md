# Üretici-Tüketici Sistemi ve Kilitlenme Tespiti

İşletim Sistemleri 2026-2027 Güz dönem projesi.

Paylaşılan sınırlı tamponlar üzerinde çalışan çok sayıda üretici ve tüketici iş parçacığı,
mutex + semafor ile senkronizasyon, bekleme grafiği (wait-for graph) ile kilitlenme tespiti
ve performans ölçümleri.

## Derleme

```
make
```

`uretici_tuketici` adında çalıştırılabilir dosya oluşur. Linux (gcc, pthread) gerekir.
`make clean` ile derleme çıktıları silinir.

Hata ayıklama için:

```
make debug                                        # -g ve ThreadSanitizer ile uretici_tuketici_debug
./uretici_tuketici_debug config/ornek.txt         # veri yarışı varsa ekrana WARNING basar
valgrind --leak-check=full ./uretici_tuketici config/ornek.txt   # bellek kontrolü
```

## Çalıştırma

```
./uretici_tuketici <yapilandirma_dosyasi> [-v] [-l log_dosyasi]
```

| Seçenek | Açıklama |
|---|---|
| `-v` | Tüm olay loglarını ekrana da yazar (varsayılan: sadece log dosyasına) |
| `-l dosya` | Log dosyasının adı (varsayılan: `calisma.log`) |

Örnekler:

```
make run                                   # config/ornek.txt ile 20 sn çalışır
./uretici_tuketici config/ornek.txt -v     # tüm logları ekranda görmek için
make deneyler                              # 5 deneyi sırayla çalıştırır (~7 dk)
```

Program süre dolmadan Ctrl+C ile durdurulursa da sonuçları yazdırıp çıkar.

Ekrana sadece önemli bilgiler basılır: yapılandırma özeti, 5 saniyede bir durum satırı,
kilitlenme raporları, uzun süre bloke kalan iş parçacığı uyarıları ve program sonunda
ölçüm sonuçları. Her kilit alma/bırakma, üretme ve tüketme olayı log dosyasına yazılır.

## Yapılandırma dosyası

Ödevde verilen biçim kullanılıyor:

```
A[22]        // A tamponu, boyutu 22
B[12]
t:20         // çalışma süresi (sn)

P1>A         // P1, A'ya üretir
A>C1         // C1, A'dan tüketir
B>C3>A       // C3, B'den tüketir ve A'ya üretir

P1:2         // P1 her 2 ms'de bir üretir
C1:2         // C1 her tüketimden sonra 2 ms işlem yapar
kilitlenme:1 // (ek) dönüştürücüler kilitleri tutarak alır -> kilitlenme oluşabilir
```

- `//` sonrası yorumdur, boşluklar önemsizdir.
- İş parçacığı adları `P` veya `C` harfi + rakamdır, diğer adlar tampon kabul edilir.
- En az 3 iş parçacığı olmalıdır. Eksik/hatalı satırda program satır numarasıyla hata verir.
- Aynı iş parçacığı iki kez tanımlanamaz, üretici adları `P`, tüketici adları `C` ile başlar,
  `A>C1>A` gibi aynı tampondan okuyup aynı tampona yazan tanım kabul edilmez.

`config/` klasöründeki dosyalar:

| Dosya | İçerik |
|---|---|
| `ornek.txt` | Ödevdeki örnek yapılandırma |
| `deney1.txt` | Düşük yük: 2 üretici, 2 tüketici, A[6] |
| `deney2.txt` | Yüksek yük: 10 üretici, 10 tüketici, A[20] |
| `deney3.txt` | Kilitlenme: 4 üretici, 5 tüketici, A[5] B[5], kilitler zıt sırada |
| `deney3_guvenli.txt` | Deney 3 ile aynı yapı, güvenli modda (karşılaştırma için) |
| `deney4.txt` | Darboğaz: 4 üretici (50 ms), 10 tüketici (10 ms), A[5] |
| `deney5.txt` | Döngüsel bağımlılık: A→B ve B→A dönüştürücüler |
| `deney5_kilitlenme.txt` | Deney 5, kilitlenme modunda (ek) |

## Dizin yapısı

```
├── Makefile
├── README.md
├── config/            yapılandırma dosyaları
├── ciktilar/          terminal çıktıları (deneyX.txt) ve log dosyalarının ilk 3000 satırı (deneyX_log_ornek.txt)
├── docs/REPORT.pdf    teknik rapor
└── src/
    ├── main.c         argümanlar, iş parçacıklarını başlatma, sonuç raporu
    ├── config.c/.h    yapılandırma dosyası ayrıştırıcısı
    ├── buffer.c/.h    sınırlı dairesel tampon + semafor beklemesi
    ├── producer.c     üretici iş parçacığı
    ├── consumer.c     tüketici ve dönüştürücü (tüketip üreten) iş parçacıkları
    ├── deadlock.c/.h  kilit takibi, bekleme grafiği, kilitlenme/bloke/çekişme tespiti
    ├── sistem.h       ortak yapı ve global değişkenler
    └── common/
        ├── utils.c    zaman ölçümü ve thread-safe loglama
        └── utils.h
```

## Kısaca nasıl çalışıyor

- **Tampon:** dairesel dizi. `bos_yer` semaforu (başlangıç = boyut), `dolu_yer` semaforu
  (başlangıç = 0) ve diziyi koruyan bir mutex. Üretici `bos_yer` bekler, tüketici `dolu_yer` bekler.
- **Kilitler:** tamponların mutex'leri `kilit_al` / `kilit_birak` fonksiyonlarıyla alınır.
  Bu fonksiyonlar hangi iş parçacığının hangi kilidi tuttuğunu ve beklediğini bir tabloya yazar.
- **Kilitlenme izleyicisi:** ayrı bir iş parçacığı her 100 ms'de bu tablodan bekleme grafiğini
  kurar (X, Y'nin tuttuğu kilidi bekliyorsa X → Y) ve döngü arar. Döngü bulunursa ekrana
  raporlar ve döngüden bir kurban seçer; kurban kilitlerini bırakıp işlemi tekrar dener.
  Ayrıca 2 sn'den uzun bekleyen iş parçacıklarını (bloke) ve kilit çekişmesini raporlar.
  Tüm iş parçacıkları bloke olursa (tamponlar üzerinden döngüsel bekleme) bunu ayrıca bildirir.
- **Güvenli mod / kilitlenme modu:** güvenli modda bir iş parçacığı aynı anda tek kilit tutar,
  bu yüzden kilitlenme oluşmaz. Kilitlenme modunda dönüştürücüler giriş kilidini tutarken çıkış
  kilidini ister; A→B ve B→A çalışanlar kilitleri zıt sırada aldığı için kilitlenme oluşur.
