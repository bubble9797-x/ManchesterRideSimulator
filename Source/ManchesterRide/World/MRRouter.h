#pragma once

#include "CoreMinimal.h"

/**
 * Sat-nav for map waypoints: the county road network from Content/GeoData/routes.bin (written by
 * Tools/geo_pipeline/make_routes.mjs) and an A* route finder over it. Unreal cm, +X east, +Y south.
 *
 * Roads, motorways, cycleways, tracks and shared paths are included; footways and steps are not.
 * One-way streets are obeyed (cycleways and paths are two-way). Read-only after load, so routes can
 * be found on worker threads.
 */
struct MANCHESTERRIDE_API FMRRouteGraph
{
	struct FEdge { int32 A, B, First, Num; float Len, Cost; uint32 Flags; bool Motorway() const { return ((Flags >> 8) & 255) == 8; } };
	TArray<FVector2f> Nodes;
	TArray<FVector2f> Points;
	// Heights of ways that carry their own: bridges, approaches and underpasses.
	TMap<int32,float> DeckZ;
	TArray<FEdge> Edges;
	// Per node: outgoing (edge, forward?) in a flat array, CSR style.
	TArray<int32> AdjStart; // Nodes.Num() + 1
	TArray<int32> Adj;      // edge index * 2 + (1 if travelling A->B, 0 if B->A)
	// 250 m buckets of edge indices for snapping (main network only).
	static constexpr float BucketCm = 25000.f;
	FVector2f GridMin = FVector2f::ZeroVector;
	int32 GridW = 0, GridH = 0;
	TArray<TArray<int32>> Buckets;
	TArray<int32> Stray; // edges that are not part of the main network

	/** Smooth heights for motorways and slip roads. Bridge approaches start at up to 1 in 5, which throws a bike in the air at speed.
	 *  Per edge that needs any: where its heights start in EvenZ, one for every piece of up to EvenCm of each of its segments. */
	static constexpr float EvenCm = 400.f;
	TMap<int32, int32> EvenAt;
	TArray<float> EvenZ;
	void Even(const struct FMRTerrain& T);
	/** Calls Fn(A, B, Za, Zb) for each of those pieces. False if this edge has no such heights. */
	bool EvenPieces(int32 Edge, TFunctionRef<void(const FVector2D&, const FVector2D&, float, float)> Fn) const;

	/** Starts loading on first call; returns null until ready (or if routes.bin is missing). */
	static TSharedPtr<const FMRRouteGraph> Get();

	/** The same, but waits for it (worker threads only). Null after Seconds, or at once if routes.bin is missing. */
	static TSharedPtr<const FMRRouteGraph> Wait(double Seconds);

	/** Loads and indexes a routes.bin file (used by Get and the tests). */
	bool Load(const FString& Path);

	/**
	 * Route along the network from From to To. OutPts runs from the point on the road nearest From
	 * to the point nearest To. Returns false if either end is more than MaxSnapCm from a road.
	 * bMotorways: false for vehicles that may not use them.
	 */
	bool FindRoute(const FVector2D& From, const FVector2D& To, TArray<FVector2f>& OutPts, float& OutLenCm, float MaxSnapCm = 30000.f, bool bMotorways = false) const;

	struct FSnap { int32 Edge = INDEX_NONE; int32 Seg = 0; float T = 0.f; float Along = 0.f; FVector2f P = FVector2f::ZeroVector; };
	bool Snap(const FVector2D& P, float MaxCm, FSnap& Out, bool bMotorways = false) const;
};

/** Distance from P to a polyline, and the index of the segment it is nearest (for progress along a route). */
MANCHESTERRIDE_API float MRDistanceToPolyline(const TArray<FVector2f>& Pts, const FVector2D& P, int32 FirstSeg, int32 LastSeg, int32& OutSeg, float& OutT);
