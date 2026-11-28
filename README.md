# Wardlight: the source code

Wardlight is an original block game about surviving a mist that will not
lift, rebuilding with the people who hid from it, and learning how the
world works from its own laws. It runs on Android phones (down to low-end
ones) and on PCs (Linux, Windows, Mac), alone or played together.

This repository is **the game's code only**, published under the GPL-3.0.
The game's art, sounds, voices, story and texts are by PavioGames, all
rights reserved. The art and sounds are not here: built from this
repository, the game runs and its tests pass, but it has no sound and none
of its art beyond what the code draws. The texts the game shows
(`strings.xml`, `StoryNotes.kt`) are here because the code is built with
them, and stay PavioGames', all rights reserved. Mods and texture packs are welcome:
[wardlight-mods](https://github.com/PavioGames/wardlight-mods).

The game is in development; this copy follows each update.

## Building

- **The game (C), on Linux:** `game/build.sh`, then `game/test.sh` (the
  rules, saves and network tests, and the whole game with no window).
- **PC:** `game/build-pc.sh` (Linux and Windows; `mac` on a Mac).
- **Android:** `./gradlew :app:assembleDebug` (JDK 17 and the Android SDK).

## License

The code is under the GNU General Public License, version 3 (`LICENSE`).
The code from other projects and their licenses are listed in
`game/third_party/README.md`.

---

# Wardlight: o código-fonte

Wardlight é um jogo de blocos original sobre sobreviver a uma névoa que
não vai embora, reconstruir com as pessoas que se esconderam dela e
aprender como o mundo funciona pelas suas próprias leis. Roda em celulares
Android (inclusive os mais simples) e no PC (Linux, Windows, Mac), sozinho
ou jogando junto.

Este repositório é **só o código do jogo**, sob a GPL-3.0. A arte, os sons,
as vozes, a história e os textos são da PavioGames, todos os direitos
reservados. A arte e os sons não estão aqui: feito a partir deste
repositório, o jogo roda e os testes passam, mas sem som e sem a arte além
do que o código desenha. Os textos que o jogo mostra (`strings.xml`,
`StoryNotes.kt`) estão aqui porque o código é feito com eles, e continuam
da PavioGames, todos os direitos reservados.
Mods e pacotes de texturas são bem-vindos:
[wardlight-mods](https://github.com/PavioGames/wardlight-mods).

O jogo está em desenvolvimento; esta cópia acompanha cada atualização.

## Como compilar

- **O jogo (C), no Linux:** `game/build.sh` e depois `game/test.sh`.
- **PC:** `game/build-pc.sh` (Linux e Windows; `mac` num Mac).
- **Android:** `./gradlew :app:assembleDebug` (JDK 17 e o Android SDK).

## Licença

O código está sob a GNU General Public License, versão 3 (`LICENSE`). O
código de outros projetos e as suas licenças estão em
`game/third_party/README.md`.
