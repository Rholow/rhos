// This file is subject to the terms and conditions defined
// in file 'LICENSE', which is part of this source code package.

// SGO mode for DepotDownloader (GPL-2.0, same license as DepotDownloader).
//   sgo-login   <statedir>            QR login; the QR matrix is written to <statedir>/qr.txt for the SGO interface to draw;
//                                     on success <statedir>/account holds the account name (token kept by DepotDownloader)
//   sgo-library <statedir> <account>  writes <statedir>/library.tsv: appid, name, oslist, windows exe, linux exe
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using SteamKit2;

namespace DepotDownloader
{
    static class SgoMode
    {
        static void State(string dir, string s) => File.WriteAllText(Path.Combine(dir, "state"), s + "\n");

        public static async Task<int> Run(string[] args)
        {
            var dir = args.Length > 1 ? args[1] : ".";
            Directory.CreateDirectory(dir);
            ContentDownloader.Config.RememberPassword = true;
            if (args[0] == "sgo-login")
            {
                Environment.SetEnvironmentVariable("SGO_QR_FILE", Path.Combine(dir, "qr.txt"));
                ContentDownloader.Config.UseQrCode = true;
                State(dir, "qr");
                if (!ContentDownloader.InitializeSteam3(null, null)) { State(dir, "erro login"); return 2; }
                var name = AccountSettingsStore.Instance.LoginTokens.Keys.LastOrDefault() ?? "";
                File.WriteAllText(Path.Combine(dir, "account"), name + "\n");
                State(dir, "ok " + name);
                ContentDownloader.ShutdownSteam3();
                return 0;
            }
            if (args[0] == "sgo-library" && args.Length > 2)
            {
                State(dir, "biblioteca");
                if (!ContentDownloader.InitializeSteam3(args[2], null)) { State(dir, "erro login"); return 2; }
                var s = ContentDownloader.Session;
                // the license list arrives in its own callback a moment after the logon (RhOS 2.0.1 test:
                // reading it right away threw "Value cannot be null")
                for (int i = 0; i < 300 && s.Licenses == null; i++) await Task.Delay(100);
                if (s.Licenses == null) { State(dir, "erro licencas"); ContentDownloader.ShutdownSteam3(); return 3; }
                var pkgs = s.Licenses.Select(l => l.PackageID).Distinct().ToList();
                await s.RequestPackageInfo(pkgs);
                var apps = new SortedSet<uint>();
                foreach (var p in pkgs)
                {
                    if (!s.PackageInfo.TryGetValue(p, out var pi) || pi == null) continue;
                    foreach (var a in pi.KeyValues["appids"].Children) apps.Add(a.AsUnsignedInteger());
                }
                var lines = new List<string>();
                int n = 0, done = 0;
                var all = apps.ToList();
                var tmp = Path.Combine(dir, "library.tsv.tmp");
                // a big account (1866 licenses in the 2.0.2 test) means thousands of apps: one request per app took
                // many minutes with nothing on screen. Batches of 200 + the list written after every batch.
                for (int b = 0; b < all.Count; b += 200)
                {
                    var chunk = all.Skip(b).Take(200).ToList();
                    await s.RequestAppInfoBatch(chunk);
                    foreach (var app in chunk)
                    {
                    done++;
                    if (!s.AppInfo.TryGetValue(app, out var ai) || ai == null) continue;
                    var kv = ai.KeyValues;
                    var common = kv["common"];
                    var type = common["type"].AsString() ?? "";
                    if (!type.Equals("game", StringComparison.OrdinalIgnoreCase)) continue;
                    string win = "", lin = "";
                    foreach (var l in kv["config"]["launch"].Children)
                    {
                        var os = l["config"]["oslist"].AsString() ?? "";
                        var exe = l["executable"].AsString() ?? "";
                        if (exe == "") continue;
                        if ((os == "" || os.Contains("windows")) && win == "") win = exe;
                        if (os.Contains("linux") && lin == "") lin = exe;
                    }
                    var nm = (common["name"].AsString() ?? app.ToString()).Replace('\t', ' ');
                    // details for the RhOS game screen: developer, release year, controller support, review score
                    string dev = "";
                    foreach (var asc in common["associations"].Children)
                        if ((asc["type"].AsString() ?? "") == "developer") { dev = asc["name"].AsString() ?? ""; break; }
                    var rel = common["steam_release_date"].AsString() ?? common["original_release_date"].AsString() ?? "";
                    var year = long.TryParse(rel, out var rs) && rs > 0 ? DateTimeOffset.FromUnixTimeSeconds(rs).Year.ToString() : "";
                    var ctrl = common["controller_support"].AsString() ?? "";
                    var review = common["review_percentage"].AsString() ?? "";
                    lines.Add($"{app}\t{nm}\t{common["oslist"].AsString() ?? ""}\t{win}\t{lin}\t{dev.Replace('\t', ' ')}\t{year}\t{ctrl}\t{review}");
                    n++;
                    }
                    lines.Sort((x, y) => string.Compare(x.Split('\t')[1], y.Split('\t')[1], StringComparison.OrdinalIgnoreCase));
                    File.WriteAllLines(tmp, lines);
                    File.Move(tmp, Path.Combine(dir, "library.tsv"), true);
                    State(dir, $"biblioteca {n} jogos ({done * 100 / Math.Max(1, all.Count)}%)");
                }
                File.WriteAllLines(Path.Combine(dir, "library.tsv"), lines);
                State(dir, $"ok {lines.Count}");
                ContentDownloader.ShutdownSteam3();
                return 0;
            }
            Console.Error.WriteLine("uso: sgo-login <dir> | sgo-library <dir> <conta>");
            return 64;
        }

        // called from Steam3Session.DisplayQrCode
        public static void WriteQr(string url, QRCoder.QRCodeData data)
        {
            var f = Environment.GetEnvironmentVariable("SGO_QR_FILE");
            if (string.IsNullOrEmpty(f)) return;
            var rows = new List<string> { url };
            foreach (var row in data.ModuleMatrix)
            {
                var c = new char[row.Length];
                for (int i = 0; i < row.Length; i++) c[i] = row[i] ? '1' : '0';
                rows.Add(new string(c));
            }
            File.WriteAllLines(f + ".tmp", rows);
            File.Move(f + ".tmp", f, true);
        }
    }
}
