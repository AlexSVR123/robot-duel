Robot Duel - ASUS CI/CD kit

Pipeline:
  merge/push to main -> TeamCity selects the exact commit -> isolated checkout
  -> Git LFS fetch -> Editor build -> generated effects -> City physics 9/9
  -> Windows Shipping package -> verify full build and binary patch
  -> latest.json for playable ASUS build -> draft GitHub Release upload
  -> publish complete release -> launcher sees the update.

Only trusted main is built. Public pull requests and forks are not run on ASUS.
The authoring checkout D:\Dev\RobotDuel is separate from D:\Dev\CI\RobotDuel.
Build/publish commands are versioned in Tools/CI and the launcher in Tools/Launcher.
TeamCity runs commands from the exact checked-out main commit.

TeamCity Professional 2026.2.2, Java 21 and PostgreSQL 18.7 are installed on ASUS.
TeamCity listens at http://localhost:8111 on ASUS. Remote browser access has not
been configured. PostgreSQL listens only on 127.0.0.1:5432, database/user teamcity.
Database credentials use Windows DPAPI in the restricted local Secrets folder.
Run Copy-TeamCityDatabasePassword.ps1 locally if the first-run form needs them.
The PostgreSQL server, TeamCity server and agent start at Windows logon as limited
tasks. Keep the ASUS user signed in; Unreal rendered validation needs its GPU.
AC sleep is disabled and closing the lid on AC no longer sends ASUS to sleep.

Configuration:
1. Run Authorize-TeamCitySetup.ps1 locally on ASUS to sign in as its TeamCity
   administrator. It saves an expiring setup API token using Windows DPAPI.
2. Run Configure-TeamCityServer.ps1 in the same signed-in user context. It creates
   the main-only VCS root and two-step build, verifies ASUS compatibility, and
   leaves automatic builds paused with publication disabled. Configure-TeamCity.ps1
   is a compatibility entry point for this server bootstrap.
3. Create a GitHub fine-grained token restricted to AlexSVR123/robot-duel, Contents:
   Read and write. Run Authorize-GitHubReleases.ps1 on ASUS and paste it into the
   hidden input. Never put tokens in chat, Git or script arguments.
4. Run Configure-Publishing.ps1 in the same user context. It stores the token as a
   password parameter in the non-versioned RobotDuelInfrastructure parent project.
5. Validate the main Shipping package and a TeamCity run with publication disabled.
   Run Configure-Publishing.ps1 -Activate once those pass and the runtime build and
   publication scripts are on main. Activation verifies the archive hash and a
   successful TeamCity run for its commit, enables the main VCS trigger and
   publishing parameter, unpauses the build and reads back those settings.
   The runtime scripts were merged in PR #28; follow-up setup helpers in PR #30
   can be reviewed separately from executing the tested main pipeline.

The Kotlin files in .teamcity are an optional configuration example. Their Maven
configuration generation passed on ASUS, but TeamCity 2026.2.2 failed to apply its
initial generated settings. The live pipeline uses the verified REST bootstrap;
Kotlin synchronization is disabled. Do not enable both management methods together.

Build-Release.ps1 limits compiler parallelism to four and serializes game builds
with the shared ASUS heavy-work mutex. TeamCity allows one concurrent release
build. Its checkout is D:\Dev\CI\RobotDuel. Avoid launching a separate validation
against that directory while TeamCity is checking out another revision.
Release output: D:\Builds\RobotDuel\Releases\<version>\
latest.json points to the latest verified local package. Play-Latest.ps1 opens it.
published.json advances only after all assets upload and the draft is published.
The publisher refuses an existing tag instead of changing published update assets.
The patch baseline is the last successfully published local release. Missing,
invalid or larger patches use the full game archive. GitHub assets must be <2 GiB.
Builds and launcher caches currently accumulate; retention is manual during setup.

Validation at setup: migrated ASUS Editor compilation and 9 rendered City checks
passed; 22 launcher integration checks passed locally and in hosted Windows CI.
The current main Shipping candidate is being built. Authenticated release upload
and a real two-release game patch/update flow still need end-to-end verification.
The launcher prototype has no self-updater; replace its ZIP to upgrade the launcher.

Official references:
https://www.jetbrains.com/help/teamcity/licensing-policy.html
https://www.jetbrains.com/help/teamcity/rest/manage-build-configuration-details.html
https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases
https://docs.github.com/en/billing/concepts/product-billing/git-lfs
