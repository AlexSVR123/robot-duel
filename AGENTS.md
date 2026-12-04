# Robot Duel build workflow

Claim a GitHub issue before writing any code, as "Issue status" in
CONTRIBUTING.md describes: check that it is free, assign the account you work
through (this adds `status: in progress`) and comment with the baseline commit,
branch, model, effort and where you run. Reference the issue from the PR with
`Fixes #N` or `Refs #N`.

## Owner's command-center laptop: ALEX

Keep this host lightweight. Make source changes and run small static checks here.
Run Unreal Editor compilation, Unreal automation, shader compilation, cooking,
packaging and rendered gameplay checks on the ASUS build host instead.

Record changes in a focused commit on a `feature/*` or `codex/*` branch and push
that branch to `AlexSVR123/robot-duel`. Open a draft PR early. The ASUS branch check
builds Editor Development and game Shipping for the exact pushed commit, then
runs `RobotDuel.*` automation tests. Review its
result before merging. Include the TeamCity build link when reporting validation.

TeamCity: http://LAPTOP-PJ3JQKN4:8111
Branch checks: RobotDuelChecks_EditorTests
Main release pipeline: RobotDuel_RobotDuelRelease

If remote validation is unavailable, report that limitation. Do not silently
fall back to a heavyweight build on ALEX or describe an older remote build as
validation of uncommitted local changes. Preserve other agents' edits.

## ASUS build host: LAPTOP-PJ3JQKN4

Use separate worktrees under D:\Dev\Worktrees for independent authoring work.
Fetch origin and start new feature worktrees from origin/main. D:\Dev\RobotDuel
contains the private migration checkpoint; its local main is not current main.
Finish and record the input changes before compiling. Submit authoring jobs with
D:\Dev\BuildMachine\Start-BuildJob.ps1 and the appropriate ProjectRoot.
Release and authoring jobs share Global\BuildboxHeavyWork. The dedicated Editor
worker uses Global\RobotDuelBranchCheck, at most four compiler actions, and waits
for 12 GiB free RAM. This permits checks during release cooking/packaging. Keep
Unreal's -WaitMutex protection. Release/authoring use at most four compiler
actions; the host limits shader workers to four. The light worker runs source and
launcher checks only. Use D:\BuildCache for caches and D:\Builds for results.
Release builds prune their own output (Tools/CI/README.txt "Retention"): to keep a
package that a measurement still uses, add its version to D:\Builds\RobotDuel\keep.txt.

The automated checkouts D:\Dev\CI\RobotDuel and D:\Dev\CI\RobotDuelChecks belong
to CI, together with D:\Dev\CI\RobotDuelLightChecks; make changes in authoring
worktrees. Main builds create the playable
Shipping package and GitHub Release. Feature-branch checks do not publish games.
