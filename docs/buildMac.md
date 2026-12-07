# Build Guide: macOS

This guide explains how to build **3SX (Street Fighter III: 3rd Strike)** on macOS.

Clone the repository with its submodules, or initialize them in an existing checkout:

```bash
git clone --recurse-submodules <REPOSITORY_URL>
git submodule update --init --recursive
```

## 1. Verify Xcode Command Line Tools

Check whether the command line tools are installed:

```bash
xcode-select -p
```

If the command does not return a valid path, install them:

```bash
xcode-select --install
```

The dependency scripts also require CMake. Confirm that it is available:

```bash
cmake --version
```

If necessary, install CMake and the supporting build tools using your preferred package manager. For example, with Homebrew:

```bash
brew install cmake nasm pkg-config
```

## 2. Prepare `third_party`

If the build complains about missing `.a` libraries, headers, or dependencies, check `third_party/` first.

Platform-specific build scripts are stored in `scripts/build/`.

For macOS:

```bash
bash scripts/build/build-deps-macos.sh
```

If you prefer the root shortcut, you can also run:

```bash
bash build-deps.sh
```

These scripts prepare FFmpeg, SDL3, libcdio, minizip-ng, and tf-psa-crypto in `third_party/`.

## 3. Configure and build

Configure the project:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```

> [!NOTE]
> Run the configure command again after changing `CMakeLists.txt` or an install rule.

Build the project:

```bash
cmake --build build --parallel
```

> [!NOTE]
> If nothing changed since the last successful build, Ninja may report `no work to do.`. That is expected.

## 4. Install the final output

Install the final output:

```bash
cmake --install build --prefix build/application
```

> [!NOTE]
> `cmake --install` does not rebuild the app. It only copies and organizes artifacts already generated in `build/`.

## 5. Add game assets

> [!IMPORTANT]
> The game will not run correctly without the original assets.
> You must use your own legally obtained original copy of the game.
> This repository is not affiliated with or endorsed by Capcom and does not include proprietary game assets.

The installed application contains:

```text
build/application/3SX.app
build/application/sf3config.app
build/application/recomplauncher.json
build/application/data/img/bezel.png
```

The configurator's intermediate bundle is generated under `appConfig/build/`. The install step copies both application bundles and their dynamic libraries to the final layout.

Create the resources directory alongside the game bundle and place your legally obtained resource at:

```text
build/application/resources/SF33RD.AFS
```

Keep both apps together in a writable directory. The game and configurator use the same `data/config` beside the bundles. The game also stores saves and replays under `data/saves/`, logs under `data/`, and screenshots under `prints/`. If you followed an older guide and stored files inside `3SX.app/Contents/MacOS/`, copy the files you want to keep to the corresponding folders beside the bundle before updating.

> [!WARNING]
> If a failed CMake configuration leaves `build/` inconsistent, remove `build/CMakeCache.txt` and `build/CMakeFiles/`, or recreate the entire `build/` directory, before configuring again.

## Native hardware validation status

Compilation and runtime validation on real Mac hardware are still pending. The build scripts have been reviewed statically, but the complete game flow must be tested on a native macOS machine before this platform is considered validated.

Pending checks include startup, ISO selection and cancellation, `SF33RD.AFS` extraction, portable writes beside the app bundle, `error.log`, MC1/MC2 saves, replays, audio, input, window behavior, shutdown and dynamic-library resolution.

---

# Guia de Compilacao: macOS

Este guia explica como compilar o **3SX (Street Fighter III: 3rd Strike)** no macOS.

Clone o repositorio com seus submodulos ou inicialize-os em um checkout existente:

```bash
git clone --recurse-submodules <URL_DO_REPOSITORIO>
git submodule update --init --recursive
```

## 1. Verifique as Xcode Command Line Tools

Confira se as ferramentas de linha de comando estao instaladas:

```bash
xcode-select -p
```

Se o comando nao retornar um caminho valido, instale as ferramentas:

```bash
xcode-select --install
```

Os scripts de dependencias tambem precisam do CMake. Confirme que ele esta disponivel:

```bash
cmake --version
```

Se necessario, instale o CMake e as ferramentas auxiliares com o gerenciador de pacotes de sua preferencia. Por exemplo, usando Homebrew:

```bash
brew install cmake nasm pkg-config
```

## 2. Prepare `third_party`

Se o build reclamar de bibliotecas `.a`, headers ou dependencias faltando, verifique `third_party/` primeiro.

Os scripts especificos por plataforma ficam em `scripts/build/`.

Para macOS:

```bash
bash scripts/build/build-deps-macos.sh
```

Se preferir usar o atalho da raiz, voce tambem pode rodar:

```bash
bash build-deps.sh
```

Esses scripts preparam FFmpeg, SDL3, libcdio, minizip-ng e tf-psa-crypto em `third_party/`.

## 3. Configure e compile

Configure o projeto:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```

> [!NOTE]
> Execute novamente o comando de configuracao depois de alterar `CMakeLists.txt` ou alguma regra de instalacao.

Compile o projeto:

```bash
cmake --build build --parallel
```

> [!NOTE]
> Se nada mudou desde o ultimo build bem-sucedido, o Ninja pode responder `no work to do.`. Isso e esperado.

## 4. Instale a saida final

Instale a saida final:

```bash
cmake --install build --prefix build/application
```

> [!NOTE]
> `cmake --install` nao recompila o app. Ele apenas copia e organiza os artefatos ja gerados em `build/`.

## 5. Adicione os assets do jogo

> [!IMPORTANT]
> O jogo nao vai funcionar corretamente sem os assets originais.
> Voce deve usar sua propria copia original obtida legalmente.
> Este repositorio nao possui afiliacao nem endosso da Capcom e nao inclui assets proprietarios do jogo.

A aplicacao instalada contem:

```text
build/application/3SX.app
build/application/sf3config.app
build/application/recomplauncher.json
build/application/data/img/bezel.png
```

O bundle intermediario do configurador e gerado em `appConfig/build/`. O passo de instalacao copia os dois bundles e suas bibliotecas dinamicas para a estrutura final.

Crie a pasta de recursos ao lado do bundle do jogo e coloque o recurso obtido legalmente em:

```text
build/application/resources/SF33RD.AFS
```

Mantenha os dois apps juntos em uma pasta gravavel. O jogo e o configurador usam o mesmo `data/config` ao lado dos bundles. O jogo tambem grava saves e replays em `data/saves/`, logs em `data/` e capturas em `prints/`. Se voce seguiu um guia antigo e guardou arquivos dentro de `3SX.app/Contents/MacOS/`, copie os arquivos que quer preservar para as pastas correspondentes ao lado do bundle antes de atualizar.

> [!WARNING]
> Se uma configuracao incompleta do CMake deixar `build/` inconsistente, remova `build/CMakeCache.txt` e `build/CMakeFiles/` ou recrie toda a pasta `build/` antes de configurar novamente.

## Situacao da validacao em hardware real

A compilacao e a execucao em hardware Mac real ainda estao pendentes. Os scripts de build foram revisados estaticamente, mas o fluxo completo do jogo precisa ser testado em uma maquina macOS nativa antes que esta plataforma seja considerada validada.

Os testes pendentes incluem inicializacao, selecao e cancelamento da ISO, extracao do `SF33RD.AFS`, escrita portatil ao lado do app bundle, `error.log`, saves no MC1/MC2, replays, audio, input, comportamento da janela, encerramento e resolucao das bibliotecas dinamicas.
