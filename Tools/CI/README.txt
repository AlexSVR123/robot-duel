Robot Duel - ASUS CI/CD kit

Pipeline:
  merge/push to main -> TeamCity selects the exact commit -> isolated checkout
  -> Git LFS fetch -> Editor build -> generated effects -> City physics 9/9
  -> Windows Shipping package -> verify full build and binary patch
  -> latest.json for playable ASUS build -> draft GitHub Release upload
  -> publish complete release -> launcher sees the update.

Release publication builds only trusted main. Public pull-request refs and forks
are not run on ASUS. Separate check configurations handle branches pushed to the
owner's repository. The bootstrap defaults to feature/* and codex/*; the live
server also accepts the owner's other branch names, including cursor/*.
The authoring checkout D:\Dev\RobotDuel is separate from D:\Dev\CI\RobotDuel.
Build/publish commands are versioned in Tools/CI and the launcher in Tools/Launcher.
TeamCity runs commands from the exact checked-out main commit.

TeamCity Professional 2026.2.2, Java 21 and PostgreSQL 18.7 are installed on ASUS.
TeamCity is available at http://LAPTOP-PJ3JQKN4:8111 on the trusted home LAN.
Windows Firewall permits TCP 8111 only from 192.168.1.0/24 through the Wi-Fi
interface. Guest access is disabled; registered TeamCity users must sign in.
PostgreSQL listens only on 127.0.0.1:5432, database/user teamcity.
Database credentials use Windows DPAPI in the restricted local Secrets folder.
Run Copy-TeamCityDatabasePassword.ps1 locally if the first-run form needs them.
The PostgreSQL server, TeamCity server and agents start at Windows logon as limited
tasks. Keep the ASUS user signed in; Unreal rendered validation needs its GPU.
AC sleep is disabled and closing the lid on AC no longer sends ASUS to sleep.
Build tasks use normal priority. C++ compilation is limited to four concurrent
actions; ASUS user configuration limits subsequent shader compilation to four
workers after the first cook approached the 32 GB host's virtual-memory limit.

Retention:
Each main build used to add about 6 GB to D: (Releases\<version> with its game
folder and zip, plus Staging\<version>), and nothing removed them; on 2026-12-04
the drive filled after 53 builds and every build failed. Build-Release.ps1 now
prunes at the start of a build and again after it succeeds. Staging is a per-build
intermediate and is emptied. Under each release root (main, or a preview
channel) it keeps the release being built, the folders that published.json (the
next patch baseline) and latest.json (the playable ASUS build) name, versions
listed one per line in keep.txt beside them, any release a running process was
started from, and the newest -KeepReleases finished releases (default 3, about
4 GB each). Everything else there is removed; published releases stay on GitHub.
BUILD_RETENTION lines in the build log say what was removed or kept and why, and a
removal problem never fails the build.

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

LAN access is opt-in during first installation. Run Check-TeamCityNetworkAuth.ps1
in the credential owner's signed-in user context, then Enable-TeamCityLan.ps1 as
administrator within five minutes. It backs up the Tomcat listener configuration,
adds the scoped firewall rule and gracefully restarts TeamCity. Set-TeamCityLanUrl.ps1
updates the public root URL through the owner API after startup. The server and
agent continue to use loopback internally. No router port forwarding is configured.

The Kotlin files in .teamcity are an optional main-pipeline example. Their Maven
configuration generation passed on ASUS, but TeamCity 2026.2.2 failed to apply its
initial generated settings. The live pipeline uses the verified REST bootstrap;
Kotlin synchronization is disabled. Do not enable both management methods together.

Build-Release.ps1 limits compiler parallelism to four and serializes game builds
with the shared ASUS heavy-work mutex. TeamCity allows one concurrent release
build. Git agent cleaning is disabled for this isolated checkout to retain Unreal
build products across the builder's exact detached-commit checkout. A deliberate
clean rebuild remains available in TeamCity. Its checkout is D:\Dev\CI\RobotDuel.
Avoid launching a separate validation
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
Main Shipping compilation, all 9 rendered City checks, and the packaged Shipping
City runtime check passed on ASUS, including the game installed by the public launcher. A real game patch reconstructed all 362 target
files exactly: 40,493,024 bytes versus the 1,955,611,963-byte full archive. The first
public release is published, and anonymous launcher installation verified all 361
game files and persisted state. TeamCity #2 published main commit 6bfabbe.
The actual public launcher update from release #2 to #3 also passed: 7,632,873
bytes downloaded instead of the 1,955,641,000-byte full archive. All 361 game files
matched their target hashes and update/rollback state was persisted.
Every generated game patch is reconstructed and all target hashes are verified
before upload.
The launcher prototype has no self-updater; replace its ZIP to upgrade the launcher.
Public releases: https://github.com/AlexSVR123/robot-duel/releases
Launcher: https://github.com/AlexSVR123/robot-duel/releases/latest/download/RobotDuelLauncher-Windows.zip
Extract the complete launcher ZIP into one directory, then run RobotDuelLauncher.exe.
The first installation downloads the full game. Later releases use verified binary
patches when the available patch chain is smaller than a full download.

