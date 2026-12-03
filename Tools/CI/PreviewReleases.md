# Playable branch releases

Main's automatic release pipeline is unchanged. Preview packaging is opt-in in
TeamCity configuration `RobotDuelPreviews_Playable` (Publish playable branch).
Choose a non-main owner-repository branch in Run custom build. Both Editor/tests
and light checks must have succeeded on the exact source commit first. There
are no VCS triggers and no public fork PR refs. One preview runs at a time on
ASUS-RobotDuel, sharing `Global\BuildboxHeavyWork` with other heavy work.

Deployment: copy a reviewed, committed `Tools/CI` and `Tools/Launcher` snapshot to
`D:\Dev\BuildMachine\CI\Preview\Tools`. Record its source commit beside it, then
run `Tools/CI/Configure-PreviewReleases.ps1 -Activate` on ASUS. This setup owns
only the new preview configuration and never reconfigures the existing checks.
Do not point its steps at scripts inside the branch checkout. Older branches
can be packaged with the trusted distribution tooling without merging it.

The preview build has no release-token environment parameter. Its trusted
publisher imports the existing ASUS DPAPI GitHub release credential only after
the build step succeeds. This is an owner-trusted build host, not a sandbox for
untrusted contributor code. Branch source and build scripts execute as its user.

Source checkout: `D:\Dev\CI\RobotDuelPreview` (CI-owned).
Build output and previous-patch baseline:
`D:\Builds\RobotDuel\Previews\branch-<sha256(branch) first16>\`.
Versions/tags: `preview-branch-<hash>-<build counter>-<source SHA12>`.
The manifest includes the exact source branch and full commit. A missing branch
field in older manifests means main. Cross-branch patch baselines are refused.

Publication creates an immutable GitHub prerelease, marks `make_latest=false`,
and embeds `<!-- robotduel-branch: feature/example -->` in its body. Main's
latest/published markers and patch baseline are untouched. The launcher discovers
the newest valid published prerelease per branch from up to 500 releases, plus
locally installed branches. Older installed branches remain playable offline.

Updating the launcher itself still requires replacing its small ZIP once.
It has no launcher self-update mechanism. Preview game saves are isolated using
Unreal's `-UserDir` argument. No gameplay compatibility between builds is implied.

Verification: build the launcher, run `Source/test_launcher.py`, parse all CI
PowerShell scripts, then run the exact launcher PR commit on ASUS light and
Editor workers. For the first preview, publish a real checked branch, retrieve
its release via the launcher, install/verify it in a fresh root and confirm
Main and preview play commands, state, and save directories remain separate.
