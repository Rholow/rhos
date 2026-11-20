#!/bin/bash
# RhOS 2.6 Steam flow of steam-cli with a fake DepotDownloader / Proton / Steam store (plain bash, no chroot):
#  download ok (100%, installed, status cleared, last-install.log), reasons of a stopped download (no space,
#  connection, licence, no internet), resume never moves the bar back, pause (interface writes "pausado" and kills
#  the job group: the status stays), reason of a game that closed (missing DLL, crash, normal exit),
#  store details for the game page (description without HTML, genres, date, publisher, metacritic, disk).
set -u
S=$(cd "$(dirname "$0")/.." && pwd); SC=$S/runtime/linux/usr/lib/sgo
pass=0; fail=0; ok() { echo "ok: $1"; pass=$((pass+1)); }; no() { echo "FALHOU: $1"; fail=$((fail+1)); }
T=$(mktemp -d); mkdir -p $T/usr/lib/sgo $T/root/.sgo-steam $T/opt/proton-arm
D=$T/root/.sgo-steam
sed -e "s#DL=/opt/sgo-steam/DepotDownloader#DL=$T/fakedl#; s#/root/#$T/root/#g; s#=/root/games#=$T/root/games#" \
    -e "s#/usr/lib/sgo/#$T/usr/lib/sgo/#g; s#\"/opt/\$1\"#\"$T/opt/\$1\"#" $SC/steam-cli > $T/steam-cli
cp $SC/dotnet_env $SC/steam-details $T/usr/lib/sgo/
printf '#!/bin/sh\n[ -e %s/noclock ] && exit 1; exit 0\n' $T > $T/usr/lib/sgo/clock-sync; chmod +x $T/usr/lib/sgo/clock-sync
echo conta > $D/account
cat > $T/fakedl <<EOF
#!/bin/bash
case "\${FAKE:-ok}" in
  ok)      for p in 5 37 81 100; do echo " \$p.00% depot/file\$p.bin"; done; echo "Total downloaded: 1000 bytes"; exit 0 ;;
  space)   echo " 12.00% a.bin"; echo "Error: No space left on device : 'a.bin'" >&2; exit 1 ;;
  net)     echo " 3.00% a.bin"; echo "Unable to connect to Steam3: timed out" >&2; exit 1 ;;
  lic)     echo "App 999 (Jogo) is not available from this account." >&2; exit 1 ;;
  resume)  echo " 10.00% b.bin"; echo " 55.00% c.bin"; exit 1 ;;
  slow)    echo " 20.00% a.bin"; sleep 30; exit 0 ;;
