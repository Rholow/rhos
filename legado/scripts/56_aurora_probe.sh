#!/bin/bash
curl -fsSL --max-time 60 https://f-droid.org/api/v1/packages/com.aurora.store
echo
tasklist.exe 2>/dev/null | grep -i "Instalar" || echo "instalador fechado"
