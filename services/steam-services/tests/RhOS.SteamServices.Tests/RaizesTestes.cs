using System.Text;
using RhOS.SteamServices;
using Xunit;

/// Raízes do Steam Cloud -> pastas reais no prefixo do Proton.
public class RaizesTestes : IDisposable
{
    readonly string _t = Path.Combine(Path.GetTempPath(), "rhos-raizes-" + Guid.NewGuid());
    public void Dispose() { if (Directory.Exists(_t)) Directory.Delete(_t, true); }
    string Pfx => Path.Combine(_t, "compatdata", "10");
    string Usuario => Path.Combine(Pfx, "pfx", "drive_c", "users", "steamuser");
    RaizesCloud R() => RaizesCloud.Proton(Pfx, Path.Combine(_t, "remote"), Path.Combine(_t, "jogo"), Path.Combine(_t, "home"));

    [Theory]
    [InlineData("%WinAppDataLocal%Empresa/Jogo/s.dat", "AppData/Local/Empresa/Jogo/s.dat")]
    [InlineData("%WinAppDataLocalLow%E/s.dat", "AppData/LocalLow/E/s.dat")]
    [InlineData("%WinAppDataRoaming%E/s.dat", "AppData/Roaming/E/s.dat")]
    [InlineData("%WinMyDocuments%My Games/E/s.dat", "Documents/My Games/E/s.dat")]
    [InlineData("%WinSavedGames%E/s.dat", "Saved Games/E/s.dat")]
    public void Raizes_do_windows_vao_para_o_prefixo_do_proton(string nome, string relativo)
        => Assert.Equal(Path.GetFullPath(Path.Combine(Usuario, relativo)), R().Caminho(nome));

    [Fact]
    public void Instalacao_linux_e_remote()
    {
        var r = R();
        Assert.Equal(Path.GetFullPath(Path.Combine(_t, "jogo", "saves", "a.sav")), r.Caminho("%GameInstall%saves/a.sav"));
        Assert.Equal(Path.GetFullPath(Path.Combine(_t, "home", ".local", "share", "E", "a")), r.Caminho("%LinuxXdgDataHome%E/a"));
        Assert.Equal(Path.GetFullPath(Path.Combine(_t, "remote", "a.sav")), r.Caminho("a.sav"));
        Assert.Equal(r.Caminho("%winappdatalocal%E/a"), r.Caminho("%WinAppDataLocal%E/a")); // maiúsculas não importam
    }

    [Theory]
    [InlineData("%RaizQueNaoExiste%a")]          // raiz desconhecida: recusa, não inventa lugar
    [InlineData("%WinAppDataLocal%../../../x")] // nada sai da raiz
    [InlineData("%WinAppDataLocal")]            // malformado
    [InlineData("%WinAppDataLocal%a/%GameInstall%b")]
    public void Nomes_perigosos_ou_desconhecidos_sao_recusados(string nome)
        => Assert.Throws<InvalidDataException>(() => R().Caminho(nome));

    [Fact]
    public void Sem_pasta_de_instalacao_GameInstall_e_recusado()
        => Assert.Throws<InvalidDataException>(() => RaizesCloud.Proton(Pfx, Path.Combine(_t, "r")).Caminho("%GameInstall%a"));

    [Fact]
    public async Task Sincronizar_grava_no_prefixo_e_faz_backup_por_arquivo()
    {
        var n = new NuvemFalsa();
        var nome = "%WinAppDataLocal%Empresa/Jogo/slot.sav";
        n.Arquivos[nome] = (Encoding.UTF8.GetBytes("v1"), DateTimeOffset.UnixEpoch.AddDays(1));
        var base_ = Path.Combine(_t, "estado.json"); var bkp = Path.Combine(_t, "backup");
        await new CloudSincronizador(n).Sincronizar(10, R(), bkp, base_, permitirEnvio: false);
        var noPrefixo = Path.Combine(Usuario, "AppData", "Local", "Empresa", "Jogo", "slot.sav");
        Assert.Equal("v1", File.ReadAllText(noPrefixo));

        n.Arquivos[nome] = (Encoding.UTF8.GetBytes("v2"), DateTimeOffset.UnixEpoch.AddDays(2));
        var r = await new CloudSincronizador(n).Sincronizar(10, R(), bkp, base_, permitirEnvio: false);
        Assert.Equal("v2", File.ReadAllText(noPrefixo));
        Assert.Equal("v1", File.ReadAllText(Path.Combine(r.Backup!, "WinAppDataLocal", "Empresa", "Jogo", "slot.sav")));
    }

    [Fact]
    public async Task Raiz_desconhecida_na_nuvem_nao_escreve_nada()
    {
        var n = new NuvemFalsa();
        n.Arquivos["%WinAppDataLocal%ok.sav"] = (Encoding.UTF8.GetBytes("a"), DateTimeOffset.UnixEpoch);
        n.Arquivos["%MacHome%x.sav"] = (Encoding.UTF8.GetBytes("b"), DateTimeOffset.UnixEpoch);
        await Assert.ThrowsAsync<InvalidDataException>(() =>
            new CloudSincronizador(n).Sincronizar(10, R(), Path.Combine(_t, "b"), Path.Combine(_t, "e.json"), false));
        Assert.False(Directory.Exists(Pfx), "valida todos os nomes antes de qualquer escrita");
    }
}
