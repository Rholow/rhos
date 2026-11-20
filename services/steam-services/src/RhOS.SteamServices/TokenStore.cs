// RhOS Steam Services: guarda do token de sessão (regra nº 3: credencial só no aparelho).
// Só o refresh token é salvo (nunca senha), num arquivo 0600 dentro de ~/.local/share/rhos/steam/.
// Se o arquivo estiver legível por outros usuários, ele é recusado e apagado.
using System.Text.Json;

namespace RhOS.SteamServices;

public sealed record SessaoSalva(string Conta, string RefreshToken, DateTimeOffset SalvoEm);

public sealed class TokenStore
{
    private readonly string _arquivo;

    public TokenStore(string? diretorio = null)
    {
        var baseDir = diretorio
            ?? Path.Combine(Environment.GetEnvironmentVariable("XDG_DATA_HOME")
                ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), ".local", "share"),
                "rhos", "steam");
        _arquivo = Path.Combine(baseDir, "sessao.json");
    }

    public string Caminho => _arquivo;

    public void Salvar(SessaoSalva s)
    {
        if (string.IsNullOrWhiteSpace(s.Conta) || string.IsNullOrWhiteSpace(s.RefreshToken))
            throw new ArgumentException("conta e token são obrigatórios");
        var dir = Path.GetDirectoryName(_arquivo)!;
        Directory.CreateDirectory(dir);
        File.SetUnixFileMode(dir, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute);
        var tmp = _arquivo + ".tmp";
        // um .tmp antigo (ex.: 0644 de uma queda no meio) manteria o modo dele no FileMode.Create
        File.Delete(tmp);
        // cria já com 0600 antes de escrever o conteúdo
        using (var fs = new FileStream(tmp, new FileStreamOptions
        {
            Mode = FileMode.Create, Access = FileAccess.Write,
            UnixCreateMode = UnixFileMode.UserRead | UnixFileMode.UserWrite,
        }))
            JsonSerializer.Serialize(fs, s);
        File.Move(tmp, _arquivo, overwrite: true);
    }

    public SessaoSalva? Carregar()
    {
        if (!File.Exists(_arquivo)) return null;
        var modo = File.GetUnixFileMode(_arquivo);
        const UnixFileMode outros = UnixFileMode.GroupRead | UnixFileMode.GroupWrite | UnixFileMode.OtherRead | UnixFileMode.OtherWrite;
        if ((modo & outros) != 0)
        {
            File.Delete(_arquivo); // token exposto: descarta e exige novo login
            return null;
        }
        try
        {
            var s = JsonSerializer.Deserialize<SessaoSalva>(File.ReadAllText(_arquivo));
            return s is { Conta.Length: > 0, RefreshToken.Length: > 0 } ? s : null;
        }
        catch (JsonException) { return null; }
    }

    public void Apagar()
    {
        if (File.Exists(_arquivo)) File.Delete(_arquivo);
    }
}
