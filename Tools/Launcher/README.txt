Robot Duel Launcher 0.1 - Windows prototype

Run Windows/RobotDuelLauncher.exe. Keep hpatchz.exe and Licenses next to it.
The application checks the public AlexSVR123/robot-duel GitHub Releases feed.
No GitHub login is required for players.

First installation: Install downloads the full verified Windows build.
Later installations: Update chooses a chain of smaller binary patches when
available. An old version does not require a full download just because it
is old. The release history retains predecessor manifest links and patches.
If the chain is missing, damaged, or larger than the full build, the launcher
uses the full build. Repair always downloads the complete current build.

Updates are reconstructed separately and checked by SHA-256 before the active
version pointer changes. Existing builds remain intact. Roll back selects the
previous build and pauses automatic updates. The game can run offline after
installation, including when GitHub is temporarily unavailable.

Game versions and download cache:
  %LOCALAPPDATA%\RobotDuelLauncher
The launcher does not delete or modify the game's separate Unreal save folder.
This prototype retains old builds/downloads; automatic disk cleanup is not
implemented yet. The launcher itself currently updates by replacing its ZIP.

Status: compiled; 22 local integration checks pass, including a two-patch
update, checksum validation, cancellation, repair, rollback, and ZIP traversal
rejection. Tests use generated binary fixtures, not a measured real-game patch.
The GitHub end-to-end release flow still needs the first published game build
and the TeamCity release credential. No game release was published by this setup.
The preview image uses illustrative version numbers and download sizes.

Source and release preparation tooling are included in Source/.
Build-Launcher.ps1 uses the Windows .NET Framework compiler and a checksum-pinned
HDiffPatch v5.1.3 Windows release. It does not require Electron or Python on a
player's PC. The build machine uses Python for preparing verified release assets.
