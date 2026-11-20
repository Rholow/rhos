#!/bin/bash
# Compila o RhOS 2.0 (binarios, modulos, initramfs) e mostra avisos
cd /mnt/c/SGO_Work/sgo-os
bash build.sh 2>&1 | grep -vE "^(-|total|d)" | grep -E "warning|error|initramfs|modules|sgo-|SHA|\.sgo" | head -60
ls -la ~/sgo-os-build/modules ~/sgo-os-build/bin
