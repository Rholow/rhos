#!/bin/bash
# (root) "Parte 2" building blocks, for real on the PC kernel:
#  1) rhos_veth: veth pair with eth0 inside another network namespace (the Android container's), host side 10.77.0.1/30;
#  2) android-net up: DHCP from dnsmasq gives eth0 10.77.0.2 + router + DNS; NAT: a server on a separate "uplink"
#     namespace (stand-in for the Wi-Fi) sees the RhOS address, not 10.77.0.2; android-net down removes everything;
#  3) rhos_freezer: cgroup v1 freezer stops a busy process completely and resumes it.
set -u
S=$(cd "$(dirname "$0")/.." && pwd); W=$(mktemp -d); pass=0; fail=0
ok() { echo "ok: $1"; pass=$((pass+1)); }; no() { echo "FALHOU: $1"; fail=$((fail+1)); }
for p in dnsmasq busybox iptables; do command -v $p > /dev/null || DEBIAN_FRONTEND=noninteractive apt-get install -y -q dnsmasq-base busybox iptables > /dev/null 2>&1; done
gcc -O1 -Wall -I$S/src -o $W/bg $S/tests/test_android_bg.c || { echo "FALHOU: compilar"; exit 1; }
AN=$S/runtime/linux/usr/lib/sgo/android-net
cleanup() { sh $AN down > /dev/null 2>&1; ip netns del rhos-uplink 2>/dev/null; ip link del rhos-up0 2>/dev/null; kill $CP 2>/dev/null; [ -n "${HP:-}" ] && kill $HP 2>/dev/null; umount $W/frz 2>/dev/null; rm -rf $W; }
trap cleanup EXIT
# "Android": a process in its own network namespace
unshare -n sleep 600 & CP=$!; sleep 0.5
# "Wi-Fi uplink": namespace with a web server at 192.0.2.1, reachable from RhOS through 192.0.2.2
ip netns add rhos-uplink; ip link add rhos-up0 type veth peer name up1; ip link set up1 netns rhos-uplink
ip addr add 192.0.2.2/24 dev rhos-up0; ip link set rhos-up0 up
ip netns exec rhos-uplink sh -c 'ip addr add 192.0.2.1/24 dev up1; ip link set up1 up; ip link set lo up'
ip netns exec rhos-uplink python3 -c '
import http.server
class H(http.server.BaseHTTPRequestHandler):
    def do_GET(s):
        s.send_response(200); s.end_headers(); s.wfile.write(("peer=%s\n" % s.client_address[0]).encode())
    def log_message(s, *a): pass
http.server.HTTPServer(("192.0.2.1", 8080), H).serve_forever()' & HP=$!
# 1)
$W/bg veth $CP && ok "veth criado" || no "rhos_veth falhou"
ip -br addr show rhos-and0 | grep -q '10.77.0.1/30' && ok "lado RhOS rhos-and0 = 10.77.0.1/30, ligado" || no "rhos-and0 sem endereço: $(ip -br addr show rhos-and0)"
nsenter -t $CP -n ip link show eth0 > /dev/null 2>&1 && ok "eth0 dentro do namespace do Android" || no "eth0 ausente no namespace"
ip link show eth0 2>/dev/null | grep -q 'veth' && no "eth0 ficou no namespace do RhOS" || ok "eth0 não aparece no RhOS"
# 2)
# exactly like on the console: "run" inside its own PID namespace (a sgo-rt session), alive while Android runs
unshare -p -f --kill-child --mount-proc sh -c "sh $AN run; echo fim" > $W/up.log 2>&1 & RP=$!; sleep 2
kill -0 $RP 2>/dev/null && ok "android-net run fica ativo dentro de uma sessão (namespace de PID) ($(head -1 $W/up.log))" || no "android-net run saiu: $(cat $W/up.log)"
cat > $W/udhcpc.sh <<'EOF'
#!/bin/sh
[ "$1" = bound ] || exit 0
ip addr add $ip/$mask dev $interface; ip route add default via $router dev $interface
echo "$ip $router $dns" > /tmp/rhos-dhcp-result
EOF
chmod +x $W/udhcpc.sh; rm -f /tmp/rhos-dhcp-result
nsenter -t $CP -n sh -c "ip link set lo up; ip link set eth0 up; busybox udhcpc -i eth0 -n -q -t 5 -s $W/udhcpc.sh" > $W/dhcp.log 2>&1
r=$(cat /tmp/rhos-dhcp-result 2>/dev/null)
[ "$r" = "10.77.0.2 10.77.0.1 10.77.0.1" ] && ok "DHCP: Android recebe 10.77.0.2, rota e DNS via 10.77.0.1" || { no "DHCP: '$r' $(tail -2 $W/dhcp.log)"; echo "    log do android-net: $(cat $W/up.log | tr '\n' ' ')"; ps -ef | grep -E 'dnsmasq' | grep -v grep | cut -c1-150; }
peer=$(nsenter -t $CP -n busybox wget -q -T 5 -O - http://192.0.2.1:8080/ 2>/dev/null)
[ "$peer" = "peer=192.0.2.2" ] && ok "NAT: o 'Wi-Fi' vê o endereço do RhOS (Android sai pela conexão do RhOS)" || no "NAT: resposta '$peer'"
kill -KILL $RP; sleep 1
if pgrep -x dnsmasq > /dev/null; then no "dnsmasq ficou vivo após o fim da sessão: $(ps -o pid,ppid,args -C dnsmasq | tail -1 | cut -c1-80) / unshare: $(ps -o pid,args -p $RP | tail -1)"; else ok "fim da sessão encerra o dnsmasq"; fi
sh $AN down > /dev/null 2>&1
ip link show rhos-and0 > /dev/null 2>&1 && no "rhos-and0 ficou após down" || ok "android-net down remove a interface"
iptables -t nat -S POSTROUTING | grep -q 10.77.0.0 && no "regra NAT ficou" || ok "android-net down remove a regra NAT"
# 3) freezer (cgroup v1)
mkdir -p $W/frz
if mount -t cgroup -o freezer cgroup $W/frz 2>/dev/null; then
  ( i=0; while :; do i=$((i+1)); echo $i > $W/count; sleep 0.05; done ) & BP=$!
  sleep 0.5; $W/bg freeze $W/frz $BP 1 && ok "congelado (FROZEN)" || no "não congelou"
  a=$(cat $W/count); sleep 1; b=$(cat $W/count)
  [ "$a" = "$b" ] && ok "processo congelado não roda ($a = $b)" || no "processo continuou ($a -> $b)"
  $W/bg freeze $W/frz $BP 0 && ok "descongelado (THAWED)" || no "não descongelou"
  sleep 1; c=$(cat $W/count); [ "$c" -gt "$b" ] && ok "processo volta a rodar ($b -> $c)" || no "não voltou ($b -> $c)"
  kill $BP; rmdir $W/frz/sgo-android 2>/dev/null
else
  echo "PULADO: este kernel não monta o freezer v1 (no Switch: CONFIG_CGROUP_FREEZER=y)"
fi
echo "test_android_bg: $pass ok, $fail falhas"; [ $fail -eq 0 ]
