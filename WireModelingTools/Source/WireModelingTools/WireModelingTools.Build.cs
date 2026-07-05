// Copyright (c) 2025 Defoulny Nelson
// SPDX-License-Identifier: MIT 

using UnrealBuildTool;

public class WireModelingTools : ModuleRules
{
	public WireModelingTools(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicIncludePaths.AddRange(
			new string[] {
				
			}
			);
				
		
		PrivateIncludePaths.AddRange(
			new string[] {
				
			}
			);
			
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Projects",
				"ModelingToolsEditorMode",
				"EditorStyle", 
				"ModelingComponents",
				"InteractiveToolsFramework",
				"GeometryCore",
				"DynamicMesh",
				"GeometryScriptingCore",
				"ModelingOperators",
				"GeometryFramework"
			}
			);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore", 
				"ModelingOperatorsEditorOnly"
			}
			);
		
		
		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				
			}
			);
	}
}
