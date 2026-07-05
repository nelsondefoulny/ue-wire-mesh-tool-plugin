// Copyright (c) 2025 Defoulny Nelson
// SPDX-License-Identifier: MIT

#include "WireModelingToolsCommands.h"
#include "WireModelingToolsStyle.h"
#include "EditorStyleSet.h"
#include "InputCoreTypes.h"

#define LOCTEXT_NAMESPACE "WireModelingToolsCommands"


FWireModelingToolsCommands::FWireModelingToolsCommands() :
	TCommands<FWireModelingToolsCommands>(
		"WireModelingToolsCommands", // Context name for fast lookup
		NSLOCTEXT("Contexts", "WireModelingToolsCommands", "Create Wire Mesh Command"), // Localized context name for displaying
		NAME_None, // Parent
		FWireModelingToolsStyle::Get()->GetStyleSetName() // Icon Style Set
	)
{
	
}

void FWireModelingToolsCommands::RegisterCommands()
{
	UI_COMMAND(BeginWireMeshTool, "Create Wire Mesh", "Create thick wireframe from source mesh edges.", EUserInterfaceActionType::ToggleButton, FInputChord());
}

#undef LOCTEXT_NAMESPACE
