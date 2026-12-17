#!/bin/bash
# Полный бэкап eMMC X96 Max на ноутбук, устойчивый к обрывам сети.
# Запуск:  bash backup_emmc.sh
# Результат: /media/admin/D/dist/x96/backup/x96max-emmc-<дата>.img.gz + .sha256
set -u
BOX=root@192.168.1.193
DEST="/media/admin/D/dist/bak/x96/backup"
DATE=$(date +%Y-%m-%d)

mkdir -p "$DEST"

echo "=== 1. Проверка связи ==="
if ! ssh -o BatchMode=yes -o ConnectTimeout=8 "$BOX" 'echo OK' >/dev/null 2>&1; then
    echo "ОШИБКА: бокс $BOX недоступен. Проверьте питание/сеть."
    exit 1
fi

echo "=== 2. Создание образа на боксе (dd + gzip) ==="
ssh -o BatchMode=yes "$BOX" '
set -e
mkdir -p /root/ddbr
IMG=/root/ddbr/emmc.img.gz
if [ -f "$IMG" ] && gzip -t "$IMG" 2>/dev/null; then
    echo "образ уже есть и цел: $(ls -lh $IMG | awk "{print \$5}")"
else
    echo "читаю eMMC (31 ГБ) и сжимаю..."
    dd if=/dev/mmcblk2 bs=4M 2>/dev/null | gzip -1 > "$IMG"
    sync
    gzip -t "$IMG" || { echo "GZIP BAD"; exit 1; }
    echo "готово: $(ls -lh $IMG | awk "{print \$5}")"
fi
sha256sum "$IMG" | tee /root/ddbr/emmc.img.gz.sha256
'

echo "=== 3. Копирование на ноутбук (с докачкой при обрыве) ==="
if ! command -v rsync >/dev/null; then
    echo "rsync не установлен локально — используем scp (без докачки)"
    scp -C "$BOX:/root/ddbr/emmc.img.gz" "$DEST/x96max-emmc-$DATE.img.gz"
else
    rsync -avP --partial --append-verify \
        "$BOX:/root/ddbr/emmc.img.gz" \
        "$DEST/x96max-emmc-$DATE.img.gz"
fi

echo "=== 4. Проверка копии ==="
gzip -t "$DEST/x96max-emmc-$DATE.img.gz" && echo "GZIP OK" || { echo "GZIP BAD — повторите копирование"; exit 1; }
sha256sum "$DEST/x96max-emmc-$DATE.img.gz" | tee "$DEST/x96max-emmc-$DATE.img.gz.sha256"
echo
echo "=== 5. Сверка с эталоном на боксе ==="
BOXHASH=$(ssh -o BatchMode=yes "$BOX" "cut -d\" \" -f1 /root/ddbr/emmc.img.gz.sha256")
LOCALHASH=$(cut -d" " -f1 "$DEST/x96max-emmc-$DATE.img.gz.sha256")
if [ "$BOXHASH" = "$LOCALHASH" ]; then
    echo "ХЕШИ СОВПАЛИ — бэкап корректен"
else
    echo "ХЕШИ РАЗОШЛИСЬ! эталон=$BOXHASH локально=$LOCALHASH"
    exit 1
fi
echo
echo "Готово. Файл: $DEST/x96max-emmc-$DATE.img.gz"
