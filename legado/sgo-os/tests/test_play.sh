#!/bin/bash
# Native store backend (runtime play-cli) against a local fake of Google's servers that speaks the same protocol
# (protobuf encoded here by an independent encoder). Checks: account + token read from the container's
# AccountManager db (row only in the WAL file, like a live Android), auth form (container GSF ID, Play signature),
# Bearer token + device id on every Play call, search with apps nested in clusters, details, purchase + delivery,
# base + split download with SHA-256 check, progress 100, "pending" for sgo-android, corrupted file rejected.
# What it CANNOT prove: that Google accepts these requests (needs the user's account on the console).
set -u
S=$(cd "$(dirname "$0")/.." && pwd); W=$(mktemp -d); PC=$S/runtime/linux/usr/lib/sgo/play-cli
pass=0; fail=0; ok() { echo "ok: $1"; pass=$((pass+1)); }; no() { echo "FALHOU: $1"; fail=$((fail+1)); }
mkdir -p $W/src $W/state
python3 - "$W" <<'EOF'
import sqlite3, sys
w = sys.argv[1]
con = sqlite3.connect(w + "/src/accounts.db"); con.execute("PRAGMA journal_mode=WAL")
con.execute("CREATE TABLE accounts (_id INTEGER PRIMARY KEY, name TEXT NOT NULL, type TEXT NOT NULL, password TEXT, previous_name TEXT, last_password_entry_time_millis_epoch INTEGER)")
con.execute("INSERT INTO accounts (name,type,password) VALUES ('outra@exemplo.com','com.whatsapp',NULL)")
con.execute("INSERT INTO accounts (name,type,password) VALUES ('usuario@gmail.com','com.google','aas_et/MASTERTOKEN')")
con.commit()
import shutil; shutil.copyfile(w + "/src/accounts.db", w + "/src/accounts.db.snap"); shutil.copyfile(w + "/src/accounts.db-wal", w + "/src/accounts.db-wal.snap")
con.close()
shutil.move(w + "/src/accounts.db.snap", w + "/src/accounts.db"); shutil.move(w + "/src/accounts.db-wal.snap", w + "/src/accounts.db-wal")
EOF
echo 4171523599118012345 > $W/src/gsf_id
printf 'ro.product.device=nx\nro.product.model=Switch\nro.build.version.sdk=35\nro.build.version.release=15\n' > $W/src/build.prop
cat > $W/fake.py <<'EOF'
import base64, hashlib, http.server, io, struct, sys, urllib.parse
PORT = [0]
def vi(n):
    o = b""
    while True:
        b = n & 0x7F; n >>= 7
        o += bytes([b | (0x80 if n else 0)])
        if not n: return o
def f(num, v):
    if isinstance(v, int): return vi(num << 3) + vi(v)
    if isinstance(v, str): v = v.encode()
    return vi(num << 3 | 2) + vi(len(v)) + v
def f32(num, x): return vi(num << 3 | 5) + struct.pack("<f", x)
def doc(pkg, title, vc, price=0):
    app = f(1, "Dev " + title) + f(3, vc) + f(4, "1.%d" % vc) + f(9, 12345) + f(13, "1.000.000+") + f(14, pkg)
    img = f(1, 4) + f(5, "http://127.0.0.1:%d/icon/%s" % (PORT[0], pkg))
    offer = f(1, price) + f(3, "R$ 1,00" if price else "")
    rating = f(1, 1) + f32(2, 4.5) + f(3, 1234)              # aggregateRating: type, starRating (float), ratingsCount
    return f(1, pkg) + f(3, 1) + f(5, title) + f(6, "Dev " + title) + f(8, offer) + f(10, img) + f(13, f(1, app)) + f(14, rating)
def icon_png():
    from PIL import Image
    im = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
    for y in range(256):
        for x in range(512): im.putpixel((x, y), (230, 20, 20, 255))   # top half red, bottom half transparent
    b = io.BytesIO(); im.save(b, "PNG"); return b.getvalue()
