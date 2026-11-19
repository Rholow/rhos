// rhos-steam: Steam Services do RhOS (sem o cliente da Valve).
//   rhos-steam login-qr        mostra a URL do QR (a UI desenha) e salva a sessão no aparelho
//   rhos-steam biblioteca      lista os jogos em JSON (uma linha por jogo) para a UI e o rhos-runtime
//   rhos-steam sair            apaga a sessão salva
//   rhos-steam cloud sincronizar <appid> <pasta-saves> [--permitir-envio]
//       baixa o que mudou na nuvem (com backup antes), envia só com --permitir-envio,
//       e só REPORTA conflitos e exclusões (nunca automáticos)
using System.Text.Json;
using RhOS.SteamServices;

var tokens = new TokenStore();
switch (args.FirstOrDefault())
{
    case "login-qr":
    {
        using var s = new SteamSession(tokens);
        var conta = await s.LoginQr(url => Console.WriteLine($"QR {url}"));
        Console.WriteLine($"OK conta={conta}");
        return 0;
    }
    case "biblioteca":
    {
        // sem sessão salva, nem abre conexão (economiza tempo, rede e RAM)
        if (tokens.Carregar() is null) { Console.Error.WriteLine("sem sessão salva: rode rhos-steam login-qr"); return 3; }
        using var s = new SteamSession(tokens);
        if (!await s.LogonSalvo()) { Console.Error.WriteLine("sem sessão salva: rode rhos-steam login-qr"); return 3; }
        foreach (var j in await s.Biblioteca())
            Console.WriteLine(JsonSerializer.Serialize(new { appid = j.AppId, nome = j.Nome, plataformas = j.Plataformas }));
        return 0;
    }
    case "cloud" when args.Length >= 4 && args[1] == "sincronizar" && uint.TryParse(args[2], out var appId):
    {
        if (tokens.Carregar() is null) { Console.Error.WriteLine("sem sessão salva: rode rhos-steam login-qr"); return 3; }
        var dados = Environment.GetEnvironmentVariable("XDG_DATA_HOME")
            ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), ".local", "share");
        var backup = Path.Combine(dados, "rhos", "steam", "cloud-backup");
        var estado = Path.Combine(dados, "rhos", "steam", "cloud-estado", $"{appId}.json");
        using var s = new SteamSession(tokens);
        if (!await s.LogonSalvo()) { Console.Error.WriteLine("sessão expirada: rode rhos-steam login-qr"); return 3; }
        using var http = new HttpClient { Timeout = TimeSpan.FromMinutes(2) };
        var r = await new CloudSincronizador(new CloudSteam(s.Mensagens, http))
            .Sincronizar(appId, args[3], backup, estado, permitirEnvio: args.Contains("--permitir-envio"));
        Console.WriteLine(JsonSerializer.Serialize(new { baixados = r.Baixados, enviados = r.Enviados, conflitos = r.Conflitos, pendentes = r.Pendentes, backup = r.Backup }));
        return r.Conflitos.Count > 0 ? 4 : 0;
    }
    case "sair":
        tokens.Apagar();
        return 0;
    default:
        Console.Error.WriteLine("uso: rhos-steam login-qr | biblioteca | sair | cloud sincronizar <appid> <pasta> [--permitir-envio]");
        return 2;
}
