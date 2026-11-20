using RhOS.SteamServices;
using Xunit;

public class TokenStoreTestes : IDisposable
{
    private readonly string _dir = Path.Combine(Path.GetTempPath(), "rhos-token-" + Guid.NewGuid());
    public void Dispose() { if (Directory.Exists(_dir)) Directory.Delete(_dir, true); }

    [Fact]
    public void Salva_com_permissao_0600_e_carrega()
    {
        var t = new TokenStore(_dir);
        t.Salvar(new SessaoSalva("conta", "token-falso", DateTimeOffset.UnixEpoch));
        Assert.Equal(UnixFileMode.UserRead | UnixFileMode.UserWrite, File.GetUnixFileMode(t.Caminho));
        Assert.Equal("token-falso", t.Carregar()!.RefreshToken);
    }

    [Fact]
    public void Token_exposto_para_outros_usuarios_e_descartado()
    {
        var t = new TokenStore(_dir);
        t.Salvar(new SessaoSalva("conta", "token-falso", DateTimeOffset.UnixEpoch));
        File.SetUnixFileMode(t.Caminho, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.OtherRead);
        Assert.Null(t.Carregar());
        Assert.False(File.Exists(t.Caminho));
    }

    [Fact]
    public void Arquivo_corrompido_ou_vazio_nao_vira_sessao()
    {
        var t = new TokenStore(_dir);
        Directory.CreateDirectory(_dir);
        File.WriteAllText(t.Caminho, "{ quebrado");
        File.SetUnixFileMode(t.Caminho, UnixFileMode.UserRead | UnixFileMode.UserWrite);
        Assert.Null(t.Carregar());
        Assert.Throws<ArgumentException>(() => t.Salvar(new SessaoSalva("", "x", DateTimeOffset.UnixEpoch)));
    }
}

public class CloudSyncTestes
{
    static ArquivoSave A(string n, string h) => new(n, h, h.Length, DateTimeOffset.UnixEpoch);
    static Acao Acao(IReadOnlyList<Decisao> d, string n) => d.Single(x => x.Nome == n).Acao;

    [Fact]
    public void Decide_cada_caso_sem_sobrescrever_nada_em_silencio()
    {
        var base_ = new[] { A("igual", "1"), A("local", "1"), A("nuvem", "1"), A("ambos", "1"), A("sumiu-nuvem", "1"), A("sumiu-local", "1") };
        var local = new[] { A("igual", "1"), A("local", "2"), A("nuvem", "1"), A("ambos", "2"), A("sumiu-nuvem", "1"), A("novo-local", "9") };
        var nuvem = new[] { A("igual", "1"), A("local", "1"), A("nuvem", "3"), A("ambos", "3"), A("sumiu-local", "1"), A("novo-nuvem", "8") };
        var d = CloudSync.Decidir(local, nuvem, base_);
        Assert.Equal(RhOS.SteamServices.Acao.Igual, Acao(d, "igual"));
        Assert.Equal(RhOS.SteamServices.Acao.Enviar, Acao(d, "local"));
        Assert.Equal(RhOS.SteamServices.Acao.Baixar, Acao(d, "nuvem"));
        Assert.Equal(RhOS.SteamServices.Acao.Conflito, Acao(d, "ambos"));
        Assert.Equal(RhOS.SteamServices.Acao.ApagarLocal, Acao(d, "sumiu-nuvem"));
        Assert.Equal(RhOS.SteamServices.Acao.ApagarNuvem, Acao(d, "sumiu-local"));
        Assert.Equal(RhOS.SteamServices.Acao.Enviar, Acao(d, "novo-local"));
        Assert.Equal(RhOS.SteamServices.Acao.Baixar, Acao(d, "novo-nuvem"));
    }

    [Fact]
    public void Primeira_sincronizacao_com_arquivos_diferentes_e_conflito()
    {
        var d = CloudSync.Decidir(new[] { A("save", "1") }, new[] { A("save", "2") }, Array.Empty<ArquivoSave>());
        Assert.Equal(RhOS.SteamServices.Acao.Conflito, d.Single().Acao);
        Assert.True(d.Single().PrecisaBackupLocal);
    }

