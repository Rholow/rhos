using System.IO.Compression;
using System.Text;
using RhOS.SteamServices;
using Xunit;

/// Nuvem falsa em memória.
sealed class NuvemFalsa : ICloudRemoto
{
    public Dictionary<string, (byte[] Dados, DateTimeOffset Data)> Arquivos = new();
    public List<string> Envios = new();
    public bool CorromperDownload;
    public Task<IReadOnlyList<ArquivoNuvem>> Listar(uint appId) => Task.FromResult<IReadOnlyList<ArquivoNuvem>>(
        Arquivos.Select(kv => new ArquivoNuvem(kv.Key, CloudArquivos.Sha1Hex(kv.Value.Dados), kv.Value.Dados.Length, kv.Value.Data)).ToList());
    public Task<byte[]> Baixar(uint appId, string nome) =>
        Task.FromResult(CorromperDownload ? Encoding.UTF8.GetBytes("corrompido") : Arquivos[nome].Dados);
    public Task Enviar(uint appId, string nome, byte[] conteudo, DateTimeOffset data)
    { Envios.Add(nome); Arquivos[nome] = (conteudo, data); return Task.CompletedTask; }
}

public class CloudTestes : IDisposable
{
    readonly string _raiz = Path.Combine(Path.GetTempPath(), "rhos-cloud-" + Guid.NewGuid());
    string Saves => Path.Combine(_raiz, "saves");
    string Backup => Path.Combine(_raiz, "backup");
    string Base => Path.Combine(_raiz, "estado", "base.json");
    public void Dispose() { if (Directory.Exists(_raiz)) Directory.Delete(_raiz, true); }
    static byte[] B(string s) => Encoding.UTF8.GetBytes(s);
    void Local(string nome, string conteudo)
    {
        var p = CloudArquivos.CaminhoLocal(Saves, nome); Directory.CreateDirectory(Path.GetDirectoryName(p)!); File.WriteAllText(p, conteudo);
    }
    string LerLocal(string nome) => File.ReadAllText(CloudArquivos.CaminhoLocal(Saves, nome));

    [Fact]
    public async Task Primeira_vez_baixa_da_nuvem_e_grava_a_base()
    {
        var n = new NuvemFalsa(); n.Arquivos["%GameInstall%saves/slot1.sav"] = (B("progresso"), DateTimeOffset.UnixEpoch.AddDays(1));
        var r = await new CloudSincronizador(n).Sincronizar(10, Saves, Backup, Base, permitirEnvio: false);
        Assert.Equal(new[] { "%GameInstall%saves/slot1.sav" }, r.Baixados);
        Assert.Equal("progresso", LerLocal("%GameInstall%saves/slot1.sav"));
        Assert.True(File.Exists(Base));
        var r2 = await new CloudSincronizador(n).Sincronizar(10, Saves, Backup, Base, false);
        Assert.Empty(r2.Baixados); Assert.Empty(r2.Pendentes); Assert.Empty(r2.Conflitos);
    }

    [Fact]
    public async Task Envio_so_com_permissao_explicita()
    {
        var n = new NuvemFalsa(); n.Arquivos["a.sav"] = (B("v1"), DateTimeOffset.UnixEpoch);
        await new CloudSincronizador(n).Sincronizar(10, Saves, Backup, Base, false);   // base = v1
        Local("a.sav", "v2-jogado-no-switch");
        var sem = await new CloudSincronizador(n).Sincronizar(10, Saves, Backup, Base, permitirEnvio: false);
        Assert.Empty(n.Envios);
        Assert.Contains("Enviar: a.sav", sem.Pendentes);
        var com = await new CloudSincronizador(n).Sincronizar(10, Saves, Backup, Base, permitirEnvio: true);
        Assert.Equal(new[] { "a.sav" }, com.Enviados);
        Assert.Equal("v2-jogado-no-switch", Encoding.UTF8.GetString(n.Arquivos["a.sav"].Dados));
    }

    [Fact]
    public async Task Os_dois_lados_mudaram_e_conflito_sem_mexer_em_nada()
    {
        var n = new NuvemFalsa(); n.Arquivos["a.sav"] = (B("v1"), DateTimeOffset.UnixEpoch);
        await new CloudSincronizador(n).Sincronizar(10, Saves, Backup, Base, false);
        Local("a.sav", "local-novo"); n.Arquivos["a.sav"] = (B("nuvem-nova"), DateTimeOffset.UnixEpoch.AddDays(2));
        var r = await new CloudSincronizador(n).Sincronizar(10, Saves, Backup, Base, permitirEnvio: true);
        Assert.Equal(new[] { "a.sav" }, r.Conflitos);
        Assert.Equal("local-novo", LerLocal("a.sav"));
        Assert.Equal("nuvem-nova", Encoding.UTF8.GetString(n.Arquivos["a.sav"].Dados));
        Assert.Empty(n.Envios);
    }

