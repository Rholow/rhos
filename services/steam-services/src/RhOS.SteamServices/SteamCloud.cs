// RhOS Steam Services: Steam Cloud (saves) pelo serviço unificado "Cloud" do SteamKit2 3.5.0.
// Política de segurança (Fase 4 + regra "nunca sobrescrever em silêncio"):
//  - download confere o SHA-1 informado pela Steam e recusa nomes que saiam da pasta (..);
//  - antes de sobrescrever qualquer save local: backup (CloudSync.Backup);
//  - envio só quando CloudSync.Decidir diz "Enviar" E o chamador passou permitirEnvio;
//  - conflitos e exclusões NUNCA são automáticos: só reportados para o usuário decidir.
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.Json;
using SteamKit2;
using SteamKit2.Internal;

namespace RhOS.SteamServices;

/// Um arquivo do Steam Cloud: nome lógico (com o prefixo do jogo, ex. "%GameInstall%saves/a.sav").
public sealed record ArquivoNuvem(string Nome, string Sha1, long Tamanho, DateTimeOffset Modificado);

/// O que a sincronização precisa da Steam (implementado por CloudSteam; trocado nos testes).
public interface ICloudRemoto
{
    Task<IReadOnlyList<ArquivoNuvem>> Listar(uint appId);
    Task<byte[]> Baixar(uint appId, string nome);
    Task Enviar(uint appId, string nome, byte[] conteudo, DateTimeOffset modificado);
}

public sealed record Relatorio(IReadOnlyList<string> Baixados, IReadOnlyList<string> Enviados,
    IReadOnlyList<string> Conflitos, IReadOnlyList<string> Pendentes, string? Backup);

public static class CloudArquivos
{
    public static string Sha1Hex(byte[] dados) => Convert.ToHexString(SHA1.HashData(dados)).ToLowerInvariant();

    /// Caminho local seguro para um nome vindo da nuvem: prefixos %X% viram pastas e nada sai de `raiz`.
    public static string CaminhoLocal(string raiz, string nome)
    {
        var limpo = nome.Replace('\\', '/');
        if (limpo.Split('/').Any(p => p is ".." ) || Path.IsPathRooted(limpo) || limpo.Contains('\0'))
            throw new InvalidDataException($"nome de arquivo inseguro vindo da nuvem: {nome}");
        limpo = limpo.Replace("%", "");
        var raizCheia = Path.GetFullPath(raiz) + Path.DirectorySeparatorChar;
        var caminho = Path.GetFullPath(Path.Combine(raizCheia, limpo));
        if (!caminho.StartsWith(raizCheia, StringComparison.Ordinal))
            throw new InvalidDataException($"nome de arquivo inseguro vindo da nuvem: {nome}");
        return caminho;
    }

    /// A Steam entrega arquivos grandes compactados em ZIP (file_size < raw_file_size).
    public static byte[] Descompactar(byte[] dados, long tamanhoReal)
    {
        if (dados.LongLength == tamanhoReal) return dados;
        using var zip = new ZipArchive(new MemoryStream(dados), ZipArchiveMode.Read);
        var entrada = zip.Entries.SingleOrDefault() ?? throw new InvalidDataException("ZIP do Steam Cloud vazio ou com vários arquivos");
        if (entrada.Length != tamanhoReal) throw new InvalidDataException("tamanho descompactado diferente do informado pela Steam");
        using var s = entrada.Open();
        var ms = new MemoryStream();
        s.CopyTo(ms);
        return ms.ToArray();
    }

    /// Estado de uma pasta de saves (nome lógico -> hash/tamanho/data), para comparar com a nuvem.
    public static IReadOnlyList<ArquivoSave> LerLocal(string raiz, IEnumerable<string> nomesConhecidos)
        => LerLocal(RaizesCloud.PastaUnica(raiz), nomesConhecidos);

    public static IReadOnlyList<ArquivoSave> LerLocal(RaizesCloud raizes, IEnumerable<string> nomesConhecidos)
    {
        var lista = new List<ArquivoSave>();
        foreach (var nome in nomesConhecidos)
        {
            var p = raizes.Caminho(nome);
            if (!File.Exists(p)) continue;
            var dados = File.ReadAllBytes(p);
            lista.Add(new ArquivoSave(nome, Sha1Hex(dados), dados.LongLength, File.GetLastWriteTimeUtc(p)));
        }
        return lista;
    }
}

/// Sincronização segura de uma pasta de saves com o Steam Cloud.
public sealed class CloudSincronizador(ICloudRemoto remoto)
{
    public Task<Relatorio> Sincronizar(uint appId, string dirSaves, string dirBackup, string arquivoBase, bool permitirEnvio)
        => Sincronizar(appId, RaizesCloud.PastaUnica(dirSaves), dirBackup, arquivoBase, permitirEnvio);

