#!/bin/bash
bash /mnt/c/SGO_Work/sgo-os/build.sh 2>&1 | grep -E -A2 'warning|error' | head
bash /mnt/c/SGO_Work/sgo-os/tests/test_ui_rhos.sh > /dev/null 2>&1
python3 - <<'EOF'
import cv2
img = cv2.imread('/mnt/c/SGO_Work/shots/rhos/r06b_liberar_play_store.png')
d, _, _ = cv2.QRCodeDetector().detectAndDecode(img[150:460, 290:600])
print('QR na tela:', d or '(não lido)')
EOF
