using UnrealBuildTool;
using System.Collections.Generic;

public class BlueCoastTarget : TargetRules
{
	public BlueCoastTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("BlueCoast");
	}
}
