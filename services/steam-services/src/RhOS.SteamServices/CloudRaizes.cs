// RhOS Steam Services: onde cada arquivo do Steam Cloud mora no disco.
// O Cloud nomeia os saves com uma raiz simbólica na frente, ex. "%WinAppDataLocal%Empresa/Jogo/s.dat"
// (raízes do Steam Auto-Cloud). Um jogo de Windows no Proton procura esses arquivos dentro do
// prefixo (compatdata/<appid>/pfx/drive_c/users/steamuser/...). Nomes sem raiz ficam na pasta
// "remote" (Steam Cloud API). Raiz desconhecida é RECUSADA: nunca grava num lugar inventado.
namespace RhOS.SteamServices;

public sealed class RaizesCloud
{
    private readonly string _padrao;
    private readonly Dictionary<string, string>? _raizes;

    private RaizesCloud(string padrao, Dictionary<string, string>? raizes)
    {
        _padrao = Path.GetFullPath(padrao);
        _raizes = raizes;
    }

    /// Modo antigo: tudo numa pasta só; a raiz vira uma subpasta ("%X%a" -> "X/a").
    public static RaizesCloud PastaUnica(string pasta) => new(pasta, null);

    /// Jogo de Windows no Proton (+ raízes Linux para jogos nativos).
    /// prefixo: compatdata/<appid> (a pasta que contém pfx/); instalacao: steamapps/common/<jogo>.
    public static RaizesCloud Proton(string prefixo, string remote, string? instalacao = null, string? linuxHome = null)
    {
        var usuario = Path.Combine(prefixo, "pfx", "drive_c", "users", "steamuser");
        var r = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
        {
            ["WinMyDocuments"] = Path.Combine(usuario, "Documents"),
            ["WinAppDataLocal"] = Path.Combine(usuario, "AppData", "Local"),
            ["WinAppDataLocalLow"] = Path.Combine(usuario, "AppData", "LocalLow"),
            ["WinAppDataRoaming"] = Path.Combine(usuario, "AppData", "Roaming"),
            ["WinSavedGames"] = Path.Combine(usuario, "Saved Games"),
        };
        if (instalacao is not null) r["GameInstall"] = instalacao;
        if (linuxHome is not null)
        {
            r["LinuxHome"] = linuxHome;
            r["LinuxXdgDataHome"] = Path.Combine(linuxHome, ".local", "share");
            r["LinuxXdgConfigHome"] = Path.Combine(linuxHome, ".config");
        }
        return new RaizesCloud(remote, r);
    }

    /// Caminho local de um nome vindo da nuvem (valida antes: nada sai da raiz certa).
    public string Caminho(string nome)
    {
        if (_raizes is null) return CloudArquivos.CaminhoLocal(_padrao, nome);
        var limpo = nome.Replace('\\', '/');
        if (limpo.StartsWith('%'))
        {
            var fim = limpo.IndexOf('%', 1);
            if (fim < 0) throw new InvalidDataException($"raiz malformada vinda da nuvem: {nome}");
            var raiz = limpo[1..fim];
            var resto = limpo[(fim + 1)..].TrimStart('/');
            if (!_raizes.TryGetValue(raiz, out var base_))
                throw new InvalidDataException($"raiz do Steam Cloud não suportada pelo RhOS: %{raiz}% ({nome})");
            if (resto.Contains('%')) throw new InvalidDataException($"nome inseguro vindo da nuvem: {nome}");
            return CloudArquivos.CaminhoLocal(base_, resto);
        }
        return CloudArquivos.CaminhoLocal(_padrao, limpo);
    }

    /// Nome lógico -> caminho relativo legível para o backup ("%WinAppDataLocal%a/b" -> "WinAppDataLocal/a/b").
    public static string NomeDeBackup(string nome) => nome.Replace('\\', '/').Replace("%", "/").TrimStart('/').Replace("//", "/");
}