    public async Task<Relatorio> Sincronizar(uint appId, RaizesCloud raizes, string dirBackup, string arquivoBase, bool permitirEnvio)
    {
        var nuvem = await remoto.Listar(appId);
        var base_ = File.Exists(arquivoBase)
            ? JsonSerializer.Deserialize<List<ArquivoSave>>(File.ReadAllText(arquivoBase)) ?? []
            : new List<ArquivoSave>();
        var nomes = nuvem.Select(n => n.Nome).Union(base_.Select(b => b.Nome)).Distinct().ToList();
        // valida TODOS os nomes antes de qualquer escrita
        foreach (var n in nomes) raizes.Caminho(n);

        var local = CloudArquivos.LerLocal(raizes, nomes);
        var nuvemSave = nuvem.Select(n => new ArquivoSave(n.Nome, n.Sha1.ToLowerInvariant(), n.Tamanho, n.Modificado)).ToList();
        var decisoes = CloudSync.Decidir(local, nuvemSave, base_);

        // backup de cada arquivo local que vai ser sobrescrito (os saves podem estar em várias raízes)
        string? backup = null;
        var aSobrescrever = decisoes.Where(d => d.PrecisaBackupLocal && d.Acao == Acao.Baixar)
                                    .Select(d => d.Nome).Where(n => File.Exists(raizes.Caminho(n))).ToList();
        if (aSobrescrever.Count > 0)
        {
            backup = Path.Combine(dirBackup, appId.ToString(), DateTimeOffset.UtcNow.ToString("yyyyMMdd-HHmmss"));
            foreach (var n in aSobrescrever)
            {
                var alvo = CloudArquivos.CaminhoLocal(backup, RaizesCloud.NomeDeBackup(n));
                Directory.CreateDirectory(Path.GetDirectoryName(alvo)!);
                File.Copy(raizes.Caminho(n), alvo, overwrite: false);
            }
        }

        var baixados = new List<string>(); var enviados = new List<string>();
        var conflitos = new List<string>(); var pendentes = new List<string>();
        foreach (var d in decisoes)
        {
            switch (d.Acao)
            {
                case Acao.Baixar:
                {
                    var n = nuvem.Single(x => x.Nome == d.Nome);
                    var dados = await remoto.Baixar(appId, d.Nome);
                    if (CloudArquivos.Sha1Hex(dados) != n.Sha1.ToLowerInvariant())
                        throw new InvalidDataException($"SHA-1 do download não confere: {d.Nome}");
                    var destino = raizes.Caminho(d.Nome);
                    Directory.CreateDirectory(Path.GetDirectoryName(destino)!);
                    var tmp = destino + ".rhos-tmp";
                    await File.WriteAllBytesAsync(tmp, dados);
                    File.Move(tmp, destino, overwrite: true);
                    File.SetLastWriteTimeUtc(destino, n.Modificado.UtcDateTime);
                    baixados.Add(d.Nome);
                    break;
                }
                case Acao.Enviar when permitirEnvio:
                {
                    var p = raizes.Caminho(d.Nome);
                    await remoto.Enviar(appId, d.Nome, await File.ReadAllBytesAsync(p), File.GetLastWriteTimeUtc(p));
                    enviados.Add(d.Nome);
                    break;
                }
                case Acao.Conflito:
                    conflitos.Add(d.Nome);
                    break;
                case Acao.Igual:
                    break;
                default: // Enviar sem permissão, ApagarLocal, ApagarNuvem: nunca automático
                    pendentes.Add($"{d.Acao}: {d.Nome}");
                    break;
            }
        }

        // nova base: arquivo igual dos dois lados agora -> estado atual; não resolvido (pendente ou
        // conflito) -> MANTÉM a base anterior, senão a próxima rodada veria "os dois mudaram"
        var nuvemDepois = enviados.Count > 0 ? await remoto.Listar(appId) : nuvem;
        var localDepois = CloudArquivos.LerLocal(raizes, nomes);
        var iguais = new List<ArquivoSave>();
        foreach (var nome in nomes)
        {
            var l = localDepois.FirstOrDefault(x => x.Nome == nome);
            var n = nuvemDepois.FirstOrDefault(x => x.Nome == nome);
            if (l is not null && n is not null && n.Sha1.Equals(l.Sha1, StringComparison.OrdinalIgnoreCase)) iguais.Add(l);
            else if (base_.FirstOrDefault(b => b.Nome == nome) is { } anterior) iguais.Add(anterior);
        }
        var dirBase = Path.GetDirectoryName(Path.GetFullPath(arquivoBase))!;
        Directory.CreateDirectory(dirBase);
        File.WriteAllText(arquivoBase, JsonSerializer.Serialize(iguais));
        return new Relatorio(baixados, enviados, conflitos, pendentes, backup);
    }
}

/// Implementação real: serviço "Cloud" (unified messages) do SteamKit2 + HTTP dos URLs que ele devolve.
public sealed class CloudSteam(SteamUnifiedMessages mensagens, HttpClient http) : ICloudRemoto
{
    private readonly Cloud _cloud = mensagens.CreateService<Cloud>();

