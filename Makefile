# İşletim Sistemleri Dönem Projesi - Üretici/Tüketici ve Kilitlenme Tespiti

CC      = gcc
CFLAGS  = -Wall -Wextra -O2 -std=gnu11 -Isrc
LDFLAGS = -pthread

HEDEF   = uretici_tuketici
KAYNAK  = src/main.c src/config.c src/buffer.c src/producer.c \
          src/consumer.c src/deadlock.c src/common/utils.c
NESNE   = $(KAYNAK:.c=.o)

all: $(HEDEF)

$(HEDEF): $(NESNE)
	$(CC) $(CFLAGS) -o $@ $(NESNE) $(LDFLAGS)

# başlık dosyası değişince her şey yeniden derlensin
$(NESNE): $(wildcard src/*.h src/common/*.h)

%.o: %.c
	$(CC) $(CFLAGS) -pthread -c $< -o $@

# Örnek yapılandırma ile çalıştır
run: $(HEDEF)
	./$(HEDEF) config/ornek.txt

# 5 deneyi sırayla çalıştırır, çıktılar ciktilar/ klasörüne yazılır (yaklaşık 7 dk)
deneyler: $(HEDEF)
	@mkdir -p ciktilar
	@for d in deney1 deney2 deney3 deney3_guvenli deney4 deney5 deney5_kilitlenme; do \
		echo "== $$d calisiyor (60 sn) =="; \
		./$(HEDEF) config/$$d.txt -l ciktilar/$$d.log | tee ciktilar/$$d.txt; \
	done

# Hata ayıklama derlemesi: -g ile sembol bilgisi, ThreadSanitizer ile yarış durumu tespiti
debug: $(KAYNAK)
	$(CC) -Wall -Wextra -g -O1 -std=gnu11 -Isrc -fsanitize=thread -o $(HEDEF)_debug $(KAYNAK) -pthread

clean:
	rm -f $(NESNE) $(HEDEF) $(HEDEF)_debug calisma.log

.PHONY: all run deneyler debug clean
