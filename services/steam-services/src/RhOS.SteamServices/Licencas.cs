namespace RhOS.SteamServices;

/// Licenças da conta -> token de acesso de cada pacote, para os pedidos PICS.
public static class Licencas
{
    /// Um pacote pode aparecer em mais de uma licença (ex.: presente + compra). O token que
    /// não é zero vence: com token 0 o PICS devolve o pacote como "desconhecido".
    public static IReadOnlyDictionary<uint, ulong> Tokens(IEnumerable<(uint Pacote, ulong Token)> licencas)
    {
        var d = new Dictionary<uint, ulong>();
        foreach (var (p, t) in licencas)
            if (!d.TryGetValue(p, out var atual) || atual == 0) d[p] = t;
        return d;
    }
}
