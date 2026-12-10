# Command Mission Recomp v0.1.2 — 60 Hz video mode

The game now runs in the European disc’s own 60 Hz mode. Menus, cutscenes and battles run at 60 frames per second and the game plays at the same speed as before. There is nothing to switch on. If a scene misbehaves, the [player guide](https://github.com/desmou/MMXCMRecomp/blob/v0.1.2/README.md#if-something-goes-wrong) explains how to start in the disc’s original 50 Hz mode.

- **Steadier frames:** a finished frame is shown in its own video field when the game runs ahead of the renderer.
- **Laptops with two GPUs:** the game asks NVIDIA and AMD drivers for the faster one.
- **Frame rate** now also adds frames on menus, the map, battle results and other 2D screens, not only in 3D scenes. A picture that has not changed is shown again, so a rate above 60 keeps a steady pace. If 3D scenes run at about 30 frames per second, choose a lower resolution or antialiasing level.
- **Settings during play:** **F1** opens the settings over the paused game at any time. **Esc → Graphics** opens the same page. Its tabs (Display, Quality, Frame rate, HDR and Game) change with your **L** and **R** bindings, the controller's shoulder buttons. The Game tab holds the campaign's difficulty and the bindings editor.
- **New Game difficulty:** the launcher no longer has this setting, which only chose the first highlighted mode. Choose a mode after **New Game**, or change it with **Esc → Difficulty**, as before.
- **Deep folders:** RecompLauncher setup works in a library folder with a long path. Where a path is still too long for Windows, setup says so.
- **Launcher artwork:** the Windows launcher can carry a portrait icon, Home illustration and transparent title logo in the EXE. Windows uses the bundled icon for the launcher window and its shortcut. High Contrast uses the system colors and a text title.

**Updating.** Close the game and the old launcher. Open the [Windows launcher](https://github.com/desmou/MMXCMRecomp/releases/download/v0.1.2/Command-Mission-Recomp-Windows-x64.exe), click **Use existing installation…** and select your installed launcher’s folder. It rebuilds the game from your verified disc files and keeps your saves, bindings and graphics preferences. For RecompLauncher, unpack the [Windows x64 ZIP](https://github.com/desmou/MMXCMRecomp/releases/download/v0.1.2/Command-Mission-Recomp-v0.1.2-Windows-x64.zip) and select its folder with **Developer tools → Add a build**.

The unsigned preview requires an OpenGL 4.1 driver. [Player guide and known limitations](https://github.com/desmou/MMXCMRecomp/blob/v0.1.2/README.md#known-limitations)
