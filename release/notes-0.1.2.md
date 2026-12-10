# Command Mission Recomp v0.1.2 — 60 Hz video mode

The European disc has its own 60 Hz mode, and the game can now start in it. Set **Video mode** to **60 Hz** in **Options → Graphics…**, on the launcher’s **Display** page or on the RecompLauncher game page, then start the game again. Menus, cutscenes and battles run at 60 frames per second and the game plays at the same speed as before. The disc’s 50 Hz mode stays the default.

- **Steadier frames:** a finished frame is shown in its own video field when the game runs ahead of the renderer.
- **Laptops with two GPUs:** the game asks NVIDIA and AMD drivers for the faster one.
- **Frame rate** still adds interpolated frames to moving 3D scenes, above the video mode’s rate. If 3D scenes run at about half the rate of menus, choose a lower resolution or antialiasing level.
- **Deep folders:** RecompLauncher setup works in a library folder with a long path. Where a path is still too long for Windows, setup says so.
- **Launcher artwork:** the Windows launcher can carry a portrait icon, Home illustration and transparent title logo in the EXE. Windows uses the bundled icon for the launcher window and its shortcut. High Contrast uses the system colors and a text title.

**Updating.** Close the game and the old launcher. Open the [Windows launcher](https://github.com/desmou/MMXCMRecomp/releases/download/v0.1.2/Command-Mission-Recomp-Windows-x64.exe), click **Use existing installation…** and select your installed launcher’s folder. It rebuilds the game from your verified disc files and keeps your saves, bindings and graphics preferences. For RecompLauncher, unpack the [Windows x64 ZIP](https://github.com/desmou/MMXCMRecomp/releases/download/v0.1.2/Command-Mission-Recomp-v0.1.2-Windows-x64.zip) and select its folder with **Developer tools → Add a build**.

The unsigned preview requires an OpenGL 4.1 driver. [Player guide and known limitations](https://github.com/desmou/MMXCMRecomp/blob/v0.1.2/README.md#known-limitations)
