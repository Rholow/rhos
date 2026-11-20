// RhOS (Rholow OS) installer for Windows.
// Prepares a microSD card for the Nintendo Switch OLED: one FAT32 partition with Hekate + RhOS, and the RhOS ext4
// data volume stored as pieces inside it (the console formats the volume on its first boot).
// Safety: only removable USB/SD/MMC disks are offered; boot/system disks are refused; the user confirms twice;
// every copied file is checked by SHA-256 read-back. Never touches the console's NAND/eMMC.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace RhOSInstaller
{
    record Disk(int Number, string Name, long Size, string Bus);

    static class Native
    {
        [System.Runtime.InteropServices.DllImport("kernel32.dll", SetLastError = true)]
        public static extern bool SetFileValidData(Microsoft.Win32.SafeHandles.SafeFileHandle h, long length);
        [System.Runtime.InteropServices.DllImport("advapi32.dll", SetLastError = true)]
        static extern bool OpenProcessToken(IntPtr process, uint access, out IntPtr token);
        [System.Runtime.InteropServices.DllImport("advapi32.dll", SetLastError = true, CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
        static extern bool LookupPrivilegeValue(string system, string name, out long luid);
        [System.Runtime.InteropServices.DllImport("advapi32.dll", SetLastError = true)]
        static extern bool AdjustTokenPrivileges(IntPtr token, bool disableAll, ref TokenPrivileges state, int len, IntPtr prev, IntPtr retLen);
        [System.Runtime.InteropServices.DllImport("kernel32.dll")]
        static extern bool CloseHandle(IntPtr h);
        [System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential, Pack = 4)]
        struct TokenPrivileges { public int Count; public long Luid; public int Attributes; }

        // Enables SeManageVolumePrivilege for this process (granted to administrators; the installer runs elevated).
        // Must happen before the files are opened: the file system checks the privilege at open time.
        public static bool EnableManageVolume()
        {
            if (!OpenProcessToken(Process.GetCurrentProcess().Handle, 0x0020 | 0x0008, out var tok)) return false;
            try
            {
                if (!LookupPrivilegeValue(null, "SeManageVolumePrivilege", out var luid)) return false;
                var tp = new TokenPrivileges { Count = 1, Luid = luid, Attributes = 2 };
                if (!AdjustTokenPrivileges(tok, false, ref tp, 0, IntPtr.Zero, IntPtr.Zero)) return false;
                return System.Runtime.InteropServices.Marshal.GetLastWin32Error() == 0;   // 1300 = not all assigned
            }
            finally { CloseHandle(tok); }
        }
    }

    static class Program
    {
        [STAThread]
        static void Main()
        {
            ApplicationConfiguration.Initialize();
            Application.Run(new MainForm());
        }
    }

    class MainForm : Form
    {
        static readonly Color Bg = Color.FromArgb(7, 17, 19), Panel = Color.FromArgb(14, 28, 31), Turq = Color.FromArgb(25, 211, 197), Txt = Color.FromArgb(232, 244, 243), Dim = Color.FromArgb(138, 163, 161);
        const long Reserve = 6L << 30;                       // free space kept on FAT32 for updates
        const long Piece = (4L << 30) - (4L << 20);          // FAT32 file limit is 4 GiB - 1
        readonly ComboBox disks = new() { DropDownStyle = ComboBoxStyle.DropDownList };
        readonly Button refresh = new() { Text = "Atualizar" }, install = new() { Text = "Instalar RhOS" };
        readonly CheckBox agree = new() { Text = "Entendo que TODO o conteúdo deste cartão será apagado." };
        readonly ProgressBar bar = new() { Minimum = 0, Maximum = 1000 };
        readonly TextBox log = new() { Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical };
        readonly Label status = new() { Text = "Conecte o microSD do Switch e escolha-o abaixo." };
        List<Disk> found = new();
        readonly string data = Path.Combine(AppContext.BaseDirectory, "dados");

        public MainForm()
        {
            Text = "RhOS 2.0 - Instalador"; ClientSize = new Size(820, 620); BackColor = Bg; ForeColor = Txt;
            Font = new Font("Segoe UI", 10f); FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen;
            var title = new Label { Text = "RhOS", Font = new Font("Segoe UI", 30f, FontStyle.Bold), ForeColor = Turq, AutoSize = true, Location = new Point(28, 18) };
            var sub = new Label { Text = "Rholow OS 2.0 para Nintendo Switch OLED", ForeColor = Dim, AutoSize = true, Location = new Point(34, 78) };
            var lbl = new Label { Text = "Cartão microSD:", AutoSize = true, Location = new Point(34, 124) };
            disks.SetBounds(34, 148, 600, 30); refresh.SetBounds(648, 147, 136, 32);
            agree.SetBounds(34, 192, 750, 28); agree.ForeColor = Txt;
            install.SetBounds(34, 230, 750, 52); install.Font = new Font("Segoe UI", 13f, FontStyle.Bold);
            status.SetBounds(34, 296, 750, 24); status.ForeColor = Dim;
            bar.SetBounds(34, 324, 750, 18);
            log.SetBounds(34, 354, 750, 240); log.BackColor = Panel; log.ForeColor = Txt; log.BorderStyle = BorderStyle.None; log.Font = new Font("Consolas", 9.5f);
            foreach (var b in new[] { refresh, install }) { b.FlatStyle = FlatStyle.Flat; b.FlatAppearance.BorderColor = Turq; b.BackColor = Panel; b.ForeColor = Txt; }
            install.BackColor = Turq; install.ForeColor = Color.FromArgb(3, 20, 19); install.Enabled = false;
            disks.BackColor = Panel; disks.ForeColor = Txt; disks.FlatStyle = FlatStyle.Flat;
            Controls.AddRange(new Control[] { title, sub, lbl, disks, refresh, agree, install, status, bar, log });
            refresh.Click += (_, _) => LoadDisks();
            agree.CheckedChanged += (_, _) => install.Enabled = agree.Checked && disks.SelectedIndex >= 0;
            disks.SelectedIndexChanged += (_, _) => install.Enabled = agree.Checked && disks.SelectedIndex >= 0;
            install.Click += async (_, _) => await Run();
            Shown += (_, _) => { if (!CheckPayload()) return; LoadDisks(); };
        }

        void Log(string s) { if (InvokeRequired) { BeginInvoke(() => Log(s)); return; } log.AppendText(s + Environment.NewLine); }
        void Status(string s) { if (InvokeRequired) { BeginInvoke(() => Status(s)); return; } status.Text = s; }
        void Progress(double f) { if (InvokeRequired) { BeginInvoke(() => Progress(f)); return; } bar.Value = Math.Max(0, Math.Min(1000, (int)(f * 1000))); }

        bool CheckPayload()
        {
            if (File.Exists(Path.Combine(data, "SHA256SUMS.txt")) && Directory.Exists(Path.Combine(data, "sd"))) return true;
            MessageBox.Show(this, "A pasta 'dados' não foi encontrada ao lado do instalador.\nExtraia o pacote RhOS inteiro antes de executar.", "RhOS", MessageBoxButtons.OK, MessageBoxIcon.Error);
            install.Enabled = refresh.Enabled = false;
            return false;
        }

        static string Ps(string script)
        {
            var psi = new ProcessStartInfo("powershell.exe", "-NoProfile -NonInteractive -ExecutionPolicy Bypass -Command -")
            { RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true, UseShellExecute = false, CreateNoWindow = true, StandardOutputEncoding = Encoding.UTF8 };
            using var p = Process.Start(psi);
            p.StandardInput.WriteLine("$ErrorActionPreference='Stop'; [Console]::OutputEncoding=[Text.Encoding]::UTF8");
            p.StandardInput.WriteLine(script);
            p.StandardInput.Close();
            string o = p.StandardOutput.ReadToEnd(), e = p.StandardError.ReadToEnd();
            p.WaitForExit();
            if (p.ExitCode != 0) throw new Exception(e.Trim().Length > 0 ? e.Trim() : "PowerShell falhou");
            return o.Trim();
        }

        static List<Disk> SafeDisks()
        {
            var json = Ps("@(Get-Disk | Where-Object { $_.BusType -in 'USB','SD','MMC' -and -not $_.IsBoot -and -not $_.IsSystem -and $_.Size -ge 8GB -and $_.Size -le 2TB } | " +
                          "Select-Object Number, FriendlyName, Size, @{n='Bus';e={[string]$_.BusType}}) | ConvertTo-Json -Compress");
            var list = new List<Disk>();
            if (string.IsNullOrWhiteSpace(json)) return list;
            using var doc = JsonDocument.Parse(json.StartsWith("[") ? json : "[" + json + "]");
            foreach (var d in doc.RootElement.EnumerateArray())
                list.Add(new Disk(d.GetProperty("Number").GetInt32(), d.GetProperty("FriendlyName").GetString() ?? "?", d.GetProperty("Size").GetInt64(), d.GetProperty("Bus").GetString() ?? "?"));
            return list;
        }

        void LoadDisks()
        {
            disks.Items.Clear();
            try { found = SafeDisks(); }
            catch (Exception ex) { Log("Erro ao listar discos: " + ex.Message); found = new(); }
            foreach (var d in found) disks.Items.Add($"Disco {d.Number}: {d.Name} ({d.Size / 1e9:0.0} GB, {d.Bus})");
            if (found.Count == 0) Status("Nenhum cartão removível encontrado. Conecte o microSD e clique em Atualizar.");
            else { disks.SelectedIndex = 0; Status("Discos internos do PC nunca aparecem aqui."); }
        }

        async Task Run()
        {
            var d = found[disks.SelectedIndex];
            if (MessageBox.Show(this, $"Apagar TUDO no {d.Name} ({d.Size / 1e9:0.0} GB) e instalar o RhOS?\n\nEsta ação não pode ser desfeita.", "Confirmar instalação",
                    MessageBoxButtons.YesNo, MessageBoxIcon.Warning, MessageBoxDefaultButton.Button2) != DialogResult.Yes) return;
            install.Enabled = refresh.Enabled = disks.Enabled = agree.Enabled = false;
            try { await Task.Run(() => Install(d)); }
            catch (Exception ex) { Log("ERRO: " + ex.Message); Status("A instalação falhou. Nada no PC foi alterado; o cartão pode ser formatado de novo."); MessageBox.Show(this, ex.Message, "RhOS", MessageBoxButtons.OK, MessageBoxIcon.Error); }
            finally { refresh.Enabled = disks.Enabled = agree.Enabled = true; install.Enabled = agree.Checked; }
        }

        void Install(Disk d)
        {
            // re-validate the exact disk right before erasing it
            var again = SafeDisks().FirstOrDefault(x => x.Number == d.Number);
            if (again == null || again.Size != d.Size) throw new Exception("O cartão selecionado mudou ou não é mais um disco removível seguro. Nada foi apagado.");
            Log("Estado inicial do disco: " + Ps($"$d = Get-Disk -Number {d.Number}; \"$($d.PartitionStyle), $($d.NumberOfPartitions) partição(ões), $($d.OperationalStatus)\""));
            var sums = File.ReadAllLines(Path.Combine(data, "SHA256SUMS.txt")).Select(l => l.Split("  ", 2)).Where(p => p.Length == 2 && p[1].StartsWith("./sd/"))
                           .Select(p => (hash: p[0], rel: p[1].Substring(5))).ToList();
            long total = sums.Sum(s => new FileInfo(Path.Combine(data, "sd", s.rel)).Length);
            if (d.Size < total + Reserve + (8L << 30)) throw new Exception("Cartão pequeno demais para o RhOS (mínimo ~" + ((total + Reserve) / 1e9 + 8).ToString("0") + " GB).");

            Status("1/4  Preparando o cartão (partição FAT32 única)..."); Log($"Disco {d.Number}: {d.Name}"); Progress(0.01);
            // Some USB card readers keep the disk "initialized" after Clear-Disk: check its state instead of assuming RAW.
            var letter = Ps($"$n={d.Number}; " +
                            "if ((Get-Disk -Number $n).PartitionStyle -ne 'RAW') { Clear-Disk -Number $n -RemoveData -RemoveOEM -Confirm:$false -ErrorAction SilentlyContinue }; " +
                            "Update-Disk -Number $n; $s = (Get-Disk -Number $n).PartitionStyle; " +
                            "if ($s -eq 'RAW') { Initialize-Disk -Number $n -PartitionStyle MBR } elseif ($s -ne 'MBR') { Set-Disk -Number $n -PartitionStyle MBR }; " +
                            "Get-Partition -DiskNumber $n -ErrorAction SilentlyContinue | Remove-Partition -Confirm:$false -ErrorAction SilentlyContinue; " +
                            "$p = New-Partition -DiskNumber $n -UseMaximumSize -MbrType FAT32 -AssignDriveLetter; Start-Sleep -Seconds 3; " +
                            "if (-not $p.DriveLetter) { $p = Get-Partition -DiskNumber $n | Where-Object DriveLetter | Select-Object -First 1 }; [string]$p.DriveLetter").Trim();
            if (letter.Length != 1) throw new Exception("O Windows não atribuiu uma letra ao cartão.");
            Log($"Partição criada: {letter}:");
            Status("2/4  Formatando em FAT32 (clusters de 32 KB)...");
            var fmt = new ProcessStartInfo("cmd.exe", $"/c format {letter}: /FS:FAT32 /A:32K /V:RHOS /Q /X /Y") { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true };
            using (var p = Process.Start(fmt)) { p.StandardOutput.ReadToEnd(); p.WaitForExit(); if (p.ExitCode != 0) throw new Exception("A formatação FAT32 falhou."); }
            var root = letter + @":\";
            var drive = new DriveInfo(root);
            if (drive.DriveFormat != "FAT32") throw new Exception("O cartão não ficou em FAT32.");
            Log("FAT32 pronto, rótulo RHOS."); Progress(0.04);

            Status("3/4  Copiando Hekate e RhOS (cada arquivo é conferido)...");
            long done = 0;
            foreach (var (hash, rel) in sums)
            {
                var src = Path.Combine(data, "sd", rel); var dst = Path.Combine(root, rel.Replace('/', '\\'));
                Directory.CreateDirectory(Path.GetDirectoryName(dst));
                CopyVerify(src, dst, hash, n => Progress(0.04 + 0.86 * (done + n) / Math.Max(1, total)));
                done += new FileInfo(src).Length;
                Log("  ok  " + rel);
            }

            Status("4/4  Reservando o volume ext4 do RhOS...");
            var vol = Path.Combine(root, "rhos", "vol"); Directory.CreateDirectory(vol);
            long free = new DriveInfo(root).AvailableFreeSpace - Reserve;
            int pieces = (int)Math.Max(1, Math.Min(400, free / Piece));
            // Windows' FAT32 driver zero-fills a file extended with SetLength when it is closed (~4 GB of writes per
            // piece, over an hour for a 128 GB card, with no visible progress). Marking the data valid with
            // SetFileValidData (admin + SeManageVolumePrivilege) skips that: the pieces are reserved in seconds.
            // The console formats the volume with mkfs.ext4 on first boot, so the old contents never matter.
            bool fast = Native.EnableManageVolume();
            Log(fast ? "  reserva rápida ativada" : "  reserva rápida indisponível: preenchendo com zeros (demora)");
            var sw = Stopwatch.StartNew(); long zeroDone = 0, zeroTotal = pieces * Piece;
            for (int i = 0; i < pieces; i++)
            {
                var path = Path.Combine(vol, $"vol{i:000}.img");
                using (var fs = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None, 1 << 20))
                {
                    if (fast)
                    {
                        fs.SetLength(Piece);
                        if (!Native.SetFileValidData(fs.SafeFileHandle, Piece))
                        {
                            fast = false; fs.SetLength(0);
                            Log($"  reserva rápida recusada pelo Windows (erro {System.Runtime.InteropServices.Marshal.GetLastWin32Error()}): preenchendo com zeros (demora)");
                        }
                    }
                    if (!fast)
                    {
                        var zero = new byte[8 << 20]; long w = 0;
                        while (w < Piece)
                        {
                            int n = (int)Math.Min(zero.Length, Piece - w); fs.Write(zero, 0, n); w += n; zeroDone += n;
                            double rate = zeroDone / Math.Max(1.0, sw.Elapsed.TotalSeconds);
                            Progress(0.90 + 0.09 * zeroDone / zeroTotal);
                            Status($"4/4  Reservando o volume: pedaço {i + 1}/{pieces}, {rate / 1e6:0} MB/s, faltam ~{(zeroTotal - zeroDone) / Math.Max(1, rate) / 60:0} min");
                        }
                    }
                    else zeroDone += Piece;
                }
                Progress(0.90 + 0.09 * (i + 1) / pieces);
                if (i % 4 == 3 || i == pieces - 1) Log($"  volume: {i + 1}/{pieces} pedaços ({sw.Elapsed.TotalSeconds:0} s)");
            }
            File.WriteAllText(Path.Combine(vol, ".format"), "o RhOS formata este volume em ext4 na primeira inicialização\n");
            Log($"Volume ext4: {pieces * Piece / 1e9:0.0} GB; livres no FAT32: {new DriveInfo(root).AvailableFreeSpace / 1e9:0.0} GB.");
            Progress(1);
            Status("Pronto! Ejete o cartão, coloque no Switch e ligue pelo Hekate.");
            Log("");
            Log("RhOS INSTALADO. Próximos passos:");
            Log("  1. Ejete o cartão pelo Windows e coloque-o no Switch.");
            Log("  2. Ligue: o Hekate inicia o RhOS sozinho (segure VOL- ao ligar para ver o menu do Hekate).");
            Log("  3. A primeira inicialização demora um pouco mais (prepara o volume de dados).");
        }

        static void CopyVerify(string src, string dst, string expect, Action<long> progress)
        {
            using (var sha = SHA256.Create())
            using (var i = new FileStream(src, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20))
            using (var o = new FileStream(dst, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20, FileOptions.WriteThrough))
            {
                var buf = new byte[4 << 20]; int n; long t = 0;
                while ((n = i.Read(buf, 0, buf.Length)) > 0) { sha.TransformBlock(buf, 0, n, null, 0); o.Write(buf, 0, n); t += n; progress(t); }
                sha.TransformFinalBlock(buf, 0, 0);
                if (Convert.ToHexString(sha.Hash).ToLowerInvariant() != expect) throw new Exception("Arquivo do pacote corrompido: " + src);
            }
            using (var sha = SHA256.Create())
            using (var r = new FileStream(dst, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20))
                if (Convert.ToHexString(sha.ComputeHash(r)).ToLowerInvariant() != expect) throw new Exception("Leitura de volta divergente no cartão: " + dst + " (cartão com defeito?)");
        }
    }
}
