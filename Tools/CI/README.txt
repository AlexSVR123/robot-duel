Robot Duel - ASUS CI/CD kit

Pipeline:
  merge/push to main -> TeamCity detects the exact commit -> isolated checkout
  -> Git LFS fetch -> editor build -> generated effects -> City physics 9/9
  -> Windows Shipping package -> verify full build and binary patch
  -> latest.json for playable ASUS build -> draft GitHub Release upload
  -> publish complete release -> launcher sees the update.

Only trusted main is fetched/built. Public pull requests and forks are not run
on this machine. The live authoring checkout D:\Dev\RobotDuel is not reset or
used as CI output. CI has its own D:\Dev\CI\RobotDuel checkout.

Build/publish scripts are versioned in Tools/CI and the launcher in Tools/Launcher.
TeamCity runs them from the exact checkout. The local server bootstrap scripts
live in D:\Dev\BuildMachine\CI. Kotlin DSL is supplied in teamcity-settings.kts
(repository location .teamcity/settings.kts). Kotlin/Maven generation has passed
on ASUS; application to the live project still needs verification. GitHub
publication defaults to false.

TeamCity 2026.2.2 is prepared under D:\DevTools\TeamCity with a dedicated Java 21
runtime. The server listens only on 127.0.0.1:8111. Its persistent data belongs
in D:\Dev\BuildMachine\TeamCityData. Do not put the database in a disposable cache.
Open http://localhost:8111 directly on ASUS. Remote browser access has not been
configured; the server remains bound to localhost.

First-run setup requires the owner's TeamCity administrator account and license
acceptance. Choose the free Professional edition and PostgreSQL. PostgreSQL 18.7
is configured on ASUS at 127.0.0.1:5432, database/user teamcity. Credentials are
stored using Windows DPAPI in the restricted local Secrets directory. Run
Copy-TeamCityDatabasePassword.ps1 locally on ASUS to paste the password into
the setup form. Do not send passwords through chat. The PostgreSQL server and
TeamCity start at Windows logon as limited tasks. Configure one ASUS build agent.
Run that agent in the logged-in
Windows desktop session, because Unreal effect authoring and rendered tests use
the GPU. The server can run in the background. Plug the ASUS in and leave it awake.

For GitHub publication create a fine-grained token scoped ONLY to robot-duel,
with repository Contents: read/write. Store it in TeamCity as a password parameter
named env.ROBOTDUEL_RELEASE_TOKEN, then set release.publish=true. Do not put the
token in a source file, commit, build log, launcher, or chat.

The City physics command and game changes must be merged to main before this
pipeline will pass. The unpublished ASUS migration checkpoint is not a release.
This kit does not push it, merge it, or publish experimental local game changes.

Releases retain all published patch files and manifests, so an old installed
version can apply several patches with one Update click. Keep the last published
full build on ASUS as the binary-diff baseline. published.json advances only
after GitHub publication succeeds. latest.json advances after a verified local
build. Full ZIP assets must stay below GitHub's 2 GiB per-file limit; the script
fails clearly if splitting/another distribution format becomes necessary.

Play-Latest.ps1 opens the latest verified ASUS package without rebuilding.
Builds and baselines currently accumulate under D:\Builds\RobotDuel; retention
is intentionally manual while the first releases are being validated.

Validation so far: PowerShell syntax and hosted launcher checks pass. ASUS editor
compilation and all 9 City physics checks pass after installing the .NET SDK and
porting two variable-name fixes already present upstream. TeamCity Kotlin/Maven
generation succeeds with .teamcity/pom.xml; application to the live project still
needs verification. A main Shipping run and authenticated publication remain.
This is a prepared configuration, not an enabled production publishing service.

The TeamCity context flags enableMainBuilds and enablePublishing default to false.
Authorize-TeamCitySetup.ps1 signs in locally and saves an expiring API token using
Windows DPAPI. Authorize-GitHubReleases.ps1 accepts a fine-grained repository token
in a hidden prompt. Configure-Publishing.ps1 places that credential in a non-versioned
parent project so it is scoped to Robot Duel without appearing in Git. Its -Activate
mode checks that the reviewed configuration exists on main before enabling triggers
and publication. These activation steps require live verification before use.

Official references:
https://www.jetbrains.com/help/teamcity/licensing-policy.html
https://www.jetbrains.com/help/teamcity/java-21.html
https://www.jetbrains.com/help/teamcity/configuring-vcs-triggers.html
https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases
https://github.com/sisong/HDiffPatch/releases/tag/v5.1.3
