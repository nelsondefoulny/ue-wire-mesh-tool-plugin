// Copyright (c) 2025 Defoulny Nelson
// SPDX-License-Identifier: MIT

#pragma once

#include "CoreMinimal.h"
#include "Styling/ISlateStyle.h"
#include "Styling/SlateStyle.h"

/**
 * 
 */
class WIREMODELINGTOOLS_API FWireModelingToolsStyle
{
public:
	static void Initialize();
	static void Shutdown();

	static TSharedPtr<ISlateStyle> Get();
	static FName GetStyleSetName();

private:
	static FString InContent(const FString& RelativePath, const ANSICHAR* Extension);
	static TSharedPtr<FSlateStyleSet> StyleSet;
};
