// Copyright (c) 2025 Defoulny Nelson
// SPDX-License-Identifier: MIT

#pragma once

#include "CoreMinimal.h"
#include "ModelingOperators.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"

class UPreviewMesh;

namespace UE {
namespace Geometry {
	
class WIREMODELINGTOOLS_API FWireMeshOp : public FDynamicMeshOperator
{
protected:
	struct FNode
	{
		FVector3d SourceVertex;
		
		TArray<int32> MeshVertexIDs;
		TArray<int32> MeshVertexUVIDs;

		TArray<FVector3d> Vertices;
		TArray<FIndex3i> Triangles;
		TArray<FIndex3i> TriangleNeighbors;
		TMap<int32, TArray<int32>> Anchors;
		TMap<int32, double> AnchorOffsets;
		
		TArray<FVector2f> VertexUVs;
		TArray<FIndex3i> TriangleUVs;
	};

	struct FUVLayout
	{
		FUVLayout(int NbElement, float InPadding)
			: Padding(InPadding)
		{
			UVGridSize.X = FMath::CeilToInt(FMath::Sqrt(static_cast<float>(NbElement)));
			UVGridSize.Y = NbElement / UVGridSize.X + (NbElement % UVGridSize.X != 0 ? 1 : 0);
			
			UVElementSize = FVector2f(1.0f / UVGridSize.X, 1.0f / UVGridSize.Y);
		}

		FVector2f GetPackedUV(int ElementID, FVector2f UniformUV) const
		{
			FVector2f Coord(ElementID % UVGridSize.X, ElementID / UVGridSize.X);
			FVector2f Scale = UVElementSize * (1 - Padding);
			FVector2f Offset = Coord * UVElementSize;
			return Scale * UniformUV + Offset;
		}
		
		FVector2i UVGridSize;
		FVector2f UVElementSize;
		float Padding;
	};

public:

	struct FOptions
	{
		/** Include/Exclude from wires list */
		bool bIncludePolygroupBoundaryEdges = false;
		
		/** Include/Exclude from wires list */
		bool bIncludeBoundaryEdges = false;
		
		/** Include/Exclude from wires list */
		bool bIncludeRegularEdges = false;
		
		/* Link radius */
		double LinkThickness = 0.1;
		
		/* Link number of radial subdivision */ 
		int LinkSteps = 4;

		/* Whether to use uniform over refined node */
		bool bUniformNodes = false;
		
		/* Assign different MaterialID to node and links */
		bool bSplitMaterials = true;

		/* Should pack UVs */
		bool bPackUVs = true;

		/* Padding used to space out packed UVs */
		float UVPadding = 0.05f;
		
		/* Multiplier to the number of relaxation steps in UV tutte embedding algorithm */
		float UVRelaxStepFactor = 1.0f;
		
		FLinearColor NodeVertexColor = FLinearColor::Red;
		FLinearColor LinkVertexColor = FLinearColor::Green;
	};
	
	FWireMeshOp(const FDynamicMesh3* Mesh, const FOptions& Options);
	virtual ~FWireMeshOp() {}

	void SetTransform(const FTransformSRT3d& XForm);
	virtual void CalculateResult(FProgressCancel* Progress) override;
	
protected:
	TArray<FNode> Nodes;
	TArray<TPair<int32, int32>> Links;
	
	FOptions Options;

	bool BuildNodes();
};
	
}
}
	
