import jetbrains.buildServer.configs.kotlin.*
import jetbrains.buildServer.configs.kotlin.buildSteps.script
import jetbrains.buildServer.configs.kotlin.triggers.vcs
import jetbrains.buildServer.configs.kotlin.vcs.GitVcsRoot

version = "2026.2"
project {
    vcsRoot(RobotDuelMain)
    buildType(RobotDuelRelease)
}
object RobotDuelMain : GitVcsRoot({
    name = "Robot Duel main"
    url = "https://github.com/AlexSVR123/robot-duel.git"
    branch = "refs/heads/main"
    branchSpec = "+:refs/heads/main"
    authMethod = anonymous()
    agentCleanPolicy = GitVcsRoot.AgentCleanPolicy.NEVER
})
object RobotDuelRelease : BuildType({
    name = "Main - build, test, playable, GitHub Release"
    maxRunningBuilds = 1
    params {
        param("release.publish", DslContext.getParameter("enablePublishing", "false"))
        // Set env.ROBOTDUEL_RELEASE_TOKEN as a password parameter in the TeamCity UI.
    }
    vcs {
        root(RobotDuelMain)
        checkoutMode = CheckoutMode.ON_AGENT
        checkoutDir = "D:/Dev/CI/RobotDuel"
        branchFilter = "+:<default>"
    }
    // Enable after the first configuration/build review; the setting stays outside source control.
    if (DslContext.getParameter("enableMainBuilds", "false").toBoolean()) {
        triggers { vcs { branchFilter = "+:<default>" } }
    }
    steps {
        script {
            name = "Build and verify on ASUS"
            scriptContent = """powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%teamcity.build.checkoutDir%\Tools\CI\Build-Release.ps1" -Commit %build.vcs.number% -Version main-%build.number%-%build.vcs.number%"""
        }
        script {
            name = "Publish verified release"
            scriptContent = """powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%teamcity.build.checkoutDir%\Tools\CI\Publish-Release.ps1" -Version main-%build.number%-%build.vcs.number% -Enabled %release.publish%"""
        }
    }
    requirements { equals("teamcity.agent.jvm.os.name", "Windows 11") }
})