ICON = icon_png()
BASE = b"APK-BASE-" * 5000; SPLIT = b"APK-SPLIT-" * 3000
H = lambda b: base64.urlsafe_b64encode(hashlib.sha256(b).digest()).decode().rstrip("=")
bad = len(sys.argv) > 2
class R(http.server.BaseHTTPRequestHandler):
    def log_message(s, *a): pass
    def out(s, b, code=200):
        s.send_response(code); s.send_header("Content-Length", str(len(b))); s.end_headers(); s.wfile.write(b)
    def chk(s):
        a = s.headers.get("Authorization"); d = s.headers.get("X-DFE-Device-Id")
        if a != "Bearer PLAYTOKEN" or d != "%x" % 4171523599118012345 or "sdk=35" not in s.headers.get("User-Agent", ""):
            s.out(b"bad headers %s %s" % (str(a).encode(), str(d).encode()), 401); return False
        return True
    def do_POST(s):
        body = urllib.parse.parse_qs(s.rfile.read(int(s.headers["Content-Length"])).decode())
        if s.path == "/auth":
            need = {"Token": "aas_et/MASTERTOKEN", "Email": "usuario@gmail.com", "app": "com.android.vending",
                    "service": "oauth2:https://www.googleapis.com/auth/googleplay", "client_sig": "38918a453d07199354f8b19af05ec6562ced5788",
                    "androidId": "%x" % 4171523599118012345}
            bad_f = [k for k, v in need.items() if body.get(k, [""])[0] != v]
            return s.out(b"Error=BadAuthentication\n" + ",".join(bad_f).encode(), 403) if bad_f else s.out(b"SID=x\nAuth=PLAYTOKEN\nExpiresInDurationSec=3600\n")
        if s.path == "/fdfe/purchase" and s.chk():
            open(sys.argv[1] + "/purchased", "w").write(body["doc"][0]); return s.out(f(1, b""))
    def do_GET(s):
        u = urllib.parse.urlparse(s.path); q = urllib.parse.parse_qs(u.query)
        if u.path.startswith("/apk/"):
            return s.out(BASE if u.path == "/apk/base" else (SPLIT[:-1] + b"X" if bad else SPLIT))
        if u.path.startswith("/icon/"):
            open(sys.argv[1] + "/icon_req", "a").write(u.path + "\n"); return s.out(ICON)
        if not s.chk(): return
        port = s.server.server_address[1]
        if u.path == "/fdfe/details":
            return s.out(f(1, f(2, f(4, doc(q["doc"][0], "Jogo Livre", 77)))))
        if u.path == "/fdfe/search":     # modern answer: listResponse.doc -> cluster -> child apps
            cluster = f(1, "cluster") + f(3, 46) + f(11, doc("com.exemplo.um", "Um", 3)) + f(11, doc("com.exemplo.dois", "Dois", 5, 1990000))
            return s.out(f(1, f(1, f(2, cluster))))
        if u.path == "/fdfe/delivery":
            dd = f(1, len(BASE)) + f(3, "http://127.0.0.1:%d/apk/base" % port) + f(19, H(BASE)) + \
                 f(15, f(1, "config.arm64_v8a") + f(2, len(SPLIT)) + f(5, "http://127.0.0.1:%d/apk/split" % port) + f(9, H(SPLIT)))
            return s.out(f(1, f(21, f(1, 1) + f(2, dd))))
        s.out(b"?", 404)
