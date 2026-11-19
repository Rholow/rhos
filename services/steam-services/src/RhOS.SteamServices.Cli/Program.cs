// rhos-steam: Steam Services do RhOS (sem o cliente da Valve).
//   rhos-steam login-qr        mostra a URL do QR (a UI desenha) e salva a sessão no aparelho
//   rhos-steam biblioteca      lista os jogos em JSON (uma linha por jogo) para a UI e o rhos-runtime
//   rhos-steam sair            apaga a sessão salva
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
    case "sair":
        tokens.Apagar();
        return 0;
    default:
        Console.Error.WriteLine("uso: rhos-steam login-qr | biblioteca | sair");
        return 2;
}
