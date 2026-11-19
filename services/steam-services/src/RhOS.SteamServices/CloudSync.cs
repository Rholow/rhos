// RhOS Steam Services: decisão de sincronização do Steam Cloud ANTES de qualquer envio.
// Regra da Fase 4: backup local e detecção de conflito; nunca sobrescrever silenciosamente.
namespace RhOS.SteamServices;

/// Estado de um arquivo de save: hash (SHA-1, como o Steam Cloud usa) e data.
public sealed record ArquivoSave(string Nome, string Sha1, long Tamanho, DateTimeOffset Modificado);

public enum Acao
{
    Igual,
    Enviar,          // só o local mudou desde a última sincronização
    Baixar,          // só a nuvem mudou
    Conflito,        // os dois mudaram: o usuário escolhe na interface
    ApagarLocal,     // sumiu da nuvem e o local não mudou
    ApagarNuvem,     // sumiu do local e a nuvem não mudou
}

public sealed record Decisao(string Nome, Acao Acao, bool PrecisaBackupLocal);

public static class CloudSync
{
    /// <param name="local">arquivos no cartão agora</param>
    /// <param name="nuvem">arquivos no Steam Cloud agora</param>
    /// <param name="base_">estado da última sincronização bem-sucedida (vazio na primeira vez)</param>
    public static IReadOnlyList<Decisao> Decidir(
        IEnumerable<ArquivoSave> local, IEnumerable<ArquivoSave> nuvem, IEnumerable<ArquivoSave> base_)
    {
        var l = local.ToDictionary(a => a.Nome, StringComparer.Ordinal);
        var n = nuvem.ToDictionary(a => a.Nome, StringComparer.Ordinal);
        var b = base_.ToDictionary(a => a.Nome, StringComparer.Ordinal);
        var nomes = l.Keys.Union(n.Keys).Union(b.Keys).OrderBy(x => x, StringComparer.Ordinal);
        var saida = new List<Decisao>();
        foreach (var nome in nomes)
        {
            l.TryGetValue(nome, out var lf);
            n.TryGetValue(nome, out var nf);
            b.TryGetValue(nome, out var bf);
            bool mudouLocal = !Mesmo(lf, bf);
            bool mudouNuvem = !Mesmo(nf, bf);

            Acao acao;
            if (Mesmo(lf, nf)) acao = Acao.Igual;
            else if (mudouLocal && mudouNuvem) acao = Acao.Conflito;   // inclui "primeira vez e diferentes"
            else if (mudouLocal) acao = lf is null ? Acao.ApagarNuvem : Acao.Enviar;
            else acao = nf is null ? Acao.ApagarLocal : Acao.Baixar;

            // qualquer coisa que mexa no arquivo local exige backup antes
            bool backup = lf is not null && acao is Acao.Baixar or Acao.ApagarLocal or Acao.Conflito;
            saida.Add(new Decisao(nome, acao, backup));
        }
        return saida;
    }

    private static bool Mesmo(ArquivoSave? a, ArquivoSave? b) =>
        a is null ? b is null : b is not null && a.Sha1.Equals(b.Sha1, StringComparison.OrdinalIgnoreCase) && a.Tamanho == b.Tamanho;

    /// Copia os saves locais para rhos/backup/steam/<appid>/<data>/ antes de qualquer download.
    public static string Backup(string dirSaves, string dirBackup, uint appId, DateTimeOffset agora)
    {
        var destino = Path.Combine(dirBackup, appId.ToString(), agora.ToString("yyyyMMdd-HHmmss"));
        foreach (var arq in Directory.EnumerateFiles(dirSaves, "*", SearchOption.AllDirectories))
        {
            var rel = Path.GetRelativePath(dirSaves, arq);
            var alvo = Path.Combine(destino, rel);
            Directory.CreateDirectory(Path.GetDirectoryName(alvo)!);
            File.Copy(arq, alvo, overwrite: false);
        }
        return destino;
    }
}