srv = http.server.HTTPServer(("127.0.0.1", 0), R); PORT[0] = srv.server_address[1]
open(sys.argv[1] + "/port", "w").write(str(srv.server_address[1])); srv.serve_forever()
EOF
python3 $W/fake.py $W & FP=$!; sleep 1; PORT=$(cat $W/port)
run() { env RHOS_PLAY_SRC=$W/src RHOS_PLAY_STATE=$W/state RHOS_PLAY_AUTH_URL=http://127.0.0.1:$PORT/auth RHOS_PLAY_FDFE=http://127.0.0.1:$PORT/fdfe python3 $PC "$@"; }
run selftest com.exemplo.livre > $W/st.log 2>&1 && ok "selftest completo" || no "selftest: $(tail -3 $W/st.log)"
grep -q "conta do Android encontrada: usu\*\*\*" $W/st.log && ok "conta lida do banco do Android (linha só no WAL; e-mail não vai inteiro para o log)" || no "conta: $(head -2 $W/st.log)"
grep -q "token do Play obtido" $W/st.log && ok "troca do token com ID do contêiner e assinatura da Play Store" || no "auth"
[ "$(stat -c %a $W/state/auth)" = 600 ] && ok "token guardado só para o dono (0600)" || no "permissão do token"
ls $W/state | grep -q '^tmp' && no "cópia temporária do banco ficou" || ok "cópia temporária do banco apagada"
run search jogo > /dev/null 2>&1; n=$(wc -l < $W/state/search.tsv 2>/dev/null || echo 0)
[ "$n" = 2 ] && ok "busca: 2 apps dentro de um cluster ($(cut -f1,2,6 $W/state/search.tsv | tr '\n\t' '; '))" || no "busca: $n linhas"
grep -q "com.exemplo.dois.*R\$ 1,00" $W/state/search.tsv && grep -q "com.exemplo.um.*Grátis" $W/state/search.tsv && ok "preço: grátis x pago" || no "preço"
grep -q "/icon/com.exemplo.um" $W/state/search.tsv && ok "ícone (imageType 4)" || no "ícone"
awk -F'\t' '$1=="com.exemplo.um" && $9=="4.5" && $10=="1.000.000+" {f=1} END {exit !f}' $W/state/search.tsv && ok "nota 4.5 (float) e 1.000.000+ downloads" || no "nota/downloads: $(head -1 $W/state/search.tsv | cut -f9,10)"
[ "$(stat -c %s $W/state/icons/com.exemplo.um.bgra 2>/dev/null)" = 262144 ] && ok "ícone convertido: 256x256 BGRA" || no "ícone .bgra ausente"
grep -q "/icon/com.exemplo.um=s256" $W/icon_req 2>/dev/null && ok "ícone pedido em 256 px (=s256)" || no "pedido do ícone: $(cat $W/icon_req 2>/dev/null)"
python3 - $W/state/icons/com.exemplo.um.bgra <<'PY' && ok "ícone: cor certa (BGRA) e transparência sobre a cor do tile" || no "pixels do ícone"
import sys; d = open(sys.argv[1], "rb").read()
top = d[(10 * 256 + 10) * 4:(10 * 256 + 10) * 4 + 4]; bot = d[(240 * 256 + 10) * 4:(240 * 256 + 10) * 4 + 4]
sys.exit(0 if top[2] > 200 and top[1] < 40 and top[0] < 40 and top[3] == 255 and tuple(bot) == (43, 40, 26, 255) else 1)
PY
[ "$(cut -f1,2 $W/state/state)" = "$(printf 'ok\tusuario@gmail.com')" ] && ok "estado da conta: ok + e-mail (para a aba Loja)" || no "estado: $(cat $W/state/state)"
run status > /dev/null 2>&1 && ok "status: conta pronta" || no "status falhou"
run download 'x;rm -rf /' > /dev/null 2>&1; [ $? = 64 ] && ok "nome de pacote inválido recusado (64)" || no "pacote inválido aceito"
run details com.exemplo.livre > /dev/null 2>&1 && grep -q "Jogo Livre" $W/state/details/com.exemplo.livre.tsv && ok "detalhes" || no "detalhes"
run download com.exemplo.livre > $W/dl.log 2>&1
[ -f $W/state/apk/com.exemplo.livre/base.apk ] && [ -f $W/state/apk/com.exemplo.livre/split_config.arm64_v8a.apk ] && ok "base + split baixados" || no "download: $(tail -2 $W/dl.log)"
[ "$(cat $W/purchased 2>/dev/null)" = com.exemplo.livre ] && ok "'aquisição' do app grátis antes da entrega" || no "purchase não chamado"
[ "$(cat $W/state/progress/com.exemplo.livre 2>/dev/null)" = 100 ] && ok "progresso 100" || no "progresso"
[ -f $W/state/pending/com.exemplo.livre ] && ok "marcado para instalação no Android" || no "pending"
grep -q "Jogo Livre" $W/state/meta/com.exemplo.livre.tsv 2>/dev/null && ok "nome do app guardado para a aba Loja (meta)" || no "meta"
kill $FP; python3 $W/fake.py $W bad & FP=$!; sleep 1; PORT=$(cat $W/port); rm -rf $W/state/apk
run download com.exemplo.livre > $W/dl2.log 2>&1 && no "arquivo corrompido aceito" || { grep -q "corrompido" $W/state/play.log && ok "split corrompido recusado (SHA-256)" || no "erro inesperado: $(tail -1 $W/dl2.log)"; }
[ -f $W/state/apk/com.exemplo.livre/split_config.arm64_v8a.apk ] && no "arquivo corrompido ficou com nome final" || ok "arquivo corrompido não fica como .apk"
mv $W/src/accounts.db $W/src/x; rm -f $W/state/auth
run selftest > $W/st3.log 2>&1; grep -q "contas do Android não disponíveis" $W/st3.log && ok "sem conta: mensagem clara" || no "sem conta: $(tail -1 $W/st3.log)"
run status > /dev/null 2>&1; [ "$(cut -f1 $W/state/state)" = sem-conta ] && ok "status sem conta: sem-conta (a Loja mostra 'Entrar com Google')" || no "status sem conta: $(cat $W/state/state)"
run search jogo > /dev/null 2>&1; grep -q "Entre com a sua conta Google" $W/state/last_error && ok "busca sem conta: erro legível em last_error" || no "last_error: $(cat $W/state/last_error)"
mv $W/src/x $W/src/accounts.db; kill $FP; sleep 0.5
run status > /dev/null 2>&1; [ "$(cut -f1 $W/state/state)" = sem-internet ] && ok "servidor fora do ar: sem-internet" || no "sem internet: $(cat $W/state/state)"
rm -rf $W
echo "test_play: $pass ok, $fail falhas"; [ $fail -eq 0 ]
