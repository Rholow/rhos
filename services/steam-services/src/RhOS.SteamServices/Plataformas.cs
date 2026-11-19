// RhOS Steam Services: de quais plataformas um jogo tem build, para o Runtime Manager
// escolher a rota (nativo ARM64 -> Linux x86 via Box64 -> Windows via Proton).
// Entrada: o "oslist" de common e, por depot, config/oslist e config/osarch do PICS.
namespace RhOS.SteamServices;

public static class Plataformas
{
    public sealed record Depot(string? OsList, string? OsArch);

    /// Plataformas disponíveis, da preferida para a menos preferida no Switch.
    /// Retorna os nomes usados pelo rhos-runtime: linux-arm64, linux-x86, windows.
    public static IReadOnlyList<string> Disponiveis(string? osListComum, IEnumerable<Depot> depots)
    {
        var temLinux = Contem(osListComum, "linux");
        var temWindows = Contem(osListComum, "windows");
        bool arm64 = false, x86 = false;
        foreach (var d in depots)
        {
            bool linuxDepot = d.OsList is null ? temLinux : Contem(d.OsList, "linux");
            if (!linuxDepot) { temWindows |= Contem(d.OsList, "windows"); continue; }
            // 🟡 hipótese: depots ARM64 da Valve marcam osarch "arm64"; sem osarch = x86/x86_64
            if (string.Equals(d.OsArch?.Trim(), "arm64", StringComparison.OrdinalIgnoreCase)) arm64 = true;
            else x86 = true;
        }
        if (temLinux && !arm64 && !x86) x86 = true; // oslist diz linux mas sem detalhe de depot
        var r = new List<string>();
        if (arm64) r.Add("linux-arm64");
        if (x86) r.Add("linux-x86");
        if (temWindows) r.Add("windows");
        return r;
    }

    private static bool Contem(string? lista, string os) =>
        lista is not null && lista.Split(',', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries)
            .Any(x => x.Equals(os, StringComparison.OrdinalIgnoreCase));
}
