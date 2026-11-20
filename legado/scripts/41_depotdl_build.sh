#!/bin/bash
# Builds DepotDownloader 3.4.0 + SGO mode as a self-contained linux-arm64 single binary (runs natively, no emulation).
set -euo pipefail
D=~/sgo-steam; S=$D/src/DepotDownloader; DN=$HOME/dotnet
if [ ! -x $DN/dotnet ]; then
  curl -fsSL --max-time 120 -o $D/dotnet-install.sh https://dot.net/v1/dotnet-install.sh
  bash $D/dotnet-install.sh --channel 9.0 --install-dir $DN > $D/dotnet-install.log 2>&1 || { tail $D/dotnet-install.log; exit 1; }
fi
export DOTNET_ROOT=$DN PATH=$DN:$PATH DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
cp /mnt/c/SGO_Work/sgo-os/steam/SgoMode.cs $S/SgoMode.cs
python3 -I - $S <<'EOF'
import sys, re
s = sys.argv[1]
p = f"{s}/Steam3Session.cs"; t = open(p).read()
if "SgoMode.WriteQr" not in t:
    t = t.replace('var qrCodeData = qrGenerator.CreateQrCode(challengeUrl, QRCodeGenerator.ECCLevel.L);',
                  'var qrCodeData = qrGenerator.CreateQrCode(challengeUrl, QRCodeGenerator.ECCLevel.L);\n            SgoMode.WriteQr(challengeUrl, qrCodeData);', 1)
    open(p, "w").write(t)
if "RequestAppInfoBatch" not in t:
    batch = '''        // RhOS: many apps per request (a large library is thousands of apps)
        public async Task RequestAppInfoBatch(IList<uint> appIds)
        {
            var need = appIds.Where(a => !AppInfo.ContainsKey(a)).ToList();
            if (need.Count == 0 || bAborted) return;
            var appTokens = await steamApps.PICSGetAccessTokens(need, []);
            foreach (var token_dict in appTokens.AppTokens) this.AppTokens[token_dict.Key] = token_dict.Value;
            var requests = need.Select(a => { var r = new SteamApps.PICSRequest(a); if (AppTokens.TryGetValue(a, out var tk)) r.AccessToken = tk; return r; }).ToList();
            var appInfoMultiple = await steamApps.PICSGetProductInfo(requests, []);
            foreach (var appInfo in appInfoMultiple.Results)
            {
                foreach (var app_value in appInfo.Apps) AppInfo[app_value.Value.ID] = app_value.Value;
                foreach (var app in appInfo.UnknownApps) AppInfo[app] = null;
            }
            foreach (var a in need) if (!AppInfo.ContainsKey(a)) AppInfo[a] = null;
        }

        public async Task RequestPackageInfo('''
    t = t.replace("        public async Task RequestPackageInfo(", batch, 1)
    open(p, "w").write(t)
p = f"{s}/ContentDownloader.cs"; t = open(p).read()
if "Session =>" not in t:
    t = t.replace("private static Steam3Session steam3;", "private static Steam3Session steam3;\n        public static Steam3Session Session => steam3;", 1)
    open(p, "w").write(t)
p = f"{s}/Program.cs"; t = open(p).read()
if "SgoMode.Run" not in t:
    t = t.replace('AccountSettingsStore.LoadFromFile("account.config");',
                  'AccountSettingsStore.LoadFromFile("account.config");\n\n            if (args[0].StartsWith("sgo-")) return await SgoMode.Run(args);', 1)
    open(p, "w").write(t)
for f in ("Steam3Session.cs", "ContentDownloader.cs", "Program.cs"):
    assert ("SgoMode" in open(f"{s}/{f}").read()) or f == "ContentDownloader.cs", f
print("patch ok")
EOF
cd $S
dotnet publish -c Release -r linux-arm64 --self-contained true -p:PublishSingleFile=true -p:PublishTrimmed=false -o $D/out > $D/publish.log 2>&1 || { grep -E "error" $D/publish.log | head -20; tail -5 $D/publish.log; exit 1; }
# same code for the PC (x86-64): lets the RhOS Steam mode be tested on the PC with a real account
dotnet publish -c Release -r linux-x64 --self-contained true -p:PublishSingleFile=true -p:PublishTrimmed=false -o $D/out-x64 >> $D/publish.log 2>&1 || { grep -E "error" $D/publish.log | head -20; exit 1; }
ls -l $D/out; file $D/out/DepotDownloader; sha256sum $D/out/DepotDownloader
echo DEPOTDL_DONE
