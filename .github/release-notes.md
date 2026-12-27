Superman 64, recompiled to run natively on Windows and Linux. It's still Superman 64. We're sorry.

**Downloads**
- **Windows:** `Superman64Recompiled-<version>-windows-x64.zip`. Unzip it and run `Superman64Recompiled.exe`.
- **Linux:** `Superman64Recompiled-<version>-x86_64.AppImage`. Run `chmod +x` on it, then run it.

The first time it starts, it asks for your **Superman (Europe) (En,Fr,De,Es,It,Nl)** ROM (`.z64`, `.n64` or `.v64`): click **Browse...** or drop the file on the window. It then builds the game code for your PC, which takes a minute or so, once. No game code or data is included in these downloads.

**New in 1.1.4**
- **Fixed the crash at the end of level 1** ([#5](https://github.com/Mcm190/Superman64Unfortunately/issues/5)). After the last stage of a level the game calls a small function that the recompiler had missed, so the game closed itself there. All levels use the same one, so this fixes the end of every level. The game code is built again by itself the first time you start this version, and your saves stay. Thanks to everyone who reported it.
- **Draw distance now has four steps:** GAME, 2X GAME, 3X GAME and FULL, in PC OPTIONS and in RecompLauncher. FULL draws the whole city, which is heavy on some PCs. If the frame rate drops there, try 2X or 3X. Your current setting is kept.

**New in 1.1.3**
- **Fixed the Windows version closing at startup** with "Cannot link libraries with conflicting compiler versions" ([#3](https://github.com/Mcm190/Superman64Unfortunately/issues/3)). The DirectX 12 shaders were built with a different version of Microsoft's shader compiler than the one included in the download. Both now come from the same one, so there's no need to replace or patch any DLLs. Thanks to MasterTaki1 for the report.

**New in 1.1.2**
- **No more flickering buildings at 60 fps.** 1.1.1's speed-up sometimes paired an object with the wrong one, so buildings flickered on the in-between frames. Objects are now paired with the nearest one from the previous frame, which picks the same matches as before at a fraction of the cost.
- **No more one-frame jumps when crossing the city.** The game re-centres its coordinates every 512 units as you fly, which made the in-between frame draw the city from the wrong spot. The renderer now detects this and carries the previous frame across.
- Objects that appear or disappear between frames are no longer blended with an unrelated object.

**New in 1.1.1**
- **60 fps no longer slows to a crawl in gameplay.** The renderer's frame interpolation compared every copy of a repeated mesh (the city's buildings) against every other copy each frame, which at a long draw distance stalled rendering at well under 1 fps. Repeated meshes are now only matched against nearby copies in draw order.
- **New default settings:** 60 fps, fog on, game draw distance. Existing `graphics.json` settings are kept.

**New in 1.1.0**
- **RecompLauncher Easy Setup**: both the Windows zip and Linux AppImage now ship `recomplauncher.json` and headless setup (`--prepare` / `RECOMPLAUNCHER_DATA`), so RecompLauncher can verify your ROM, build the game code, manage graphics settings, and keep saves and updates in one place.
- **Recomp Achievements**: integrated the Recomp Achievements SDK (`rl_achievements` with N64 RDRAM rule evaluation, Controller Pak save-load notifications, cheat detection, and rich presence) for RecompLauncher.

**What's in it**
- Any resolution up to 4K, MSAA, 16:9 by default, and ultrawide with no letterbox bars.
- 25 (original), 60 or 120 fps.
- Fog on/off, and a draw distance from the game's own up to the whole map.
- Controller support with rumble, keyboard and mouse, and Controller Pak saves.
- A PC OPTIONS menu in the main menu and the pause menu, applied instantly.

**Known limitations**
- Only the European ROM is supported for now.
- Controls can't be remapped yet.
- On Linux, use the AppImage. The Windows version's first-run build can't run under Wine or Proton.

`SHA256SUMS.txt` lists the checksums of the files.
