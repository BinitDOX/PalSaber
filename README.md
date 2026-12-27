# PalSaber

Companion mod for Beat Saber on Meta Quest. Adds an animated character to the menu and to gameplay.

- **Current version:** 1.0.1
- **Compatible Beat Saber version:** 1.40.8

![Cover](cover.png)

## Video

https://github.com/user-attachments/assets/9059de5f-184f-4f3e-9a1c-41cb5d89e1b5


## Screenshots

![Companion in the menu](images/menu.jpg)

| | |
|---|---|
| ![High five](images/high-five.jpg)<br>High five | ![Rock paper scissors](images/rock-paper-scissors.jpg)<br>Rock paper scissors |
| ![Phone camera](images/phone-camera.jpg)<br>Phone camera | ![Snack](images/snack.jpg)<br>Snack |
| ![Tip card](images/tip-card.jpg)<br>Tip card | ![Duel](images/duel.jpg)<br>Duel |

![Photos taken in the game](images/photos.jpg)

Photos taken in the game

## Installation

1.  Download `PalSaber.qmod` from the [releases page](https://github.com/BinitDOX/PalSaber/releases).
2.  Open [Mods Before Friday (MBF)](https://mbf.bsquest.xyz/) and connect the Quest by USB.
3.  Select **Upload File** and choose `PalSaber.qmod`. Required mods are installed automatically.
4.  Start the game. Settings: **Mod Settings > PalSaber**.

Optional: [TriickSaber](https://github.com/BinitDOX/TriickSaber) v0.4.0 or newer, for throwing sabers.

## Performance

| | Song, companion off | Song, companion on | Duel |
|---|---|---|---|
| Frame rate | 90 fps | 90 fps | 89 fps |
| GPU time per frame | 5.2 ms | 6.2 ms | 7.4 ms |
| GPU load | 59 % | 68 % | 78 % |
| CPU load | 33 to 34 % | 39 to 40 % | 43 % |

Measured on a Quest 2 at 90 Hz with a development build.

## Building from source

Requirements: Android NDK r27c (27.2.12479018), [QPM](https://github.com/QuestPackageManager/QPM.CLI), PowerShell 7, CMake, Ninja.

1.  `qpm restore`, with the NDK set up for QPM (`qpm ndk --help`, or the environment variable `ANDROID_NDK_HOME`)
2.  `pwsh ./scripts/build.ps1`, output: `build/libPalSaber.so`

## Credits

Features, design, implementation, testing and release by a team of Claude agents, working largely autonomously. Third-party work: see [CREDITS.md](CREDITS.md).

## Licence

PalSaber source code: MIT License (see [LICENSE](LICENSE)). Models, animations and voice clips are excluded and remain under the terms of their respective owners. Third-party licences: [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).