    public async Task<IReadOnlyList<ArquivoNuvem>> Listar(uint appId)
    {
        var r = await _cloud.GetAppFileChangelist(new CCloud_GetAppFileChangelist_Request { appid = appId, synced_change_number = 0 });
        if (r.Result != EResult.OK) throw new InvalidOperationException($"Cloud: lista recusada ({r.Result})");
        var prefixos = r.Body.path_prefixes;
        return r.Body.files
            .Where(f => f.persist_state != ECloudStoragePersistState.k_ECloudStoragePersistStateDeleted)
            .Select(f => new ArquivoNuvem(
                (f.path_prefix_index < prefixos.Count ? prefixos[(int)f.path_prefix_index] : "") + f.file_name,
                Convert.ToHexString(f.sha_file).ToLowerInvariant(), f.raw_file_size,
                DateTimeOffset.FromUnixTimeSeconds((long)f.time_stamp)))
            .ToList();
    }

    public async Task<byte[]> Baixar(uint appId, string nome)
    {
        var r = await _cloud.ClientFileDownload(new CCloud_ClientFileDownload_Request { appid = appId, filename = nome });
        if (r.Result != EResult.OK) throw new InvalidOperationException($"Cloud: download recusado ({r.Result}) {nome}");
        var b = r.Body;
        if (b.encrypted) throw new NotSupportedException($"arquivo criptografado no Cloud (não suportado): {nome}");
        using var req = new HttpRequestMessage(HttpMethod.Get, $"{(b.use_https ? "https" : "http")}://{b.url_host}{b.url_path}");
        foreach (var h in b.request_headers) req.Headers.TryAddWithoutValidation(h.name, h.value);
        using var resp = await http.SendAsync(req);
        resp.EnsureSuccessStatusCode();
        var dados = CloudArquivos.Descompactar(await resp.Content.ReadAsByteArrayAsync(), b.raw_file_size);
        if (!CloudArquivos.Sha1Hex(dados).Equals(Convert.ToHexString(b.sha_file), StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"SHA-1 não confere: {nome}");
        return dados;
    }

    public async Task Enviar(uint appId, string nome, byte[] conteudo, DateTimeOffset modificado)
    {
        var lote = await _cloud.BeginAppUploadBatch(new CCloud_BeginAppUploadBatch_Request
        {
            appid = appId, machine_name = "RhOS (Nintendo Switch)", files_to_upload = { nome },
        });
        if (lote.Result != EResult.OK) throw new InvalidOperationException($"Cloud: lote recusado ({lote.Result})");
        var resultado = EResult.Fail;
        try
        {
            var sha = SHA1.HashData(conteudo);
            var ini = await _cloud.ClientBeginFileUpload(new CCloud_ClientBeginFileUpload_Request
            {
                appid = appId, file_size = (uint)conteudo.Length, raw_file_size = (uint)conteudo.Length, file_sha = sha,
                time_stamp = (ulong)modificado.ToUnixTimeSeconds(), filename = nome, platforms_to_sync = uint.MaxValue,
                can_encrypt = false, upload_batch_id = lote.Body.batch_id,
            });
            if (ini.Result != EResult.OK) throw new InvalidOperationException($"Cloud: envio recusado ({ini.Result}) {nome}");
            bool ok = true;
            foreach (var bloco in ini.Body.block_requests)
            {
                // EHTTPMethod da Steam: 3 = POST, 4 = PUT
                var metodo = bloco.http_method switch { 3 => HttpMethod.Post, 4 => HttpMethod.Put, _ => throw new NotSupportedException($"método HTTP {bloco.http_method}") };
                var corpo = bloco.explicit_body_data is { Length: > 0 } e ? e : conteudo.AsSpan((int)bloco.block_offset, (int)bloco.block_length).ToArray();
                using var req = new HttpRequestMessage(metodo, $"{(bloco.use_https ? "https" : "http")}://{bloco.url_host}{bloco.url_path}")
                { Content = new ByteArrayContent(corpo) };
                foreach (var h in bloco.request_headers)
                    if (!req.Headers.TryAddWithoutValidation(h.name, h.value)) req.Content.Headers.TryAddWithoutValidation(h.name, h.value);
                using var resp = await http.SendAsync(req);
                ok &= resp.IsSuccessStatusCode;
            }
            var commit = await _cloud.ClientCommitFileUpload(new CCloud_ClientCommitFileUpload_Request
            { transfer_succeeded = ok, appid = appId, file_sha = sha, filename = nome });
            if (!ok || commit.Result != EResult.OK || !commit.Body.file_committed) throw new InvalidOperationException($"Cloud: envio não confirmado {nome}");
            resultado = EResult.OK;
        }
        finally
        {
            await _cloud.CompleteAppUploadBatchBlocking(new CCloud_CompleteAppUploadBatch_Request
            { appid = appId, batch_id = lote.Body.batch_id, batch_eresult = (uint)resultado });
        }
    }
}
