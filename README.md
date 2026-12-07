<p align="center"><img src="docs/logo.png" width="128" alt=""></p>

<h1 align="center">Open Factory Studio</h1>

<p align="center">A free editor for M.U.G.E.N and Ikemen GO characters, stages and screenpacks.</p>

<p align="center">
  <a href="https://github.com/HBProductionOfficial/OpenFactoryStudio/releases/latest"><img src="https://img.shields.io/github/v/release/HBProductionOfficial/OpenFactoryStudio?label=download" alt="Latest release"></a>
  <img src="https://img.shields.io/badge/runs%20on-Windows%20%7C%20Linux-blue" alt="Runs on Windows and Linux">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-green" alt="GPL-3.0"></a>
</p>

It looks and works like Fighter Factory Studio 3.7, so if you've used that, you'll find your way around. It runs on Windows and Linux.

<table>
  <tr>
    <td width="50%"><img src="docs/screenshots/sprites.png" alt="Sprites editor with Kung Fu Man"><p align="center">Sprites and palettes</p></td>
    <td width="50%"><img src="docs/screenshots/animations.png" alt="Animations editor with the attack box of a punch"><p align="center">Animations and their collision boxes</p></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/code.png" alt="States code editor"><p align="center">Code with highlighting, completion and a checker</p></td>
    <td><img src="docs/screenshots/emulator.png" alt="Kung Fu Man against Kung Fu Man in the emulator"><p align="center">The built-in emulator</p></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/optimize.png" alt="Optimize project listing what Kung Fu Man doesn't use"><p align="center">Optimize project</p></td>
    <td><img src="docs/screenshots/aero.png" alt="The Animations editor in the Aero theme"><p align="center">The Aero theme</p></td>
  </tr>
</table>

## What it does

- Editors for sprites, animations, palettes, sounds, backgrounds and code.
- A built-in emulator to try a character against another without leaving the editor.
- Run in engine starts your own M.U.G.E.N or Ikemen GO with the character or stage you are working on. If that engine is missing a character or stage, it can copy one in.
- The code editors know Ikemen GO's additions, ZSS state files included. Ctrl+click on a controller or trigger shows its documentation, and F12 goes to the state, animation or sound a number names.
- Tools > Optimize project finds what a character doesn't use and what could be stored smaller.
- Seven themes: Fighter Factory's Neo, Ultimate and Classic looks, and the new Aero.
- Lua scripts can add tools of your own.

## Download

Get it from the [releases page](https://github.com/HBProductionOfficial/OpenFactoryStudio/releases). For Windows there is an installer and a portable zip, for Linux an AppImage.

No game files come with it. The emulator and Run in engine use your own M.U.G.E.N or Ikemen GO folder.

## Building

See [Building.pdf](docs/Building.pdf).

## License

GPL-3.0, see [LICENSE](LICENSE). The libraries it uses are listed in [Third party notices.pdf](Third%20party%20notices.pdf). Changes in each version are in [CHANGELOG.md](CHANGELOG.md).
