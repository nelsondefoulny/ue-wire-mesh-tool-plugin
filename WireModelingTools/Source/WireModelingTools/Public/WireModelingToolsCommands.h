// Copyright (c) 2025 Defoulny Nelson
// SPDX-License-Identifier: MIT

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"

/**
 * TInteractiveToolCommands implementation for this module that provides standard Editor hotkey support
 */
class WIREMODELINGTOOLS_API FWireModelingToolsCommands : public TCommands<FWireModelingToolsCommands>
{
public:
	FWireModelingToolsCommands();
	
	TSharedPtr<FUICommandInfo> BeginWireMeshTool;

	/**
	 * Initialize commands
	 */
	virtual void RegisterCommands() override;
};