esac
EOF
chmod +x $T/fakedl
run() { bash $T/steam-cli "$@" > $T/out 2>&1; }
FAKE=ok run install 100 windows; rc=$?
[ $rc = 0 ] && [ "$(cat $D/progress/100)" = 100 ] && [ "$(cat $D/installed/100)" = windows ] && ok "download ok: 100%, instalado" || no "download ok: rc=$rc $(cat $T/out)"
[ ! -e $D/status/100 ] && [ -s $D/last-install.log ] && ok "estado limpo e log do último download guardado" || no "status/last-install"
FAKE=space run install 101 windows; [ "$(cat $D/status/101)" = "erro: sem espaço no cartão" ] && [ "$(cat $D/progress/101)" = 12 ] && ok "motivo: sem espaço (e o % fica: 12)" || no "sem espaço: $(cat $D/status/101 2>&1)"
FAKE=net run install 102 windows; grep -q "conexão com a Steam caiu" $D/status/102 && ok "motivo: conexão caiu" || no "conexão: $(cat $D/status/102)"
FAKE=lic run install 103 windows; grep -q "não tem acesso a este jogo" $D/status/103 && ok "motivo: conta sem acesso" || no "licença: $(cat $D/status/103)"
touch $T/noclock; FAKE=ok run install 104 windows; rc=$?; rm -f $T/noclock
[ $rc = 3 ] && grep -q "sem internet" $D/status/104 && ok "sem internet: para na hora com motivo (rc 3)" || no "sem internet: rc=$rc $(cat $D/status/104 2>&1)"
echo 40 > $D/progress/105; FAKE=resume run install 105 windows
[ "$(cat $D/progress/105)" = 55 ] && ok "retomada: a barra não volta (40 -> 55, ignorou 10)" || no "retomada: $(cat $D/progress/105)"
grep -q "linux" $D/status/105.os || [ "$(cat $D/status/105.os)" = windows ] && ok "sistema do download guardado para o Retomar" || no "status.os"
# pause: the interface writes "pausado" then kills the job's process group
FAKE=slow setsid bash $T/steam-cli install 106 windows > /dev/null 2>&1 & P=$!
for i in $(seq 1 30); do [ "$(cat $D/progress/106 2>/dev/null)" = 20 ] && break; sleep 0.2; done
echo pausado > $D/status/106; kill -TERM -$P 2>/dev/null; sleep 1; kill -KILL -$P 2>/dev/null; wait $P 2>/dev/null
[ "$(cat $D/status/106)" = pausado ] && [ "$(cat $D/progress/106)" = 20 ] && ok "pausar: estado 'pausado' e 20% mantidos" || no "pausa: $(cat $D/status/106) $(cat $D/progress/106)"
pgrep -f "fakedl" > /dev/null && no "processo do download ficou vivo" || ok "pausar encerra o downloader inteiro"
# reason a game closed
mkdir -p $T/root/games/200 $D/runner; touch $T/root/games/200/jogo.exe; printf '200\tJogo\twindows\tjogo.exe\t\n' > $D/library.tsv
echo windows > $D/installed/200; echo proton-arm > $D/runner/200
cat > $T/opt/proton-arm/proton <<'EOF'
import os, sys, time
m = os.environ.get("FAKEGAME", "dll")
if m == "dll": print("0024:err:module:import_dll Library d3dx9_43.dll (which is needed by L\"C:\\\\jogo.exe\") not found"); sys.exit(5)
if m == "crash": print("wine: Unhandled page fault on read access to 0000000000000000"); sys.exit(1)
sys.exit(0)
EOF
FAKEGAME=dll run run 200; [ "$(cut -f4 $D/last-result)" = "falta a biblioteca d3dx9_43.dll do Windows" ] && ok "jogo fechou: falta DLL (motivo legível)" || no "motivo dll: $(cat $D/last-result 2>&1)"
grep -q "import_dll" $D/last-run.log && ok "saída do jogo guardada (last-run.log)" || no "last-run.log vazio"
FAKEGAME=crash run run 200; grep -q "travou dentro do emulador" $D/last-result && ok "jogo fechou: travou no emulador" || no "motivo crash: $(cat $D/last-result)"
FAKEGAME=ok run run 200; [ "$(cut -f2 $D/last-result)" = 0 ] && grep -q "fechado normalmente" $D/last-result && ok "saída normal: rc 0" || no "rc 0: $(cat $D/last-result)"
grep -q 'WINEDEBUG=fixme-all' $T/steam-cli && ok "erros do Wine ficam no log (WINEDEBUG=fixme-all)" || no "WINEDEBUG"
# store details for the game page
cat > $T/store.py <<'EOF'
import http.server, json, sys, urllib.parse
class R(http.server.BaseHTTPRequestHandler):
    def log_message(s, *a): pass
    def do_GET(s):
        q = urllib.parse.parse_qs(urllib.parse.urlparse(s.path).query); a = q["appids"][0]
        assert q.get("l") == ["brazilian"]
        d = {a: {"success": a == "435790", "data": {"name": "10 Second Ninja X", "short_description": "Um jogo de <b>plataforma</b> &amp; velocidade.<br>Dez segundos!",
             "genres": [{"description": "Ação"}, {"description": "Indie"}], "release_date": {"date": "19 jul. 2016"},
             "publishers": ["Curve Digital"], "metacritic": {"score": 80},
             "pc_requirements": {"minimum": "<strong>Mínimos:</strong><ul><li>Armazenamento: 2 GB de espaço disponível</li></ul>"}}}}
        b = json.dumps(d).encode(); s.send_response(200); s.send_header("Content-Length", str(len(b))); s.end_headers(); s.wfile.write(b)
srv = http.server.HTTPServer(("127.0.0.1", 0), R); open(sys.argv[1], "w").write(str(srv.server_address[1])); srv.serve_forever()
EOF
python3 $T/store.py $T/port & SP=$!; sleep 1
RHOS_STEAM_STORE=http://127.0.0.1:$(cat $T/port)/api run details 435790
IFS=$'\t' read -r d g dt pub mc disk < $D/details/435790.tsv
[ "$d" = "Um jogo de plataforma & velocidade. Dez segundos!" ] && ok "descrição sem HTML: $d" || no "descrição: $d"
[ "$g" = "Ação, Indie" ] && [ "$dt" = "19 jul. 2016" ] && [ "$pub" = "Curve Digital" ] && [ "$mc" = 80 ] && [ "$disk" = 2048 ] && ok "gêneros, data, publicadora, metacritic 80, disco 2048 MB" || no "campos: $g|$dt|$pub|$mc|$disk"
RHOS_STEAM_STORE=http://127.0.0.1:$(cat $T/port)/api run details 123; [ "$(tr -d '\t\n' < $D/details/123.tsv)" = "" ] && ok "jogo sem página na loja: linha vazia (não trava)" || no "sem página"
kill $SP; rm -rf $T
echo "test_steam_flow: $pass ok, $fail falhas"; [ $fail -eq 0 ]
