// rhos-steam: Steam Services do RhOS (sem o cliente da Valve).
//   rhos-steam login-qr        mostra a URL do QR (a UI desenha) e salva a sessão no aparelho
//   rhos-steam biblioteca      lista os jogos em JSON (uma linha por jogo) para a UI e o rhos-runtime
//   rhos-steam sair            apaga a sessão salva
// Saída: 0 ok, 2 uso, 3 sem sessão (fazer login-qr), 4 conflito no Cloud, 5 Steam indisponível (tentar de novo)
//   rhos-steam cloud sincronizar <appid> <pasta-saves> [--permitir-envio]
//   rhos-steam cloud sincronizar <appid> --proton <compatdata/appid> [--instalacao <dir>] [--remote <dir>] [--permitir-envio]
//       com --proton, cada raiz do Cloud (%WinAppDataLocal%, %GameInstall%...) vai para a pasta real do jogo
//       baixa o que mudou na nuvem (com backup antes), envia só com --permitir-envio,
//       e só REPORTA conflitos e exclusões (nunca automáticos)
using System.Text.Json;
using RhOS.SteamServices;

var tokens = new TokenStore();
try
{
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
        string? Opcao(string nome) { var i = Array.IndexOf(args, nome); return i >= 0 && i + 1 < args.Length ? args[i + 1] : null; }
        RaizesCloud raizes;
        if (Opcao("--proton") is { } pfx)
            raizes = RaizesCloud.Proton(pfx,
                Opcao("--remote") ?? Path.Combine(dados, "rhos", "steam", "cloud-remote", appId.ToString()),
                Opcao("--instalacao"),
                Environment.GetFolderPath(Environment.SpecialFolder.UserProfile));
        else
            raizes = RaizesCloud.PastaUnica(args[3]);
        var r = await new CloudSincronizador(new CloudSteam(s.Mensagens, http))
            .Sincronizar(appId, raizes, backup, estado, permitirEnvio: args.Contains("--permitir-envio"));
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
}
catch (SteamIndisponivel e)
{
    // falha passageira da Steam: a sessão salva continua; a UI mostra a mensagem e oferece tentar de novo
    Console.Error.WriteLine(e.Message);
    return 5;
}
