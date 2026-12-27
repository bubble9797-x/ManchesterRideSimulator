#pragma once

#include "CoreMinimal.h"
#include "Sim/SignalPlan.h"

/**
 * Stop lines and pedestrian crossings on the road graph (Content/GeoData/signals.bin, written by
 * Tools/geo_pipeline/make_signals.mjs). Unreal cm, +X east, +Y south. Read-only after loading, so
 * cell workers and the traffic pool share it.
 */
struct FMRSignals
{
	struct FStop
	{
		int32 Edge, Junction;
		float S;        // distance from the edge's A end
		bool bForward;  // applies to traffic going A->B
		int32 Phase;
		bool bTwoPhase, bOneWay;
		FVector2D P, Dir; // stop line centre and direction of travel
		MRCity::FSignalPlan Plan() const { return { Junction, bTwoPhase }; }
	};
	struct FCrossing
	{
		int32 Edge, Junction; // Junction INDEX_NONE: zebra
		float S;
		bool bTwoPhase;
		FVector2D P;
		MRCity::FSignalPlan Plan() const { return { Junction, bTwoPhase }; }
	};
	/** Middle of a signalled crossroads, where two roads cross near square. U and V point along them. */
	struct FBox { FVector2D C, U, V; float ReachU, ReachV; };
	TMultiMap<FIntPoint, FBox> BoxesIn;                   // 256 m cell -> box junction (placement inferred)
	TArray<FStop> Stops;
	TArray<FCrossing> Crossings;
	TMultiMap<int32, int32> StopsOn, CrossingsOn;         // edge -> index
	TMultiMap<FIntPoint, int32> StopsIn, CrossingsIn;     // 256 m cell -> index
	uint32 GraphPoints = 0, GraphEdges = 0;

	static FIntPoint CellOf(const FVector2D& P) { return FIntPoint(FMath::FloorToInt32(P.X / 25600.0), FMath::FloorToInt32(P.Y / 25600.0)); }
	/** Loaded on first use, from any thread. Null if the file is missing or damaged. */
	static TSharedPtr<const FMRSignals> Get();
	bool Load(const FString& Path);
private:
	void FindBoxes();
};
