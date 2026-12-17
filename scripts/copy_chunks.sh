#!/bin/bash
# Копирование образа eMMC кусками по 1 ГБ (устойчиво к обрывам Wi-Fi).
# Исходник на боксе: /root/ddbr/emmc.img.gz (проверен gzip -t = OK).
set -u
BOX=root@192.168.1.193
SRC=/root/ddbr/emmc.img.gz
DEST="/media/admin/D/dist/bak/x96/backup/x96max-emmc-2026-12-14.img.gz"
CHUNK_MB=1024
TMP="/media/admin/D/dist/bak/x96/backup/parts"

mkdir -p "$TMP"
SIZE=$(ssh -o BatchMode=yes "$BOX" "stat -c%s $SRC")
TOTAL=$(( (SIZE + CHUNK_MB*1024*1024 - 1) / (CHUNK_MB*1024*1024) ))
echo "размер: $SIZE, кусков: $TOTAL"

for i in $(seq 0 $((TOTAL-1))); do
    P="$TMP/part_$(printf %03d $i)"
    skip=$((i * CHUNK_MB * 1024 * 1024))
    expected=$(( SIZE - skip ))
    [ "$expected" -gt $((CHUNK_MB*1024*1024)) ] && expected=$((CHUNK_MB*1024*1024))
    # уже есть и верного размера?
    if [ -f "$P" ] && [ "$(stat -c%s "$P")" = "$expected" ]; then
        echo "кусок $i уже есть"
        continue
    fi
    ok=0
    for attempt in 1 2 3 4; do
        echo "кусок $i (попытка $attempt)..."
        ssh -o BatchMode=yes "$BOX" \
            "dd if=$SRC bs=1M skip=$((skip/1048576)) count=$((expected/1048576)) status=none" \
            > "$P" 2>/dev/null
        got=$(stat -c%s "$P" 2>/dev/null || echo 0)
        if [ "$got" = "$expected" ]; then ok=1; break; fi
        echo "  недокачано: $got из $expected"
        sleep 3
    done
    [ "$ok" = "1" ] || { echo "ОШИБКА: кусок $i не скачался"; exit 1; }
done

echo "склейка..."
cat $(for i in $(seq 0 $((TOTAL-1))); do printf "%s/part_%03d " "$TMP" "$i"; done) > "$DEST"
echo "проверка gzip..."
gzip -t "$DEST" && echo "GZIP OK — файл цел" || { echo "GZIP BAD"; exit 1; }
ls -lh "$DEST"
sha256sum "$DEST" | tee "$DEST.sha256"
