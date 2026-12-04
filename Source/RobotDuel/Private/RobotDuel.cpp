#include "Modules/ModuleManager.h"
#include "Misc/CoreDelegates.h"
#include "RobotArt.h"
#include "RobotDiagnostics.h"
#include "Misc/NetworkVersion.h"

/** Game module: in the editor it builds the generated arena / effect art once the engine is up. */
class FRobotDuelModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		// Movement is predicted from shared balance data. Reject older, faster clients
		// rather than repeatedly correcting their positions against this host.
		FNetworkVersion::SetGameNetworkProtocolVersion(4);
		FNetworkVersion::SetGameCompatibleNetworkProtocolVersion(4);
		FRobotDiagnostics::Start(nullptr);
#if WITH_EDITOR
		if (GIsEditor && !IsRunningCommandlet())
			PostInitHandle = FCoreDelegates::GetOnPostEngineInit().AddLambda([]() { FRobotDiagnostics::Event(nullptr,TEXT("editor_art_begin"),TEXT("checking generated assets"));FRobotArt::EnsureGenerated();FRobotDiagnostics::Event(nullptr,TEXT("editor_art_end"),TEXT("generated assets ready")); });
#endif
	}
	virtual void ShutdownModule() override
	{
		if (PostInitHandle.IsValid()) FCoreDelegates::GetOnPostEngineInit().Remove(PostInitHandle);
	}
private:
	FDelegateHandle PostInitHandle;
};

IMPLEMENT_PRIMARY_GAME_MODULE(FRobotDuelModule, RobotDuel, "RobotDuel");