    [Fact]
    public async Task Backup_antes_de_sobrescrever_o_local()
    {
        var n = new NuvemFalsa(); n.Arquivos["a.sav"] = (B("v1"), DateTimeOffset.UnixEpoch);
        await new CloudSincronizador(n).Sincronizar(10, Saves, Backup, Base, false);
        n.Arquivos["a.sav"] = (B("v2-de-outro-pc"), DateTimeOffset.UnixEpoch.AddDays(3));
        var r = await new CloudSincronizador(n).Sincronizar(10, Saves, Backup, Base, false);
        Assert.Equal(new[] { "a.sav" }, r.Baixados);
        Assert.NotNull(r.Backup);
        Assert.Equal("v1", File.ReadAllText(Path.Combine(r.Backup!, "a.sav")));
        Assert.Equal("v2-de-outro-pc", LerLocal("a.sav"));
    }

    [Fact]
    public async Task Download_corrompido_nao_e_gravado()
    {
        var n = new NuvemFalsa { CorromperDownload = true }; n.Arquivos["a.sav"] = (B("bom"), DateTimeOffset.UnixEpoch);
        await Assert.ThrowsAsync<InvalidDataException>(() => new CloudSincronizador(n).Sincronizar(10, Saves, Backup, Base, false));
        Assert.False(File.Exists(CloudArquivos.CaminhoLocal(Saves, "a.sav")));
    }

    [Fact]
    public async Task Nome_malicioso_da_nuvem_e_recusado_antes_de_escrever()
    {
        var n = new NuvemFalsa(); n.Arquivos["../../.bashrc"] = (B("ataque"), DateTimeOffset.UnixEpoch);
        n.Arquivos["ok.sav"] = (B("ok"), DateTimeOffset.UnixEpoch);
        await Assert.ThrowsAsync<InvalidDataException>(() => new CloudSincronizador(n).Sincronizar(10, Saves, Backup, Base, false));
        Assert.False(Directory.Exists(Saves), "nada foi escrito");
        Assert.Throws<InvalidDataException>(() => CloudArquivos.CaminhoLocal(Saves, "/etc/passwd"));
        Assert.Throws<InvalidDataException>(() => CloudArquivos.CaminhoLocal(Saves, "a\\..\\..\\b"));
    }

    [Fact]
    public void Arquivo_compactado_em_zip_e_aberto_e_conferido()
    {
        var original = B(new string('x', 5000));
        var ms = new MemoryStream();
        using (var z = new ZipArchive(ms, ZipArchiveMode.Create, leaveOpen: true)) using (var s = z.CreateEntry("f").Open()) s.Write(original);
        Assert.Equal(original, CloudArquivos.Descompactar(ms.ToArray(), original.Length));
        Assert.Equal(original, CloudArquivos.Descompactar(original, original.Length));
        Assert.Throws<InvalidDataException>(() => CloudArquivos.Descompactar(ms.ToArray(), 1234));
    }
}

public class CloudBaseTestes : IDisposable
{
    readonly string _raiz = Path.Combine(Path.GetTempPath(), "rhos-cloudb-" + Guid.NewGuid());
    public void Dispose() { if (Directory.Exists(_raiz)) Directory.Delete(_raiz, true); }

    [Fact]
    public async Task Conflito_nao_resolvido_continua_conflito_e_nao_vira_envio_nem_download()
    {
        string S = Path.Combine(_raiz, "s"), Bk = Path.Combine(_raiz, "b"), Bs = Path.Combine(_raiz, "e.json");
        var n = new NuvemFalsa(); n.Arquivos["a.sav"] = (Encoding.UTF8.GetBytes("v1"), DateTimeOffset.UnixEpoch);
        await new CloudSincronizador(n).Sincronizar(1, S, Bk, Bs, false);
        File.WriteAllText(Path.Combine(S, "a.sav"), "local");
        n.Arquivos["a.sav"] = (Encoding.UTF8.GetBytes("nuvem"), DateTimeOffset.UnixEpoch.AddDays(1));
        for (int i = 0; i < 3; i++)
        {
            var r = await new CloudSincronizador(n).Sincronizar(1, S, Bk, Bs, permitirEnvio: true);
            Assert.Equal(new[] { "a.sav" }, r.Conflitos);
        }
        Assert.Equal("local", File.ReadAllText(Path.Combine(S, "a.sav")));
        Assert.Empty(n.Envios);
    }
}
