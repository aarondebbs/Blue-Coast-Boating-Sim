using UnrealBuildTool;
using System.Collections.Generic;

public class BlueCoastEditorTarget : TargetRules
{
	public BlueCoastEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("BlueCoast");
	}
}
