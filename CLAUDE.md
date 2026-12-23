# RH Pack — regras gerais

- Responda sempre em português do Brasil.
- Antes de trabalhar, leia rhpack/docs/ESTADO.md e rhemu/docs/ESTADO.md. Decisões antigas: procure com grep em vez de ler os arquivos inteiros.
- Nunca peça permissão nem confirmação: decida, anote nas decisões da versão e siga. Ao fim de cada item: git pull --rebase, commit e push no main.
- Uma pasta por projeto: rhpack (apps/rhboot, apps/rhtransfer, apps/rhlauncher, apps/rhsetup), rhemu e rhsteam.
- Nada roda no PC do Rholow: tudo no GitHub (Claude Code na nuvem e GitHub Actions). Instalar, compilar, montar o pack e publicar são feitos lá; o único passo dele é baixar o zip da release e copiar na raiz do microSD.
- Chaves (*.keys), firmware, BIOS e jogos nunca entram no repositório, na nuvem, no Actions nem no zip. Nunca sigpatches nem sys-patch. Nenhum .nsp no zip nem na release, menos os 5 forwarders do workflow forwarders.yml, que o build.yml põe em rhpack/instalar/ dentro dos dois zips (decisão do dono, C11-4); nada de .nsp solto na release.
- Builds saem em rhpack/build, fora do git; builds antigos são apagados a cada build. O pack é montado pelo workflow .github/workflows/build.yml: push no main atualiza a pré-release rhpack-teste; tag v* (ou Run workflow com a versão) publica a release.
- rhpack/meus-arquivos é versionada no git e vai por cima do pack no zip -microSD, com o mesmo bloqueio de chaves, firmware, BIOS e jogos.
- Componentes de terceiros sempre da página original no GitHub.
- Pode apagar e sobrescrever o que o trabalho pedir, sem perguntar. Nunca apague nem mude os branches antigos do RhOS (cloud/*, importa/rhos-2.5.0, pc/*) nem nada no Google Drive.
- Na nuvem, rode tools/preparar-nuvem.sh primeiro quando o devkitPro não estiver instalado.
- O RhOS antigo é só consulta: está nos branches cloud/*, importa/rhos-2.5.0 e pc/* do Rholow/rhos e na pasta "RhOS" do Google Drive. Nunca apague, mude nem faça merge desses branches, e nada no Drive.
