// Copyright (c) 2025 Defoulny Nelson
// SPDX-License-Identifier: MIT

#pragma once

#include "CoreMinimal.h"
#include "ModelingOperators.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"

class UPreviewMesh;

namespace UE {
namespace Geometry {
	
class WIREMODELINGTOOLS_API FWireMeshOp_Prototype : public FDynamicMeshOperator
{
protected:
	struct FNode
	{
		FVector3d SourceVertex;

		float Size = 0.0f;
		TArray<int32> Indices;
		TMap<int32, TArray<int32>> Anchors;
	};
	
	struct FUVRect
	{
		float U, V, W, H;
		
		FVector2f GetPos() const { return FVector2f(U, V); }
		FVector2f GetSize() const { return FVector2f(W, H); }
	};

	/**
	 * Uniform grid layout that dispatch rects of given aspect ratio
	 * Cell aspect ratio is height / width 
	 */
	struct FUVGrid
	{
		FUVGrid(int NbCell, float CellAspectRatio, float CellPaddingRatio, FUVRect InUVRect = FUVRect(0.0f, 0.0f, 1.0f, 1.0f))
			: ClipRect(InUVRect)
		{
			float RectAspectRatio = ClipRect.H / ClipRect.W;
			
			GridSize.X = FMath::CeilToInt(FMath::Sqrt(NbCell * CellAspectRatio / RectAspectRatio));
			GridSize.Y = FMath::CeilToInt(NbCell / static_cast<float>(GridSize.X));

			CellSize.X = ClipRect.W / static_cast<float>(GridSize.X);
			CellSize.Y = ClipRect.H / static_cast<float>(GridSize.Y);

			CellPadding = FMath::Min(CellPaddingRatio * CellSize.X, CellPaddingRatio * CellSize.Y);
		}
		
		FUVRect GetCellUV(int ElementID, bool bIncludePadding = true) const
		{
			FVector2i Coord(ElementID % GridSize.X, ElementID / GridSize.X);
			return FUVRect(ClipRect.U + Coord.X * CellSize.X,ClipRect.V + Coord.Y * CellSize.Y, CellSize.X - CellPadding, CellSize.Y - CellPadding);
		}
		
		FUVRect ClipRect = FUVRect(0.0f, 0.0f, 1.0f, 1.0f);

		FVector2i GridSize = FVector2i(1, 1);
		
		FVector2f CellSize = FVector2f::One();
		float CellPadding = 0.0f;
	};

public:

	struct FOptions
	{		
		double LinkThickness = 0.1;
		int LinkSteps = 4;
		bool bSplitMaterials = true;
	};
	
	FWireMeshOp_Prototype(const FDynamicMesh3* Mesh, const FOptions& Options);
	virtual ~FWireMeshOp_Prototype() {}

	// Inputs
	
	
	void SetTransform(const FTransformSRT3d& XForm);

	virtual void CalculateResult(FProgressCancel* Progress) override;
	
protected:
	TArray<FNode> Nodes;
	TArray<TPair<int32, int32>> Links;

	FOptions WireMeshOptions;

	FIndex3i NodeVertexColorIndices;
	FIndex3i LinkVertexColorIndices;

	// List wires from source mesh bondary edges
	void InitFromMesh();

	// Compute node vertices from link anchors circles
	void GenerateNodeVertices(int32 NodeID);

	// Compute node triangles using convex hull
	void BuildNodeTriangles(int32 NodeID, const FUVGrid& UVGrid);

	// Compute link triangles
	void BuildLinkTriangles(int32 LinkID, const FUVGrid& UVGrid);

};
	
}
}
	
