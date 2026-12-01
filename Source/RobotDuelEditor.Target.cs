using UnrealBuildTool;
using System.Collections.Generic;

public class RobotDuelEditorTarget : TargetRules
{
	public RobotDuelEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("RobotDuel");
	}
}