    [Fact]
    public void Backup_antes_de_mexer_no_local()
    {
        var d = CloudSync.Decidir(new[] { A("s", "1") }, new[] { A("s", "2") }, new[] { A("s", "1") });
        Assert.Equal(RhOS.SteamServices.Acao.Baixar, d.Single().Acao);
        Assert.True(d.Single().PrecisaBackupLocal);
        var envio = CloudSync.Decidir(new[] { A("s", "2") }, new[] { A("s", "1") }, new[] { A("s", "1") });
        Assert.False(envio.Single().PrecisaBackupLocal);
    }

    [Fact]
    public void Backup_copia_a_arvore_de_saves()
    {
        var raiz = Path.Combine(Path.GetTempPath(), "rhos-cloud-" + Guid.NewGuid());
        var saves = Path.Combine(raiz, "saves", "slot1"); Directory.CreateDirectory(saves);
        File.WriteAllText(Path.Combine(saves, "a.sav"), "dados");
        var destino = CloudSync.Backup(Path.Combine(raiz, "saves"), Path.Combine(raiz, "backup"), 367520, DateTimeOffset.UnixEpoch);
        Assert.Equal("dados", File.ReadAllText(Path.Combine(destino, "slot1", "a.sav")));
        Directory.Delete(raiz, true);
    }
}

public class PlataformasTestes
{
    [Fact]
    public void Ordem_de_preferencia_arm64_x86_windows()
    {
        var p = Plataformas.Disponiveis("windows,linux", new[] { new Plataformas.Depot("linux", "arm64"), new Plataformas.Depot("linux", null), new Plataformas.Depot("windows", null) });
        Assert.Equal(new[] { "linux-arm64", "linux-x86", "windows" }, p);
    }

    [Fact]
    public void So_windows_vai_para_proton()
    {
        Assert.Equal(new[] { "windows" }, Plataformas.Disponiveis("windows", new[] { new Plataformas.Depot(null, null) }));
    }

    [Fact]
    public void Linux_sem_detalhe_de_depot_e_x86()
    {
        Assert.Equal(new[] { "linux-x86" }, Plataformas.Disponiveis("linux", Array.Empty<Plataformas.Depot>()));
    }
}

public class LicencasTestes
{
    [Fact]
    public void Token_de_cada_pacote_vai_para_o_PICS_e_o_nao_zero_vence()
    {
        var t = Licencas.Tokens(new (uint, ulong)[] { (10, 0), (10, 555), (20, 7), (20, 0), (30, 0) });
        Assert.Equal(555ul, t[10]);
        Assert.Equal(7ul, t[20]);
        Assert.Equal(0ul, t[30]);
        Assert.Equal(3, t.Count);
    }

    [Fact]
    public void Lote_do_PICS_e_menor_que_a_biblioteca_grande()
    {
        Assert.InRange(SteamSession.LotePics, 50, 500);
        Assert.Equal(10, Enumerable.Range(0, 1866).Chunk(SteamSession.LotePics).Count());
    }
}

public class SessoesTestes : IDisposable
{
    private readonly string _dir = Path.Combine(Path.GetTempPath(), "rhos-sess-" + Guid.NewGuid());
    public void Dispose() { if (Directory.Exists(_dir)) Directory.Delete(_dir, true); }

    [Theory]
    [InlineData(SteamKit2.EResult.Expired, true)]
    [InlineData(SteamKit2.EResult.Revoked, true)]
    [InlineData(SteamKit2.EResult.AccessDenied, true)]
    [InlineData(SteamKit2.EResult.TryAnotherCM, false)]
    [InlineData(SteamKit2.EResult.ServiceUnavailable, false)]
    [InlineData(SteamKit2.EResult.Busy, false)]
    [InlineData(SteamKit2.EResult.Timeout, false)]
    public void So_token_invalido_apaga_a_sessao(SteamKit2.EResult r, bool apaga)
        => Assert.Equal(apaga, Sessoes.TokenInvalido(r));

    [Fact]
    public void Tmp_antigo_com_0644_nao_deixa_o_token_exposto()
    {
        var t = new TokenStore(_dir);
        Directory.CreateDirectory(_dir);
        var tmp = t.Caminho + ".tmp";
        File.WriteAllText(tmp, "lixo");
        File.SetUnixFileMode(tmp, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.GroupRead | UnixFileMode.OtherRead);
        t.Salvar(new SessaoSalva("conta", "token-falso", DateTimeOffset.UnixEpoch));
        Assert.Equal(UnixFileMode.UserRead | UnixFileMode.UserWrite, File.GetUnixFileMode(t.Caminho));
        Assert.NotNull(t.Carregar());
    }
}