Pre-merge workflow:
  edit on ALEX -> focused commit on feature/* or codex/* -> push -> draft PR
  -> ASUS RobotDuelChecks_EditorTests -> review result -> merge to main.
Configure-BranchChecks.ps1 creates the isolated RobotDuelChecks project under Root,
without the inherited release password parameter. Its initial setup is paused;
use -Activate after a successful manual check. The REST bootstrap sets the VCS
property teamcity:branchSpec so the
server discovers the same logical branch names used by the trigger filter.
Build-Check.ps1 lives outside the checkout, fetches the requested branch from the
fixed owner repository, verifies
the exact commit, builds RobotDuelEditor Development and RobotDuel Shipping with
four compiler actions each, sequentially, and runs
RobotDuel automation tests with
NullRHI. It fails on either compilation error, missing reports, failures,
incomplete tests or zero successes. Shipping compilation covers runtime code
with development-only review hooks excluded; it does not cook or package assets.
It does not cook, package or publish a game. The separate manual checkout is
D:\Dev\CI\RobotDuelChecks, and its Git LFS object cache is on D:\BuildCache.
The initial codex/ci-check-smoke check succeeded at main commit 6bfabbe: six
RobotDuel tests passed, with expected malformed-JSON warnings in the Cosmetics
test. Automatic feature/* and codex/* branch triggers are now enabled.
Push detection uses TeamCity VCS polling. The live Editor configuration now
publishes the GitHub status "ASUS Editor / RobotDuel tests" through a server-side
integration. This bootstrap does not recreate that integration or
branch protection. Do not reapply initial bootstrap settings over the live
server without reviewing its branch filters and integrations.
Include the TeamCity result link in the PR. Root AGENTS.md and CLAUDE.md document
the command-center/build-host workflow for both coding agents.

Three-worker pool on the 32 GiB ASUS:
- ASUS-RobotDuel: main Shipping build, generated effects, City checks and release
  publication. Four compiler actions; owns the release/authoring heavy-work lock.
- ASUS-EditorChecks: feature/codex Editor, Shipping compilation and game automation checks. Four compiler
  actions; separate branch-check lock and a 12 GiB free-RAM start threshold.
- ASUS-LightChecks: source hygiene, PowerShell parsing and launcher integration
  tests. It skips Git LFS asset downloads and does not invoke Unreal.
Unreal -WaitMutex still serializes compiler phases when required by the engine;
Editor checks can overlap release cooking, archive generation and uploading.
Each agent has its own work/temp/system directories and loopback port. Validation
projects do not inherit the release password parameter. All three agents run as
limited interactive tasks at ASUS logon, with 512 MiB Java heaps.

To prepare the pool on a fresh server: run Prepare-AgentPool.ps1; then, in the
setup credential owner's interactive session, run Configure-AgentPool.ps1
-AuthorizeOnly, Configure-BranchChecks.ps1, and Configure-AgentPool.ps1. Validate
an Editor run before Configure-BranchChecks.ps1 -Activate. Start-TeamCityWorker.ps1
starts the Editor or Light worker without copying another agent's identity.
TeamCity Professional includes three agent slots without an additional license.

Install-BuildMutexGuard.ps1 installs a protected logon helper that gives the
current Windows user SID access to the shared mutexes across elevated and limited
sessions. It keeps handles open without acquiring the work locks, preserving
serialization while avoiding logon-specific default permissions after a reboot.
Its executable script is protected under ProgramData; build agents stay limited.

Release performance:
Optimize-ReleaseTriggers.ps1 updates only the existing main VCS trigger, retaining
its other properties and backing up its previous settings. Root documentation,
docs/, .github/, .teamcity/ and the CI README do not trigger a game release by
themselves. A change containing game code, assets, configuration, launcher code
or runtime build scripts still triggers the full release. Branch checks and their
required GitHub status are unchanged. Configure-Publishing.ps1 uses the same
rules when activating a fresh server.

The main and Editor checkouts share the immutable Git LFS object cache at
D:\BuildCache\GitLFS\robot-duel. Exact revision checks and dirty-source guards
remain enabled. Build-Release.ps1 emits separate TeamCity statistics for queue
wait, checkout, Editor, asset preparation, City tests, packaging and release
assets. Python release preparation and individual uploads also log their timings.

The full ZIP stores .ucas files directly because IoStore data is already
compressed; other files retain Deflate compression. This is a standard ZIP that
the existing launcher supports. SHA-256 inventories, previous-release checks and
complete patch reconstruction remain mandatory. GitHub's 2 GiB asset limit is
still checked. Published assets are immutable; test archives use a private
benchmark directory rather than replacing any release.

Official references:
https://www.jetbrains.com/help/teamcity/licensing-policy.html
https://www.jetbrains.com/help/teamcity/rest/manage-build-configuration-details.html
https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases
https://docs.github.com/en/billing/concepts/product-billing/git-lfs
