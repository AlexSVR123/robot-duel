Robot Duel Launcher 0.2 - Windows

Run Windows/RobotDuelLauncher.exe. Keep hpatchz.exe and Licenses next to it.
The application checks the public AlexSVR123/robot-duel GitHub Releases feed.
No GitHub login is required for players.

Use Release branch to choose Main (stable) or a published branch test build.
Only branches with a published playable prerelease appear, not every Git branch.
Refresh releases discovers new builds. Selecting a branch does not install it.
Press Install, then Play. Return to Main to play the stable version again.
Friends in the same online match must install the same build.

Main preserves the existing installation and saves. Each test branch has its
own installation, cache, rollback history and Unreal user/save folder under
channels/branch-<hash>/. Auto update defaults off for new test branches.
Installed branches remain available offline. Your selected branch is remembered.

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
Updates retain the current build and one rollback build per branch. Intermediate
patch outputs and failed staging folders are removed; consumed downloads are
deleted. Before each step the launcher checks free space for its output,
uncached download and a 256 MiB reserve. A patch chain needs at most two temporary
game copies at once, rather than one for every release in the chain.
The launcher itself currently updates by replacing its ZIP.

Validation: test_launcher.py checks stable and branch patch updates, save and
state isolation, rollback, repair, cancellation, feed filtering, SHA verification
and ZIP traversal rejection with generated binary fixtures. The UI preview uses
illustrative version labels; see the PR for actual ASUS publication checks.

Source and release preparation tooling are included in Source/.
Build-Launcher.ps1 uses the Windows .NET Framework compiler and a checksum-pinned
HDiffPatch v5.1.3 Windows release. It does not require Electron or Python on a
player's PC. The build machine uses Python for preparing verified release assets.
