#!/bin/bash
# Encodes several texts with the RhOS QR encoder and decodes them back with OpenCV's QR detector.
S=/mnt/c/SGO_Work/sgo-os; T=~/sgo-os-build/qrtest; mkdir -p $T
gcc -O2 -I$S/src -o $T/qr $S/tests/test_qr.c $S/src/sgo_qr.c || exit 1
P=0; F=0
for t in "https://www.google.com/android/uncertified" "RhOS" "3918273645012345678" "https://github.com/" "Rholow OS 1.0 - teste de QR com texto mais longo para a versao 5 do codigo"; do
  $T/qr "$t" $T/q.pgm > $T/info || { echo "FALHOU ao codificar: $t"; F=$((F+1)); continue; }
  got=$(python3 -c "import cv2,sys; img=cv2.imread('$T/q.pgm',0); d,_,_=cv2.QRCodeDetector().detectAndDecode(img); print(d)")
  if [ "$got" = "$t" ]; then P=$((P+1)); echo "ok  $(cat $T/info): $t"; else F=$((F+1)); echo "FALHOU $(cat $T/info): esperado '$t' lido '$got'"; fi
done
echo "TESTES QR: $P ok, $F falhas"
