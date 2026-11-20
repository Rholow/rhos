#!/bin/bash
f=$(find /home/usuario/sgo-steam/src -name Steam3Session.cs | head -1); echo $f
grep -nE 'public async Task RequestAppInfo|public async Task RequestPackageInfo|PICSGetProductInfo|PICSGetAccessTokens|AppInfo|steamApps|AppTokens|public .*Licenses' $f | head -40
sed -n "$(grep -n 'public async Task RequestAppInfo' $f | cut -d: -f1),+45p" $f
