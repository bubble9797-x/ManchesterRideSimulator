#include "World/MRGeoWorld.h"

#include "ManchesterRide.h"
#include "RideSimTypes.h"
#include "GeoProjection.h"
#include "Vehicles/MRVehicleMeshBuilder.h"
#include "World/MRRouter.h"
#include "World/MRSignals.h"
#include "Sim/TrafficRules.h"
#include "World/MRSigns.h"
#include "Components/TextRenderComponent.h"
#include "World/MRCitySpots.h"
#include "World/MRGarage.h"
#include "World/MRWorldEnvironment.h"
#include "Core/MRSaveGame.h"
#include "Core/MRPlayerController.h"

#include "Async/Async.h"
#include "Components/PointLightComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/ConfigCacheIni.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/ConstructorHelpers.h"

using MRSim::ESurface;

namespace GeoBuild
{
	// Material/surface groups. Each group becomes one procedural mesh component per cell
	// with its own colour and physical surface (so tyre grip matches the real surface tag).
	enum EGroup : int32
	{
		Ground, MajorRoad, MinorRoad, Paving, CycleLane, Cobbles, Gravel, DirtPath, Grass, Woodland, Water, Rail,
		Ironwork, MarkWhite, MarkBus, MarkYellow,               // road details (no collision, no shadow)
		Foliage, Bark, PropMetal, PropRed, PropGlass, LampHead, // trees and street furniture (cast shadows)
		PropBrick, PropConcrete, PropBlue, PropWhite,            // viaduct piers, bridge piers, landmark/stadium parts
		Brick, Stone, Glass, Industrial, Count
	};
	inline bool CastsShadow(int32 G) { return G >= Foliage; }
	struct FGroupDef { FLinearColor Color; ESurface Surface; bool bCollide; };
	const FGroupDef Groups[Count] = {
		{ FLinearColor(0.20f, 0.20f, 0.19f), ESurface::Concrete, true },   // Ground (urban default: weathered concrete)
		{ FLinearColor(0.035f, 0.035f, 0.04f), ESurface::Asphalt, true },  // MajorRoad
		{ FLinearColor(0.05f, 0.05f, 0.055f), ESurface::Asphalt, true },   // MinorRoad
		{ FLinearColor(0.30f, 0.29f, 0.27f), ESurface::Concrete, true },   // Paving (footways, pedestrian areas)
		{ FLinearColor(0.30f, 0.06f, 0.05f), ESurface::Asphalt, true },    // CycleLane (UK red surfacing)
		{ FLinearColor(0.18f, 0.17f, 0.17f), ESurface::Cobbles, true },    // Cobbles / setts
		{ FLinearColor(0.30f, 0.27f, 0.22f), ESurface::Gravel, true },     // Gravel / tracks
		{ FLinearColor(0.28f, 0.17f, 0.08f), ESurface::Dirt, true },       // Dirt paths
		{ FLinearColor(0.065f, 0.115f, 0.03f), ESurface::Grass, true },    // Grass / parks (measured turf albedo, not cartoon green)
		{ FLinearColor(0.05f, 0.065f, 0.03f), ESurface::ForestTrail, true },// Woodland floor (leaf litter)
		{ FLinearColor(0.02f, 0.06f, 0.09f), ESurface::Mud, true },        // Water (painted ground / river ribbons; solid + low grip, never a hole)
		{ FLinearColor(0.12f, 0.10f, 0.09f), ESurface::Gravel, true },     // Rail / tram ballast
		{ FLinearColor(0.065f,0.07f,0.078f), ESurface::Asphalt, false }, // Ironwork
		{ FLinearColor(0.75f, 0.75f, 0.72f), ESurface::Asphalt, false },   // MarkWhite (centre/edge lines, zebra)
		{ FLinearColor(0.32f, 0.055f, 0.035f), ESurface::Asphalt, false }, // MarkBus
		{ FLinearColor(0.75f, 0.55f, 0.05f), ESurface::Asphalt, false },   // MarkYellow (double yellows)
		{ FLinearColor(0.04f, 0.075f, 0.022f), ESurface::Grass, false },   // Foliage (tree canopies: ride-through)
		{ FLinearColor(0.09f, 0.07f, 0.05f), ESurface::Concrete, true },   // Bark (trunks, timber benches)
		{ FLinearColor(0.09f, 0.1f, 0.1f), ESurface::Concrete, true },     // PropMetal (lamp posts, signals, shelters)
		{ FLinearColor(0.55f, 0.03f, 0.03f), ESurface::Concrete, true },   // PropRed (post boxes, K6 phone boxes)
		{ FLinearColor(0.35f, 0.4f, 0.42f), ESurface::Concrete, true },    // PropGlass (shelter / phone box glazing)
		{ FLinearColor(1.0f, 0.82f, 0.55f), ESurface::Concrete, false },   // LampHead (lit at night)
		{ FLinearColor(0.30f, 0.11f, 0.07f), ESurface::Concrete, true },   // PropBrick (railway viaducts)
		{ FLinearColor(0.42f, 0.41f, 0.39f), ESurface::Concrete, true },   // PropConcrete (road bridge piers)
		{ FLinearColor(0.32f, 0.6f, 0.86f), ESurface::Concrete, true },    // PropBlue (Etihad seats)
		{ FLinearColor(0.85f, 0.86f, 0.88f), ESurface::Concrete, true },   // PropWhite (stadium roofs, masts, columns)
		{ FLinearColor(0.36f, 0.13f, 0.08f), ESurface::Concrete, true },   // Brick (terraces, mills, churches)
		{ FLinearColor(0.42f, 0.40f, 0.36f), ESurface::Concrete, true },   // Stone / render (commercial, civic)
		{ FLinearColor(0.16f, 0.20f, 0.24f), ESurface::Concrete, true },   // Glass / office towers
		{ FLinearColor(0.28f, 0.30f, 0.31f), ESurface::Concrete, true },   // Industrial cladding
	};

	using FSec = FMRMeshSection; // same V/N/T layout; lets the shared shape kit (MRMeshKit) build props and trees

	bool GFlipWinding = false; // set from config if faces render inside-out on some engine version

	// Unreal computes face normals as (P1 - P2) ^ (P0 - P2); orient each triangle to Desired.
	void Tri(FSec& S, const FVector& A, const FVector& B, const FVector& C, const FVector& Desired)
	{
		const FVector Nrm = FVector::CrossProduct(B - C, A - C);
		const bool bSwap = (FVector::DotProduct(Nrm, Desired) < 0.f) != GFlipWinding;
		const int32 Base = S.V.Num();
		S.V.Add(A); S.V.Add(bSwap ? C : B); S.V.Add(bSwap ? B : C);
		S.N.Add(Desired); S.N.Add(Desired); S.N.Add(Desired);
		S.T.Add(Base); S.T.Add(Base + 1); S.T.Add(Base + 2);
	}

	double SignedArea(const TArray<FVector2D>& P)
	{
		double A = 0.0;
		for (int32 i = 0, j = P.Num() - 1; i < P.Num(); j = i++) A += (P[j].X * P[i].Y - P[i].X * P[j].Y);
		return A * 0.5;
	}

	/** Ear clipping triangulation (O(n^2), fine for OSM footprints). Returns index triples. */
	TArray<int32> Triangulate(const TArray<FVector2D>& InPts)
	{
		TArray<int32> Out;
		const int32 N = InPts.Num();
		if (N < 3) return Out;
		TArray<int32> Idx;
		for (int32 i = 0; i < N; ++i) Idx.Add(i);
		const bool bCCW = SignedArea(InPts) > 0.0;
		auto Cross = [](const FVector2D& O, const FVector2D& A, const FVector2D& B) { return (A.X - O.X) * (B.Y - O.Y) - (A.Y - O.Y) * (B.X - O.X); };
		auto Inside = [&](const FVector2D& P, const FVector2D& A, const FVector2D& B, const FVector2D& C)
		{
			const double D1 = Cross(A, B, P), D2 = Cross(B, C, P), D3 = Cross(C, A, P);
			const bool bNeg = D1 < 0 || D2 < 0 || D3 < 0, bPos = D1 > 0 || D2 > 0 || D3 > 0;
			return !(bNeg && bPos);
		};
		int32 Guard = N * N;
		while (Idx.Num() > 3 && Guard-- > 0)
		{
			bool bClipped = false;
			for (int32 i = 0; i < Idx.Num(); ++i)
			{
				const int32 Ia = Idx[(i + Idx.Num() - 1) % Idx.Num()], Ib = Idx[i], Ic = Idx[(i + 1) % Idx.Num()];
				const FVector2D& A = InPts[Ia]; const FVector2D& B = InPts[Ib]; const FVector2D& C = InPts[Ic];
				const double Cr = Cross(A, B, C);
				if (bCCW ? Cr <= 0 : Cr >= 0) continue; // reflex vertex
				bool bEar = true;
				for (int32 k : Idx)
				{
					if (k == Ia || k == Ib || k == Ic) continue;
					if (Inside(InPts[k], A, B, C)) { bEar = false; break; }
				}
				if (!bEar) continue;
				Out.Add(Ia); Out.Add(Ib); Out.Add(Ic);
				Idx.RemoveAt(i);
				bClipped = true;
				break;
			}
			if (!bClipped) break; // degenerate polygon: give up on the rest
		}
		if (Idx.Num() == 3) { Out.Add(Idx[0]); Out.Add(Idx[1]); Out.Add(Idx[2]); }
		return Out;
	}

	void FlatPolygon(FSec& S, const TArray<FVector2D>& Ring, float Z, bool bFacingUp = true)
	{
		const TArray<int32> T = Triangulate(Ring);
		const FVector Up = bFacingUp ? FVector::UpVector : -FVector::UpVector;
		for (int32 i = 0; i + 2 < T.Num(); i += 3)
		{
			Tri(S, FVector(Ring[T[i]], Z), FVector(Ring[T[i + 1]], Z), FVector(Ring[T[i + 2]], Z), Up);
		}
	}

	/** Ground height for mesh building: the terrain's ground mesh, or flat 0 without terrain data. */
	inline float GroundAt(const FMRTerrain* T, double X, double Y) { return T ? T->GroundZ(X, Y) : 0.f; }

	/**
	 * Road/path/river ribbon draped on the terrain. The centre line is resampled every <= 4 m and
	 * wide roads get extra columns every <= 4 m across, and every vertex sits at the ground mesh
	 * height + Offset, so the terrain never pokes through and there is no gap to fall into.
	 * Bridges, their approaches and underpasses carry their own height (DeckZ, raise_bridges.mjs), which
	 * already meets the ground wherever the way does; Body says what stands under or beside them.
	 */
	enum class EBody : uint8 { Sheet, Slab, Bank, Cutting, Tunnel };
	/** The two edges of a ribbon as built, and the row that each point of its line became. */
	struct FEdges { TArray<int32> First; TArray<FVector> Side[2]; };
	struct FBody
	{
		EBody Kind = EBody::Sheet;
		bool bSunk = false;      // below the ground on purpose
		bool bParapet = false;
		int32 Ends = 0;          // 1/2: tunnel mouth at the first/last point, 4/8: nothing beyond it
		float Room = 480.f;      // tunnel floor to ceiling
		FSec* Walls = nullptr;
		FSec* Lamps = nullptr;
		TFunction<bool(const FVector&, float&)> Beside; // height of another way of the same kind that runs there, if any
		TFunction<bool(const FVector&)> InRoad; // sunk ways: this point is on another one, which meets this one here
		TFunction<bool(const FVector&, float&)> Under; // sunk ways: another one passes over this point, at this height
		TFunction<bool(const FVector&)> Street; // a street on the ground runs over this point (raised ways: at nearly this height), so no wall sticks up here
		TFunction<bool(const FVector&)> Lane; // raised ways: a street runs here with room under this point
		struct FEdges* Edges = nullptr; // where to note the edges of the surface
		TFunction<float(const FVector2D&, float)> Bed; // the ground as this way takes it, for a point and the ground there
		bool bSkirt = false; // slope the sides down to the ground
		TFunction<bool(const FVector2D&)> Cut; // the ground is dug away here, so no such side
		TFunction<bool(const FVector2D&)> Shared; // the edge of this road lies on another carriageway here
		TFunction<bool(const FVector&)> Thin; // little headroom on a lane under this point of a bridge
		TFunction<float(const FVector&)> Trim; // how far the edge of a bridge or an approach stands in the lane of a road that lies lower
		FVector2D GoesOn[2] = { FVector2D::ZeroVector, FVector2D::ZeroVector }; // which way the road goes on past its first and last point, if it does
		bool bMeets = false; // Level counts on the ground too, so a piece on it and a piece above it join without a step
		TFunction<float(const FVector2D&, float, const FVector2D&, float)> Level; // middle of the way and half its width, a point across it, its height: the height once ways drawn into each other agree
	};

	void Quad(FSec& S, const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& Facing)
	{
		Tri(S, A, B, C, Facing);
		Tri(S, A, C, D, Facing);
	}

	/**
	 * What holds a way up or keeps the earth off it, along the ribbon's grid of points: an 80 cm slab under
	 * a bridge, walls down to the ground under an approach, retaining walls beside a cutting, a lined tube
	 * for a tunnel, and parapets wherever there is a drop.
	 */
	void Structure(const TArray<FVector>& Grid, const TArray<float>& Lift, int32 Cols, const FBody& Body, const FMRTerrain* T)
	{
		FSec& W = *Body.Walls;
		const int32 Rows = Lift.Num();
		const bool bUp = Body.Kind == EBody::Slab || Body.Kind == EBody::Bank;
		const FVector Up = FVector::UpVector;
		auto High = [&](double Z) { return FVector(0, 0, Z); };
		auto Ground = [&](const FVector& P) { return FVector(P.X, P.Y, GroundAt(T, P.X, P.Y)); };
		auto Slab = [&](const FVector& P) { return P - High(Body.Thin && Body.Thin(P) ? 22.0 : 80.0); }; // its underside
		auto Across = [&](int32 Row, int32 c) { return FVector(FVector2D(Grid[Row * Cols + c] - Grid[Row * Cols + (c ? 0 : Cols - 1)]).GetSafeNormal(), 0.f); }; // outwards
		// Height of the parapet at each point of an edge. It grows out of the road over a short stretch.
		auto Guard = [&](int32 Row, int32 c)
		{
			float Drop = bUp ? Lift[Row] : -Lift[Row];
			if (bUp && Body.bMeets) { const FVector& E = Grid[Row * Cols + c]; Drop = FMath::Min(Drop, float(E.Z - Ground(E + Across(Row, c) * 60.0).Z)); } // on a hillside the upper edge has none
			return (bUp ? 100.f : 95.f) * FMath::Clamp((Drop - 50.f) / 40.f, 0.f, 1.f);
		};
		// An approach is solid, but where a street passes under it with room to spare it is a bridge: no wall down into the street.
		TArray<bool> Open;
		Open.Init(false, Rows);
		if (Body.Kind == EBody::Bank && Body.Lane)
			for (int32 i = 0; i + 1 < Rows; ++i)
				if (FMath::Min(Lift[i], Lift[i + 1]) >= 280.f)
					for (int32 c = 0; c < Cols && !Open[i]; ++c)
						for (const double F : { 0.0, 0.5, 1.0 }) Open[i] |= Body.Lane(FMath::Lerp(Grid[i * Cols + c], Grid[(i + 1) * Cols + c], F));
		for (const int32 c : { 0, Cols - 1 })
		{
			bool bOpen = false; // a parapet or wall is running
			struct FSide { FVector A, B, Oa, Ob; float La, Lb, Ga, Gb; bool bUnder; bool bFlush = false, bOpen = false; };
			TArray<FSide> Sides;
			for (int32 i = 0; i + 1 < Rows; ++i)
			{
				FVector A = Grid[i * Cols + c], B = Grid[(i + 1) * Cols + c];
				const FVector Oa = Across(i, c), Ob = Across(i + 1, c);
				const int32 Before = Sides.Num();
				if (!bUp) // the next piece of a road may set off at an angle: run on past the join so that no gap shows between their walls
				{
					const FVector On = (B - A).GetSafeNormal() * 45.0;
					if (i == 0 && !(Body.Ends & 4)) A -= On;
					if (i + 2 == Rows && !(Body.Ends & 8)) B += On;
				}
				const FSide Whole{ A, B, Oa, Ob, Lift[i], Lift[i + 1], Guard(i, c), Guard(i + 1, c), false };
				// Where two sunk ways meet, neither has a wall across the other: keep only the half metres that stand clear.
				const int32 Steps = Body.InRoad ? FMath::Max(1, FMath::CeilToInt32(FVector::Dist2D(A, B) / 50.0)) : 1;
				// Under a third one the wall stops below it.
				enum : uint8 { Clear, Crossed, Below, Flush };
				TArray<uint8, TInlineAllocator<16>> Is;
				float Z;
				for (int32 k = 0; k < Steps; ++k)
				{
					const FVector Mid = FMath::Lerp(A, B, (k + 0.5) / Steps);
					Is.Add(Body.InRoad && Body.InRoad(Mid) ? Crossed : Body.Kind == EBody::Cutting && Body.Under && Body.Under(Mid, Z) ? Below : Body.Street && Body.Street(Mid) ? Flush : Clear);
				}
				for (int32 k = 0; k < Steps;)
				{
					if (Is[k] == Crossed) { ++k; Sides.Add({}); continue; } // an empty side: the wall is broken here
					int32 End = k + 1;
					while (End < Steps && Is[End] == Is[k]) ++End;
					const double F0 = double(k) / Steps, F1 = double(End) / Steps;
					if (k == 0 && End == Steps) { Sides.Add(Whole); Sides.Last().bUnder = Is[k] == Below; }
					else Sides.Add({ FMath::Lerp(A, B, F0), FMath::Lerp(A, B, F1), Oa, Ob, FMath::Lerp(Whole.La, Whole.Lb, float(F0)), FMath::Lerp(Whole.La, Whole.Lb, float(F1)),
						FMath::Lerp(Whole.Ga, Whole.Gb, float(F0)), FMath::Lerp(Whole.Ga, Whole.Gb, float(F1)), Is[k] == Below });
					if (Is[k] == Flush) { FSide& Last = Sides.Last(); Last.bFlush = true; Last.Ga = Last.Gb = 0.f; }
					k = End;
				}
				for (int32 k = Before; k < Sides.Num(); ++k) Sides[k].bOpen = Open[i];
			}
			for (const FSide& Side : Sides)
			{
				const FVector A = Side.A, B = Side.B, Oa = Side.Oa, Ob = Side.Ob, Out = (Oa + Ob).GetSafeNormal();
				if (Oa.IsZero()) { bOpen = false; continue; }
				if (Side.bUnder)
				{
					float Za = 0.f, Zb = 0.f;
					const bool bA = Body.Under(FMath::Lerp(A, B, 0.02), Za), bB = Body.Under(FMath::Lerp(A, B, 0.98), Zb);
					if (!bA && !bB) Body.Under((A + B) * 0.5, Za);
					Quad(W, A - High(15), B - High(15), FVector(B.X, B.Y, (bB ? Zb : Za) - 30.f), FVector(A.X, A.Y, (bA || !bB ? Za : Zb) - 30.f), -Out);
					bOpen = false;
					continue;
				}
				if (Body.Kind == EBody::Tunnel)
				{
					Quad(W, A - High(15), B - High(15), B + High(Body.Room), A + High(Body.Room), -Out);
					continue;
				}
				if (bUp && FMath::Max(Side.La, Side.Lb) > 15.f)
				{
					const bool bBank = Body.Kind == EBody::Bank && !Side.bOpen;
					const FVector La = bBank ? FVector(A.X, A.Y, FMath::Min(Ground(A).Z, A.Z) - 40.0) : Slab(A), Lb = bBank ? FVector(B.X, B.Y, FMath::Min(Ground(B).Z, B.Z) - 40.0) : Slab(B);
					Quad(W, A, B, Lb, La, Out);
				}
				const float Ga = Side.Ga, Gb = Side.Gb;
				bool bWall = bUp ? Body.bParapet && FMath::Max(Ga, Gb) > 1.f : FMath::Min(Side.La, Side.Lb) < -3.f;
				if (bWall && Body.Beside)
				{
					// Ways that run side by side open into each other. Where one lies deeper, its wall stops at the other's edge.
					float At[3]; bool bAt[3];
					for (int32 k = 0; k < 3; ++k) { const FVector P = FMath::Lerp(A, B, 0.05f + 0.45f * k) + Out * 45.f; bAt[k] = Body.Beside(P, At[k]); }
					if (bUp)
					{
						for (int32 k = 0; k < 3; ++k) bWall &= !bAt[k] || FMath::Abs(At[k] - FMath::Lerp(A.Z, B.Z, 0.05 + 0.45 * k)) > 200.0;
					}
					else if (bAt[0] || bAt[1] || bAt[2])
					{
						bOpen = false;
						if (bAt[1] && At[1] < (A.Z + B.Z) * 0.5 + 5.0) continue; // the deeper one builds it
						auto Top = [&](const FVector& P, bool bHas, float Z)
						{
							const double Rim = bHas ? double(Z) : FMath::Max(Ground(P).Z, P.Z);
							return FVector(P.X, P.Y, FMath::Max(P.Z, Rim + (Side.bFlush ? 0.0 : 95.0) * FMath::Clamp((Rim - P.Z - 60.0) / 60.0, 0.0, 1.0)));
						};
						const FVector Ta = Top(A, bAt[0], At[0]), Tb = Top(B, bAt[2], At[2]);
						Quad(W, A - High(15), B - High(15), Tb, Ta, -Out);
						Quad(W, A + Oa * 12.0 - High(15), B + Ob * 12.0 - High(15), Tb + Ob * 12.0, Ta + Oa * 12.0, Out);
						Quad(W, Ta, Tb, Tb + Ob * 12.0, Ta + Oa * 12.0, Up);
						continue;
					}
				}
				if (!bWall) { bOpen = false; continue; }
				const float Thick = bUp ? 18.f : 25.f;
				const FVector Ta = (bUp ? A : FVector(A.X, A.Y, FMath::Max(Ground(A).Z, A.Z))) + High(Ga), Tb = (bUp ? B : FVector(B.X, B.Y, FMath::Max(Ground(B).Z, B.Z))) + High(Gb);
				const FVector Xa = Ta + Oa * Thick, Xb = Tb + Ob * Thick; // top, outer edge
				const FVector Fa = bUp ? A + Oa * Thick - High(20) : Ground(A + Oa * Thick) - High(30), Fb = bUp ? B + Ob * Thick - High(20) : Ground(B + Ob * Thick) - High(30);
				Quad(W, A - High(15), B - High(15), Tb, Ta, -Out);
				Quad(W, Ta, Tb, Xb, Xa, Up);
				Quad(W, Fa, Fb, Xb, Xa, Out);
				if (bUp) Quad(W, A - High(20), B - High(20), Fb, Fa, -Up);
				const FVector Along = (B - A).GetSafeNormal();
				if (!bOpen) Quad(W, A - High(15), Ta, Xa, Fa, -Along); // ends are closed: a gap in the wall shows no hollow
				Quad(W, B - High(15), Tb, Xb, Fb, Along);
				bOpen = true;
			}
		}
		auto Edge = [&](int32 Row, int32 c, double Z) { return Grid[Row * Cols + c] + High(Z); };
		for (int32 i = 0; i + 1 < Rows; ++i)
		{
			if (i && Open[i] != Open[i - 1]) // the solid part ends here
			{
				const FVector On = (Grid[(i + 1) * Cols] - Grid[i * Cols]).GetSafeNormal() * (Open[i] ? 1.0 : -1.0);
				for (int32 c = 0; c + 1 < Cols; ++c) // as the surface goes: its edges may be higher than its middle
					Quad(W, Edge(i, c, -20), Edge(i, c + 1, -20), Ground(Edge(i, c + 1, 0)) - High(40), Ground(Edge(i, c, 0)) - High(40), On);
			}
			if (Open[i] || Body.Kind == EBody::Slab && FMath::Max(Lift[i], Lift[i + 1]) > 15.f)
				for (int32 c = 0; c + 1 < Cols; ++c) Quad(W, Slab(Edge(i, c, 0)), Slab(Edge(i, c + 1, 0)), Slab(Edge(i + 1, c + 1, 0)), Slab(Edge(i + 1, c, 0)), -Up);
			if (Body.Kind != EBody::Tunnel) continue;
			Quad(W, Edge(i, 0, Body.Room), Edge(i, Cols - 1, Body.Room), Edge(i + 1, Cols - 1, Body.Room), Edge(i + 1, 0, Body.Room), -Up);
			if (Body.Lamps && i % 3 == 1)
			{
				const FVector M = (Edge(i, 0, Body.Room - 4) + Edge(i, Cols - 1, Body.Room - 4) + Edge(i + 1, 0, Body.Room - 4) + Edge(i + 1, Cols - 1, Body.Room - 4)) * 0.25;
				const FVector X = (Grid[(i + 1) * Cols] - Grid[i * Cols]).GetSafeNormal() * 60.0, Y = Across(i, 0) * 9.0;
				Quad(*Body.Lamps, M - X - Y, M + X - Y, M + X + Y, M - X + Y, -Up);
			}
		}
		auto Cap = [&](const FVector& P) { return Ground(P) + High(Body.Street && Body.Street(P) ? 0 : 95); }; // top of an end wall
		for (int32 End = 0; End < 2; ++End)
		{
			const int32 Row = End ? Rows - 1 : 0;
			const FVector Away = FVector(FVector2D(Grid[Row * Cols] - Grid[(End ? Rows - 2 : 1) * Cols]).GetSafeNormal(), 0.f);
			const FVector A = Edge(Row, 0, 0), B = Edge(Row, Cols - 1, 0);
			const bool bHangs = Rows > 1 && Open[End ? Rows - 2 : 0];
			if (Body.Kind == EBody::Bank && Lift[Row] > 30.f)
				for (int32 c = 0; c + 1 < Cols; ++c)
				{
					const FVector U = Edge(Row, c, -1), V = Edge(Row, c + 1, -1);
					Quad(W, U, V, bHangs ? Slab(V) : Ground(V) - High(40), bHangs ? Slab(U) : Ground(U) - High(40), Away);
				}
			if ((Body.Ends & (4 << End)) && !(Body.InRoad && (Body.InRoad((A + B) * 0.5 + Away * 60.0) || Body.InRoad((A + B) * 0.5 - Away * 60.0) && Body.Kind == EBody::Cutting && Lift[Row] > -100.f))) // the way stops down here
			{
				const FVector Ta = Body.Kind == EBody::Tunnel ? A + High(Body.Room) : Cap(A), Tb = Body.Kind == EBody::Tunnel ? B + High(Body.Room) : Cap(B);
				Quad(W, A - High(15), B - High(15), Tb, Ta, -Away);
				if (Body.Kind != EBody::Tunnel) Quad(W, Ground(A) - High(30), Ground(B) - High(30), Tb, Ta, Away);
			}
			if (Body.Kind == EBody::Tunnel && (Body.Ends & (1 << End))) // headwall over the mouth
			{
				const FVector La = A + High(Body.Room), Lb = B + High(Body.Room), Ta = Cap(A), Tb = Cap(B), In = -Away * 25.0;
				Quad(W, La, Lb, Tb, Ta, Away);
				Quad(W, Ta, Tb, Tb + In, Ta + In, Up);
				Quad(W, Ground(A) + In - High(30), Ground(B) + In - High(30), Tb + In, Ta + In, -Away);
			}
		}
	}

	/** How far a triangle of road must rise to keep the ground 6 cm below it. The ground is flat between its
	 *  lattice lines, so it is closest where one of them crosses an edge, or at a lattice point inside. */
	float CrestLift(const FMRTerrain& T, const FVector& A, const FVector& B, const FVector& C)
	{
		constexpr double L = FMRTerrain::LatticeCm;
		float Need = 0.f;
		auto At = [&](const FVector& P) { Need = FMath::Max(Need, T.GroundZ(P.X, P.Y) + 6.f - static_cast<float>(P.Z)); };
		const FVector* Corners[4] = { &A, &B, &C, &A };
		for (int32 e = 0; e < 3; ++e)
		{
			const FVector& U = *Corners[e]; const FVector& V = *Corners[e + 1];
			const double From[3] = { U.X / L, U.Y / L, (U.X + U.Y) / L }, To[3] = { V.X / L, V.Y / L, (V.X + V.Y) / L };
			for (int32 f = 0; f < 3; ++f) // lines along Y, along X, and the diagonals
				if (From[f] != To[f])
					for (double K = FMath::CeilToDouble(FMath::Min(From[f], To[f])); K <= FMath::Max(From[f], To[f]); K += 1.0)
						At(FMath::Lerp(U, V, (K - From[f]) / (To[f] - From[f])));
		}
		const FVector2D AB(B - A), AC(C - A);
		const double Det = AB.X * AC.Y - AB.Y * AC.X;
		if (FMath::Abs(Det) > 1.0)
			for (double X = FMath::CeilToDouble(FMath::Min3(A.X, B.X, C.X) / L) * L; X <= FMath::Max3(A.X, B.X, C.X); X += L)
				for (double Y = FMath::CeilToDouble(FMath::Min3(A.Y, B.Y, C.Y) / L) * L; Y <= FMath::Max3(A.Y, B.Y, C.Y); Y += L)
				{
					const double Dx = X - A.X, Dy = Y - A.Y, S = (Dx * AC.Y - Dy * AC.X) / Det, R = (AB.X * Dy - AB.Y * Dx) / Det;
					if (S >= 0.0 && R >= 0.0 && S + R <= 1.0) At(FVector(X, Y, A.Z + (B.Z - A.Z) * S + (C.Z - A.Z) * R));
				}
		return Need;
	}

	void Ribbon(FSec& S, const TArray<FVector2D>& InPts, const TArray<float>& InDeckZ, float Width, float Offset, const FMRTerrain* T, bool bRamp = false, const FBody& Body = FBody())
	{
		if (InPts.Num() < 2) return;
		const bool bDeck = InDeckZ.Num() == InPts.Num();
		TArray<FVector2D> Pts; TArray<float> DeckZ;
		constexpr double StepCm = 400.0;
		for (int32 i = 0; i + 1 < InPts.Num(); ++i)
		{
			const double Len = FVector2D::Distance(InPts[i], InPts[i + 1]);
			const int32 N = FMath::Max(1, FMath::CeilToInt(Len / StepCm));
			if (Body.Edges) Body.Edges->First.Add(Pts.Num());
			for (int32 k = 0; k < N; ++k)
			{
				const double A = static_cast<double>(k) / N;
				Pts.Add(FMath::Lerp(InPts[i], InPts[i + 1], A));
				if (bDeck) DeckZ.Add(FMath::Lerp(InDeckZ[i], InDeckZ[i + 1], static_cast<float>(A)));
			}
		}
		Pts.Add(InPts.Last());
		if (bDeck) DeckZ.Add(InDeckZ.Last());

		const float H = Width * 50.f; // half width in cm
		const int32 Cols = FMath::Max(2, FMath::CeilToInt(Width / 4.f) + 1);
		TArray<FVector> Grid; // Pts.Num() rows x Cols columns, left to right
		Grid.Reserve(Pts.Num() * Cols);
		TArray<float> Lift; // per row: height of the way above the ground under its middle
		Lift.Init(0.f, Pts.Num());
		if (bDeck && !bRamp)
			for (int32 i = 0; i < Pts.Num(); ++i)
			{
				const float Under = GroundAt(T, Pts[i].X, Pts[i].Y);
				if (!Body.bSunk) DeckZ[i] = FMath::Max(DeckZ[i], Under);
				Lift[i] = DeckZ[i] - Under;
			}
		for (int32 i = 0; i < Pts.Num(); ++i)
		{
			const FVector2D Prev = Pts[FMath::Max(0, i - 1)], Next = Pts[FMath::Min(Pts.Num() - 1, i + 1)];
			FVector2D Dir = (Next - Prev).GetSafeNormal();
			// The next stretch may set off at an angle. Both end on the line halfway between, or a wedge would be missing from the road.
			const bool bOn = i == 0 ? !Body.GoesOn[0].IsZero() : i == Pts.Num() - 1 && !Body.GoesOn[1].IsZero();
			const FVector2D In = i ? (Pts[i] - Pts[i - 1]).GetSafeNormal() : -Body.GoesOn[0], Away = i < Pts.Num() - 1 ? (Pts[i + 1] - Pts[i]).GetSafeNormal() : Body.GoesOn[1];
			if (bOn) Dir = (In + Away).GetSafeNormal();
			if (Dir.IsNearlyZero()) Dir = FVector2D(1, 0);
			const FVector2D Nrm(-Dir.Y, Dir.X);
			// Miter at joints, limited so sharp corners don't spike
			float Scale = 1.f;
			if (bOn || (i > 0 && i < Pts.Num() - 1))
			{
				const FVector2D D0 = In, D1 = Away;
				const float CosHalf = FMath::Sqrt(FMath::Max(0.05f, (1.f + FVector2D::DotProduct(D0, D1)) * 0.5f));
				Scale = FMath::Min(1.f / CosHalf, 2.5f);
			}
			for (int32 c = 0; c < Cols; ++c)
			{
				const float Across = FMath::Lerp(H, -H, static_cast<float>(c) / (Cols - 1)) * Scale;
				const FVector2D P = Pts[i] + Nrm * Across;
				const float Under = Body.Bed ? Body.Bed(P, GroundAt(T, P.X, P.Y)) : GroundAt(T, P.X, P.Y);
				if (bDeck && !bRamp && Body.bMeets && Body.Level)
				{
					Grid.Add(FVector(P, Body.Level(Pts[i], H, P, MRDeckSurface(DeckZ[i], DeckZ[i] - Lift[i], Under)) + Offset));
					continue;
				}
				Grid.Add(FVector(P, !bDeck ? (Body.Level ? Body.Level(Pts[i], H, P, Under) : Under) + Offset : bRamp ? Under + DeckZ[i] : MRDeckSurface(Body.Level ? FMath::Lerp(DeckZ[i], Body.Level(Pts[i], H, P, DeckZ[i]), FMath::Clamp(FMath::Abs(Lift[i]) / (Body.bSunk ? 15.f : 80.f), 0.f, 1.f)) : DeckZ[i], DeckZ[i] - Lift[i], Under) + Offset)); // none where it comes down to the ground: the piece it joins there has none either
			}
		}
		if (Body.Trim)
			for (int32 i = 0; i < Pts.Num(); ++i)
				for (const int32 c : { 0, Cols - 1 })
				{
					FVector& E = Grid[i * Cols + c];
					if (const float In = Body.Trim(E); In > 0.f) E += FVector(FVector2D(Grid[i * Cols + (c ? 0 : Cols - 1)] - E).GetSafeNormal() * In, 0.0);
				}
		// Crest pass: on convex ground (hill crests, humps) a flat quad between vertices can dip under
		// the terrain. Lift the corners of every triangle until the ground is at least 6 cm below it.
		// Verified on the real county data by Tools/geo_pipeline/test_ground.mjs.
		if (T && !Body.bSunk) // decks too: where one lies on the ground it must clear it like any road
		{
			TArray<float> Poke;
			Poke.Init(0.f, Grid.Num());
			for (int32 i = 0; i + 1 < Pts.Num(); ++i)
			{
				for (int32 c = 0; c + 1 < Cols; ++c)
				{
					const int32 Ids[4] = { i * Cols + c, i * Cols + c + 1, (i + 1) * Cols + c + 1, (i + 1) * Cols + c };
					const int32 TriIds[2][3] = { { Ids[0], Ids[1], Ids[2] }, { Ids[0], Ids[2], Ids[3] } }; // the two triangles emitted below
					for (const auto& TI : TriIds)
						if (const float Need = CrestLift(*T, Grid[TI[0]], Grid[TI[1]], Grid[TI[2]]); Need > 0.f)
							for (const int32 K : TI) Poke[K] = FMath::Max(Poke[K], Need);
				}
			}
			for (int32 K = 0; K < Grid.Num(); ++K) Grid[K].Z += Poke[K];
		}
		// Where another carriageway begins beside it, or a bank, the edge of a motorway would jump up. It rises to that little by little,
		// measured against the middle of the road. The ends stay as they are: the next piece of road joins there.
		if (Body.bMeets && Pts.Num() > 2)
		{
			constexpr double Gain = 0.07;
			TArray<double> At; At.Add(0.0); // along the road
			for (int32 i = 1; i < Pts.Num(); ++i) At.Add(At.Last() + FVector2D::Distance(Pts[i - 1], Pts[i]));
			TArray<double> Mid, Up; Mid.SetNum(Pts.Num()); Up.SetNum(Pts.Num());
			for (int32 i = 0; i < Pts.Num(); ++i) Mid[i] = (Grid[i * Cols + (Cols - 1) / 2].Z + Grid[i * Cols + Cols / 2].Z) * 0.5;
			for (int32 c = 0; c < Cols; ++c)
			{
				for (int32 i = 0; i < Pts.Num(); ++i) Up[i] = Grid[i * Cols + c].Z - Mid[i];
				for (int32 i = 1; i < Pts.Num(); ++i) Up[i] = FMath::Max(Up[i], Up[i - 1] - (At[i] - At[i - 1]) * Gain);
				for (int32 i = Pts.Num() - 2; i >= 0; --i) Up[i] = FMath::Max(Up[i], Up[i + 1] - (At[i + 1] - At[i]) * Gain);
				const bool bRim = c == 0 || c == Cols - 1;
				for (int32 i = 0; i < Pts.Num(); ++i) { double& Z = Grid[i * Cols + c].Z; if (bRim && Body.Shared && Body.Shared(FVector2D(Grid[i * Cols + c]))) continue; Z += FMath::Min(Up[i] + Mid[i] - Z, FMath::Min(At[i], At.Last() - At[i]) * Gain); }
			}
		}
		if (Body.Edges)
		{
			Body.Edges->First.Add(Pts.Num() - 1);
			for (int32 i = 0; i < Pts.Num(); ++i) { Body.Edges->Side[0].Add(Grid[i * Cols]); Body.Edges->Side[1].Add(Grid[i * Cols + Cols - 1]); }
		}
		// The surface lies above the ground: without sides one looks under it, and it seems to float.
		if (Body.bSkirt && !Body.bSunk)
			for (const int32 c : { 0, Cols - 1 })
			{
				auto Foot = [&](int32 Row)
				{
					const FVector& E = Grid[Row * Cols + c];
					const FVector Out = FVector(FVector2D(E - Grid[Row * Cols + (c ? 0 : Cols - 1)]).GetSafeNormal(), 0.f);
					const double Drop = FMath::Clamp(double(E.Z) - GroundAt(T, E.X, E.Y), 0.0, 170.0);
					const FVector Q = E + Out * (25.0 + Drop * 1.5);
					return FVector(Q.X, Q.Y, FMath::Min(E.Z, double(GroundAt(T, Q.X, Q.Y))) - 3.0);
				};
				FVector F0 = Foot(0);
				for (int32 i = 0; i + 1 < Pts.Num(); ++i)
				{
					const FVector F1 = Foot(i + 1), &E0 = Grid[i * Cols + c], &E1 = Grid[(i + 1) * Cols + c];
					if (FMath::Max(Lift[i], Lift[i + 1]) <= 15.f && !(Body.Cut && (Body.Cut(FVector2D(F0)) || Body.Cut(FVector2D(F1)) || Body.Cut(FVector2D((F0 + F1) * 0.5))))) // higher up it has walls
					{
						Tri(S, E0, E1, F1, FVector::UpVector);
						Tri(S, E0, F1, F0, FVector::UpVector);
					}
					F0 = F1;
				}
			}

		for (int32 i = 0; i + 1 < Pts.Num(); ++i)
		{
			for (int32 c = 0; c + 1 < Cols; ++c)
			{
				const FVector& A = Grid[i * Cols + c]; const FVector& B = Grid[i * Cols + c + 1];
				const FVector& C = Grid[(i + 1) * Cols + c + 1]; const FVector& D = Grid[(i + 1) * Cols + c];
				Tri(S, A, B, C, FVector::UpVector);
				Tri(S, A, C, D, FVector::UpVector);
			}
		}
		if (bDeck && !bRamp && Body.Walls && Body.Kind != EBody::Sheet) Structure(Grid, Lift, Cols, Body, T);
	}

	/** Point-in-polygon (ray casting) for area painting. */
	bool InRing(const TArray<FVector2D>& Ring, const FBox2D& Bounds, const FVector2D& P)
	{
		if (!Bounds.IsInside(P)) return false;
		bool bIn = false;
		for (int32 i = 0, j = Ring.Num() - 1; i < Ring.Num(); j = i++)
		{
			const FVector2D& A = Ring[i]; const FVector2D& B = Ring[j];
			if ((A.Y > P.Y) != (B.Y > P.Y) && P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y) + A.X) bIn = !bIn;
		}
		return bIn;
	}

	float Hash01(double X, double Y, uint32 Salt);
	/** Usual storey height and window spacing of each wall material. */
	float FloorHeight(int32 G) { return G == Brick ? 300.f : G == Industrial ? 650.f : 380.f; }
	float BaySpacing(int32 G) { return G == Brick ? 260.f : G == Industrial ? 700.f : G == Glass ? 160.f : 320.f; }

	const FVector2D NoWindow(0.0, -1.0), WorldWindows(0.0, -9999.0); // the second: the shader spaces windows by world position

	/** Everything added to the section since the last call gets this window position. */
	void PadWindows(FSec& S, const FVector2D& Value)
	{
		if (S.Storey > 0.f) while (S.W.Num() < S.V.Num()) S.W.Add(Value);
	}

	/**
	 * Windows of one building: whole bays along each straight run of wall and whole storeys between Base and
	 * Top, so none is cut off at a corner, the roof or the ground. The facade shader reads them from the UVs.
	 */
	struct FWindows
	{
		TArray<FVector2D> Runs; // per edge: bay number at its two ends. X < 0: too narrow for a window
		double Base = 0.0, High = 1.0;
		int32 Rows = 0;

		FWindows(const FSec& S, const TArray<FVector2D>& Ring, double InBase, double Top) : Base(InBase), High(FMath::Max(1.0, Top - InBase))
		{
			const int32 N = Ring.Num();
			Runs.Init(FVector2D(-1.0), N);
			if (S.Storey <= 0.f || N < 3) return;
			// Low stone and render buildings have ordinary storeys. Sheds and garages have no windows.
			const double Usual = S.Storey > 350.f && S.Storey < 400.f && High < 850.0 ? 300.0 : S.Storey;
			Rows = S.Storey > 600.f && High < 390.0 ? 0 : FMath::Max(1, FMath::RoundToInt32(High / Usual));
			auto Dir = [&](int32 i) { return (Ring[(i + 1) % N] - Ring[i % N]).GetSafeNormal(); };
			auto Turns = [&](int32 i) { const FVector2D A = Dir((i + N - 1) % N), B = Dir(i); return !A.IsNearlyZero() && !B.IsNearlyZero() && (A | B) < 0.87; }; // a corner of 30 degrees or more before edge i
			int32 First = 0;
			while (First < N && !Turns(First)) ++First;
			First %= N;
			for (int32 k = 0; k < N;)
			{
				int32 End = k + 1;
				double Len = FVector2D::Distance(Ring[(First + k) % N], Ring[(First + k + 1) % N]);
				for (; End < N && !Turns((First + End) % N); ++End) Len += FVector2D::Distance(Ring[(First + End) % N], Ring[(First + End + 1) % N]);
				if (Len >= S.Bay * 0.6 || S.Bay < 200.f) // curtain walls are glass however narrow
				{
					const FVector2D& P = Ring[(First + k) % N];
					const double Bays = FMath::Max(1, FMath::RoundToInt32(Len / S.Bay)), From = FMath::FloorToDouble(Hash01(P.X, P.Y, 91) * 15.9);
					double Along = 0.0;
					for (int32 e = k; e < End; ++e)
					{
						const int32 i = (First + e) % N;
						const double Next = Along + FVector2D::Distance(Ring[i], Ring[(i + 1) % N]);
						Runs[i] = FVector2D(From + Along / FMath::Max(Len, 1.0) * Bays, From + Next / FMath::Max(Len, 1.0) * Bays);
						Along = Next;
					}
				}
				k = End;
			}
		}

		double Storey(const FSec& S) const { return Rows ? High / Rows : double(S.Storey); }

		/** Window positions for the wall of edge i added since the last call. */
		void Dress(FSec& S, int32 i, const FVector2D& A, const FVector2D& B) const
		{
			if (S.Storey <= 0.f) return;
			const FVector2D D = B - A;
			while (S.W.Num() < S.V.Num())
			{
				const FVector& P = S.V[S.W.Num()];
				if (!Rows || Runs[i].X < 0.0) { S.W.Add(NoWindow); continue; }
				S.W.Emplace(FMath::Lerp(Runs[i].X, Runs[i].Y, ((FVector2D(P) - A) | D) / FMath::Max(1.0, D.SizeSquared())), (P.Z - Base) / High * Rows);
			}
		}
	};

	void Extrude(FSec& S, const TArray<FVector2D>& Ring, float ZMin, float ZMax, const FWindows* Given = nullptr)
	{
		PadWindows(S, WorldWindows);
		const FWindows Own(S, Ring, ZMin + 100.0, ZMax); // walls start a metre down
		const FWindows& Windows = Given ? *Given : Own;
		const bool bCCW = SignedArea(Ring) > 0.0;
		for (int32 i = 0; i < Ring.Num(); ++i)
		{
			const FVector2D A2 = Ring[i], B2 = Ring[(i + 1) % Ring.Num()];
			const FVector2D Edge = (B2 - A2).GetSafeNormal();
			if (Edge.IsNearlyZero()) continue;
			// Outward normal depends on ring orientation
			const FVector2D Out2 = bCCW ? FVector2D(Edge.Y, -Edge.X) : FVector2D(-Edge.Y, Edge.X);
			const FVector Out(Out2, 0.f);
			const FVector A(A2, ZMin), B(B2, ZMin), C(B2, ZMax), D(A2, ZMax);
			Tri(S, A, B, C, Out);
			Tri(S, A, C, D, Out);
			Windows.Dress(S, i, A2, B2);
		}
		FlatPolygon(S, Ring, ZMax, true);
		PadWindows(S, NoWindow);
	}

	/** The parts of A-B inside a ring, as pairs of 0..1. */
	TArray<TPair<double, double>> InsideParts(const FVector2D& A, const FVector2D& B, const TArray<FVector2D>& Ring, const FBox2D& Bounds)
	{
		TArray<double> At{ 0.0, 1.0 };
		const FVector2D D = B - A;
		for (int32 i = 0; i < Ring.Num(); ++i)
		{
			const FVector2D P = Ring[i], E = Ring[(i + 1) % Ring.Num()] - P;
			const double Den = FVector2D::CrossProduct(D, E);
			if (FMath::Abs(Den) < 1.0) continue;
			const double S = FVector2D::CrossProduct(P - A, E) / Den, U = FVector2D::CrossProduct(P - A, D) / Den;
			if (S > 0.0 && S < 1.0 && U >= 0.0 && U <= 1.0) At.Add(S);
		}
		At.Sort();
		TArray<TPair<double, double>> Out;
		for (int32 i = 0; i + 1 < At.Num(); ++i)
			if (At[i + 1] - At[i] > 1e-6 && InRing(Ring, Bounds, A + D * ((At[i] + At[i + 1]) * 0.5))) Out.Emplace(At[i], At[i + 1]);
		return Out;
	}

	/** One street through a building: an opening in the walls it crosses, side walls and a ceiling at Head. */
	struct FArch { TArray<FVector2D> Pts; double HalfW; float Head; bool bLined = true; }; // not lined: an underpass has walls of its own

	/** Extrude, with openings where the arches pass. */
	void ExtrudeArched(FSec& S, const TArray<FVector2D>& Ring, float ZMin, float ZMax, const TArray<FArch>& Arches, const FMRTerrain* T, const FWindows& Windows)
	{
		PadWindows(S, WorldWindows);
		const bool bCCW = SignedArea(Ring) > 0.0;
		const FBox2D Bounds(Ring);
		for (int32 i = 0; i < Ring.Num(); ++i)
		{
			const FVector2D A2 = Ring[i], B2 = Ring[(i + 1) % Ring.Num()], Edge = (B2 - A2).GetSafeNormal();
			if (Edge.IsNearlyZero()) continue;
			const FVector Out(bCCW ? FVector2D(Edge.Y, -Edge.X) : FVector2D(-Edge.Y, Edge.X), 0.f);
			const int32 N = FMath::Max(1, FMath::CeilToInt32(FVector2D::Distance(A2, B2) / 25.0));
			auto Foot = [&](int32 k) // bottom of the wall in one 25 cm strip
			{
				const FVector2D P = FMath::Lerp(A2, B2, (k + 0.5) / N);
				float Z = ZMin;
				for (const FArch& Arch : Arches)
					for (int32 j = 0; j + 1 < Arch.Pts.Num(); ++j)
						if (FVector2D::DistSquared(P, FMath::ClosestPointOnSegment2D(P, Arch.Pts[j], Arch.Pts[j + 1])) < FMath::Square(Arch.HalfW)) { Z = FMath::Min(ZMax, FMath::Max(Z, Arch.Head)); break; }
				return Z;
			};
			for (int32 k = 0; k < N;)
			{
				const float Z = Foot(k);
				int32 e = k + 1;
				while (e < N && Foot(e) == Z) ++e;
				const FVector2D P = FMath::Lerp(A2, B2, double(k) / N), Q = FMath::Lerp(A2, B2, double(e) / N);
				Quad(S, FVector(P, Z), FVector(Q, Z), FVector(Q, ZMax), FVector(P, ZMax), Out);
				k = e;
			}
			Windows.Dress(S, i, A2, B2);
		}
		FlatPolygon(S, Ring, ZMax, true);
		for (const FArch& Arch : Arches)
			for (int32 j = 0; Arch.bLined && j + 1 < Arch.Pts.Num(); ++j)
			{
				const FVector2D A = Arch.Pts[j], B = Arch.Pts[j + 1], Dir = (B - A).GetSafeNormal(), Left(-Dir.Y, Dir.X);
				if (Dir.IsNearlyZero()) continue;
				for (const double Side : { -1.0, 1.0 })
				{
					const FVector2D Off = Left * (Side * Arch.HalfW);
					for (const TPair<double, double>& Part : InsideParts(A + Off, B + Off, Ring, Bounds))
					{
						const FVector2D P = FMath::Lerp(A, B, Part.Key) + Off, Q = FMath::Lerp(A, B, Part.Value) + Off;
						Quad(S, FVector(P, GroundAt(T, P.X, P.Y) - 30.f), FVector(Q, GroundAt(T, Q.X, Q.Y) - 30.f), FVector(Q, Arch.Head), FVector(P, Arch.Head), FVector(Left * -Side, 0.f));
						const FVector2D P0 = P - Off, Q0 = Q - Off;
						Quad(S, FVector(P, Arch.Head), FVector(Q, Arch.Head), FVector(Q0, Arch.Head), FVector(P0, Arch.Head), -FVector::UpVector);
					}
				}
			}
		PadWindows(S, NoWindow);
	}

	TArray<FVector2D> ReadPts(const TArray<TSharedPtr<FJsonValue>>& Arr)
	{
		TArray<FVector2D> P;
		P.Reserve(Arr.Num());
		for (const TSharedPtr<FJsonValue>& V : Arr)
		{
			const TArray<TSharedPtr<FJsonValue>>& XY = V->AsArray();
			if (XY.Num() >= 2) P.Add(FVector2D(XY[0]->AsNumber(), XY[1]->AsNumber()));
		}
		return P;
	}

	/** Bridge deck heights: the pipeline writes [x, y, z] for bridge points. Empty if any point lacks z. */
	TArray<float> ReadDeckZ(const TArray<TSharedPtr<FJsonValue>>& Arr)
	{
		TArray<float> Z;
		for (const TSharedPtr<FJsonValue>& V : Arr)
		{
			const TArray<TSharedPtr<FJsonValue>>& XYZ = V->AsArray();
			if (XYZ.Num() < 3) return TArray<float>();
			Z.Add(static_cast<float>(XYZ[2]->AsNumber()));
		}
		return Z;
	}

	/** Ways for feet and bicycles, which need less room above them. */
	bool IsFootway(const FString& Kind)
	{
		return Kind == TEXT("footway") || Kind == TEXT("cycleway") || Kind == TEXT("path") || Kind == TEXT("pedestrian") || Kind == TEXT("steps");
	}

	int32 RoadGroup(const FString& Kind, const FString& Cls, int32 Surface)
	{
		if (Kind.StartsWith(TEXT("railway"))) return Rail;
		if (Kind.StartsWith(TEXT("waterway"))) return Water;
		switch (static_cast<ESurface>(Surface))
		{
		case ESurface::Cobbles: return Cobbles;
		case ESurface::Gravel: return Gravel;
		case ESurface::Dirt: case ESurface::Mud: return DirtPath;
		case ESurface::Grass: return Grass;
		default: break;
		}
		if (Kind == TEXT("motorway") || Kind == TEXT("major")) return MajorRoad;
		if (Kind == TEXT("cycleway")) return CycleLane;
		if (Kind == TEXT("footway") || Kind == TEXT("pedestrian") || Kind == TEXT("steps")) return Paving;
		if (Kind == TEXT("path")) return DirtPath;
		if (Kind == TEXT("track")) return Gravel;
		return MinorRoad;
	}

	/**
	 * Three buildings in four have no height in OpenStreetMap, and the pipeline writes 7.5 m for those. This
	 * works out a likely one from the kind of building, its name, its size and how central it is. The few by
	 * name are round figures for well-known places, not surveyed. Block is the same for a whole street, so
	 * the houses of a terrace match.
	 */
	double LikelyHeight(const FString& Style, const FString& Type, const FString& Name, double M2, const FVector2D& At, float R, float Block)
	{
		static const TMap<FString, double> Known = {
			{ TEXT("AO Arena"), 34.0 }, { TEXT("Aviva Studios"), 32.0 }, { TEXT("Opera House"), 20.0 }, { TEXT("Albert Hall"), 21.0 }, { TEXT("Great Northern"), 25.0 },
			{ TEXT("Chill Factor e"), 38.0 }, { TEXT("Manchester Velodrome"), 19.0 }, { TEXT("National Indoor BMX Arena"), 13.0 }, { TEXT("National Squash Centre"), 11.0 },
			{ TEXT("Terminal 1"), 16.0 }, { TEXT("Terminal 2"), 22.0 }, { TEXT("Terminal 3"), 14.0 }, { TEXT("Rylands Mill"), 21.0 }, { TEXT("Pioneer Mills"), 21.0 },
			// These get their real shape on top of a low block.
			{ TEXT("Manchester Central Convention Complex"), 7.5 }, { TEXT("Manchester Piccadilly"), 7.5 }, { TEXT("Bridgewater Hall"), 7.5 } };
		if (!Name.IsEmpty()) if (const double* H = Known.Find(Name)) return *H;
		auto Has = [](const FString& In, std::initializer_list<const TCHAR*> Words) { for (const TCHAR* W : Words) if (In.Contains(W)) return true; return false; };
		const bool bCentre = At.SizeSquared() < FMath::Square(130000.0);
		if (Style == TEXT("house") || Style == TEXT("semi") || Style == TEXT("detached"))
		{
			if (M2 > 0.0 && M2 < 22.0) return 2.7; // an outhouse or garage
			if (Style == TEXT("house") && M2 > 45.0 && Block < 0.07f) return 8.3; // a tall Victorian street
			return 5.3 + 0.6 * (Style == TEXT("detached") ? R : Block);
		}
		if (Has(Type, { TEXT("greenhouse"), TEXT("caravan"), TEXT("cabin"), TEXT("shelter"), TEXT("lych"), TEXT("guardhouse"), TEXT("substation"), TEXT("shaft"), TEXT("outbuilding"), TEXT("ruins") })) return M2 > 1500.0 ? 5.0 : 3.0;
		if (Has(Type, { TEXT("barn"), TEXT("farm_aux"), TEXT("cowshed"), TEXT("stable"), TEXT("hangar") })) return M2 < 60.0 ? 3.4 : M2 < 400.0 ? 4.6 + R : 6.5 + 2.0 * R;
		if (Has(Type, { TEXT("pavilion"), TEXT("kindergarten"), TEXT("bandstand") })) return 4.0 + 0.8 * R;
		if (Type == TEXT("grandstand")) return M2 > 4000.0 ? 24.0 : M2 > 1000.0 ? 11.0 : 6.0;
		if (Type == TEXT("parking") || Has(Name, { TEXT("Multi-Storey"), TEXT("Car Park") })) return M2 > 700.0 ? 12.0 + 3.0 * FMath::FloorToDouble(R * 2.99) : 5.6;
		if (Has(Name, { TEXT("Shopping"), TEXT("Arndale"), TEXT("Arcade"), TEXT("Outlet"), TEXT("Department Store") })) return M2 > 2500.0 ? 13.0 + 4.0 * R : 9.0;
		if (Has(Type, { TEXT("manufacture"), TEXT("depot"), TEXT("prison"), TEXT("transportation") }) || Has(Name, { TEXT("Warehouse"), TEXT("Depot"), TEXT("Distribution"), TEXT("Works"), TEXT("Factory"), TEXT("Manufactur"), TEXT("Industrial"), TEXT("Cargo"), TEXT("Hangar") })) return M2 > 3000.0 ? 11.0 + 3.0 * R : 7.0 + 2.0 * R;
		if (Has(Name, { TEXT("Tesco"), TEXT("Asda"), TEXT("Sainsbury"), TEXT("Morrisons"), TEXT("Aldi"), TEXT("Lidl"), TEXT("B&Q"), TEXT("Costco"), TEXT("Makro"), TEXT("IKEA"), TEXT("Homebase"), TEXT("Wickes"), TEXT("Matalan"), TEXT("Retail Park") })) return M2 > 3000.0 ? 9.0 + 1.5 * R : 6.0;
		if (Has(Type, { TEXT("chapel"), TEXT("mosque"), TEXT("temple"), TEXT("synagogue") }) || Has(Name, { TEXT("Church"), TEXT("Chapel"), TEXT("Mosque"), TEXT("Masjid") })) return M2 > 250.0 ? 10.0 + 2.0 * R : 7.0;
		if (Has(Name, { TEXT("Hotel"), TEXT("Travelodge"), TEXT("Premier Inn"), TEXT("Holiday Inn"), TEXT("Hospital") })) return M2 > 500.0 ? 15.0 + 6.0 * FMath::FloorToDouble(R * 1.99) : 8.5;
		if (Has(Name, { TEXT(" Mill") }) && M2 > 800.0) return 19.0 + 4.0 * R;
		if (Has(Type, { TEXT("cinema"), TEXT("sport"), TEXT("tank"), TEXT("velodrome") }) || Has(Name, { TEXT("Arena"), TEXT("Leisure"), TEXT("Sports"), TEXT("Stadium") })) return M2 > 1000.0 ? 10.0 + 3.0 * R : 6.5;
		if (Has(Type, { TEXT("college"), TEXT("civic"), TEXT("government"), TEXT("public"), TEXT("fire_station"), TEXT("bus_station"), TEXT("school") }) || Has(Name, { TEXT("College"), TEXT("School"), TEXT("Academy"), TEXT("Library") })) return M2 > 1200.0 ? 11.4 : M2 > 200.0 ? 7.8 : 4.2;
		// Nothing but a footprint to go by.
		if (M2 > 0.0 && M2 < 40.0) return 2.7;
		if (bCentre && M2 > 60.0) return 3.6 * (M2 < 250.0 ? 3.0 + FMath::FloorToDouble(R * 1.99) : M2 < 900.0 ? 4.0 + FMath::FloorToDouble(R * 2.99) : 5.0 + FMath::FloorToDouble(R * 2.99));
		if (M2 < 260.0) return 5.3 + 0.6 * Block;
		if (M2 < 900.0) return R < 0.35f ? 4.6 : 7.4 + R;
		if (M2 < 3000.0) return 7.2 + 2.6 * R;
		return 9.5 + 3.5 * R;
	}

	int32 BuildingGroup(const FString& Style, const FString& Material)
	{
		if (Material.Contains(TEXT("brick"))) return Brick;
		if (Material.Contains(TEXT("glass"))) return Glass;
		if (Style == TEXT("office")) return Glass;
		if (Style == TEXT("industrial") || Style == TEXT("garage")) return Industrial;
		if (Style == TEXT("commercial") || Style == TEXT("retail") || Style == TEXT("civic") || Style == TEXT("stadium") || Style == TEXT("generic")) return Stone;
		return Brick; // houses, terraces, semis, mills, churches
	}

	// ------------------------------------------------------------------ street detail
	// Deterministic 0..1 noise from a position, so every machine builds identical props and trees.
	float Hash01(double X, double Y, uint32 Salt = 0)
	{
		uint32 H = HashCombine(GetTypeHash(FMath::FloorToInt32(X)), GetTypeHash(FMath::FloorToInt32(Y)));
		H = HashCombine(H, GetTypeHash(Salt));
		return static_cast<float>(H & 0xFFFFFF) / static_cast<float>(0xFFFFFF);
	}

	// ---------------------------------------------------------------- buildings: colour and roofs
	/** Per-building wall colour (linear RGB) from palettes of real Greater Manchester materials. */
	FLinearColor BuildingColour(int32 Group, const FString& Style, float R)
	{
		struct FPick { float Weight; FLinearColor C; };
		auto Choose = [R](std::initializer_list<FPick> L)
		{
			float Sum = 0.f; for (const FPick& P : L) Sum += P.Weight;
			float X = R * Sum;
			for (const FPick& P : L) { if (X < P.Weight) return P.C; X -= P.Weight; }
			return L.begin()->C;
		};
		if (Group == Glass) return Choose({ { 3, FLinearColor(0.16f, 0.2f, 0.24f) }, { 2, FLinearColor(0.08f, 0.09f, 0.1f) }, { 1, FLinearColor(0.12f, 0.18f, 0.18f) }, { 1, FLinearColor(0.35f, 0.37f, 0.4f) } });
		if (Group == Industrial) return Choose({ { 3, FLinearColor(0.28f, 0.3f, 0.31f) }, { 2, FLinearColor(0.15f, 0.22f, 0.3f) }, { 1, FLinearColor(0.15f, 0.25f, 0.18f) }, { 2, FLinearColor(0.45f, 0.42f, 0.36f) }, { 3, FLinearColor(0.32f, 0.12f, 0.07f) } });
		if (Group == Stone) return Choose({ { 3, FLinearColor(0.55f, 0.45f, 0.32f) }, { 2, FLinearColor(0.7f, 0.68f, 0.62f) }, { 2, FLinearColor(0.45f, 0.45f, 0.45f) }, { 2, FLinearColor(0.45f, 0.17f, 0.1f) }, { 2, FLinearColor(0.36f, 0.13f, 0.08f) } });
		// Brick: Victorian/Edwardian terraces and 1930s semis: mostly red brick, some render and pebble-dash.
		const bool bSuburban = Style == TEXT("semi") || Style == TEXT("detached") || Style == TEXT("bungalow");
		return Choose({ { 5, FLinearColor(0.36f, 0.13f, 0.08f) }, { 3, FLinearColor(0.26f, 0.09f, 0.06f) }, { 2, FLinearColor(0.45f, 0.18f, 0.09f) },
			{ 2, FLinearColor(0.28f, 0.15f, 0.09f) }, { 1, FLinearColor(0.18f, 0.09f, 0.07f) }, { 0.5f, FLinearColor(0.55f, 0.42f, 0.28f) },
			{ bSuburban ? 2.f : 0.6f, FLinearColor(0.75f, 0.73f, 0.68f) }, { bSuburban ? 1.6f : 0.3f, FLinearColor(0.45f, 0.43f, 0.4f) } });
	}

	/** Pads the section's colour array so every vertex added since the last call gets this building's colour. */
	void PaintNewVerts(FSec& S, const FLinearColor& Wall, bool bTileRoof)
	{
		FColor C = Wall.ToFColor(false); // vertex colours reach the shader as linear values
		C.A = bTileRoof ? 0 : 255; // facade shader: A = 255 slate/felt roof, 0 red clay tiles
		while (S.C.Num() < S.V.Num()) S.C.Add(C);
	}

	/**
	 * Gabled or hipped roof over the footprint's minimum-area bounding rectangle, ridge along the long
	 * side (how terrace rows and semis are roofed). Pitch ~35 degrees, capped at 4.5 m, 30 cm eaves.
	 */
	void PitchedRoof(FSec& S, const TArray<FVector2D>& Ring, float EavesZ, bool bHipped)
	{
		// Minimum-area rectangle: try each edge direction.
		double BestArea = TNumericLimits<double>::Max();
		FVector2D U(1, 0), Ctr(0, 0); double HalfA = 0, HalfB = 0;
		for (int32 i = 0; i < Ring.Num(); ++i)
		{
			const FVector2D E = (Ring[(i + 1) % Ring.Num()] - Ring[i]).GetSafeNormal();
			if (E.IsNearlyZero()) continue;
			const FVector2D W(-E.Y, E.X);
			double MinU = 1e18, MaxU = -1e18, MinW = 1e18, MaxW = -1e18;
			for (const FVector2D& P : Ring)
			{
				const double Pu = FVector2D::DotProduct(P, E), Pw = FVector2D::DotProduct(P, W);
				MinU = FMath::Min(MinU, Pu); MaxU = FMath::Max(MaxU, Pu); MinW = FMath::Min(MinW, Pw); MaxW = FMath::Max(MaxW, Pw);
			}
			const double Area = (MaxU - MinU) * (MaxW - MinW);
			if (Area < BestArea)
			{
				BestArea = Area;
				const bool bLongU = (MaxU - MinU) >= (MaxW - MinW);
				const FVector2D Mid = E * ((MinU + MaxU) * 0.5) + W * ((MinW + MaxW) * 0.5);
				Ctr = Mid;
				U = bLongU ? E : W;
				HalfA = (bLongU ? (MaxU - MinU) : (MaxW - MinW)) * 0.5;
				HalfB = (bLongU ? (MaxW - MinW) : (MaxU - MinU)) * 0.5;
			}
		}
		if (HalfB < 150.0) return; // sheds etc.: leave flat
		PadWindows(S, WorldWindows);
		const FVector2D Wd(-U.Y, U.X);
		const double Oh = 30.0;
		const double A = HalfA + Oh, B = HalfB + Oh;
		const float Rise = static_cast<float>(FMath::Min(HalfB * 0.7, 450.0)); // tan(35 deg) ~ 0.7
		auto P3 = [&](double Su, double Sw, float Z) { const FVector2D P = Ctr + U * Su + Wd * Sw; return FVector(P.X, P.Y, Z); };
		const float Ez = EavesZ - 15.f;
		const FVector E1 = P3(-A, -B, Ez), E2 = P3(A, -B, Ez), E3 = P3(A, B, Ez), E4 = P3(-A, B, Ez);
		const double Ridge = bHipped ? FMath::Max(A - B, 0.0) : A;
		const FVector R1 = P3(-Ridge, 0, EavesZ + Rise), R2 = P3(Ridge, 0, EavesZ + Rise);
		const FVector UpS = FVector(-Wd.X, -Wd.Y, 1.f).GetSafeNormal(), UpN = FVector(Wd.X, Wd.Y, 1.f).GetSafeNormal();
		// Two long slopes (both faces, so the eaves read from below too).
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FVector N = Side == 0 ? UpS : UpN;
			const FVector Ea = Side == 0 ? E1 : E4, Eb = Side == 0 ? E2 : E3;
			Tri(S, Ea, Eb, R2, N); Tri(S, Ea, R2, R1, N);
			Tri(S, Ea, R2, Eb, -N); Tri(S, Ea, R1, R2, -N);
		}
		if (bHipped)
		{
			const FVector Nw = FVector(-U.X, -U.Y, 1.f).GetSafeNormal(), Ne = FVector(U.X, U.Y, 1.f).GetSafeNormal();
			Tri(S, E1, E4, R1, Nw); Tri(S, E2, E3, R2, Ne);
		}
		else
		{
			// Gable walls: brick triangles flush with the walls.
			const FVector G1a = P3(-HalfA, -HalfB, EavesZ), G1b = P3(-HalfA, HalfB, EavesZ), G1t = P3(-HalfA, 0, EavesZ + Rise * (HalfB / B));
			const FVector G2a = P3(HalfA, -HalfB, EavesZ), G2b = P3(HalfA, HalfB, EavesZ), G2t = P3(HalfA, 0, EavesZ + Rise * (HalfB / B));
			Tri(S, G1a, G1b, G1t, FVector(-U, 0.f));
			Tri(S, G2a, G2b, G2t, FVector(U, 0.f));
		}
		PadWindows(S, NoWindow);
	}

	// ---------------------------------------------------------------- landmarks
	// Recognisable models of Manchester's landmarks, built on their real OSM footprints (or, for the two
	// stadiums, on the real pitches measured from the map data). Heights are the real ones where OSM's are wrong.

	void Paint(FSec& S, const FLinearColor& C, uint8 RoofA = 255)
	{
		FColor F = C.ToFColor(false);
		F.A = RoofA; // facade shader roof: 255 slate/lead, 128 copper, 0 red tile
		while (S.C.Num() < S.V.Num()) S.C.Add(F);
	}

	struct FRect { FVector2D C, U; double HA = 0, HB = 0; };
	FRect MinRect(const TArray<FVector2D>& Ring)
	{
		FRect Best; double BestArea = TNumericLimits<double>::Max();
		for (int32 i = 0; i < Ring.Num(); ++i)
		{
			const FVector2D E = (Ring[(i + 1) % Ring.Num()] - Ring[i]).GetSafeNormal();
			if (E.IsNearlyZero()) continue;
			const FVector2D W(-E.Y, E.X);
			double A0 = 1e18, A1 = -1e18, B0 = 1e18, B1 = -1e18;
			for (const FVector2D& P : Ring)
			{
				const double a = FVector2D::DotProduct(P, E), b = FVector2D::DotProduct(P, W);
				A0 = FMath::Min(A0, a); A1 = FMath::Max(A1, a); B0 = FMath::Min(B0, b); B1 = FMath::Max(B1, b);
			}
			const double Area = (A1 - A0) * (B1 - B0);
			if (Area >= BestArea) continue;
			BestArea = Area;
			const bool bLong = (A1 - A0) >= (B1 - B0);
			Best.C = E * ((A0 + A1) * 0.5) + W * ((B0 + B1) * 0.5);
			Best.U = bLong ? E : W;
			Best.HA = (bLong ? A1 - A0 : B1 - B0) * 0.5;
			Best.HB = (bLong ? B1 - B0 : A1 - A0) * 0.5;
		}
		return Best;
	}

	FVector2D RingCentroid(const TArray<FVector2D>& Ring)
	{
		FVector2D S(0, 0);
		for (const FVector2D& P : Ring) S += P;
		return Ring.Num() ? S / Ring.Num() : S;
	}

	TArray<FVector2D> GrowRing(const TArray<FVector2D>& Ring, double D)
	{
		const FVector2D C = RingCentroid(Ring);
		TArray<FVector2D> O;
		for (const FVector2D& P : Ring) O.Add(P + (P - C).GetSafeNormal() * D);
		return O;
	}

	/** Rounded rectangle around C (long axis U), same vertex count for any size so rings can be lofted. */
	TArray<FVector2D> RoundRect(const FVector2D& C, const FVector2D& U, double HA, double HB, double R, int32 Seg = 8)
	{
		const FVector2D W(-U.Y, U.X);
		const double Ax[4] = { HA - R, -(HA - R), -(HA - R), HA - R }, Bx[4] = { HB - R, HB - R, -(HB - R), -(HB - R) };
		TArray<FVector2D> Out;
		for (int32 k = 0; k < 4; ++k)
			for (int32 s = 0; s <= Seg; ++s)
			{
				const double A = (k * 90.0 + 90.0 * s / Seg) * PI / 180.0;
				Out.Add(C + U * (Ax[k] + R * FMath::Cos(A)) + W * (Bx[k] + R * FMath::Sin(A)));
			}
		return Out;
	}

	/** Surface between two rings of equal count; normals lean towards (Inward > 0) or away from the centre, plus UpBias. */
	void Loft(FSec& S, const TArray<FVector2D>& A, float Za, const TArray<FVector2D>& B, float Zb, const FVector2D& Ctr, float Inward, float UpBias, bool bTwoSided = false)
	{
		const int32 N = FMath::Min(A.Num(), B.Num());
		for (int32 i = 0; i < N; ++i)
		{
			const int32 j = (i + 1) % N;
			const FVector2D Mid = (A[i] + A[j] + B[i] + B[j]) * 0.25;
			const FVector2D ToC = (Ctr - Mid).GetSafeNormal() * Inward;
			const FVector Nrm = FVector(ToC.X, ToC.Y, UpBias).GetSafeNormal();
			const FVector Ai(A[i], Za), Aj(A[j], Za), Bi(B[i], Zb), Bj(B[j], Zb);
			Tri(S, Ai, Aj, Bj, Nrm); Tri(S, Ai, Bj, Bi, Nrm);
			if (bTwoSided) { Tri(S, Ai, Aj, Bj, -Nrm); Tri(S, Ai, Bj, Bi, -Nrm); }
		}
	}

	void Pyramid(FSec& S, const FVector& Base, const FVector2D& U, double Half, float Height)
	{
		const FVector2D W(-U.Y, U.X);
		const FVector Top = Base + FVector(0, 0, Height);
		const FVector2D Dirs[4] = { U, W, -U, -W };
		for (int32 k = 0; k < 4; ++k)
		{
			const FVector2D Ax = Dirs[k], Side = Dirs[(k + 1) % 4];
			const FVector P0 = Base + FVector(Ax * Half + Side * Half, 0.f), P1 = Base + FVector(Ax * Half - Side * Half, 0.f);
			Tri(S, P0, P1, Top, FVector(Ax.X, Ax.Y, 0.6f).GetSafeNormal());
		}
	}

	/** Victorian clock tower: shaft, four clock faces (lit at night), corner pinnacles, slate spire. */
	void ClockTower(FSec* Secs, const FVector& Base, const FVector2D& U, double Half, float Shaft, float Spire, const FLinearColor& StoneC)
	{
		using namespace MRMeshKit;
		const FVector2D W(-U.Y, U.X);
		const FQuat Q = FRotationMatrix::MakeFromXY(FVector(U, 0.f), FVector(W, 0.f)).ToQuat();
		Box(Secs[Stone], Base + FVector(0, 0, Shaft * 0.5f), Q, FVector(Half, Half, Shaft * 0.5f));
		Box(Secs[Stone], Base + FVector(0, 0, Shaft + 60.f), Q, FVector(Half + 60.0, Half + 60.0, 60.f)); // cornice
		for (int32 k = 0; k < 4; ++k)
		{
			const FVector2D Ax = k == 0 ? U : k == 1 ? W : k == 2 ? -U : -W;
			Disc(Secs[LampHead], Base + FVector(Ax * (Half + 15.0), Shaft * 0.8f), FVector(Ax, 0.f), 0.f, static_cast<float>(Half * 0.62), 20.f, 32);
			const FVector2D Corner = (Ax + (k % 2 ? U : W)) * Half;
			Tube(Secs[Stone], Base + FVector(Corner, Shaft), Base + FVector(Corner, Shaft + Spire * 0.35f), 60.f, 25.f, 8, true); // pinnacles
		}
		Pyramid(Secs[PropMetal], Base + FVector(0, 0, Shaft + 120.f), U, Half * 0.85, Spire); // lead/slate spire (too steep for the roof shading)
		Paint(Secs[Stone], StoneC, 255);
	}

	struct FStadium { const TCHAR* Name; FVector2D C; float YawDeg; float HA, HB; bool bCity; };
	// Real pitch centres, orientation and size measured from the OSM pitch polygons (Tools: see DEVELOPMENT_STATUS).
	const FStadium Stadiums[] = {
		{ TEXT("Old Trafford"), FVector2D(-308894, 181195), 160.7f, 5275.f, 3392.f, false },
		{ TEXT("Etihad Stadium"), FVector2D(294992, -42466), 79.9f, 5242.f, 3383.f, true },
	};

	bool InStadium(const FVector2D& P)
	{
		for (const FStadium& St : Stadiums)
		{
			const FVector2D U(FMath::Cos(FMath::DegreesToRadians(St.YawDeg)), FMath::Sin(FMath::DegreesToRadians(St.YawDeg))), W(-U.Y, U.X);
			const FVector2D D = P - St.C;
			if (FMath::Abs(FVector2D::DotProduct(D, U)) < St.HA + 5600.f && FMath::Abs(FVector2D::DotProduct(D, W)) < St.HB + 5600.f) return true;
		}
		return false;
	}

	void BuildStadium(FSec* Secs, const FMRTerrain* T, const FStadium& St)
	{
		using namespace MRMeshKit;
		const FVector2D U(FMath::Cos(FMath::DegreesToRadians(St.YawDeg)), FMath::Sin(FMath::DegreesToRadians(St.YawDeg))), W(-U.Y, U.X);
		const FVector2D C = St.C;
		const float G = GroundAt(T, C.X, C.Y);
		const int32 SeatG = St.bCity ? PropBlue : PropRed;
		const TArray<FVector2D> Inner = RoundRect(C, U, St.HA + 600, St.HB + 600, 900);
		const TArray<FVector2D> Mid = RoundRect(C, U, St.HA + 2900, St.HB + 2900, 2700);
		const TArray<FVector2D> Outer = RoundRect(C, U, St.HA + 4900, St.HB + 4900, 4500);
		const TArray<FVector2D> RoofIn = RoundRect(C, U, St.HA + 1800, St.HB + 1800, 1700);
		Loft(Secs[SeatG], Inner, G + 100.f, Mid, G + 1400.f, C, 1.f, 1.2f);                 // lower tier
		Loft(Secs[PropMetal], Mid, G + 1400.f, Mid, G + 1750.f, C, 1.f, 0.f);                // tier front / executive boxes
		Loft(Secs[SeatG], Mid, G + 1750.f, Outer, G + 4300.f, C, 1.f, 1.2f);                 // upper tier
		Loft(Secs[PropMetal], Outer, G - 150.f, Outer, G + 4700.f, C, -1.f, 0.f);            // outer cladding
		Loft(Secs[PropWhite], Outer, G + 5000.f, RoofIn, G + 4600.f, C, 0.f, 1.f, true);     // cantilever roof
		Loft(Secs[PropMetal], Outer, G + 4300.f, Outer, G + 5000.f, C, 1.f, 0.f);            // roof fascia
		for (int32 i = 0; i < Outer.Num(); i += 2)                                           // roof trusses
			Tube(Secs[PropWhite], FVector(Outer[i], G + 5700.f), FVector(RoofIn[i], G + 4700.f), 45.f, 30.f, 6, false);
		// Pitch: mown stripes, touchlines, halfway line, centre circle, penalty boxes.
		const FQuat Q = FRotationMatrix::MakeFromXY(FVector(U, 0.f), FVector(W, 0.f)).ToQuat();
		for (int32 k = 0; k < 14; ++k)
		{
			const double A0 = -St.HA - 300 + (2.0 * St.HA + 600) * k / 14.0, A1 = -St.HA - 300 + (2.0 * St.HA + 600) * (k + 1) / 14.0;
			Box(Secs[k % 2 ? Grass : Woodland], FVector(C + U * ((A0 + A1) * 0.5), G + 18.f), Q, FVector((A1 - A0) * 0.5, St.HB + 300.0, 2.0));
		}
		auto Line = [&](const FVector2D& A, const FVector2D& B) { Bar(Secs[MarkWhite], FVector(A, G + 22.f), FVector(B, G + 22.f), 12.f, 1.f); };
		const FVector2D Ca = C + U * St.HA, Cb = C - U * St.HA;
		Line(Ca + W * St.HB, Cb + W * St.HB); Line(Ca - W * St.HB, Cb - W * St.HB);
		Line(Ca + W * St.HB, Ca - W * St.HB); Line(Cb + W * St.HB, Cb - W * St.HB);
		Line(C + W * St.HB, C - W * St.HB);
		Torus(Secs[MarkWhite], FVector(C, G + 22.f), FVector::UpVector, 915.f, 6.f, 48, 4, 0.2f);
		for (const float Sg : { 1.f, -1.f })
		{
			const FVector2D E = C + U * (Sg * St.HA), In = C + U * (Sg * (St.HA - 1650.f));
			Line(E + W * 2016.f, In + W * 2016.f); Line(E - W * 2016.f, In - W * 2016.f); Line(In + W * 2016.f, In - W * 2016.f);
		}
		if (St.bCity)
		{
			// The Etihad's twelve cable masts around the outside, each guying the roof.
			for (int32 m = 0; m < 12; ++m)
			{
				const int32 i = (m * Outer.Num()) / 12;
				const FVector2D Out2 = (Outer[i] - C).GetSafeNormal();
				const FVector Foot(Outer[i] + Out2 * 1400.f, G - 50.f), Top(Outer[i] + Out2 * 1100.f, G + 7600.f);
				Tube(Secs[PropWhite], Foot, Top, 140.f, 60.f, 10, true);
				for (const int32 d : { -2, 2 })
				{
					const int32 k = (i + d + Outer.Num()) % Outer.Num();
					Tube(Secs[PropWhite], Top, FVector(Outer[k], G + 5000.f), 9.f, 9.f, 4, false);
				}
				Tube(Secs[PropWhite], Top - FVector(0, 0, 600.f), FVector(RoofIn[i], G + 4650.f), 9.f, 9.f, 4, false);
			}
		}
	}

	/** Named landmark on its real footprint. Returns true when it replaced the plain extrusion. */
	bool BuildNamedLandmark(FSec* Secs, const FMRTerrain* T, const FString& Name, const TArray<FVector2D>& Ring, float GMin)
	{
		using namespace MRMeshKit;
		const FRect R = MinRect(Ring);
		const FVector2D Cn = RingCentroid(Ring);
		auto At = [&](const FVector2D& P, float Up = 0.f) { return FVector(P.X, P.Y, GroundAt(T, P.X, P.Y) + Up); };
		const FLinearColor Sandstone(0.42f, 0.35f, 0.26f), DarkStone(0.27f, 0.21f, 0.16f), RedStone(0.3f, 0.13f, 0.1f), Portland(0.7f, 0.68f, 0.62f);

		if (Name == TEXT("Beetham Tower"))
		{
			// 169 m; the upper floors cantilever 4 m out from the 23rd floor; glass blade on the roof.
			Extrude(Secs[Glass], Ring, GMin - 100.f, GMin + 7500.f);
			Extrude(Secs[Glass], GrowRing(Ring, 250.0), GMin + 7500.f, GMin + 15700.f);
			Bar(Secs[Glass], FVector(R.C - R.U * (R.HA * 0.95), GMin + 16300.f), FVector(R.C + R.U * (R.HA * 0.95), GMin + 16300.f), 90.f, 1300.f);
			Paint(Secs[Glass], FLinearColor(0.11f, 0.14f, 0.19f));
			return true;
		}
		if (Name == TEXT("Co-operative Insurance Tower"))
		{
			Extrude(Secs[Glass], Ring, GMin - 100.f, GMin + 10100.f); // 25 storeys, photovoltaic cladding
			Paint(Secs[Glass], FLinearColor(0.06f, 0.07f, 0.09f));
			return true;
		}
		if (Name == TEXT("CIS Tower"))
		{
			Extrude(Secs[Stone], Ring, GMin - 100.f, GMin + 11800.f); // the concrete service tower, 118 m
			Paint(Secs[Stone], FLinearColor(0.4f, 0.4f, 0.4f));
			return true;
		}
		if (Name == TEXT("Manchester Central Library"))
		{
			// Rotunda with an upper colonnade, entablature and shallow lead dome.
			const float G = GroundAt(T, Cn.X, Cn.Y);
			const float Rad = static_cast<float>((R.HA + R.HB) * 0.5 * 0.93);
			Tube(Secs[Stone], FVector(Cn, G - 100.f), FVector(Cn, G + 1400.f), Rad, Rad, 64, false);
			Tube(Secs[Stone], FVector(Cn, G + 1400.f), FVector(Cn, G + 2450.f), Rad - 300.f, Rad - 300.f, 64, false);
			Disc(Secs[Stone], FVector(Cn, G + 2500.f), FVector::UpVector, 0.f, Rad, 120.f, 64);
			Ellipsoid(Secs[Stone], FVector(Cn, G + 2560.f), FVector(Rad - 450.f, Rad - 450.f, 950.f), FQuat::Identity, 40, 14);
			Tube(Secs[Stone], FVector(Cn, G + 3400.f), FVector(Cn, G + 3900.f), 320.f, 320.f, 16, true);
			Paint(Secs[Stone], Portland);
			for (int32 k = 0; k < 44; ++k)
			{
				const double A = 2.0 * PI * k / 44.0;
				const FVector2D P = Cn + FVector2D(FMath::Cos(A), FMath::Sin(A)) * (Rad - 140.f);
				Tube(Secs[PropWhite], FVector(P, G + 1400.f), FVector(P, G + 2440.f), 48.f, 42.f, 10, false);
			}
			return true;
		}
		if (Name.Contains(TEXT("Town Hall")))
		{
			const bool bManchester = Name == TEXT("Manchester Town Hall");
			const float H = bManchester ? 3000.f : 1900.f;
			Extrude(Secs[Stone], Ring, GMin - 100.f, GMin + H);
			Paint(Secs[Stone], bManchester ? Sandstone : FLinearColor(0.45f, 0.4f, 0.32f));
			FVector2D TowerAt = Cn;
			if (bManchester)
			{
				// The 85 m clock tower stands on the Albert Square front: the footprint point nearest the square.
				double X = 0, Y = 0;
				MRGeo::LocalToUnreal(MRGeo::ToLocal(MRGeo::FLatLon{ 53.47975, -2.24525 }), X, Y);
				const FVector2D Square(X, Y);
				double Best = 1e18;
				for (const FVector2D& P : Ring) { const double D = FVector2D::DistSquared(P, Square); if (D < Best) { Best = D; TowerAt = P; } }
				TowerAt += (Cn - TowerAt).GetSafeNormal() * 900.0;
			}
			ClockTower(Secs, At(TowerAt), R.U, bManchester ? 650.0 : 500.0, bManchester ? 6800.f : 4300.f, bManchester ? 1800.f : 1100.f, bManchester ? Sandstone : FLinearColor(0.45f, 0.4f, 0.32f));
			return true;
		}
		if (Name == TEXT("Manchester Cathedral"))
		{
			Extrude(Secs[Stone], Ring, GMin - 100.f, GMin + 1800.f);
			PitchedRoof(Secs[Stone], Ring, GMin + 1800.f, false);
			// West tower (39 m) with battlements, at the west end of the footprint.
			FVector2D West = Ring[0];
			for (const FVector2D& P : Ring) if (P.X < West.X) West = P;
			West += (Cn - West).GetSafeNormal() * 500.0;
			const FQuat Q = FRotationMatrix::MakeFromX(FVector(R.U, 0.f)).ToQuat();
			const FVector B = At(West);
			Box(Secs[Stone], B + FVector(0, 0, 1950.f), Q, FVector(450.f, 450.f, 1950.f));
			for (int32 k = -2; k <= 2; ++k)
				for (const float Sg : { -1.f, 1.f })
				{
					Box(Secs[Stone], B + Q.RotateVector(FVector(k * 180.f, Sg * 450.f, 3960.f)), Q, FVector(55.f, 30.f, 70.f));
					Box(Secs[Stone], B + Q.RotateVector(FVector(Sg * 450.f, k * 180.f, 3960.f)), Q, FVector(30.f, 55.f, 70.f));
				}
			Paint(Secs[Stone], DarkStone);
			return true;
		}
		if (Name == TEXT("John Rylands Library"))
		{
			Extrude(Secs[Stone], Ring, GMin - 100.f, GMin + 2400.f);
			PitchedRoof(Secs[Stone], Ring, GMin + 2400.f, false);
			const FVector2D W(-R.U.Y, R.U.X);
			for (const FVector2D& Sg : { FVector2D(1, 1), FVector2D(1, -1), FVector2D(-1, 1), FVector2D(-1, -1) })
			{
				const FVector2D P = R.C + R.U * (Sg.X * (R.HA - 150.0)) + W * (Sg.Y * (R.HB - 150.0));
				Tube(Secs[Stone], At(P, -100.f), At(P, 2900.f), 230.f, 230.f, 12, false);
				Pyramid(Secs[PropMetal], At(P, 2900.f), R.U, 240.0, 700.f);
			}
			Paint(Secs[Stone], RedStone);
			return true;
		}
		if (Name == TEXT("The Lowry"))
		{
			Extrude(Secs[Glass], Ring, GMin - 100.f, GMin + 1800.f);
			Tube(Secs[Glass], At(Cn + R.U * (R.HA * 0.4), -100.f), At(Cn + R.U * (R.HA * 0.4), 4000.f), 650.f, 650.f, 24, true); // steel-clad tower
			Paint(Secs[Glass], FLinearColor(0.5f, 0.52f, 0.56f));
			return true;
		}
		if (Name == TEXT("Imperial War Museum North"))
		{
			Extrude(Secs[Industrial], Ring, GMin - 100.f, GMin + 2000.f);
			const FVector2D P = Cn + R.U * (R.HA * 0.55);
			Box(Secs[Industrial], At(P, 2700.f), FQuat(FVector(R.U, 0.f), FMath::DegreesToRadians(6.f)) * FRotationMatrix::MakeFromX(FVector(R.U, 0.f)).ToQuat(), FVector(450.f, 1100.f, 2800.f)); // the Air Shard
			Paint(Secs[Industrial], FLinearColor(0.58f, 0.6f, 0.63f));
			return true;
		}
		if (Name == TEXT("The Trafford Centre"))
		{
			Extrude(Secs[Stone], Ring, GMin - 100.f, GMin + 1500.f);
			Paint(Secs[Stone], FLinearColor(0.72f, 0.64f, 0.5f), 255); // cream stone, grey flat roofs
			Ellipsoid(Secs[Stone], At(R.C, 1500.f), FVector(2600.f, 2600.f, 1900.f), FQuat::Identity, 36, 12);
			const FVector2D W(-R.U.Y, R.U.X);
			for (const FVector2D& Sg : { FVector2D(0.55, 0), FVector2D(-0.55, 0), FVector2D(0.25, 0.5), FVector2D(-0.25, -0.5) })
				Ellipsoid(Secs[Stone], At(R.C + R.U * (Sg.X * R.HA) + W * (Sg.Y * R.HB), 1500.f), FVector(1000.f, 1000.f, 800.f), FQuat::Identity, 20, 8);
			Paint(Secs[Stone], FLinearColor(0.72f, 0.64f, 0.5f), 128); // cream stone, verdigris domes
			return true;
		}
		return false;
	}

	struct FRoadSeg { FVector2D A, B; float HalfW; float Z; float Z1 = 0.f; }; // Z1: height at B, for ways that carry their own

	bool NearestRoad(const TArray<FRoadSeg>& Segs, const FVector2D& P, double MaxDist, FVector2D& OutDir, FVector2D& OutClosest, const FRoadSeg*& OutSeg)
	{
		double Best = MaxDist;
		OutSeg = nullptr;
		for (const FRoadSeg& S : Segs)
		{
			const FVector2D C = FMath::ClosestPointOnSegment2D(P, S.A, S.B);
			const double D = FVector2D::Distance(P, C);
			if (D < Best) { Best = D; OutClosest = C; OutDir = (S.B - S.A).GetSafeNormal(); OutSeg = &S; }
		}
		return OutSeg != nullptr;
	}

	/** Polyline offset sideways by D cm (+ = right in east/south coordinates). */
	TArray<FVector2D> OffsetLine(const TArray<FVector2D>& P, double D)
	{
		TArray<FVector2D> O;
		O.Reserve(P.Num());
		for (int32 i = 0; i < P.Num(); ++i)
		{
			const FVector2D Tg = (P[FMath::Min(i + 1, P.Num() - 1)] - P[FMath::Max(i - 1, 0)]).GetSafeNormal();
			O.Add(P[i] + FVector2D(-Tg.Y, Tg.X) * D);
		}
		return O;
	}

	/** Splits a polyline into dashes (Mark cm long, Gap cm apart); keeps bridge deck heights. */
	void Dashes(const TArray<FVector2D>& P, const TArray<float>& Deck, double Mark, double Gap,
		TFunctionRef<void(const TArray<FVector2D>&, const TArray<float>&)> Emit)
	{
		if (P.Num() < 2) return;
		const bool bDeck = Deck.Num() == P.Num();
		TArray<double> Cum;
		Cum.Add(0.0);
		for (int32 i = 1; i < P.Num(); ++i) Cum.Add(Cum.Last() + FVector2D::Distance(P[i - 1], P[i]));
		auto At = [&](double S, FVector2D& OutP, float& OutZ)
		{
			int32 i = 0;
			while (i + 2 < P.Num() && Cum[i + 1] < S) ++i;
			const double Seg = FMath::Max(Cum[i + 1] - Cum[i], 1e-3);
			const double A = FMath::Clamp((S - Cum[i]) / Seg, 0.0, 1.0);
			OutP = FMath::Lerp(P[i], P[i + 1], A);
			OutZ = bDeck ? FMath::Lerp(Deck[i], Deck[i + 1], static_cast<float>(A)) : 0.f;
		};
		for (double S0 = Gap * 0.5; S0 < Cum.Last(); S0 += Mark + Gap)
		{
			const double S1 = FMath::Min(S0 + Mark, Cum.Last());
			TArray<FVector2D> Sub; TArray<float> SubZ;
			FVector2D Q; float Z;
			At(S0, Q, Z); Sub.Add(Q); SubZ.Add(Z);
			for (int32 i = 1; i + 1 < P.Num(); ++i) if (Cum[i] > S0 && Cum[i] < S1) { Sub.Add(P[i]); SubZ.Add(bDeck ? Deck[i] : 0.f); }
			At(S1, Q, Z); Sub.Add(Q); SubZ.Add(Z);
			Emit(Sub, bDeck ? SubZ : TArray<float>());
		}
	}

	FVector At3(const FMRTerrain* T, const FVector2D& P, float Up = 0.f) { return FVector(P.X, P.Y, GroundAt(T, P.X, P.Y) + Up); }

	/** Carriageway lookup: how far a point is from the nearest road edge (below 0 = on a road). */
	struct FSegGrid
	{
		static constexpr double Bucket = 1600.0, Reach = 400.0;
		TArray<FRoadSeg> Segs;
		TMap<FIntPoint, TArray<int32>> Cells;
		void Add(const FRoadSeg& S)
		{
			const int32 Id = Segs.Add(S);
			const double M = S.HalfW + Reach;
			const int32 X0 = FMath::FloorToInt32((FMath::Min(S.A.X, S.B.X) - M) / Bucket), X1 = FMath::FloorToInt32((FMath::Max(S.A.X, S.B.X) + M) / Bucket);
			const int32 Y0 = FMath::FloorToInt32((FMath::Min(S.A.Y, S.B.Y) - M) / Bucket), Y1 = FMath::FloorToInt32((FMath::Max(S.A.Y, S.B.Y) + M) / Bucket);
			for (int32 Y = Y0; Y <= Y1; ++Y) for (int32 X = X0; X <= X1; ++X) Cells.FindOrAdd(FIntPoint(X, Y)).Add(Id);
		}
		/** Distance from P to the nearest carriageway edge in cm, capped at Reach. */
		double Clearance(const FVector2D& P) const
		{
			double Best = Reach;
			if (const TArray<int32>* L = Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / Bucket), FMath::FloorToInt32(P.Y / Bucket))))
			{
				for (const int32 Id : *L)
				{
					const FRoadSeg& S = Segs[Id];
					Best = FMath::Min(Best, FVector2D::Distance(P, FMath::ClosestPointOnSegment2D(P, S.A, S.B)) - S.HalfW);
				}
			}
			return Best;
		}
		/** Where the way with its middle at Mid is drawn into one of these at nearly the same height, the higher (Sign 1) or lower (-1)
		 *  surface counts. It fades out over 4 m beside the other way, so there is no ledge between them. */
		float Agree(const FVector2D& Mid, float Half, const FVector2D& P, float Z, float Sign, float Early = 0.f, float Own = 0.f, float Limit = 225.f, const FMRTerrain* T = nullptr) const
		{
			float Best = Z;
			const TArray<int32>* L = Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / Bucket), FMath::FloorToInt32(P.Y / Bucket)));
			if (L) for (const int32 Id : *L)
			{
				const FRoadSeg& S = Segs[Id];
				const FVector2D On = FMath::ClosestPointOnSegment2D(P, S.A, S.B);
				// Only a way that runs beside this point, not one that begins further on: that may be this one's own next stretch, uphill.
				const FVector2D Dir = (S.B - S.A).GetSafeNormal();
				const double Along = FVector2D::DotProduct(P - S.A, Dir);
				if (Along < -60.0 || Along > FVector2D::Distance(S.A, S.B) + 60.0) continue;
				float Weight = FMath::Clamp((S.HalfW + 440.f - static_cast<float>(FVector2D::Distance(P, On))) / 400.f, 0.f, 1.f);
				const float Gap = static_cast<float>(FVector2D::Distance(Mid, FMath::ClosestPointOnSegment2D(Mid, S.A, S.B))) - Half - S.HalfW;
				if (Early > 0.f && S.HalfW > 300.f) Weight *= FMath::Clamp(1.f - Gap / Early, 0.f, 1.f); // little by little while they draw together, or the edge would jump up where they touch
				else if (Gap > -10.f) continue;
				if (Weight <= 0.f) continue;
				float Here = FMath::Lerp(S.Z, S.Z1, static_cast<float>(FVector2D::Distance(S.A, On) / FMath::Max(1.0, FVector2D::Distance(S.A, S.B))));
				const float Apart = FMath::Abs(Here - (Early > 0.f ? Own : Z)); // Own: the height in the middle, so that all of it decides alike
				const float Most = Early > 0.f ? Limit : 260.f; // a motorway may pass under a low bridge
				if (T) // its surface here, not its middle: one that lies on a hillside leans with it
				{
					const FVector2D Side = P - On, Rim = On + Side * FMath::Min(1.0, S.HalfW / FMath::Max(1.0, Side.Size()));
					Here = MRDeckSurface(Here, GroundAt(T, On.X, On.Y), GroundAt(T, Rim.X, Rim.Y));
				}
				if ((Here - Z) * Sign <= 0.f || Apart > Most) continue;
				const float To = FMath::Lerp(Z, Here, Weight * FMath::Min(1.f, (Most - Apart) / (Early > 0.f ? 60.f : 80.f))); // too far apart to be one road: let go little by little, not at a ledge
				if ((To - Best) * Sign > 0.f) Best = To;
			}
			return Best;
		}
		/** Whether a street of these passes under P with room to spare. */
		bool RunsUnder(const FVector& P, double Room) const
		{
			if (const TArray<int32>* L = Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / Bucket), FMath::FloorToInt32(P.Y / Bucket))))
				for (const int32 Id : *L)
				{
					const FRoadSeg& S = Segs[Id];
					const FVector2D On = FMath::ClosestPointOnSegment2D(FVector2D(P), S.A, S.B);
					if (S.HalfW < 200.f || FVector2D::Distance(FVector2D(P), On) >= S.HalfW + Room) continue;
					if (P.Z - FMath::Lerp(S.Z, S.Z1, static_cast<float>(FVector2D::Distance(S.A, On) / FMath::Max(1.0, FVector2D::Distance(S.A, S.B)))) > 280.0) return true;
				}
			return false;
		}
		/** The lowest of these ways within Room of P, or a very large number. */
		float Lowest(const FVector2D& P, double Room) const
		{
			float Z = 1e9f;
			if (const TArray<int32>* L = Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / Bucket), FMath::FloorToInt32(P.Y / Bucket))))
				for (const int32 Id : *L)
				{
					const FRoadSeg& S = Segs[Id];
					const FVector2D On = FMath::ClosestPointOnSegment2D(P, S.A, S.B);
					if (FVector2D::Distance(P, On) < S.HalfW + Room) Z = FMath::Min(Z, FMath::Lerp(S.Z, S.Z1, static_cast<float>(FVector2D::Distance(S.A, On) / FMath::Max(1.0, FVector2D::Distance(S.A, S.B)))));
				}
			return Z;
		}
		/** Where a road of this width that ends at P, heading Dir, goes on: the straightest of these ways that starts there. Best is how straight, so far. */
		void GoesOn(const FVector2D& P, const FVector2D& Dir, float Half, double& Best, FVector2D& Out) const
		{
			if (const TArray<int32>* L = Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / Bucket), FMath::FloorToInt32(P.Y / Bucket))))
				for (const int32 Id : *L)
				{
					const FRoadSeg& S = Segs[Id];
					const bool bA = FVector2D::DistSquared(S.A, P) < 25.0;
					if (FMath::Abs(S.HalfW - Half) > 30.f || (!bA && FVector2D::DistSquared(S.B, P) >= 25.0)) continue;
					const FVector2D D = ((bA ? S.B : S.A) - P).GetSafeNormal();
					if ((D | Dir) > Best) { Best = D | Dir; Out = D; }
				}
		}
		/** The height at P of the one of these ways that runs along here, heading Dir. */
		bool HeightAlong(const FVector2D& P, const FVector2D& Dir, float& Z) const
		{
			double Best = 30.0;
			if (const TArray<int32>* L = Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / Bucket), FMath::FloorToInt32(P.Y / Bucket))))
				for (const int32 Id : *L)
				{
					const FRoadSeg& S = Segs[Id];
					const FVector2D On = FMath::ClosestPointOnSegment2D(P, S.A, S.B);
					const double D = FVector2D::Distance(P, On);
					if (D >= Best || FMath::Abs((S.B - S.A).GetSafeNormal() | Dir) < 0.97) continue;
					Best = D; Z = FMath::Lerp(S.Z, S.Z1, static_cast<float>(FVector2D::Distance(S.A, On) / FMath::Max(1.0, FVector2D::Distance(S.A, S.B))));
				}
			return Best < 30.0;
		}
		/** Whether one of these ways runs along the line A-B itself. */
		bool Has(const FVector2D& A, const FVector2D& B) const
		{
			const FVector2D Dir = (B - A).GetSafeNormal();
			for (const double F : { 0.5, 0.2, 0.8 }) // a slip road may touch another one in one of them
			{
				const FVector2D P = FMath::Lerp(A, B, F);
				bool bOn = false;
				if (const TArray<int32>* L = Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / Bucket), FMath::FloorToInt32(P.Y / Bucket))))
					for (const int32 Id : *L)
					{
						const FRoadSeg& S = Segs[Id];
						bOn |= FVector2D::Distance(P, FMath::ClosestPointOnSegment2D(P, S.A, S.B)) < 25.0 && FMath::Abs((S.B - S.A).GetSafeNormal() | Dir) > 0.97;
					}
				if (!bOn) return false;
			}
			return true;
		}
		/** Whether P lies on one of these ways, at its height and at least In from its edge. */
		bool Covers(const FVector& P, double In, double Tall = 150.0, double Past = 1.0) const
		{
			if (const TArray<int32>* L = Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / Bucket), FMath::FloorToInt32(P.Y / Bucket))))
				for (const int32 Id : *L)
				{
					const FRoadSeg& S = Segs[Id];
					const FVector2D On = FMath::ClosestPointOnSegment2D(FVector2D(P), S.A, S.B), Off = FVector2D(P) - On;
					if (Off.Size() >= S.HalfW - In || FMath::Abs(Off | (S.B - S.A).GetSafeNormal()) > Past) continue; // Past: the outer side of a bend belongs to neither of its pieces
					if (FMath::Abs(FMath::Lerp(S.Z, S.Z1, static_cast<float>(FVector2D::Distance(S.A, On) / FMath::Max(1.0, FVector2D::Distance(S.A, S.B)))) - P.Z) < Tall) return true;
				}
			return false;
		}
		/** Whether P lies on one of these ways on the ground, at least In from its edge and no more than Tall above its middle. */
		bool CoversLow(const FVector& P, double In, double Tall, const FMRTerrain* T) const
		{
			if (const TArray<int32>* L = Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / Bucket), FMath::FloorToInt32(P.Y / Bucket))))
				for (const int32 Id : *L)
				{
					const FRoadSeg& S = Segs[Id];
					const FVector2D On = FMath::ClosestPointOnSegment2D(FVector2D(P), S.A, S.B);
					if (FVector2D::Distance(FVector2D(P), On) < S.HalfW - In && P.Z - FMath::Max(GroundAt(T, On.X, On.Y), GroundAt(T, P.X, P.Y)) < Tall) return true;
				}
			return false;
		}
		/** The lowest of these ways that passes over P with room to be under it. */
		bool Over(const FVector& P, float& Z) const
		{
			bool bFound = false;
			if (const TArray<int32>* L = Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / Bucket), FMath::FloorToInt32(P.Y / Bucket))))
				for (const int32 Id : *L)
				{
					const FRoadSeg& S = Segs[Id];
					const FVector2D On = FMath::ClosestPointOnSegment2D(FVector2D(P), S.A, S.B), Off = FVector2D(P) - On;
					if (Off.Size() >= S.HalfW || FMath::Abs(Off | (S.B - S.A).GetSafeNormal()) > 1.0) continue;
					const float Here = FMath::Lerp(S.Z, S.Z1, static_cast<float>(FVector2D::Distance(S.A, On) / FMath::Max(1.0, FVector2D::Distance(S.A, S.B))));
					if (Here > P.Z + 150.0 && (!bFound || Here < Z)) { Z = Here; bFound = true; }
				}
			return bFound;
		}
		/** For ways with heights of their own: the height, nearest to P's, of one that covers P. */
		bool HeightNear(const FVector& P, float& Z) const
		{
			bool bFound = false;
			if (const TArray<int32>* L = Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / Bucket), FMath::FloorToInt32(P.Y / Bucket))))
				for (const int32 Id : *L)
				{
					const FRoadSeg& S = Segs[Id];
					const FVector2D On = FMath::ClosestPointOnSegment2D(FVector2D(P), S.A, S.B), Off = FVector2D(P) - On;
					if (Off.SizeSquared() >= FMath::Square(S.HalfW) || FMath::Abs(Off | (S.B - S.A).GetSafeNormal()) > 100.0) continue; // not past its end
					const float Here = FMath::Lerp(S.Z, S.Z1, static_cast<float>(FVector2D::Distance(S.A, On) / FMath::Max(1.0, FVector2D::Distance(S.A, S.B))));
					if (!bFound || FMath::Abs(Here - P.Z) < FMath::Abs(Z - P.Z)) { Z = Here; bFound = true; }
				}
			return bFound;
		}
	};

	/** A box fixed to a wall: front, top and sides only. Out is the wall's outward direction. A third fewer vertices than a full box. */
	void WallBox(FSec& S, const FVector& C, const FQuat& Q, const FVector& H, const FVector& Out)
	{
		// Outlines run either way round, so the local Y axis may point into the wall.
		const FVector X = Q.GetAxisX() * H.X, Y = Q.GetAxisY() * ((Q.GetAxisY() | Out) < 0.0 ? -H.Y : H.Y), Z = Q.GetAxisZ() * H.Z;
		auto Face = [&](const FVector& N, const FVector& U, const FVector& V)
		{
			const FVector A = C + N - U - V, B = C + N + U - V, D = C + N - U + V;
			const bool bSwap = (FVector::DotProduct(FVector::CrossProduct(B - D, A - D), N) < 0.f) != GFlipWinding;
			const int32 I = S.V.Num();
			S.V.Append({ A, B, C + N + U + V, D });
			const FVector Dir = N.GetSafeNormal();
			S.N.Append({ Dir, Dir, Dir, Dir });
			if (bSwap) S.T.Append({ I, I + 3, I + 1, I + 1, I + 3, I + 2 }); else S.T.Append({ I, I + 1, I + 3, I + 1, I + 2, I + 3 });
		};
		Face(Y, X, Z); Face(Z, X, Y); Face(X, Y, Z); Face(-X, Y, Z);
	}

	/** What a building looks like at street level. Chosen from its OSM style, size and district. */
	enum class EFront : uint8 { None, Terrace, Semi, Shop, Mill, Tower, Civic, Flats };

	/**
	 * Street-level kit on the walls that face a road: doors, bays, garden walls, bins and chimneys on
	 * houses, shopfronts, warehouse loading bays, tower canopies and civic cornices. Everything is
	 * invented from the footprint and its position, never surveyed. Returns the boxes used.
	 */
	int32 StreetFront(FSec* Secs, const FMRTerrain* T, const TArray<FVector2D>& Ring, EFront Kind, float Top, const FSegGrid& Roads, int32 Budget, float Rich, double Base, double Storey)
	{
		struct FFace { FVector2D A, U, Out; double Len, Set; };
		TArray<FFace> Faces, Plaza;
		const bool bCCW = SignedArea(Ring) > 0.0;
		for (int32 i = 0; i < Ring.Num(); ++i)
		{
			const FVector2D A = Ring[i], B = Ring[(i + 1) % Ring.Num()], U = (B - A).GetSafeNormal();
			const double Len = FVector2D::Distance(A, B);
			if (Len < 330.0) continue;
			const FVector2D Out = bCCW ? FVector2D(U.Y, -U.X) : FVector2D(-U.Y, U.X), Mid = (A + B) * 0.5;
			// Walk out from the wall until a carriageway edge is reached.
			double Set = -1.0;
			for (double D = 0.0; D <= 1200.0; D += 60.0)
				if (Roads.Clearance(Mid + Out * D) <= 40.0) { Set = D; break; }
			if (Set > 60.0) Faces.Add({ A, U, Out, Len, Set });
			else if (Kind == EFront::Tower && Set < 0.0 && Len >= 1000.0) Plaza.Add({ A, U, Out, Len, 1200.0 });
		}
		// Office towers often stand in a paved square with no road at all: use their two longest walls.
		if (Faces.IsEmpty() && Plaza.Num())
		{
			Plaza.Sort([](const FFace& X, const FFace& Y) { return X.Len > Y.Len; });
			Plaza.SetNum(FMath::Min(Plaza.Num(), 2));
			Faces = Plaza;
		}
		if (Faces.IsEmpty()) return 0;
		Faces.Sort([](const FFace& X, const FFace& Y) { return X.Set - X.Len * 0.1 < Y.Set - Y.Len * 0.1; });
		int32 Used = 0;
		auto Put = [&](int32 G, const FFace& F, double Along, double Off, double Z, double HalfU, double HalfOut, double HalfZ, double Tilt = 0.0)
		{
			const FVector2D P = F.A + F.U * Along + F.Out * Off;
			// The road was measured from the middle of the wall. It may run at an angle, or another one may pass the corner.
			if (Off > HalfOut + 20.0) for (const double E : { -1.0, -0.5, 0.0, 0.5, 1.0 }) if (Roads.Clearance(P + F.U * (HalfU * E)) < HalfOut + 30.0) return;
			const FQuat Q = FRotationMatrix::MakeFromXZ(FVector(F.U, 0), FVector::UpVector).ToQuat() * FQuat(FVector::ForwardVector, bCCW ? -Tilt : Tilt);
			// Anything standing clear of the wall can be seen from behind or below.
			if (Off <= HalfOut + 20.0 && Tilt == 0.0) WallBox(Secs[G], FVector(P.X, P.Y, Z), Q, FVector(HalfU, HalfOut, HalfZ), FVector(F.Out, 0));
			else MRMeshKit::Box(Secs[G], FVector(P.X, P.Y, Z), Q, FVector(HalfU, HalfOut, HalfZ));
			++Used;
		};
		auto Ground = [&](const FFace& F, double Along, double Off) { const FVector2D P = F.A + F.U * Along + F.Out * Off; return double(GroundAt(T, P.X, P.Y)); };
#if WITH_EDITOR
		// -MRLogKits prints a camera position facing each rarer feature, for checking by eye.
		auto Report = [&](const TCHAR* What, const FFace& F, double Along, double Up)
		{
			static const bool bLog = FParse::Param(FCommandLine::Get(), TEXT("MRLogKits"));
			if (!bLog || F.Set < 700.0) return;
			const FVector2D P = F.A + F.U * Along + F.Out * 1100.0;
			UE_LOG(LogTemp, Display, TEXT("Kit %s: -ViewCam=%.6f,%.6f,%.1f,%.0f,8"), What, 53.47936 - P.Y / 11125000.0, -2.24484 + P.X / 6625000.0,
				Up, FMath::RadiansToDegrees(FMath::Atan2(-F.Out.Y, -F.Out.X)) + 90.0); // compass bearing
		};
#else
		auto Report = [](const TCHAR*, const FFace&, double, double) {};
#endif
		// The bare wall between two rows of windows, at or above Z (see FWindows).
		auto Band = [Base, Storey](double Z) { return Base + (FMath::CeilToDouble((Z - Base) / Storey) + 0.07) * Storey; };
		constexpr int32 Paint[4] = { PropRed, PropBlue, PropWhite, PropMetal };
		const FFace Main = Faces[0];
		for (const FFace& F : Faces)
		{
			if (Used >= Budget) break;
			const bool bMain = FVector2D::DotProduct(F.Out, Main.Out) > 0.95 && F.Set < Main.Set + 250.0;
			const bool bHouse = Kind == EFront::Terrace || Kind == EFront::Semi;
			if (bHouse && !bMain) continue; // houses have one front
			const double Unit = Kind == EFront::Terrace ? 500.0 : Kind == EFront::Semi ? 680.0 : Kind == EFront::Shop ? 620.0 : F.Len;
			const int32 N = FMath::Max(1, FMath::RoundToInt32(F.Len / Unit));
			const double W = F.Len / N;
			for (int32 k = 0; k < N && Used < Budget; ++k)
			{
				const double C = (k + 0.5) * W, Z = Ground(F, C, 20.0);
				const FVector2D Seed = F.A + F.U * C;
				const float R1 = Hash01(Seed.X, Seed.Y, 41), R2 = Hash01(Seed.X, Seed.Y, 42), R3 = Hash01(Seed.X, Seed.Y, 43);
				if (Top - Z < 230.0) continue;
				const bool bPlain = Rich < 1.f;
				if (bHouse)
				{
					const double Hand = Kind == EFront::Terrace ? 1.0 : (k % 2 ? 1.0 : -1.0); // semis mirror each other
					const double Door = C + Hand * W * 0.27, Bay = C - Hand * W * 0.17;
					Put(Paint[int32(R1 * 3.99f)], F, Door, 3.0, Z + 112.0, 43.0, 5.0, 100.0);
					if (!bPlain) Put(PropConcrete, F, Door, 18.0, Z + 5.0, 55.0, 20.0, 9.0);
					if (Hash01(Seed.X, Seed.Y, 46) > Rich) continue; // just a door on some houses of a dense estate
					// Space for a yard: 2 m of pavement plus at least 1.2 m.
					const double Yard = F.Set - 215.0;
					if (Yard > 130.0 && (Kind == EFront::Semi || R2 < 0.6f))
					{
						const double Deep = FMath::Min(38.0, Yard * 0.25);
						Put(PropBrick, F, Bay, Deep, Z + 40.0, 105.0, Deep, 52.0);
						Put(PropMetal, F, Bay, Deep, Z + 160.0, 98.0, Deep - 4.0, 70.0);
						Put(PropWhite, F, Bay, Deep, Z + 238.0, 112.0, Deep + 6.0, 9.0);
						if (!bPlain) for (const double M : { -99.0, -34.0, 34.0, 99.0 }) Put(PropWhite, F, Bay + M, Deep * 2.0 - 4.0, Z + 160.0, 5.0, 5.0, 70.0);
					}
					if (Yard > 130.0)
					{
						const double Off = FMath::Min(Yard, 620.0), Gz = Ground(F, C, Off);
						// Low wall with a gap for the gate opposite the door.
						const double G0 = Door - 55.0, G1 = Door + 55.0, L0 = C - W * 0.5, L1 = C + W * 0.5;
						if (G0 - L0 > 40.0) Put(PropBrick, F, (L0 + G0) * 0.5, Off, Gz + 30.0, (G0 - L0) * 0.5, 11.0, 50.0);
						if (L1 - G1 > 40.0) Put(PropBrick, F, (G1 + L1) * 0.5, Off, Gz + 30.0, (L1 - G1) * 0.5, 11.0, 50.0);
						if (R3 < (bPlain ? 0.25f : 0.55f))
						{
							const double Bz = Ground(F, Door - Hand * 80.0, 60.0);
							Put(PropMetal, F, Door - Hand * 80.0, Yard > 260.0 ? 120.0 : 60.0, Bz + 50.0, 28.0, 34.0, 50.0);
							Put(R1 < 0.5f ? PropBlue : PropMetal, F, Door - Hand * 80.0, Yard > 260.0 ? 120.0 : 60.0, Bz + 104.0, 31.0, 38.0, 4.0);
						}
					}
				}
				else if (Kind == EFront::Shop && (bMain ? Report(TEXT("shop front"), F, F.Len * 0.5, 2.0) : void(), true))
				{
					const double Half = W * 0.5 - 14.0, Head = FMath::Min(Top - Z - 25.0, 335.0);
					if (F.Len < 420.0 || Head < 240.0) break;
					Put(Paint[int32(R3 * 3.99f)], F, C, 4.0, Z + 25.0, Half, 7.0, 30.0);
					Put(PropMetal, F, C, 3.0, Z + (55.0 + Head - 55.0) * 0.5 + 27.0, Half, 5.0, (Head - 110.0) * 0.5);
					Put(Paint[int32(R1 * 3.99f)], F, C, 10.0, Z + Head - 27.0, Half + 8.0, 13.0, 27.0);
					Put(PropWhite, F, C - Half, 6.0, Z + Head * 0.5, 8.0, 9.0, Head * 0.5);
					Put(PropWhite, F, C - W * 0.12, 6.0, Z + Head * 0.5, 3.5, 7.0, Head * 0.5 - 30.0);
					Put(Paint[int32(R2 * 3.99f)], F, C + W * 0.27, 8.0, Z + 112.0, 46.0, 6.0, 104.0);
					Put(LampHead, F, C, 15.0, Z + Head - 57.0, Half - 20.0, 7.0, 2.5); // lights the window after dark
					if (R2 < 0.35f && F.Set > 330.0) Put(Paint[int32(R3 * 2.99f)], F, C, 62.0, Z + Head - 74.0, Half - 10.0, 62.0, 3.0, -0.42);
				}
				else if (Kind == EFront::Mill)
				{
					// A stack of loading doors under a hoist beam, and stone bands at each floor.
					const double High = Top - Z;
					if (High < 700.0 || F.Len < 900.0) break;
					for (double Up = 0.0; Up + 260.0 < High - 90.0 && Up < 2200.0; Up += 380.0) Put(R1 < 0.5f ? PropMetal : PropBlue, F, C, 4.0, Z + Up + 125.0, 85.0, 7.0, 120.0);
					Put(PropMetal, F, C, 75.0, Top - 45.0, 9.0, 80.0, 12.0);
					const bool bEscape = R2 < 0.5f && F.Len > 1300.0 && F.Set > 260.0;
					if (bEscape)
					{
						// Iron fire escape: a landing per storey joined by flights that alternate direction.
						const double X0 = F.Len * 0.22;
						auto At = [&](double Along, double Off, double Up) { const FVector2D P = F.A + F.U * Along + F.Out * Off; return FVector(P.X, P.Y, Z + Up); };
						Report(TEXT("fire escape"), F, X0, 3.0);
						double Low = 300.0;
						for (int32 i = 0; Low + 200.0 < High && i < 6; ++i, Low += Storey)
						{
							Put(PropMetal, F, X0, 58.0, Z + Low, 170.0, 52.0, 4.0);
							MRMeshKit::Tube(Secs[PropMetal], At(X0 - 170.0, 108.0, Low + 100.0), At(X0 + 170.0, 108.0, Low + 100.0), 2.5f, 2.5f, 4, false);
							for (const double Post : { -168.0, 0.0, 168.0 }) MRMeshKit::Tube(Secs[PropMetal], At(X0 + Post, 108.0, Low), At(X0 + Post, 108.0, Low + 100.0), 2.f, 2.f, 4, false);
							const double Dir = i % 2 ? 1.0 : -1.0, Drop = i ? Storey : 240.0;
							for (const double Rail : { 72.0, 104.0 }) MRMeshKit::Tube(Secs[PropMetal], At(X0 + Dir * 140.0, Rail, Low), At(X0 - Dir * 110.0, Rail, Low - Drop), 4.f, 4.f, 4, false);
							Used += 4;
						}
					}
					if (!bMain && !bEscape && F.Len > 700.0 && R3 < 0.45f)
					{
						// Street art: an abstract painted panel of our own on a side wall.
						Report(TEXT("mural"), F, C, 3.0);
						const double Hw = FMath::Min(F.Len * 0.36, 420.0), Hh = FMath::Min(High * 0.32, 300.0), Cz = Z + 60.0 + Hh;
						Put(Paint[int32(R1 * 2.99f)], F, C, 2.0, Cz, Hw, 3.0, Hh);
						for (int32 i = 0; i < 7; ++i)
						{
							const float Ra = Hash01(Seed.X + i * 97, Seed.Y, 51), Rb = Hash01(Seed.X, Seed.Y + i * 97, 52), Rc = Hash01(Seed.X + i * 31, Seed.Y, 53);
							const double Sw = Hw * (0.08 + 0.2 * Ra), Sh = Hh * (0.1 + 0.3 * Rc);
							Put(i % 3 == 0 ? MarkYellow : Paint[int32(Rc * 3.99f)], F, C + (Rb * 2.0 - 1.0) * (Hw - Sw), 5.0 + i * 0.4, Cz + (Ra * 2.0 - 1.0) * (Hh - Sh), Sw, 1.5, Sh);
						}
					}
					Put(PropConcrete, F, C, 6.0, Band(Z + 260.0), F.Len * 0.5, 9.0, 12.0);
					Put(PropConcrete, F, C, 10.0, Top - 8.0, F.Len * 0.5, 16.0, 16.0);
				}
				else if (Kind == EFront::Tower)
				{
					if (F.Len < 1000.0) break;
					if (bMain && F.Set > 420.0)
					{
						Report(TEXT("tower"), F, C, 3.0);
						Put(PropMetal, F, C, 95.0, Z + 372.0, FMath::Min(F.Len * 0.2, 420.0), 100.0, 11.0);
						Put(LampHead, F, C, 95.0, Z + 359.0, FMath::Min(F.Len * 0.17, 360.0), 70.0, 2.0);
					}
					const int32 Fins = FMath::Clamp(int32(F.Len / 420.0), 2, 12);
					for (int32 i = 0; i <= Fins; ++i) Put(PropWhite, F, F.Len * i / Fins, 12.0, (Z + 460.0 + Top) * 0.5, 7.0, 14.0, (Top - Z - 460.0) * 0.5);
				}
				else if (Kind == EFront::Flats)
				{
					// Balconies stacked over the main front.
					if (!bMain || F.Len < 800.0) break;
					const int32 Bays = FMath::Clamp(int32(F.Len / 700.0), 1, bPlain ? 2 : 5);
					const double First = Base + (FMath::CeilToDouble((Z + 200.0 - Base) / Storey) + 0.05) * Storey;
					int32 Floor = 0;
					for (double Bz = First; Bz + 230.0 < Top && Floor < 8; Bz += Storey, ++Floor)
						for (int32 i = 0; i < Bays; ++i)
						{
							const double X = F.Len * (i + 0.5) / Bays;
							Put(PropConcrete, F, X, 62.0, Bz, 150.0, 65.0, 8.0);
							Put(PropGlass, F, X, 124.0, Bz + 58.0, 148.0, 2.5, 48.0);
						}
				}
				else if (Kind == EFront::Civic)
				{
					if (F.Len < 600.0 || Top - Z < 700.0) break;
					Put(PropConcrete, F, C, 14.0, Top - 22.0, F.Len * 0.5 + 14.0, 22.0, 22.0);
					Put(PropConcrete, F, C, 7.0, Band(Z + 260.0), F.Len * 0.5 + 6.0, 11.0, 13.0);
					Put(PropConcrete, F, C, 6.0, Z + 30.0, F.Len * 0.5 + 6.0, 10.0, 45.0);
				}
			}
		}
		// Party-wall chimney stacks along the ridge.
		if ((Kind == EFront::Terrace || Kind == EFront::Semi) && Used < Budget)
		{
			const FRect Foot = MinRect(Ring);
			if (Foot.HB >= 150.0 && Foot.HB < 700.0)
			{
				const FQuat Q = FRotationMatrix::MakeFromX(FVector(Foot.U, 0)).ToQuat();
				const bool bRow = FMath::Abs(FVector2D::DotProduct(Foot.U, Main.U)) > 0.7;
				const int32 N = bRow ? FMath::Max(1, FMath::RoundToInt32(Foot.HA * 2.0 / (Kind == EFront::Terrace ? 1000.0 : 1360.0))) : 1;
				for (int32 i = 0; i < N && Used < Budget; ++i)
				{
					const double S = bRow ? -Foot.HA + (i + 0.5) * Foot.HA * 2.0 / N : Foot.HA * 0.55;
					const FVector2D P = Foot.C + Foot.U * S;
					const double Rz = Top + FMath::Min(Foot.HB * 0.7, 450.0);
					MRMeshKit::Box(Secs[PropBrick], FVector(P.X, P.Y, Rz + 15.0), Q, FVector(32.0, 48.0, 85.0));
					++Used;
					if (Rich < 1.f) continue;
					for (const double Pot : { -22.0, 22.0 })
						MRMeshKit::Box(Secs[PropBrick], FVector(P.X, P.Y, Rz + 118.0) + Q.RotateVector(FVector(0, Pot, 0)), Q, FVector(9.0, 9.0, 20.0));
					Used += 2;
				}
			}
		}
		return Used;
	}
	/**
	 * Raised pavements with kerbs along both sides of a street: a 12 cm kerb face at the road edge, a
	 * kerb stone, 2 m of flags and a short bevel back down to the ground. The kerb drops to road level
	 * wherever another carriageway meets or crosses (junctions, side streets, driveways), so the road
	 * surface always runs through. NoPavement(P) switches pavements off (fields, woods, water).
	 */
	void Kerbs(FSec* Secs, const FMRTerrain* T, const TArray<FVector2D>& InPts, float HalfW, float RoadZ, const FSegGrid& Roads, const FEdges& Road, TFunctionRef<bool(const FVector2D&)> NoPavement)
	{
		constexpr float KerbH = 12.f, KerbW = 14.f, PaveW = 200.f, Bevel = 35.f;
		struct FSample { FVector2D P, N; bool bVertex; float Row; };
		TArray<FSample> S;
		FVector2D PrevDir = FVector2D::ZeroVector;
		for (int32 i = 0; i + 1 < InPts.Num(); ++i)
		{
			const double Len = FVector2D::Distance(InPts[i], InPts[i + 1]);
			const FVector2D Dir = (InPts[i + 1] - InPts[i]).GetSafeNormal();
			if (Dir.IsNearlyZero()) continue;
			const int32 N = FMath::Max(1, FMath::CeilToInt(Len / 100.0));
			for (int32 k = 0; k < N; ++k)
			{
				FVector2D D = Dir;
				if (k == 0 && !PrevDir.IsNearlyZero()) { D = (PrevDir + Dir).GetSafeNormal(); if (D.IsNearlyZero()) D = Dir; }
				S.Add({ FMath::Lerp(InPts[i], InPts[i + 1], static_cast<double>(k) / N), FVector2D(-D.Y, D.X), k == 0, FMath::Lerp(float(Road.First[i]), float(Road.First[i + 1]), float(k) / N) });
			}
			PrevDir = Dir;
		}
		if (S.Num() == 0) return;
		S.Add({ InPts.Last(), FVector2D(-PrevDir.Y, PrevDir.X), true, float(Road.First.Last()) });

		const float Far = HalfW + KerbW + PaveW;
		TArray<float> H, Shift, Near, Back;
		TArray<int32> Keep;
		for (const float Side : { 1.f, -1.f })
		{
			H.SetNumUninitialized(S.Num());
			for (int32 i = 0; i < S.Num(); ++i)
			{
				const FVector2D Q = S[i].P + S[i].N * (Side * Far);
				const double D = Roads.Clearance(Q);
				H[i] = KerbH * static_cast<float>(FMath::Clamp((D - 110.0) / 60.0, 0.0, 1.0));
				if (H[i] > 0.f && NoPavement(Q)) H[i] = 0.f;
			}
			// The surface is flat between its rows and rises over crests: the kerb follows that, not the ground.
			const TArray<FVector>& Rim = Road.Side[Side > 0.f ? 0 : 1];
			Shift.SetNumUninitialized(S.Num()); Near.SetNumUninitialized(S.Num()); Back.SetNumUninitialized(S.Num());
			for (int32 i = 0; i < S.Num(); ++i)
			{
				const int32 Row = FMath::Clamp(FMath::FloorToInt32(S[i].Row), 0, Rim.Num() - 2);
				Near[i] = static_cast<float>(FMath::Lerp(Rim[Row].Z, Rim[Row + 1].Z, double(S[i].Row - Row)));
				const FVector2D E = S[i].P + S[i].N * (Side * HalfW), D = S[i].P + S[i].N * (Side * Far);
				Shift[i] = Near[i] - GroundAt(T, E.X, E.Y) - RoadZ;
				Back[i] = GroundAt(T, D.X, D.Y) + Shift[i];
			}
			auto Bends = [&](int32 From, int32 To) // a straight piece between these would leave the road or the ground
			{
				for (int32 m = From + 1; m < To; ++m)
				{
					const float F = float(m - From) / (To - From);
					if (FMath::Abs(FMath::Lerp(Near[From], Near[To], F) - Near[m]) > 1.5f || FMath::Abs(FMath::Lerp(Back[From], Back[To], F) - Back[m]) > 3.f) return true;
				}
				return false;
			};
			// Keep bends, every change of height, and one sample every 6 m on plain straights.
			Keep.Reset();
			for (int32 i = 0; i < S.Num(); ++i)
			{
				const bool bEdge = i == 0 || i == S.Num() - 1;
				if (bEdge || S[i].bVertex || H[i] != H[i - 1] || H[i] != H[i + 1] || i - Keep.Last() >= 6 || Bends(Keep.Last(), i + 1)) Keep.Add(i);
			}
			auto Pt = [&](int32 i, float Off, float Up) { const FVector2D Q = S[i].P + S[i].N * (Side * Off); return FVector(Q.X, Q.Y, GroundAt(T, Q.X, Q.Y) + Up); };
			auto Quad = [](FSec& Sec, const FVector& A0, const FVector& B0, const FVector& B1, const FVector& A1, const FVector& Nrm) { Tri(Sec, A0, B0, B1, Nrm); Tri(Sec, A0, B1, A1, Nrm); };
			for (int32 k = 0; k + 1 < Keep.Num(); ++k)
			{
				const int32 a = Keep[k], b = Keep[k + 1];
				if (FMath::Max(H[a], H[b]) < 0.5f) continue;
				const float Ra = RoadZ + Shift[a], Rb = RoadZ + Shift[b], Ha = Ra + H[a], Hb = Rb + H[b];
				const FVector A0 = Pt(a, HalfW - 3.f, Ra - 4.f), A1 = Pt(b, HalfW - 3.f, Rb - 4.f);
				const FVector B0 = Pt(a, HalfW - 3.f, Ha), B1 = Pt(b, HalfW - 3.f, Hb);
				const FVector C0 = Pt(a, HalfW + KerbW, Ha), C1 = Pt(b, HalfW + KerbW, Hb);
				const FVector D0 = Pt(a, Far, Ha), D1 = Pt(b, Far, Hb);
				const FVector E0 = Pt(a, Far + Bevel, 1.f), E1 = Pt(b, Far + Bevel, 1.f);
				const FVector Out(S[a].N * Side, 0.f);
				Quad(Secs[Ground], A0, B0, B1, A1, -Out);                              // kerb face, towards the road
				Quad(Secs[Ground], B0, C0, C1, B1, FVector::UpVector);                 // kerb stone
				Quad(Secs[Paving], C0, D0, D1, C1, FVector::UpVector);                 // flags
				Quad(Secs[Paving], D0, E0, E1, D1, (Out * 0.5f + FVector::UpVector).GetSafeNormal()); // back edge down to the ground
			}
		}
	}

	/** UK column lamp: 8 m pole, short arm out over the road, lantern lit at night. */
	FVector StreetLamp(FSec* Secs, const FMRTerrain* T, const FVector2D& P, const FVector2D& ToRoad)
	{
		using namespace MRMeshKit;
		const FVector Base = At3(T, P, -20.f);
		const FVector Top = Base + FVector(0, 0, 800.f);
		Tube(Secs[PropMetal], Base, Top, 10.f, 6.f, 8, true);
		const FVector ArmEnd = Top + FVector(ToRoad.X * 140.f, ToRoad.Y * 140.f, 15.f);
		Tube(Secs[PropMetal], Top - FVector(0, 0, 20.f), ArmEnd, 4.f, 4.f, 6, true);
		const FQuat Q = FRotationMatrix::MakeFromX(FVector(ToRoad, 0.f)).ToQuat();
		Box(Secs[PropMetal], ArmEnd + FVector(0, 0, 4.f), Q, FVector(28.f, 12.f, 6.f));
		Box(Secs[LampHead], ArmEnd - FVector(0, 0, 3.f), Q, FVector(24.f, 10.f, 1.5f));
		return ArmEnd - FVector(0, 0, 12.f); // where the night light goes
	}

	void TrafficSignal(FSec* Secs, const FMRTerrain* T, const FVector2D& P, const FVector2D& ToRoad)
	{
		using namespace MRMeshKit;
		const FVector Base = At3(T, P, -20.f);
		Tube(Secs[PropMetal], Base, Base + FVector(0, 0, 330.f), 6.f, 6.f, 8, true);
		const FQuat Q = FRotationMatrix::MakeFromX(FVector(ToRoad, 0.f)).ToQuat();
		const FVector H = Base + FVector(0, 0, 310.f);
		Box(Secs[PropMetal], H, Q, FVector(12.f, 16.f, 48.f));
		for (int32 k = 0; k < 3; ++k)
			Disc(Secs[LampHead], H + FVector(ToRoad, 0.f) * 12.5f + FVector(0, 0, (k - 1) * 30.f), FVector(ToRoad, 0.f), 0.f, 10.f, 1.f, 12);
	}

	/** Signal post at the stop line facing oncoming traffic. Lenses are dark; UpdateSignals lights them. */
	AMRGeoWorld::FSignalHead SignalPost(FSec* Secs, const FMRTerrain* T, const FVector2D& P, const FMRSignals::FStop& Stop)
	{
		using namespace MRMeshKit;
		const FVector Face(-Stop.Dir, 0.f);
		const FVector Base = At3(T, P, -20.f);
		Tube(Secs[PropMetal], Base, Base + FVector(0, 0, 300.f), 6.f, 6.f, 8, true);
		const FQuat Q = FRotationMatrix::MakeFromX(Face).ToQuat();
		const FVector H = Base + FVector(0, 0, 300.f);
		Box(Secs[PropMetal], H, Q, FVector(12.f, 17.f, 50.f));
		for (int32 k = -1; k <= 1; ++k) // hoods over each lens
			Box(Secs[PropMetal], H + Face * 19.f + FVector(0, 0, k * 30.f + 13.f), Q, FVector(8.f, 11.f, 1.f));
		AMRGeoWorld::FSignalHead Head;
		Head.Lens = H + Face * 13.5f; Head.Facing = Face;
		Head.Junction = Stop.Junction; Head.Phase = Stop.Phase; Head.bTwoPhase = Stop.bTwoPhase;
		return Head;
	}

	/** Flat triangle, point down, facing Face. */
	void SignTriangle(FSec& S, const FVector& C, const FVector& Face, float R)
	{
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Face);
		const FVector A = C - FVector(0, 0, R), B = C + Side * (R * 0.866f) + FVector(0, 0, R * 0.5f), D = C - Side * (R * 0.866f) + FVector(0, 0, R * 0.5f);
		Tri(S, A, B, D, Face);
	}

	/** Post and plate for one sign. Returns the lettering, with Size 0 when the sign has none. */
	AMRGeoWorld::FSignText SignPost(FSec* Secs, const FMRTerrain* T, const FVector2D& P, const FMRSigns::FSign& Sign, const FVector2D& Facing, int32 Letters)
	{
		using namespace MRMeshKit;
		using EKind = FMRSigns::EKind;
		const FVector Face(Facing, 0.f), Base = At3(T, P, -20.f);
		const FQuat Q = FRotationMatrix::MakeFromX(Face).ToQuat();
		AMRGeoWorld::FSignText Text;
		Text.Facing = Face; Text.Name = Sign.Name; Text.Mph = Sign.Mph;
		if (Sign.Kind == EKind::Nameplate)
		{
			const float Half = FMath::Clamp(14.f + Letters * 5.6f, 45.f, 165.f);
			const FVector C = Base + FVector(0, 0, 125.f), Side = FVector::CrossProduct(FVector::UpVector, Face);
			for (const float E : { -0.8f, 0.8f }) Tube(Secs[PropMetal], Base + Side * (Half * E) - Face * 4.f, C + Side * (Half * E) - Face * 4.f, 3.f, 3.f, 6, true);
			Box(Secs[PropMetal], C - Face * 1.f, Q, FVector(1.f, Half + 2.f, 17.f)); // dark border
			Box(Secs[PropWhite], C, Q, FVector(1.f, Half, 15.f));
			Text.P = C + Face * 1.6f; Text.Size = 17.f; Text.MaxWidth = Half * 2.f - 12.f;
			return Text;
		}
		const FVector C = Base + FVector(0, 0, 255.f);
		Tube(Secs[PropMetal], Base, C + FVector(0, 0, 25.f), 3.8f, 3.8f, 8, true);
		const FVector Front = C + Face * 5.f;
		if (Sign.Kind == EKind::GiveWay)
		{
			SignTriangle(Secs[PropMetal], Front, -Face, 46.f);
			SignTriangle(Secs[PropRed], Front + Face * 0.5f, Face, 46.f);
			SignTriangle(Secs[PropWhite], Front + Face * 1.f, Face, 31.f);
			Text.P = Front + Face * 1.6f + FVector(0, 0, 7.f); Text.Size = 9.f; Text.MaxWidth = 34.f;
			return Text;
		}
		Disc(Secs[PropMetal], Front - Face * 1.f, Face, 0.f, 30.f, 1.f, 24);
		Disc(Secs[PropRed], Front, Face, 0.f, 30.f, 1.f, 24);
		if (Sign.Kind == EKind::NoEntry)
		{
			Box(Secs[PropWhite], Front + Face * 0.6f, Q, FVector(0.5f, 21.f, 5.f));
			Text.Size = 0.f;
			return Text;
		}
		Disc(Secs[PropWhite], Front + Face * 0.6f, Face, 0.f, 23.f, 1.f, 24);
		Text.P = Front + Face * 1.7f; Text.Size = 30.f; Text.MaxWidth = 36.f;
		return Text;
	}

	/** Double broken line across the approach and the warning triangle before it. */
	void GiveWayMarking(FSec* Secs, const FMRTerrain* T, const FMRSigns::FSign& Sign, float RoadZ)
	{
		const FVector2D Left(Sign.Dir.Y, -Sign.Dir.X);
		const float From = Sign.bOneWay ? -Sign.HalfW + 20.f : 15.f, To = Sign.HalfW - 20.f;
		for (const float Row : { 0.f, -45.f })
			for (float A = From; A + 30.f <= To; A += 90.f)
				Ribbon(Secs[MarkWhite], { Sign.P + Left * A + Sign.Dir * Row, Sign.P + Left * FMath::Min(A + 60.f, To) + Sign.Dir * Row }, TArray<float>(), 0.2f, RoadZ + 3.f, T);
		const FVector2D C = Sign.P + Left * ((From + To) * 0.5f);
		const FVector2D Tip = C - Sign.Dir * 575.f, L = C - Sign.Dir * 200.f + Left * 62.f, R = C - Sign.Dir * 200.f - Left * 62.f;
		if (To - From > 150.f) Ribbon(Secs[MarkWhite], { Tip, L, R, Tip }, TArray<float>(), 0.15f, RoadZ + 3.f, T);
	}

	/** Yellow box: a border and crossed diagonals over the part two carriageways share. */
	bool BoxJunction(FSec* Secs, const FMRTerrain* T, const FMRSignals::FBox& Box, const TArray<FRoadSeg>& Roads)
	{
		float WideU = 0.f, WideV = 0.f, Z = 0.f;
		for (const FRoadSeg& R : Roads)
		{
			if (FVector2D::Distance(Box.C, FMath::ClosestPointOnSegment2D(Box.C, R.A, R.B)) > 250.0) continue;
			const FVector2D D = (R.B - R.A).GetSafeNormal();
			if (FMath::Abs(D | Box.U) > 0.92) { WideU = FMath::Max(WideU, R.HalfW); Z = FMath::Max(Z, R.Z); }
			else if (FMath::Abs(D | Box.V) > 0.92) { WideV = FMath::Max(WideV, R.HalfW); Z = FMath::Max(Z, R.Z); }
		}
		// The road along U is crossed by the one along V, so V's width sets the length along U.
		const double Skew = FMath::Abs(FVector2D::CrossProduct(Box.U, Box.V));
		const double A = FMath::Min<double>(WideV / Skew - 20.0, Box.ReachU), B = FMath::Min<double>(WideU / Skew - 20.0, Box.ReachV);
		if (A < 250.0 || B < 250.0) return false;
		UE_LOG(LogManchesterRide, Verbose, TEXT("Box painted at %.0f,%.0f (%.0f x %.0f cm)"), Box.C.X, Box.C.Y, A * 2, B * 2);
		auto Paint = [&](double X0, double Y0, double X1, double Y1, float Width)
		{
			Ribbon(Secs[MarkYellow], { Box.C + Box.U * X0 + Box.V * Y0, Box.C + Box.U * X1 + Box.V * Y1 }, TArray<float>(), Width, Z + 3.f, T);
		};
		Paint(-A, -B, A, -B, 0.2f); Paint(A, -B, A, B, 0.2f); Paint(A, B, -A, B, 0.2f); Paint(-A, B, -A, -B, 0.2f);
		constexpr double Gap = 250.0;
		for (double K = -FMath::FloorToDouble((A + B) / Gap) * Gap; K < A + B; K += Gap)
		{
			const double X0 = FMath::Max(-A, K - B), X1 = FMath::Min(A, K + B); // Y = X - K inside the box
			if (X1 - X0 < 40.0) continue;
			Paint(X0, X0 - K, X1, X1 - K, 0.15f);
			Paint(X0, K - X0, X1, K - X1, 0.15f);
		}
		return true;
	}

	/** Signal-controlled crossing: two rows of studs, no zebra stripes or beacons. */
	void CrossingStuds(FSec* Secs, const FMRTerrain* T, const FVector2D& Closest, const FVector2D& Along, float HalfW, float RoadZ)
	{
		const FVector2D Across(-Along.Y, Along.X);
		for (const float Row : { -130.f, 130.f })
			for (float S = -HalfW + 30.f; S <= HalfW - 30.f; S += 55.f)
				Ribbon(Secs[MarkWhite], { Closest + Across * (S - 6.f) + Along * Row, Closest + Across * (S + 6.f) + Along * Row }, TArray<float>(), 0.12f, RoadZ + 3.f, T);
	}

	/** Bus shelter aligned with the kerb: glass back and ends, roof, bench, flag. */
	void BusShelter(FSec* Secs, const FMRTerrain* T, const FVector2D& P, const FVector2D& Along, const FVector2D& ToRoad)
	{
		using namespace MRMeshKit;
		const FVector2D Back = -ToRoad;
		const FVector C = At3(T, P);
		const FVector X(Along, 0.f), Y(Back, 0.f);
		const FQuat Q = FRotationMatrix::MakeFromXY(X, Y).ToQuat();
		for (const float Sx : { -150.f, 150.f })
			for (const float Sy : { -60.f, 60.f })
				Tube(Secs[PropMetal], C + X * Sx + Y * Sy - FVector(0, 0, 20.f), C + X * Sx + Y * Sy + FVector(0, 0, 250.f), 4.f, 4.f, 6, true);
		Box(Secs[PropMetal], C + FVector(0, 0, 254.f), Q, FVector(165.f, 75.f, 5.f));                  // roof
		Box(Secs[PropGlass], C + Y * 60.f + FVector(0, 0, 130.f), Q, FVector(148.f, 1.f, 105.f));      // back glazing
		for (const float Sx : { -150.f, 150.f })
			Box(Secs[PropGlass], C + X * Sx + FVector(0, 0, 130.f), Q, FVector(1.f, 55.f, 105.f));      // end panels
		Box(Secs[Bark], C + Y * 40.f + FVector(0, 0, 48.f), Q, FVector(110.f, 14.f, 3.f));             // perch seat
		const FVector Flag = C - Y * 70.f + X * 190.f;
		Tube(Secs[PropMetal], Flag - FVector(0, 0, 20.f), Flag + FVector(0, 0, 280.f), 4.f, 4.f, 6, true);
		Disc(Secs[PropRed], Flag + FVector(0, 0, 270.f), FVector(Along, 0.f), 0.f, 22.f, 2.f, 16);
	}

	void Bench(FSec* Secs, const FMRTerrain* T, const FVector2D& P, const FVector2D& Along);

	/** Interchange stand: long canopy, windbreaks, seats, a lit departures board and a marked bay in the road. */
	void BusStand(FSec* Secs, const FMRTerrain* T, const FVector2D& P, const FVector2D& Along, const FVector2D& ToRoad, double Half, const FVector2D& Bay, double BayHalf, float BayZ, int32 Index)
	{
		using namespace MRMeshKit;
		const FVector C = At3(T, P);
		const FVector X(Along, 0.f), Y(-ToRoad, 0.f), Up(0, 0, 1);
		const FQuat Q = FRotationMatrix::MakeFromXY(X, Y).ToQuat();
		const int32 Bays = FMath::Max(1, FMath::RoundToInt32(Half * 2.0 / 400.0));
		for (int32 i = 0; i <= Bays; ++i)
		{
			const FVector Post = C + X * (Half * (2.0 * i / Bays - 1.0) * 0.96) + Y * 62.0;
			Tube(Secs[PropMetal], Post - Up * 20.0, Post + Up * 285.0, 6.f, 6.f, 8, true);
			Bar(Secs[PropMetal], Post + Up * 278.0, Post - Y * 150.0 + Up * 296.0, 7.f, 10.f);
			if (i < Bays)
			{
				const FVector Mid = Post + X * (Half * 0.96 / Bays);
				Box(Secs[PropGlass], Mid + Up * 135.0, Q, FVector(Half * 0.96 / Bays - 12.0, 1.0, 100.0));
				if (i % 2 == 0) Box(Secs[Bark], Mid - Y * 24.0 + Up * 48.0, Q, FVector(FMath::Min(120.0, Half / Bays - 30.0), 16.0, 3.0));
			}
		}
		Box(Secs[PropWhite], C - Y * 14.0 + Up * 303.0, Q, FVector(Half, 92.0, 5.0));
		Box(Secs[PropBlue], C - Y * 104.0 + Up * 300.0, Q, FVector(Half, 3.0, 13.0));
		Box(Secs[LampHead], C - Y * 20.0 + Up * 296.0, Q, FVector(Half * 0.8, 6.0, 2.0));
		// Departures board hung across the stand, and a post carrying the stand's position in the row as bars.
		const FVector Board = C + X * (Half * 0.55) - Y * 10.0 + Up * 248.0;
		Box(Secs[PropMetal], Board, Q, FVector(5.0, 58.0, 20.0));
		for (int32 r = -1; r <= 1; ++r) for (const double S : { -1.0, 1.0 }) Box(Secs[LampHead], Board + X * (S * 5.4) + Up * (r * 11.0), Q, FVector(0.5, 48.0 - 9.0 * ((Index + r + 3) % 3), 2.2));
		const FVector Flag = C - X * (Half - 25.0) - Y * 96.0;
		Tube(Secs[PropMetal], Flag - Up * 20.0, Flag + Up * 265.0, 4.f, 4.f, 6, true);
		Box(Secs[PropBlue], Flag + Up * 238.0, Q, FVector(24.0, 3.0, 27.0));
		for (int32 b = 0; b <= Index % 4; ++b) Box(Secs[PropWhite], Flag + X * (b * 10.0 - 15.0) + Up * 238.0, Q, FVector(2.6, 3.6, 17.0));
		// Yellow bus bay: a broken outline against the kerb.
		const double Hl = FMath::Min(Half + 40.0, 650.0);
		const FVector2D In = ToRoad * BayHalf, Al = Along * Hl;
		const TArray<FVector2D> Corners = { Bay - Al - In, Bay - Al + In, Bay + Al + In, Bay + Al - In };
		Dashes(Corners, {}, 90.0, 60.0, [&](const TArray<FVector2D>& Sub, const TArray<float>&) { Ribbon(Secs[MarkYellow], Sub, {}, 0.12f, BayZ, T); });
	}

	/**
	 * Canal banks: a stone edge along both sides, then mooring bollards, lifebuoy posts, benches and
	 * mileposts spaced along one bank. Invented placement, clear of streets, buildings and other water.
	 */
	void Canalside(FSec* Secs, const FMRTerrain* T, const TArray<TArray<FVector2D>>& Canals, const FIntPoint& Cell,
		TFunctionRef<bool(const FVector2D&)> InWater, TFunctionRef<bool(const FVector2D&, double)> Free)
	{
		using namespace MRMeshKit;
		int32 Items = 0;
		for (const TArray<FVector2D>& Line : Canals)
			for (const double Side : { -1.0, 1.0 })
			{
				TArray<FVector2D> Run;
				double Along = 0.0, LastOff = 0.0;
				auto Lay = [&]() { if (Run.Num() > 2) Ribbon(Secs[PropConcrete], Run, {}, 0.45f, 15.f, T); Run.Reset(); };
				for (int32 i = 0; i + 1 < Line.Num(); ++i)
				{
					const FVector2D D = (Line[i + 1] - Line[i]).GetSafeNormal(), Out = FVector2D(-D.Y, D.X) * Side;
					const int32 Steps = FMath::Max(1, FMath::CeilToInt32(FVector2D::Distance(Line[i], Line[i + 1]) / 200.0));
					for (int32 s = 0; s < Steps; ++s, Along += 200.0)
					{
						const FVector2D W = FMath::Lerp(Line[i], Line[i + 1], double(s) / Steps);
						// The mapped basin may be wider than the channel: step out to its real bank.
						double Off = 500.0;
						while (Off < 1700.0 && InWater(W + Out * Off)) Off += 40.0;
						if (Off > 500.0 && Off < 1700.0)
							for (double Step = 20.0; Step > 1.0; Step *= 0.5) Off += InWater(W + Out * Off) ? Step : -Step;
						if (Run.Num() && FMath::Abs(Off - LastOff) > 70.0) Lay(); // the bank jumps: start a new stone run
						LastOff = Off;
						const FVector2D Edge = W + Out * (Off + 15.0);
						if (Off >= 1700.0 || !Free(Edge, 60.0)) { Lay(); continue; }
						if (Run.Num() && FVector2D::Distance(Run.Last(), Edge) > 420.0) Lay();
						Run.Add(Edge);
						const FVector2D Bank = Edge + Out * 55.0, Rear = Edge + Out * 330.0;
						if (Side < 0.0 || Items >= 60 || FMath::Abs(GroundAt(T, Bank.X, Bank.Y) - GroundAt(T, W.X, W.Y)) > 120.f || !Free(Bank, 150.0)) continue;
						const int32 Slot = FMath::RoundToInt32(Along / 200.0);
						const FVector B = At3(T, Bank, 12.f), Up(0, 0, 1);
						const FQuat Q = FRotationMatrix::MakeFromX(FVector(D, 0)).ToQuat();
						if (Slot % 9 == 4)
						{
							Tube(Secs[PropMetal], B - Up * 15.0, B + Up * 42.0, 9.f, 7.f, 10, true);
							Disc(Secs[PropWhite], B + Up * 43.0, Up, 0.f, 10.f, 5.f, 12);
							++Items;
						}
						else if (Slot % 45 == 20)
						{
							Tube(Secs[PropMetal], B - Up * 15.0, B + Up * 150.0, 4.f, 4.f, 6, true);
							Torus(Secs[PropRed], B + Up * 120.0 - FVector(Out, 0) * 8.0, FVector(Out, 0), 28.f, 6.f, 20, 8);
							++Items;
						}
						else if (Slot % 60 == 33 && Free(Rear, 150.0) && !InWater(Rear)) { Bench(Secs, T, Rear, Side > 0.0 ? D : -D); ++Items; }
						else if (Slot % 120 == 57)
						{
							Box(Secs[PropConcrete], B + Up * 28.0, Q, FVector(16.0, 9.0, 40.0));
							Box(Secs[PropMetal], B + Up * 42.0 - FVector(Out, 0) * 9.5, Q, FVector(11.0, 1.0, 14.0));
							++Items;
						}
					}
				}
				Lay();
			}
	}

	void Bench(FSec* Secs, const FMRTerrain* T, const FVector2D& P, const FVector2D& Along)
	{
		using namespace MRMeshKit;
		const FVector C = At3(T, P);
		const FVector X(Along, 0.f);
		const FVector Y(-Along.Y, Along.X, 0.f);
		const FQuat Q = FRotationMatrix::MakeFromXY(X, Y).ToQuat();
		Box(Secs[Bark], C + FVector(0, 0, 45.f), Q, FVector(90.f, 22.f, 3.f));
		Box(Secs[Bark], C + Y * 22.f + FVector(0, 0, 75.f), Q, FVector(90.f, 3.f, 18.f));
		for (const float Sx : { -75.f, 75.f })
			Box(Secs[PropMetal], C + X * Sx + FVector(0, 0, 22.f), Q, FVector(3.f, 22.f, 25.f));
	}

	void PostBox(FSec* Secs, const FMRTerrain* T, const FVector2D& P)
	{
		using namespace MRMeshKit;
		const FVector C = At3(T, P, -10.f);
		Tube(Secs[PropRed], C, C + FVector(0, 0, 140.f), 28.f, 28.f, 16, false);
		Ellipsoid(Secs[PropRed], C + FVector(0, 0, 140.f), FVector(31.f, 31.f, 14.f), FQuat::Identity, 16, 6);
		Disc(Secs[PropRed], C + FVector(0, 0, 133.f), FVector::UpVector, 0.f, 31.f, 4.f, 16);
		Box(Secs[PropMetal], C + FVector(28.f, 0, 110.f), FQuat::Identity, FVector(1.f, 10.f, 2.f)); // slot
	}

	/** K6 telephone box: red cast iron, glazed sides, domed roof. */
	void PhoneBox(FSec* Secs, const FMRTerrain* T, const FVector2D& P, const FVector2D& Along)
	{
		using namespace MRMeshKit;
		const FVector C = At3(T, P, -5.f);
		const FVector X(Along, 0.f), Y(-Along.Y, Along.X, 0.f);
		const FQuat Q = FRotationMatrix::MakeFromXY(X, Y).ToQuat();
		Box(Secs[PropRed], C + FVector(0, 0, 122.f), Q, FVector(46.f, 46.f, 122.f));
		Ellipsoid(Secs[PropRed], C + FVector(0, 0, 244.f), FVector(48.f, 48.f, 14.f), Q, 12, 6);
		for (int32 Face = 0; Face < 4; ++Face)
		{
			const FVector N = Face < 2 ? X * (Face == 0 ? 1.f : -1.f) : Y * (Face == 2 ? 1.f : -1.f);
			const FVector Tg = Face < 2 ? Y : X;
			Box(Secs[PropGlass], C + N * 46.5f + FVector(0, 0, 125.f), FRotationMatrix::MakeFromXY(N, Tg).ToQuat(), FVector(0.6f, 30.f, 80.f));
		}
		Box(Secs[LampHead], C + X * 46.8f + FVector(0, 0, 222.f), Q, FVector(0.5f, 28.f, 6.f)); // TELEPHONE sign
	}

	void CycleStands(FSec* Secs, const FMRTerrain* T, const FVector2D& P, const FVector2D& Along)
	{
		using namespace MRMeshKit;
		const FVector X(Along, 0.f), Y(-Along.Y, Along.X, 0.f);
		for (int32 k = -1; k <= 1; ++k)
		{
			const FVector C = At3(T, P + Along * (k * 100.f));
			PathTube(Secs[PropMetal], { C - Y * 35.f - FVector(0, 0, 10.f), C - Y * 35.f + FVector(0, 0, 70.f), C - Y * 25.f + FVector(0, 0, 80.f),
				C + Y * 25.f + FVector(0, 0, 80.f), C + Y * 35.f + FVector(0, 0, 70.f), C + Y * 35.f - FVector(0, 0, 10.f) }, 2.4f, 6, false);
		}
	}

	/** Zebra crossing across the carriageway, with Belisha beacons on both kerbs. */
	void Zebra(FSec* Secs, const FMRTerrain* T, const FVector2D& Closest, const FVector2D& Along, float HalfW, float RoadZ)
	{
		using namespace MRMeshKit;
		const FVector2D Across(-Along.Y, Along.X);
		for (float S = -HalfW + 30.f; S <= HalfW - 30.f; S += 100.f)
			Ribbon(Secs[MarkWhite], { Closest + Across * S - Along * 150.f, Closest + Across * S + Along * 150.f }, TArray<float>(), 0.5f, RoadZ + 3.f, T);
		for (const float Side : { -1.f, 1.f })
		{
			const FVector B = At3(T, Closest + Across * (Side * (HalfW + 60.f)), -20.f);
			Tube(Secs[PropMetal], B, B + FVector(0, 0, 260.f), 5.f, 5.f, 8, true);
			Ellipsoid(Secs[LampHead], B + FVector(0, 0, 275.f), FVector(16.f), FQuat::Identity, 12, 8);
		}
	}

	/** Broadleaf tree: trunk + three canopy masses, sized by a per-position hash. */
	void Tree(FSec* Secs, const FMRTerrain* T, const FVector2D& P, float Scale)
	{
		using namespace MRMeshKit;
		const float R = Hash01(P.X, P.Y, 7);
		const float H = (300.f + 260.f * R) * Scale;
		const FVector Base = At3(T, P, -30.f);
		Tube(Secs[Bark], Base, Base + FVector(0, 0, H + 60.f), (16.f + 10.f * R) * Scale, (9.f + 5.f * R) * Scale, 7, false);
		const float Cr = (230.f + 170.f * Hash01(P.X, P.Y, 11)) * Scale;
		const FVector Crown = Base + FVector(0, 0, H + Cr * 0.55f);
		// Crown built from a core plus irregular leaf masses, so the outline is lumpy like a real broadleaf.
		Ellipsoid(Secs[Foliage], Crown, FVector(Cr * 0.8f, Cr * 0.8f, Cr * 0.7f), FQuat::Identity, 9, 5);
		for (int32 k = 0; k < 7; ++k)
		{
			const float A = 2.f * PI * (k / 7.f + 0.12f * Hash01(P.X, P.Y, 13 + k));
			const float Up = (Hash01(P.X, P.Y, 23 + k) - 0.35f) * Cr * 0.7f;
			const float Rk = Cr * (0.38f + 0.2f * Hash01(P.X, P.Y, 31 + k));
			const float Out = Cr * (0.5f + 0.15f * Hash01(P.X, P.Y, 41 + k));
			Ellipsoid(Secs[Foliage], Crown + FVector(FMath::Cos(A) * Out, FMath::Sin(A) * Out, Up), FVector(Rk, Rk, Rk * 0.85f), FQuat::Identity, 7, 4);
		}
		Ellipsoid(Secs[Foliage], Crown + FVector(0, 0, Cr * 0.55f), FVector(Cr * 0.5f), FQuat::Identity, 7, 4); // top
	}

	/** Worker-thread: parse one cell file into mesh sections. */
	void AddMapLine(TArray<AMRGeoWorld::FMapLine>& Lines, const TArray<FVector2D>& Pts, AMRGeoWorld::EMapLine Kind)
	{
		if (Pts.Num() < 2) return;
		AMRGeoWorld::FMapLine& L = Lines.AddDefaulted_GetRef();
		L.Kind = Kind;
		L.Bounds = FBox2f(ForceInit);
		L.Pts.Reserve(Pts.Num());
		for (const FVector2D& P : Pts) { const FVector2f F(P); L.Pts.Add(F); L.Bounds += F; }
	}

#include "World/MRDirtTrails.inl"

	struct FStreetDetails
	{
		enum EKind { Hump, Bump, Cushion, Cover, Drain, Bollard };
		struct FPoint { FVector2D P; EKind Type; };
		TMap<FIntPoint,TArray<FPoint>> Cells;
		FStreetDetails()
		{
			FString Text;
			TSharedPtr<FJsonObject> Data;
			const TArray<TSharedPtr<FJsonValue>>* Points=nullptr;
			double Version=0;
			if(!FFileHelper::LoadFileToString(Text,*FPaths::Combine(AMRGeoWorld::GeoDataDir(),TEXT("street_details.json"))) ||
				!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Data) || !Data ||
				!Data->TryGetNumberField(TEXT("version"),Version) || Version!=1 ||
				!Data->TryGetArrayField(TEXT("points"),Points)) return;
			for(const auto& Item:*Points)
			{
				const TArray<TSharedPtr<FJsonValue>>* Fields=nullptr;
				double X,Y,K;
				if(!Item->TryGetArray(Fields) || Fields->Num()!=3 || !(*Fields)[0]->TryGetNumber(X) ||
					!(*Fields)[1]->TryGetNumber(Y) || !(*Fields)[2]->TryGetNumber(K) ||
					K<0 || K>double(Bollard) || K!=int32(K) || FMath::Abs(X)>1.e7 || FMath::Abs(Y)>1.e7) continue;
				Cells.FindOrAdd(FIntPoint(FMath::FloorToInt(X/25600.),FMath::FloorToInt(Y/25600.))).Add(FPoint{{X,Y},EKind(int32(K))});
			}
		}

		// Taper end and side slopes to the road, with no vertical collision faces.
		static void Raise(FSec* Secs,const FMRTerrain* T,FVector2D C,FVector2D Along,float Z,double Half,EKind Kind)
		{
			const FVector2D Across(-Along.Y,Along.X);
			const double Run=Kind==Bump?85.:Kind==Hump?185.:140.;
			const double Rise=Kind==Bump?5.:7.;
			auto Point=[&](double U,double V,float Lift)
			{
				const double Side=FMath::Clamp((Half-FMath::Abs(V))/FMath::Min(30.,Half*.4),0.,1.);
				return At3(T,C+Along*(Run*U)+Across*V,Z+Lift+float(Rise*.5*(1+FMath::Cos(UE_DOUBLE_PI*U))*Side));
			};
			const double Inner=Half-FMath::Min(30.,Half*.4);
			const double Offsets[]={-Half,-Inner,Inner,Half};
			for(int I=0;I<12;++I)
			{
				const double U=I/6.-1, V=(I+1)/6.-1;
				for(int J=0;J<3;++J)
				{
					const FVector A=Point(U,Offsets[J],0), B=Point(V,Offsets[J],0);
					const FVector D=Point(U,Offsets[J+1],0), E=Point(V,Offsets[J+1],0);
					Tri(Secs[MinorRoad],A,B,E,FVector::UpVector);
					Tri(Secs[MinorRoad],A,E,D,FVector::UpVector);
				}
			}
			for(double Direction:{-1.,1.})
			for(double Side:{-1.,1.})
			for(int I=0;I<4;++I)
			{
				auto Stripe=[&](double F,double Width){return Point(Direction*(.14+.62*F),Side*(F*FMath::Min(Inner-8.,46.)+Width),1.8f);};
				const double U=I*.25,V=U+.25;
				Tri(Secs[MarkWhite],Stripe(U,-4),Stripe(U,4),Stripe(V,4),FVector::UpVector);
				Tri(Secs[MarkWhite],Stripe(U,-4),Stripe(V,4),Stripe(V,-4),FVector::UpVector);
			}
		}

		void Build(FIntPoint Cell,FSec* Secs,const FMRTerrain* T,const TArray<FRoadSeg>& Streets,const FSegGrid& Carriage,TArray<FVector>& Vents) const
		{
			TArray<FPoint> Entries;
			if(const auto* Mapped=Cells.Find(Cell)) Entries=*Mapped;
			// OSM maps very few covers. In the centre, add up to three invented ones per cell on longer streets.
			if(FVector2D((Cell.X+.5)*25600.,(Cell.Y+.5)*25600.).SizeSquared()<FMath::Square(170000.))
			{
				int32 Added=0;
				for(const auto& Street:Streets)
				{
					const FVector2D D=Street.B-Street.A;
					if(Added==3) break;
					if(D.SizeSquared()<FMath::Square(900.) || Street.HalfW<200 || Hash01(Street.A.X,Street.A.Y,17)>.2f) continue;
					const FVector2D Dir=D.GetSafeNormal(), P=(Street.A+Street.B)*.5+FVector2D(-Dir.Y,Dir.X)*(Street.HalfW-75.);
					if(FMath::FloorToInt(P.X/25600.)!=Cell.X || FMath::FloorToInt(P.Y/25600.)!=Cell.Y) continue;
					Entries.Add({P,Cover}); ++Added;
				}
			}
			if(Entries.IsEmpty()) return;
			using namespace MRMeshKit;
			int32 Raised=0,Posts=0,Metal=0;
			for(const auto& Item:Entries)
			{
				const FVector2D P=Item.P;
				if(Item.Type==Bollard)
				{
					if(Carriage.Clearance(P)<35) continue;
					const FVector Base=At3(T,P,-5);
					Tube(Secs[PropMetal],Base,Base+FVector(0,0,112),9,7,8,true);
					Tube(Secs[PropWhite],Base+FVector(0,0,89),Base+FVector(0,0,101),8,8,8,false);
					++Posts;
					continue;
				}
				FVector2D Along,C;
				const FRoadSeg* S=nullptr;
				if(!NearestRoad(Streets,P,900.,Along,C,S) || Along.IsNearlyZero()) continue;
				const double Distance=FVector2D::Distance(P,C);
				const FVector2D Across(-Along.Y,Along.X);
				if(Item.Type==Drain || Item.Type==Cover)
				{
					if(Distance>S->HalfW-25.) continue;
					const FVector Centre=At3(T,P,S->Z+1.7f);
					if(Item.Type==Cover)
					{
						Vents.Add(Centre);
						Disc(Secs[Ironwork],Centre,FVector::UpVector,0,31,1,18);
						Disc(Secs[Ironwork],Centre+FVector(0,0,1),FVector::UpVector,26,30,1,18);
					}
					const FQuat Q=FVector(Along,0).Rotation().Quaternion();
					for(int J=-3;J<=3;++J)
						Box(Secs[Ironwork],Centre+FVector(Along,0)*(J*5.)+FVector(0,0,1),Q,FVector(1.5,18,.75));
					++Metal;
					continue;
				}
				if(Distance>80 || S->HalfW<140 || S->HalfW>630) continue;
				if(Item.Type==Cushion && S->HalfW>=210)
				{
					for(double Side:{-1.,1.}) Raise(Secs,T,C+Across*(Side*S->HalfW*.5),Along,S->Z,FMath::Min(90.,S->HalfW*.4),Item.Type);
				}
				else Raise(Secs,T,C,Along,S->Z,S->HalfW-25.,Item.Type);
				++Raised;
			}
			if(Raised+Posts+Metal) UE_LOG(LogManchesterRide,Verbose,TEXT("Road detail %d,%d raised=%d posts=%d iron=%d"),Cell.X,Cell.Y,Raised,Posts,Metal);
		}
	};

	struct FTransitOverlay
	{
		TMap<FIntPoint,TMap<int64,int32>> Lanes;
		TArray<TArray<FVector2D>> Platforms;
		FTransitOverlay()
		{
			FString Text;
			TSharedPtr<FJsonObject> Data;
			if (!FFileHelper::LoadFileToString(Text,*FPaths::Combine(AMRGeoWorld::GeoDataDir(),TEXT("transit.json"))) ||
				!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Data) || !Data) return;
			const TSharedPtr<FJsonObject>* Entries=nullptr;
			if (Data->TryGetObjectField(TEXT("lanes"),Entries))
			for (const auto& Pair:(*Entries)->Values)
			{
				FString CellKey,Way,X,Y;
				double Side=0;
				if (Pair.Key.Split(TEXT("/"),&CellKey,&Way) && CellKey.Split(TEXT("_"),&X,&Y) &&
					Pair.Value->TryGetNumber(Side) && FMath::Abs(Side)==1)
					Lanes.FindOrAdd(FIntPoint(FCString::Atoi(*X),FCString::Atoi(*Y))).Add(FCString::Atoi64(*Way),int32(Side));
			}
			const TArray<TSharedPtr<FJsonValue>>* Stops=nullptr;
			if (Data->TryGetArrayField(TEXT("platforms"),Stops))
			for (const auto& Stop:*Stops)
			{
				const TSharedPtr<FJsonObject>* Obj=nullptr;
				const TArray<TSharedPtr<FJsonValue>>* Ring=nullptr;
				if (Stop->TryGetObject(Obj) && (*Obj)->TryGetArrayField(TEXT("ring"),Ring) && Ring->Num()<=128)
				{
					auto P=ReadPts(*Ring);
					if (P.Num()>=3 && P.Num()==Ring->Num()) Platforms.Add(MoveTemp(P));
				}
			}
		}
	};

	TSharedPtr<AMRGeoWorld::FCellBuild> BuildCell(const FString& Path, FIntPoint Cell, float CellSizeCm, TSharedPtr<const FMRTerrain> TerrainPtr)
	{
		const FMRTerrain* T = TerrainPtr.Get();
		TArray<AMRGeoWorld::FMapLine> MapLines;
		// Cells with no data file still get full terrain ground, so there is no edge to fall off anywhere.
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			Root = MakeShared<FJsonObject>();
		}

		FSec Secs[Count];
		for (const int32 G : { Brick, Stone, Glass, Industrial }) { Secs[G].Storey = FloorHeight(G); Secs[G].Bay = BaySpacing(G); }
		static const FTransitOverlay Transit;
		const auto* BusLanes=Transit.Lanes.Find(Cell);
		int32 PlatformCount=0, LaneCount=0;
		for (const auto& Ring:Transit.Platforms)
		{
			const FVector2D C=FBox2D(Ring).GetCenter();
			if (Cell!=FIntPoint(FMath::FloorToInt(C.X/CellSizeCm),FMath::FloorToInt(C.Y/CellSizeCm))) continue;
			auto& Slab=Secs[PropConcrete];
			const int32 Base=Slab.V.Num();
			Extrude(Slab,Ring,-20.f,55.f);
			for (int32 I=Base;I<Slab.V.Num();++I)
			{
				auto& P=Slab.V[I];
				P.Z+=GroundAt(T,P.X,P.Y);
			}
			for (int32 I=0;I<Ring.Num();++I)
			{
				const auto A=Ring[I],B=Ring[(I+1)%Ring.Num()];
				if (FVector2D::Distance(A,B)<400) continue;
				const FVector2D D=(B-A).GetSafeNormal();
				const FVector2D In=FVector2D(-D.Y,D.X)*(SignedArea(Ring)>0?23.0:-23.0);
				const FVector PA=At3(T,A,57.f)+FVector(In,0),PB=At3(T,B,57.f)+FVector(In,0);
				const FVector W(In.GetSafeNormal()*6.,0);
				Tri(Secs[MarkYellow],PA-W,PB-W,PB+W,FVector::UpVector);
				Tri(Secs[MarkYellow],PA-W,PB+W,PA+W,FVector::UpVector);
			}
			++PlatformCount;
		}

		// Painted areas (clipped to this cell by the pipeline). Higher priority wins where they overlap.
		struct FArea { TArray<FVector2D> Ring; FBox2D Bounds; int32 Group; int32 Priority; bool bScrub = false; };
		TArray<FArea> AreaList;
		const TArray<TSharedPtr<FJsonValue>>* Areas;
		if (Root->TryGetArrayField(TEXT("areas"), Areas))
		{
			for (const TSharedPtr<FJsonValue>& V : *Areas)
			{
				const TSharedPtr<FJsonObject>& A = V->AsObject();
				const FString Kind = A->GetStringField(TEXT("kind"));
				FArea Ar;
				if (Kind == TEXT("water")) { Ar.Group = Water; Ar.Priority = 6; }
				else if (Kind == TEXT("bank")) { Ar.Group = INDEX_NONE; Ar.Priority = 7; } // a street across the water: ordinary ground under it
				else if (Kind == TEXT("pitch")) { Ar.Group = Grass; Ar.Priority = 5; }
				else if (Kind == TEXT("car_park")) { Ar.Group = MinorRoad; Ar.Priority = 5; }
				else if (Kind == TEXT("woodland")) { Ar.Group = Woodland; Ar.Priority = 4; }
				else if (Kind == TEXT("green")) { Ar.Group = Grass; Ar.Priority = 3; }
				else if (Kind == TEXT("scrub")) { Ar.Group = Grass; Ar.Priority = 3; Ar.bScrub = true; } // heath and moor: rough grass, bushes, rocks
				else if (Kind == TEXT("quarry")) { Ar.Group = Gravel; Ar.Priority = 3; }
				else if (Kind == TEXT("farmland")) { Ar.Group = Grass; Ar.Priority = 2; }
				else if (Kind == TEXT("industrial") || Kind == TEXT("retail")) { Ar.Group = Paving; Ar.Priority = 1; }
				else continue; // residential etc. keep the default ground
				Ar.Ring = ReadPts(A->GetArrayField(TEXT("ring")));
				if (Ar.Ring.Num() < 3) continue;
				Ar.Bounds = FBox2D(Ar.Ring);
				AreaList.Add(MoveTemp(Ar));
			}
			AreaList.Sort([](const FArea& A, const FArea& B) { return A.Priority > B.Priority; });
		}
		// Outlines of open underpass ramps: no ground there.
		TArray<TPair<FBox2D, TArray<FVector2D>>> Holes;
		const TArray<TSharedPtr<FJsonValue>>* CutArr;
		if (Root->TryGetArrayField(TEXT("cuts"), CutArr))
			for (const TSharedPtr<FJsonValue>& V : *CutArr)
			{
				TArray<FVector2D> Ring = ReadPts(V->AsArray());
				if (Ring.Num() >= 3) Holes.Emplace(FBox2D(Ring), MoveTemp(Ring));
			}

		// Terrain ground: the cell's 8 m lattice, two triangles per square, each painted by the area
		// under its centre. Vertices on cell edges are shared exactly with the neighbour cell, so the
		// ground is watertight across the whole county.
		{
			const double L = FMRTerrain::LatticeCm;
			const int32 N = FMath::Max(1, FMath::RoundToInt(CellSizeCm / L));
			const double X0 = Cell.X * static_cast<double>(CellSizeCm), Y0 = Cell.Y * static_cast<double>(CellSizeCm);
			TArray<FVector> P;
			P.SetNumUninitialized((N + 1) * (N + 1));
			for (int32 j = 0; j <= N; ++j)
				for (int32 i = 0; i <= N; ++i)
				{
					const double X = X0 + i * L, Y = Y0 + j * L;
					P[j * (N + 1) + i] = FVector(X, Y, T ? T->LatticeZ(FMath::RoundToInt32(X / L), FMath::RoundToInt32(Y / L)) : 0.f);
				}
			auto GroupAt = [&](const FVector& Q)
			{
				for (const TPair<FBox2D, TArray<FVector2D>>& Hole : Holes) if (InRing(Hole.Value, Hole.Key, FVector2D(Q))) return -2; // nothing
				for (const FArea& Ar : AreaList) if (InRing(Ar.Ring, Ar.Bounds, FVector2D(Q))) { if (Ar.Group == INDEX_NONE) break; return Ar.Group; }
				// Flagstones belong to the city centre. Everywhere else open ground is gardens, verges and moor.
				return static_cast<int32>(FVector2D(Q).SizeSquared() < FMath::Square(190000.0) ? Ground : Grass);
			};
			// Squares an outline passes through are cut along it. New points stay on the original flat
			// triangle, so the surface keeps its shape and still meets the next cell.
			TArray<uint8> Cuts;
			Cuts.SetNumZeroed(N * N);
			auto Mark = [&](const TArray<FVector2D>& Ring, uint8 Fine)
			{
				for (int32 k = 0; k < Ring.Num(); ++k)
				{
					const FVector2D E0 = Ring[k], E1 = Ring[(k + 1) % Ring.Num()];
					const int32 Steps = FMath::Clamp(FMath::CeilToInt32(FVector2D::Distance(E0, E1) / (L * 0.2)), 1, 4000);
					for (int32 s = 0; s <= Steps; ++s)
					{
						const FVector2D Q = FMath::Lerp(E0, E1, double(s) / Steps);
						const int32 Ci = FMath::FloorToInt32((Q.X - X0) / L), Cj = FMath::FloorToInt32((Q.Y - Y0) / L);
						if (Ci >= 0 && Cj >= 0 && Ci < N && Cj < N) Cuts[Cj * N + Ci] = FMath::Max<uint8>(Cuts[Cj * N + Ci], Fine);
					}
				}
			};
			for (const FArea& Ar : AreaList) Mark(Ar.Ring, Ar.Group == Water || Ar.Group == INDEX_NONE ? 3 : 1);
			for (const TPair<FBox2D, TArray<FVector2D>>& Hole : Holes) Mark(Hole.Value, 3);
			auto Lay = [&](int32 Group, const FVector& A, const FVector& B, const FVector& C) { if (Group >= 0) Tri(Secs[Group], A, B, C, FVector::UpVector); };
			auto Meet = [&](FVector A, FVector B, int32 GA) // where the paint changes between A and B
			{
				for (int32 k = 0; k < 9; ++k) { const FVector M = (A + B) * 0.5; if (GroupAt(M) == GA) A = M; else B = M; }
				return (A + B) * 0.5;
			};
			TFunction<void(const FVector&, const FVector&, const FVector&, int32)> Paint = [&](const FVector& A, const FVector& B, const FVector& C, int32 Depth)
			{
				const FVector Mid = (A + B + C) / 3.0;
				// Look slightly inside the corners: outlines are clipped exactly on the cell edge.
				const int32 G[3] = { GroupAt(FMath::Lerp(A, Mid, 0.01)), GroupAt(FMath::Lerp(B, Mid, 0.01)), GroupAt(FMath::Lerp(C, Mid, 0.01)) };
				const FVector AB = (A + B) * 0.5, BC = (B + C) * 0.5, CA = (C + A) * 0.5;
				const bool bSame = G[0] == G[1] && G[1] == G[2];
				if (Depth > 0)
				{
					if (bSame && Depth < 3 && GroupAt(Mid) == G[0] && GroupAt(AB) == G[0] && GroupAt(BC) == G[0] && GroupAt(CA) == G[0]) { Lay(G[0], A, B, C); return; }
					Paint(A, AB, CA, Depth - 1); Paint(AB, B, BC, Depth - 1); Paint(CA, BC, C, Depth - 1); Paint(AB, BC, CA, Depth - 1);
					return;
				}
				if (bSame) { Lay(G[0], A, B, C); return; }
				const FVector* V[3] = { &A, &B, &C };
				for (int32 k = 0; k < 3; ++k)
				{
					const int32 k1 = (k + 1) % 3, k2 = (k + 2) % 3;
					if (G[k1] != G[k2]) continue;
					const FVector P1 = Meet(*V[k], *V[k1], G[k]), P2 = Meet(*V[k], *V[k2], G[k]);
					Lay(G[k], *V[k], P1, P2);
					Lay(G[k1], P1, *V[k1], *V[k2]);
					Lay(G[k1], P1, *V[k2], P2);
					return;
				}
				Lay(GroupAt(Mid), A, B, C);
			};
			for (int32 j = 0; j < N; ++j)
				for (int32 i = 0; i < N; ++i)
				{
					// Same split as FMRTerrain::GroundZ: diagonal from (i+1, j) to (i, j+1).
					const FVector& A = P[j * (N + 1) + i]; const FVector& B = P[j * (N + 1) + i + 1];
					const FVector& C = P[(j + 1) * (N + 1) + i]; const FVector& D = P[(j + 1) * (N + 1) + i + 1];
					const int32 Cut = Cuts[j * N + i];
					Paint(A, B, C, Cut);
					Paint(B, D, C, Cut);
				}
		}
		TArray<FRoadSeg> RoadSegs, AllWays, Tracks;
		TArray<FRoadSeg> StreetDecks;
		TArray<TArray<FVector2D>> Canals;
		TArray<TPair<FBox2D, TArray<FVector2D>>> Footprints;
		TArray<TPair<FVector2D, FVector2D>> LampSpots; // position, direction towards the road
		const TArray<TSharedPtr<FJsonValue>>* Roads;
		// First pass: where every carriageway is, so kerbs can drop at junctions and nothing solid
		// (bridge piers, lamp posts, street furniture) is ever built in a road.
		FSegGrid Carriage;
		FSegGrid Above, Below, Bored; // ways above the ground, open ways sunk into it, and tunnels
		FSegGrid Street;  // the carriageways that lie on the ground
		FSegGrid Passing; // ways of the cells next door that have heights of their own
		struct FPassage { TArray<FVector2D> Pts; double HalfW; float Room; };
	TArray<FArch> Dug; // one per stretch of an underpass: where a building must leave it open
		TArray<FPassage> Passages; // streets that run through a building
		TArray<FBox2D> Sunk;
		struct FLot { FVector2D Edge, Along, Out; bool bHomes, bMain; }; // a point on the kerb line, and the way a house there would face
		TArray<FLot> Lots;
		TArray<FBox2D> Occupied;
		TArray<FVector2D> ThroughSamples; // every 3 m along public streets (not service roads): buildings on these get a passage
		// Motorways follow a smoother line than the map gives them (FMRRouteGraph::Even). Where that lies above the ground, the road
		// is a piece of its own, with heights.
		struct FPiece { TArray<FVector2D> Pts; TArray<float> Deck; bool bRaised; };
		FSegGrid Even;
		auto EvenOut = [&](const FString& Kind, bool bLow, const TArray<FVector2D>& Pts, const TArray<float>& Deck, bool bRaised)
		{
			TArray<FPiece> Out;
			if (bLow || Kind != TEXT("motorway") || Even.Segs.IsEmpty() || Pts.Num() < 2) { Out.Add({ Pts, Deck, bRaised }); return Out; }
			const bool bDeck = Deck.Num() == Pts.Num();
			TArray<FVector2D> P; TArray<float> Z, Up; TArray<bool> Own; // Own: a point of the map, not one between
			for (int32 i = 0; i + 1 < Pts.Num(); ++i)
			{
				const FVector2D Dir = (Pts[i + 1] - Pts[i]).GetSafeNormal();
				const int32 N = FMath::Max(1, FMath::CeilToInt32(FVector2D::Distance(Pts[i], Pts[i + 1]) / FMRRouteGraph::EvenCm));
				for (int32 k = i ? 1 : 0; k <= N; ++k)
				{
					const double F = double(k) / N;
					const FVector2D Q = FMath::Lerp(Pts[i], Pts[i + 1], F);
					const float G = GroundAt(T, Q.X, Q.Y), Was = bDeck ? FMath::Max(G, FMath::Lerp(Deck[i], Deck[i + 1], static_cast<float>(F))) : G;
					float To = Was;
					Even.HeightAlong(Q, Dir, To);
					P.Add(Q); Own.Add(k == 0 || k == N); Up.Add(FMath::Max(0.f, To - Was)); Z.Add(FMath::Max(To, Was));
				}
			}
			if (!Up.ContainsByPredicate([](float U) { return U > 2.f; })) { Out.Add({ Pts, Deck, bRaised }); return Out; }
			TArray<bool> High; // per stretch between two points
			for (int32 i = 0; i + 1 < P.Num(); ++i) High.Add(bDeck || FMath::Max(Up[i], Up[i + 1]) > 2.f);
			for (int32 i = 0; i < High.Num();) // no scraps of plain road between two raised pieces
			{
				int32 End = i; double Len = 0.0;
				while (End < High.Num() && High[End] == High[i]) { Len += FVector2D::Distance(P[End], P[End + 1]); ++End; }
				if (!High[i] && i > 0 && End < High.Num() && Len < 2500.0) for (int32 k = i; k < End; ++k) High[k] = true;
				i = End;
			}
			for (int32 i = 0; i < High.Num();)
			{
				int32 End = i;
				while (End < High.Num() && High[End] == High[i]) ++End;
				FPiece Piece{ {}, {}, bDeck ? bRaised : High[i] };
				for (int32 k = i, Last = i; k <= End; ++k)
				{
					bool bKeep = k == i || k == End || Own[k];
					if (!bKeep && High[i]) // one between two points stays only where the line bends there
						for (int32 m = Last + 1; m <= k && !bKeep; ++m)
							bKeep = FMath::Abs(FMath::Lerp(Z[Last], Z[k + 1], static_cast<float>(FVector2D::Distance(P[Last], P[m]) / FMath::Max(1.0, FVector2D::Distance(P[Last], P[k + 1])))) - Z[m]) > 1.f;
					if (!bKeep) continue;
					Piece.Pts.Add(P[k]);
					if (High[i]) Piece.Deck.Add(Z[k]);
					Last = k;
				}
				Out.Add(MoveTemp(Piece));
				i = End;
			}
			return Out;
		};
		const TSharedPtr<const FMRRouteGraph> Net = FMRRouteGraph::Wait(30.0);
		auto Slot = [](double V, float Min, int32 N) { return FMath::Clamp(FMath::FloorToInt32((V - Min) / FMRRouteGraph::BucketCm), 0, N - 1); };
		if (Net && Net->GridW && Net->EvenAt.Num() && Root->TryGetArrayField(TEXT("roads"), Roads))
		{
			FBox2D Fast(ForceInit); // where this cell's motorways run
			for (const TSharedPtr<FJsonValue>& V : *Roads)
				if (V->AsObject()->GetStringField(TEXT("kind")) == TEXT("motorway")) for (const FVector2D& P : ReadPts(V->AsObject()->GetArrayField(TEXT("pts")))) Fast += P;
			if (Fast.bIsValid)
			{
				TSet<int32> Seen(Net->Stray);
				for (int32 By = Slot(Fast.Min.Y, Net->GridMin.Y, Net->GridH); By <= Slot(Fast.Max.Y, Net->GridMin.Y, Net->GridH); ++By)
					for (int32 Bx = Slot(Fast.Min.X, Net->GridMin.X, Net->GridW); Bx <= Slot(Fast.Max.X, Net->GridMin.X, Net->GridW); ++Bx)
						Seen.Append(Net->Buckets[By * Net->GridW + Bx]);
				for (const int32 e : Seen)
					Net->EvenPieces(e, [&](const FVector2D& A, const FVector2D& B, float Za, float Zb)
					{
						FBox2D Box(ForceInit); Box += A; Box += B;
						if (Fast.Intersect(Box.ExpandBy(100.0))) Even.Add({ A, B, 0.f, Za, Zb });
					});
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* Beyond; // sunk ways of other cells that touch the ones here (raise_bridges.mjs)
		if (Root->TryGetArrayField(TEXT("below"), Beyond))
			for (const TSharedPtr<FJsonValue>& V : *Beyond)
			{
				const TSharedPtr<FJsonObject>& R = V->AsObject();
				bool bTunnel = false;
				R->TryGetBoolField(TEXT("tunnel"), bTunnel);
				const TArray<TSharedPtr<FJsonValue>>& PtsJson = R->GetArrayField(TEXT("pts"));
				const TArray<FVector2D> Pts = ReadPts(PtsJson);
				const TArray<float> Heights = ReadDeckZ(PtsJson);
				bool bFoot = false;
				R->TryGetBoolField(TEXT("foot"), bFoot);
				double Room = bFoot ? 260.0 : bTunnel ? 480.0 : 430.0;
				R->TryGetNumberField(TEXT("room"), Room);
				if (Heights.Num() == Pts.Num()) for (int32 i = 0; i + 1 < Pts.Num(); ++i)
				{
					const float Half = static_cast<float>(R->GetNumberField(TEXT("width"))) * 50.f + 40.f;
					(bTunnel ? Bored : Below).Add({ Pts[i], Pts[i + 1], Half, Heights[i], Heights[i + 1] });
					Dug.Add({ { Pts[i], Pts[i + 1] }, Half, FMath::Max(Heights[i], Heights[i + 1]) + static_cast<float>(Room) + 6.f, false });
				}
			}
		for (const TCHAR* Which : { TEXT("above"), TEXT("under") }) // raised ways of other cells that meet the ones here, and streets there that pass under bridges here
			if (Root->TryGetArrayField(Which, Beyond))
				for (const TSharedPtr<FJsonValue>& V : *Beyond)
				{
					const TSharedPtr<FJsonObject>& R = V->AsObject();
					const TArray<TSharedPtr<FJsonValue>>& PtsJson = R->GetArrayField(TEXT("pts"));
					const TArray<FVector2D> Pts = ReadPts(PtsJson);
					const TArray<float> Heights = ReadDeckZ(PtsJson);
					const float Half = static_cast<float>(R->GetNumberField(TEXT("width"))) * 50.f;
					for (int32 i = 0; i + 1 < Pts.Num(); ++i)
						if (Heights.Num() == Pts.Num()) Above.Add({ Pts[i], Pts[i + 1], Half, Heights[i], Heights[i + 1] });
						else { Carriage.Add({ Pts[i], Pts[i + 1], Half, 0.f }); Street.Add({ Pts[i], Pts[i + 1], Half, 0.f }); } // approaches open for it too
				}
		if (Root->TryGetArrayField(TEXT("roads"), Roads))
		{
			for (const TSharedPtr<FJsonValue>& V : *Roads)
			{
				const TSharedPtr<FJsonObject>& R = V->AsObject();
				const FString Kind = R->GetStringField(TEXT("kind"));
				if (Kind.StartsWith(TEXT("waterway")) || Kind.StartsWith(TEXT("railway"))) continue;
				bool bTunnel = false, bSunk = false, bRaised = false, bPassage = false;
				R->TryGetBoolField(TEXT("tunnel"), bTunnel);
				R->TryGetBoolField(TEXT("sunk"), bSunk);
				R->TryGetBoolField(TEXT("raised"), bRaised);
				R->TryGetBoolField(TEXT("passage"), bPassage);
				FString Cls;
				R->TryGetStringField(TEXT("cls"), Cls);
				double Width = 4.0, Surface = 0.0;
				R->TryGetNumberField(TEXT("width"), Width);
				R->TryGetNumberField(TEXT("surface"), Surface);
				const TArray<TSharedPtr<FJsonValue>>& PtsJson = R->GetArrayField(TEXT("pts"));
				for (const FPiece& Piece : EvenOut(Kind, bTunnel || bSunk, ReadPts(PtsJson), ReadDeckZ(PtsJson), bRaised))
				{
				const TArray<FVector2D>& Pts = Piece.Pts;
				const TArray<float>& Heights = Piece.Deck;
				const bool bDeck = Heights.Num() > 0;
				bRaised = Piece.bRaised;
				if (bSunk) Sunk.Add(FBox2D(Pts).ExpandBy(Width * 50.0 + 300.0));
				if (bDeck && !bTunnel) for (int32 i = 0; i + 1 < Pts.Num(); ++i) (bSunk ? Below : Above).Add({ Pts[i], Pts[i + 1], static_cast<float>(Width) * 50.f + (bSunk ? 40.f : 0.f), Heights[i], Heights[i + 1] });
				if (bDeck && bTunnel) for (int32 i = 0; i + 1 < Pts.Num(); ++i) Bored.Add({ Pts[i], Pts[i + 1], static_cast<float>(Width) * 50.f + 40.f, Heights[i], Heights[i + 1] });
				if (bDeck && bSunk)
				{
					double Room = IsFootway(Kind) ? 260.0 : bTunnel ? 480.0 : 430.0;
					R->TryGetNumberField(TEXT("room"), Room);
					for (int32 i = 0; i + 1 < Pts.Num(); ++i) Dug.Add({ { Pts[i], Pts[i + 1] }, Width * 50.0 + 40.0, FMath::Max(Heights[i], Heights[i + 1]) + static_cast<float>(Room) + 6.f, false });
				}
				if (bPassage) Passages.Add({ Pts, Width * 50.0, IsFootway(Kind) ? 280.f : 430.f });
				if (bTunnel) continue; // under the street
				const int32 G = RoadGroup(Kind, Cls, static_cast<int32>(Surface));
				if (G != MajorRoad && G != MinorRoad && G != CycleLane && G != Cobbles && G != Gravel) continue;
				if (bDeck && !bSunk && !bRaised) // a bridge above all this, unless it is level with the street and what it crosses lies deeper
				{
					for (int32 i = 0; i + 1 < Pts.Num(); ++i)
						if (FMath::Max(Heights[i] - GroundAt(T, Pts[i].X, Pts[i].Y), Heights[i + 1] - GroundAt(T, Pts[i + 1].X, Pts[i + 1].Y)) < 100.f)
							Carriage.Add({ Pts[i], Pts[i + 1], static_cast<float>(Width) * 50.f, 0.f });
					continue;
				}
				FString Limit;
				R->TryGetStringField(TEXT("maxspeed"), Limit);
				// Main roads through a town are built up too; dual carriageways between towns are not.
				if (!bDeck && (Kind == TEXT("residential") || Kind == TEXT("minor") || (Kind == TEXT("major") && (Limit == TEXT("20 mph") || Limit == TEXT("30 mph")))))
				{
					// Every 1.5 m along the whole street, bends included. The builder below picks the spacing.
					double Left = 600.0;
					for (int32 i = 0; i + 1 < Pts.Num(); ++i)
					{
						const double Length = FVector2D::Distance(Pts[i], Pts[i + 1]);
						const FVector2D Axis = (Pts[i + 1] - Pts[i]).GetSafeNormal(), Side(-Axis.Y, Axis.X);
						for (; Left < Length; Left += 150.0)
							for (const double Sign : { -1.0, 1.0 })
								Lots.Add({ Pts[i] + Axis * Left + Side * (Sign * Width * 50.0), Axis, Side * Sign, Kind == TEXT("residential"), Kind == TEXT("major") });
						Left -= Length;
					}
				}
				const bool bThrough = !bDeck && !bPassage && (Kind == TEXT("major") || Kind == TEXT("minor") || Kind == TEXT("residential") || Kind == TEXT("cycleway") || Kind == TEXT("motorway"));
				for (int32 i = 0; i + 1 < Pts.Num(); ++i)
				{
					Carriage.Add({ Pts[i], Pts[i + 1], static_cast<float>(Width) * 50.f, 0.f });
					if (!bDeck || (!bSunk && FMath::Max(Heights[i] - GroundAt(T, Pts[i].X, Pts[i].Y), Heights[i + 1] - GroundAt(T, Pts[i + 1].X, Pts[i + 1].Y)) < 60.f)) Street.Add({ Pts[i], Pts[i + 1], static_cast<float>(Width) * 50.f, 0.f });

					if (!bThrough) continue;
					const int32 N = FMath::Max(1, FMath::CeilToInt(FVector2D::Distance(Pts[i], Pts[i + 1]) / 300.0));
					for (int32 k = 0; k < N; ++k) ThroughSamples.Add(FMath::Lerp(Pts[i], Pts[i + 1], static_cast<double>(k) / N));
				}
				}
			}
		}
		// A road is built by one cell only, but may run through several. The road network knows those of the cells next door,
		// so that this one puts no tree, lamp post, kerb or house on them.
		if (Net && Net->GridW)
		{
			// Its own roads may run on far beyond it, with their lamps, kerbs and railings.
			const FBox2D Home(FVector2D(Cell) * CellSizeCm, FVector2D(Cell) * CellSizeCm + FVector2D(CellSizeCm));
			FBox2D Zone = Home;
			for (const FSegGrid* Own : { &Carriage, &Above }) for (const FRoadSeg& S : Own->Segs) { Zone += S.A; Zone += S.B; }
			Zone = Zone.ExpandBy(3000.0);
			TSet<int32> Seen;
			TArray<int32> Near = Net->Stray;
			for (int32 By = Slot(Zone.Min.Y, Net->GridMin.Y, Net->GridH); By <= Slot(Zone.Max.Y, Net->GridMin.Y, Net->GridH); ++By)
				for (int32 Bx = Slot(Zone.Min.X, Net->GridMin.X, Net->GridW); Bx <= Slot(Zone.Max.X, Net->GridMin.X, Net->GridW); ++Bx)
					Near.Append(Net->Buckets[By * Net->GridW + Bx]);
			for (const int32 e : Near)
			{
				bool bSeen = false;
				Seen.Add(e, &bSeen);
				const FMRRouteGraph::FEdge& E = Net->Edges[e];
				const MRCity::FRoad Way{ E.Flags };
				if (bSeen) continue;
				const float Half = Way.Width() * 0.5f;
				if (Way.Kind() > 3 && !Way.Motorway()) // a path: only nothing may grow on it
				{
					for (int32 i = 0; i + 1 < E.Num; ++i)
					{
						const FVector2D A(Net->Points[E.First + i]), B(Net->Points[E.First + i + 1]);
						FBox2D Box(ForceInit); Box += A; Box += B;
						if (Home.Intersect(Box.ExpandBy(Half + 400.f))) AllWays.Add({ A, B, Half, 0.f });
					}
					continue;
				}
				if (Net->EvenPieces(e, [&](const FVector2D& A, const FVector2D& B, float Za, float Zb)
					{
						FBox2D Box(ForceInit); Box += A; Box += B;
						if (!Zone.Intersect(Box.ExpandBy(Half)) || Above.Has(A, B)) return;
						const bool bKnown = Carriage.Has(A, B); // on the ground here, or listed as a street under a bridge
						const FRoadSeg Seg{ A, B, Half, Za, Zb };
						const float Up = FMath::Max(Za - GroundAt(T, A.X, A.Y), Zb - GroundAt(T, B.X, B.Y));
						if (Up > (bKnown ? 2.5f : 1.f)) Passing.Add(Seg);
						if (bKnown) return;
						if (Up < 60.f)
						{
							Carriage.Add(Seg); Street.Add(Seg);
							if (Zone.IsInside(A)) ThroughSamples.Add(A);
						}
						AllWays.Add(Seg);
					})) continue;
				for (int32 i = 0; i + 1 < E.Num; ++i)
				{
					const FVector2D A(Net->Points[E.First + i]), B(Net->Points[E.First + i + 1]);
					FBox2D Box(ForceInit); Box += A; Box += B;
					if (!Zone.Intersect(Box.ExpandBy(Half)) || Carriage.Has(A, B) || Above.Has(A, B) || Below.Has(A, B) || Bored.Has(A, B)) continue; // its own
					const float* Za = Net->DeckZ.Find(E.First + i); const float* Zb = Net->DeckZ.Find(E.First + i + 1);
					FRoadSeg Seg{ A, B, Half, 0.f };
					if (Za || Zb)
					{
						Seg.Z = Za ? *Za : GroundAt(T, A.X, A.Y); Seg.Z1 = Zb ? *Zb : GroundAt(T, B.X, B.Y);
						Passing.Add(Seg);
					}
					if (FMath::Max(Za ? *Za - GroundAt(T, A.X, A.Y) : 0.f, Zb ? *Zb - GroundAt(T, B.X, B.Y) : 0.f) < 60.f) // one that has a height only where the next piece climbs lies on the ground
					{
						Carriage.Add(Seg);
						Street.Add(Seg);
						if (Way.Kind() != 3)
						{
							const int32 N = FMath::Max(1, FMath::CeilToInt(FVector2D::Distance(A, B) / 300.0));
							for (int32 k = 0; k < N; ++k) if (const FVector2D Q = FMath::Lerp(A, B, static_cast<double>(k) / N); Zone.IsInside(Q)) ThroughSamples.Add(Q);
						}
					}
					AllWays.Add(Seg);
				}
			}
		}
		// Nothing within Room of P on any of these.
		auto Off = [](const TArray<FRoadSeg>& Segs, const FVector2D& P, double Room)
		{
			for (const FRoadSeg& S : Segs) if (FVector2D::DistSquared(P, FMath::ClosestPointOnSegment2D(P, S.A, S.B)) < FMath::Square(S.HalfW + Room)) return false;
			return true;
		};
		// Room for something Tall at P: no raised road at its height, and no cutting.
		auto Headroom = [&](const FVector2D& P, double Room, float Tall)
		{
			return Below.Clearance(P) >= Room && FMath::Min(Above.Lowest(P, Room), Passing.Lowest(P, Room)) - GroundAt(T, P.X, P.Y) >= Tall;
		};
		// Pavements belong to streets, not to lanes across fields, woods or water.
		auto NoPavement = [&](const FVector2D& P)
		{
			for (const FArea& Ar : AreaList)
				if (InRing(Ar.Ring, Ar.Bounds, P)) return Ar.Group == Water || Ar.Group == Woodland || (Ar.Group == Grass && Ar.Priority == 2);
			return false;
		};
		if (Root->TryGetArrayField(TEXT("roads"), Roads))
		{
			for (const TSharedPtr<FJsonValue>& V : *Roads)
			{
				const TSharedPtr<FJsonObject>& R = V->AsObject();
				const FString Kind = R->GetStringField(TEXT("kind"));
				FString Cls;
				R->TryGetStringField(TEXT("cls"), Cls);
				double Width = 4.0, Surface = 0.0;
				R->TryGetNumberField(TEXT("width"), Width);
				R->TryGetNumberField(TEXT("surface"), Surface);
				if (Kind.StartsWith(TEXT("waterway"))) Width = Kind.EndsWith(TEXT("canal")) ? 10.0 : (Kind.EndsWith(TEXT("river")) ? 18.0 : 2.0);
				if (Kind.StartsWith(TEXT("railway"))) Width = 4.0;
				bool bTunnel = false;
				R->TryGetBoolField(TEXT("tunnel"), bTunnel);
				const int32 G = RoadGroup(Kind, Cls, static_cast<int32>(Surface));
				// Height above the ground mesh (cm): distinct per class so overlapping ribbons don't z-fight.
				const float Z = G == MajorRoad ? 12.f : (G == Paving ? 16.f : (G == Water ? 6.f : (G == Rail ? 8.f : 10.f)));
				const TArray<TSharedPtr<FJsonValue>>& PtsJson = R->GetArrayField(TEXT("pts"));
				bool bRaised = false, bSunken = false;
				R->TryGetBoolField(TEXT("sunk"), bSunken);
				R->TryGetBoolField(TEXT("raised"), bRaised);
				for (const FPiece& Piece : EvenOut(Kind, bTunnel || bSunken, ReadPts(PtsJson), ReadDeckZ(PtsJson), bRaised))
				{
				const TArray<FVector2D>& Pts = Piece.Pts;
				const TArray<float>& Deck = Piece.Deck;
				if (bTunnel && Deck.IsEmpty()) continue; // no room to go under here: stays shut
				FBody Body, Marks; // the way itself, and what is painted on it
				Body.bSunk = bSunken;
				bRaised = Piece.bRaised;
				Marks.bSunk = Body.bSunk;
				FEdges Rims;
				Body.bSkirt = G == MajorRoad || G == MinorRoad || G == Cobbles || G == Gravel || G == CycleLane || G == Paving;
				if (Deck.IsEmpty())
				{
					Body.Edges = &Rims;
				}
				if (!Body.bSunk && (G == MajorRoad || G == MinorRoad || G == Cobbles))
				{
					// Where the ground falls away beside a road (a bank, the end of a bridge) its edge does not fall with it: a road
					// leans by so much at most, and stands on a slope of earth there.
					for (int32 End = 0; End < 2 && Pts.Num() > 1; ++End)
					{
						const FVector2D E = End ? Pts.Last() : Pts[0], Dir = (E - Pts[End ? Pts.Num() - 2 : 1]).GetSafeNormal();
						double Best = 0.7;
						for (const FSegGrid* Grid : { &Street, &Above, &Passing }) Grid->GoesOn(E, Dir, static_cast<float>(Width) * 50.f, Best, Body.GoesOn[End]);
					}
					const double Lean = Kind == TEXT("motorway") ? 0.05 : 0.12;
					// Not beside another road on the ground: there both follow the ground, or the edge of the upper one would stand over the other.
					TArray<FRoadSeg> Others;
					const FBox2D Reach = FBox2D(Pts).ExpandBy(Width * 50.0 + 600.0);
					for (const FRoadSeg& S : Street.Segs)
					{
						FBox2D Box(ForceInit); Box += S.A; Box += S.B;
						if (!Reach.Intersect(Box.ExpandBy(S.HalfW))) continue;
						const FVector2D Mid = (S.A + S.B) * 0.5, Dir = (S.B - S.A).GetSafeNormal();
						bool bOwn = false;
						for (int32 i = 0; i + 1 < Pts.Num() && !bOwn; ++i) bOwn = FVector2D::DistSquared(Mid, FMath::ClosestPointOnSegment2D(Mid, Pts[i], Pts[i + 1])) < 900.0 && FMath::Abs((Pts[i + 1] - Pts[i]).GetSafeNormal() | Dir) > 0.97;
						if (!bOwn) Others.Add(S);
					}
					// The road goes on past its ends under another number: that is no road beside it.
					for (int32 End = 0; End < 2; ++End)
					{
						const FVector2D E = End ? Pts.Last() : Pts[0];
						TArray<TPair<FVector2D, FVector2D>> Open{ { E, (E - Pts[End ? Pts.Num() - 2 : 1]).GetSafeNormal() } };
						for (int32 k = 0; k < Open.Num(); ++k)
							for (int32 i = Others.Num() - 1; i >= 0; --i)
							{
								const TPair<FVector2D, FVector2D> Node = Open[k];
								const FRoadSeg S = Others[i];
								const bool bA = FVector2D::DistSquared(S.A, Node.Key) < 900.0;
								if (!bA && FVector2D::DistSquared(S.B, Node.Key) >= 900.0) continue;
								const FVector2D Next = bA ? S.B : S.A, D = (Next - Node.Key).GetSafeNormal();
								if ((D | Node.Value) < 0.7) continue;
								Others.RemoveAtSwap(i);
								if (FVector2D::Distance(Next, E) < 3000.0) Open.Emplace(Next, D);
							}
					}
					Marks.Bed = Body.Bed = [&Pts, T, Lean, Others = MoveTemp(Others)](const FVector2D& P, float Under)
					{
						double Best = 1e18; FVector2D On = P;
						for (int32 i = 0; i + 1 < Pts.Num(); ++i)
							if (const FVector2D C = FMath::ClosestPointOnSegment2D(P, Pts[i], Pts[i + 1]); FVector2D::DistSquared(P, C) < Best) { Best = FVector2D::DistSquared(P, C); On = C; }
						float Up = GroundAt(T, On.X, On.Y) - static_cast<float>(FMath::Sqrt(Best) * Lean) - Under;
						if (Up <= 0.f) return Under;
						for (const FRoadSeg& S : Others)
						{
							const FVector2D C = FMath::ClosestPointOnSegment2D(P, S.A, S.B);
							if (FMath::Abs((P - C) | (S.B - S.A).GetSafeNormal()) > 1.0) continue; // the next stretch of the same road, or one that ends here
							Up = FMath::Min(Up, (GroundAt(T, On.X, On.Y) - static_cast<float>(FMath::Sqrt(Best) * Lean) - Under) * static_cast<float>(FMath::Clamp((FVector2D::Distance(P, C) - S.HalfW) / 600.0, 0.0, 1.0)));
						}
						return Under + Up;
					};
				}
				// Other roads do the same where one on a ramp or a bridge meets them, or its edge would stand across the end of the road that joins it.
				bool bJoins = false;
				if (!Body.bSunk && (Kind == TEXT("major") || Kind == TEXT("minor") || Kind == TEXT("residential")) && (G == MajorRoad || G == MinorRoad || G == Cobbles) && Pts.Num() > 1) // not service roads: those wind up inside car parks
				{
					const FBox2D Reach = FBox2D(Pts).ExpandBy(Width * 50.0);
					for (const FSegGrid* Grid : { &Above, &Passing })
						for (const FRoadSeg& S : Grid->Segs)
						{
							if (bJoins) break;
							FBox2D Box(ForceInit); Box += S.A; Box += S.B;
							bJoins = Reach.Intersect(Box.ExpandBy(S.HalfW));
						}
				}
				if (!Body.bSunk && (Kind == TEXT("motorway") || bJoins) && G != Rail)
				{
					// Where a slip road climbs away beside the carriageway, or two of them run into each other at different heights,
					// the lower one rises to the edge of the higher one. Lines painted on it ask for the same place on the way itself.
					Marks.bMeets = Body.bMeets = true;
					
					Marks.Shared = Body.Shared = [&Street, &Above, &Passing](const FVector2D& P) { return FMath::Min3(Street.Clearance(P), Above.Clearance(P), Passing.Clearance(P)) < -8.0; };
					Marks.Level = Body.Level = [&Pts, &Deck, &Above, &Passing, T, Half = static_cast<float>(Width) * 50.f, Limit = bJoins ? 130.f : 225.f](const FVector2D&, float, const FVector2D& P, float Z)
					{
						double Best = 1e18; FVector2D On = P; int32 At = 0;
						for (int32 i = 0; i + 1 < Pts.Num(); ++i)
							if (const FVector2D C = FMath::ClosestPointOnSegment2D(P, Pts[i], Pts[i + 1]); FVector2D::DistSquared(P, C) < Best) { Best = FVector2D::DistSquared(P, C); On = C; At = i; }
						float Own = GroundAt(T, On.X, On.Y);
						if (Deck.Num() == Pts.Num()) Own = FMath::Max(Own, FMath::Lerp(Deck[At], Deck[At + 1], static_cast<float>(FVector2D::Distance(Pts[At], On) / FMath::Max(1.0, FVector2D::Distance(Pts[At], Pts[At + 1])))));
						
						return FMath::Max(Above.Agree(On, Half, P, Z, 1.f, 150.f, Own, Limit, T), Passing.Agree(On, Half, P, Z, 1.f, 150.f, Own, Limit, T));
					};
				}
				Body.Cut = [&Below](const FVector2D& P) { return Below.Clearance(P) < 0.0; };
				if (Body.bSunk) Body.Street = [&Street](const FVector& P) { return Street.Clearance(FVector2D(P)) < 20.0; };
				if (Deck.Num())
				{
					double Ends = 0.0;
					R->TryGetNumberField(TEXT("ends"), Ends);
					Body.Ends = static_cast<int32>(Ends);
					Body.Kind = Body.bSunk ? (bTunnel ? EBody::Tunnel : EBody::Cutting) : bRaised ? EBody::Bank : EBody::Slab;
					Body.bParapet = G != Rail;
					double Room = IsFootway(Kind) ? 260.0 : 480.0;
					R->TryGetNumberField(TEXT("room"), Room);
					Body.Room = static_cast<float>(Room);
					Body.Walls = &Secs[G == Rail ? PropBrick : PropConcrete];
					Body.Lamps = &Secs[LampHead];
					Body.Beside = [&Other = Body.bSunk ? Below : Above](const FVector& P, float& Z) { return Other.HeightNear(P, Z); };
					if (G != Rail && !Body.bMeets) Body.Level = [&Above, &Below, &Bored, bSunk = Body.bSunk](const FVector2D& Mid, float Half, const FVector2D& P, float Z)
						{ return bSunk ? FMath::Min(Below.Agree(Mid, Half, P, Z, -1.f), Bored.Agree(Mid, Half, P, Z, -1.f)) : Above.Agree(Mid, Half, P, Z, 1.f); };
					Marks.Level = Body.Level;
					if (Body.bSunk) Body.Under = [&Above, &Below, &Bored](const FVector& P, float& Z) { float A = 0.f, B = 0.f; const bool bA = Below.Over(P, A), bB = Bored.Over(P, B); Z = bA && (!bB || A < B) ? A : B; float C = 0.f; if (Above.Over(P, C) && (!(bA || bB) || C < Z)) { Z = C; return true; } return bA || bB; };
					if (!Body.bSunk)
					{
						Body.Lane = [&Street, &Above, &Passing](const FVector& P) { return Street.Clearance(FVector2D(P)) < 40.0 || Above.RunsUnder(P, 40.0) || Passing.RunsUnder(P, 40.0); };
						if (G != Rail) Body.InRoad = [&Above, &Passing, Past = Body.bMeets ? 60.0 : 1.0](const FVector& P) { return Above.Covers(P, 8.0, 200.0, Past) || Passing.Covers(P, 8.0, 200.0, Past); }; // no railing across a side road
						if (G != Rail) Body.Street = [&Street, T](const FVector& P) { return Street.CoversLow(P, 30.0, 200.0, T); };
						if (Kind == TEXT("motorway")) Body.Thin = [&Street, &Above, &Passing, T](const FVector& P)
						{
							for (const FSegGrid* Grid : { &Street, &Above, &Passing })
								if (const TArray<int32>* L = Grid->Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / FSegGrid::Bucket), FMath::FloorToInt32(P.Y / FSegGrid::Bucket))))
									for (const int32 Id : *L)
									{
										const FRoadSeg& S = Grid->Segs[Id];
										const FVector2D On = FMath::ClosestPointOnSegment2D(FVector2D(P), S.A, S.B);
										if (S.HalfW < 150.f || FVector2D::Distance(FVector2D(P), On) > S.HalfW + 200.f) continue;
										const float Z = Grid == &Street ? GroundAt(T, On.X, On.Y) : FMath::Lerp(S.Z, S.Z1, static_cast<float>(FVector2D::Distance(S.A, On) / FMath::Max(1.0, FVector2D::Distance(S.A, S.B))));
										if (P.Z - Z > 100.0 && P.Z - Z < 350.0) return true;
									}
							return false;
						};
						if (Kind == TEXT("motorway")) Body.Trim = [&Street, &Above, &Passing, T](const FVector& P)
						{
							float In = 0.f;
							for (const FSegGrid* Grid : { &Street, &Above, &Passing })
								if (const TArray<int32>* L = Grid->Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / FSegGrid::Bucket), FMath::FloorToInt32(P.Y / FSegGrid::Bucket))))
									for (const int32 Id : *L)
									{
										const FRoadSeg& S = Grid->Segs[Id];
										const FVector2D On = FMath::ClosestPointOnSegment2D(FVector2D(P), S.A, S.B);
										const float Deep = S.HalfW + 25.f - static_cast<float>(FVector2D::Distance(FVector2D(P), On)); // the parapet is 18 cm thick
										if (Deep <= 0.f || Deep > 125.f || S.HalfW < 200.f || S.HalfW > 400.f) continue; // a slip road; further in it crosses over it
										const float Z = Grid == &Street ? GroundAt(T, On.X, On.Y) : FMath::Lerp(S.Z, S.Z1, static_cast<float>(FVector2D::Distance(S.A, On) / FMath::Max(1.0, FVector2D::Distance(S.A, S.B))));
										if (P.Z - Z > 90.0 && P.Z - Z < 480.0) In = FMath::Max(In, Deep);
									}
							return In;
						};
						Body.Beside = [&Above, &Passing](const FVector& P, float& Z)
						{
							float Next = 0.f;
							const bool bOwn = Above.HeightNear(P, Z), bNext = Passing.HeightNear(P, Next);
							if (bNext && (!bOwn || FMath::Abs(Next - P.Z) < FMath::Abs(Z - P.Z))) Z = Next;
							return bOwn || bNext;
						};
					}
					if (Body.bSunk) Body.InRoad = [&Below, &Bored](const FVector& P) { return Below.Covers(P, 70.0) || Bored.Covers(P, 70.0); }; // 30 cm inside the kerb line, as they are kept 40 cm wider
				}
				if (G == Paving && Deck.IsEmpty())
				{
					// A mapped crossing carries on over the street. Pave only up to the kerbs.
					TArray<FVector2D> Run;
					auto Lay = [&]() { if (Run.Num() > 1) Ribbon(Secs[G], Run, {}, static_cast<float>(Width), Z, T); Run.Reset(); };
					for (int32 i = 0; i + 1 < Pts.Num(); ++i)
					{
						const int32 N = FMath::Max(1, FMath::CeilToInt(FVector2D::Distance(Pts[i], Pts[i + 1]) / 50.0));
						bool bLast = false;
						for (int32 k = i ? 1 : 0; k <= N; ++k)
						{
							const FVector2D Q = FMath::Lerp(Pts[i], Pts[i + 1], double(k) / N);
							if (Carriage.Clearance(Q) < 0.0 || Below.Clearance(Q) < 0.0) { Lay(); bLast = false; continue; } // nor across a road that goes down here
							// Keep only the ends of a straight run: Ribbon resamples it anyway.
							if (bLast && Run.Num() > 1) Run.Last() = Q; else Run.Add(Q);
							bLast = k > 0 && Run.Num() > 1;
						}
					}
					Lay();
				}
				else Ribbon(Secs[G], Pts, Deck, static_cast<float>(Width) + (Body.bSunk ? 0.8f : 0.f), Z, T, false, Body);
				const float HalfW = static_cast<float>(Width) * 50.f;
				if (G==Rail && (Kind==TEXT("railway:light_rail") || Kind==TEXT("railway:tram")) && Pts.Num()>=2)
				{
					// Keep the running surface smooth. The narrow rails and contact wire have no collision.
					for (double Side : {-1.,1.})
						Ribbon(Secs[MarkWhite],OffsetLine(Pts,Side*71.75),Deck,.085f,19.f,T,false,Marks);
					if (!Deck.Num())
					{
						using namespace MRMeshKit;
						double UntilPole=1100;
						for (int K=1;K<Pts.Num();++K)
						{
							const FVector2D D=Pts[K]-Pts[K-1];
							const double Length=D.Size();
							if (Length<1) continue;
							const FVector2D Dir=D/Length;
							const FVector2D Left(Dir.Y,-Dir.X);
							Tube(Secs[MarkWhite],At3(T,Pts[K-1],545.f),At3(T,Pts[K],545.f),1.4f,1.4f,4,false);
							for (;UntilPole<Length;UntilPole+=3500)
							{
								const FVector2D P=Pts[K-1]+Dir*UntilPole;
								const FVector Mast=At3(T,P+Left*236.,0.f);
								const FVector Head=Mast+FVector(0,0,583);
								Tube(Secs[MarkWhite],Mast,Head,7.f,5.f,6,true);
								Tube(Secs[MarkWhite],Head,At3(T,P,545.f),4.f,3.f,6,true);
							}
							UntilPole-=Length;
						}
					}
				}
				if (Kind == TEXT("waterway:canal") && Deck.IsEmpty())
				{
					Canals.Add(Pts);
					// Moored narrowboats, 16 m long, on straight stretches clear of bridges.
					Dashes(Pts, Deck, 1700.0, 2600.0, [&](const TArray<FVector2D>& Sub, const TArray<float>&)
					{
						const FVector2D A = Sub[0], B = Sub.Last(), Mid = (A + B) * 0.5, U = (B - A).GetSafeNormal();
						const float R1 = Hash01(Mid.X, Mid.Y, 61), R2 = Hash01(Mid.X, Mid.Y, 62);
						if (R1 > 0.45f || FVector2D::Distance(A, B) < 1660.0) return;
						const FVector2D Side = FVector2D(-U.Y, U.X) * (R2 < 0.5f ? 340.0 : -340.0), C = Mid + Side;
						for (const double S : { -800.0, -400.0, 0.0, 400.0, 800.0 }) if (Carriage.Clearance(C + U * S) < 250.0) return;
						const FQuat Q = FRotationMatrix::MakeFromX(FVector(U, 0)).ToQuat();
						const FVector O = At3(T, C, Z);
						constexpr int32 Hues[4] = { PropRed, PropBlue, PropMetal, PropBrick };
						const int32 Hull = Hues[int32(R2 * 3.99f)], Cabin = Hues[int32(R1 / 0.45f * 3.99f) % 4];
						auto Part = [&](int32 Sec, double X, double Y, double Up, double Hx, double Hy, double Hz) { MRMeshKit::Box(Secs[Sec], O + Q.RotateVector(FVector(X, Y, Up)), Q, FVector(Hx, Hy, Hz)); };
						Part(PropMetal, 0, 0, 28, 690, 104, 30);
						Part(Hull, 0, 0, 66, 700, 106, 9);
						Part(PropMetal, 745, 0, 32, 60, 66, 32);
						Part(PropMetal, -735, 0, 30, 48, 82, 28);
						Part(Cabin, -40, 0, 118, 520, 82, 46);
						Part(PropWhite, -40, 0, 167, 528, 88, 4);
						for (int32 i = -3; i <= 3; ++i) Part(PropGlass, -40 + i * 140.0, 0, 126, 30, 84, 17);
						Part(PropMetal, 260, 0, 196, 9, 9, 28);
					});
				}
				if ((G == Gravel || G == DirtPath) && !bTunnel)
					for (int32 i = 0; i + 1 < Pts.Num(); ++i) Tracks.Add({ Pts[i], Pts[i + 1], HalfW, Z });
				if (G == MajorRoad || G == MinorRoad || G == Paving || G == CycleLane || G == Cobbles)
					for (int32 i = 0; i + 1 < Pts.Num(); ++i)
					{
						if (!bTunnel) AllWays.Add({ Pts[i], Pts[i + 1], HalfW, Z });
						if (Deck.IsEmpty()) RoadSegs.Add({ Pts[i], Pts[i + 1], HalfW, Z }); // signs, crossings and shelters stand on the ground
					}
				bool bBridge=false;
				R->TryGetBoolField(TEXT("bridge"),bBridge);
				if((G==MajorRoad || G==MinorRoad || G==Cobbles) && Deck.IsEmpty() && !bBridge)
					for(int32 I=1;I<Pts.Num();++I) StreetDecks.Add({Pts[I-1],Pts[I],HalfW,Z});
				// Streets get raised pavements with kerbs on both sides.
				if ((G == MajorRoad || G == MinorRoad) && Deck.Num() == 0 && Width >= 4.5
					&& (Kind == TEXT("major") || Kind == TEXT("minor") || Kind == TEXT("residential")) && Rims.First.Num() == Pts.Num())
					Kerbs(Secs, T, Pts, HalfW, Z, Carriage, Rims, NoPavement);
				// UK markings: dashed white centre line on two-way carriageways, solid edge lines on major roads.
				if ((G == MajorRoad || G == MinorRoad) && Width >= 5.0)
				{
					double Lanes = 2.0; bool bOneway = false;
					R->TryGetNumberField(TEXT("lanes"), Lanes);
					R->TryGetBoolField(TEXT("oneway"), bOneway);
					const float MZ = Z + 3.f;
					double Way=0;
					const bool bWay=R->TryGetNumberField(TEXT("id"),Way);
					if (BusLanes && Pts.Num()>=2 && Width>=6 && bWay)
					{
						const int32 Side=BusLanes->FindRef(int64(Way));
						if (Side)
						{
							const double W=FMath::Min(300.,HalfW-30.);
							Ribbon(Secs[MarkBus],OffsetLine(Pts,Side*(HalfW-W*.5)),Deck,float(W*.01),Z+1.f,T,false,Marks);
							Ribbon(Secs[MarkWhite],OffsetLine(Pts,Side*(HalfW-W)),Deck,.24f,MZ,T,false,Marks);
							++LaneCount;
						}
					}
					// Unmapped lanes follow the road's size, so every district has them: bus lanes on wide town
					// roads, advisory cycle lanes on ordinary main roads. A whole road gets the same answer in every cell.
					if (!BusLanes || !BusLanes->Contains(int64(Way)))
					{
						const float Turn = Hash01(double(int64(Way) % 100003), double(int64(Way) % 7919), 91);
						const bool bTown = Kind == TEXT("major") && Cls != TEXT("motorway") && Cls != TEXT("motorway_link") && Pts.Num() >= 2 && !NoPavement(Pts[0]);
						if (bTown && Width >= 13.0 && Turn < 0.55f)
						{
							Ribbon(Secs[MarkBus], OffsetLine(Pts, -(HalfW - 150.0)), Deck, 3.f, Z + 1.f, T, false, Marks);
							Ribbon(Secs[MarkWhite], OffsetLine(Pts, -(HalfW - 300.0)), Deck, .24f, MZ, T, false, Marks);
							++LaneCount;
						}
						else if ((bTown || Kind == TEXT("minor")) && Width >= 7.0 && Width < 13.0 && Turn < 0.6f)
							for (const double Side : { -1.0, 1.0 })
							{
								if (bOneway && Side > 0.0) continue;
								Ribbon(Secs[CycleLane], OffsetLine(Pts, Side * (HalfW - 75.0)), Deck, 1.4f, Z + 1.f, T, false, Marks);
								Dashes(OffsetLine(Pts, Side * (HalfW - 150.0)), Deck, 300.0, 200.0, [&](const TArray<FVector2D>& Sub, const TArray<float>& SubZ) { Ribbon(Secs[MarkWhite], Sub, SubZ, .1f, MZ, T, false, Marks); });
								++LaneCount;
							}
					}
					if (!bOneway && Lanes >= 2.0)
						Dashes(Pts, Deck, G == MajorRoad ? 600.0 : 400.0, G == MajorRoad ? 900.0 : 500.0,
							[&](const TArray<FVector2D>& Sub, const TArray<float>& SubZ) { Ribbon(Secs[MarkWhite], Sub, SubZ, 0.12f, MZ, T, false, Marks); });
					if (G == MajorRoad)
						for (const double Side : { -1.0, 1.0 })
						{
							if (Deck.Num()) { Ribbon(Secs[MarkWhite], OffsetLine(Pts, Side * (HalfW - 35.0)), Deck, 0.1f, MZ, T, false, Marks); continue; }
							// Break the line where another carriageway joins: just outside our own edge is inside theirs.
							const TArray<FVector2D> Inner = OffsetLine(Pts, Side * (HalfW - 35.0)), Outer = OffsetLine(Pts, Side * (HalfW + 45.0));
							if (Inner.Num() != Outer.Num()) continue;
							TArray<FVector2D> Run;
							auto Paint = [&] { if (Run.Num() >= 2) Ribbon(Secs[MarkWhite], Run, {}, 0.1f, MZ, T, false, Marks); Run.Reset(); };
							for (int32 i = 0; i + 1 < Inner.Num(); ++i)
							{
								const int32 Steps = FMath::Max(1, FMath::CeilToInt32(FVector2D::Distance(Inner[i], Inner[i + 1]) / 150.0));
								for (int32 k = 0; k <= Steps; ++k)
								{
									const double F = double(k) / Steps;
									if (Carriage.Clearance(FMath::Lerp(Outer[i], Outer[i + 1], F)) < 0.0) { Paint(); continue; }
									// Keep only the ends of each straight, so unbroken lines cost no more than before.
									const FVector2D Q = FMath::Lerp(Inner[i], Inner[i + 1], F);
									if (k > 1 && Run.Num() >= 2) Run.Last() = Q; else if (Run.IsEmpty() || !Run.Last().Equals(Q, 1.0)) Run.Add(Q);
								}
							}
							Paint();
						}
				}
				// Bridges and viaducts: brick piers and a solid deck under railways (Stockport Viaduct,
				// Castlefield's arches), concrete piers under road bridges, wherever the deck is well above ground.
				if (Deck.Num() == Pts.Num() && !Body.bSunk && !bRaised && (G == Rail || G == MajorRoad || G == MinorRoad))
				{
					const bool bRail = G == Rail;
					const int32 PierG = bRail ? PropBrick : PropConcrete;
					TArray<FVector> Piers;
					Dashes(Pts, Deck, 1.0, bRail ? 1800.0 : 2600.0, [&](const TArray<FVector2D>& Sub, const TArray<float>& SubZ)
					{
						if (SubZ.Num() == 0) return;
						const float GroundZ = GroundAt(T, Sub[0].X, Sub[0].Y);
						if (SubZ[0] - GroundZ < 450.f) { Piers.Add(FVector(Sub[0], -1e9f)); return; } // too low: no pier, breaks the deck run
						const FVector2D Tg = (Sub.Last() - Sub[0]).GetSafeNormal();
						const float Hgt = SubZ[0] - 80.f - GroundZ;
						// No pier where a road runs underneath: the deck just spans it.
						const FVector2D Across(-Tg.Y, Tg.X);
						const float PierHalf = HalfW + (bRail ? 60.f : -100.f);
						bool bInRoad = false;
						for (const float F : { -1.f, -0.5f, 0.f, 0.5f, 1.f }) bInRoad |= FMath::Min(Carriage.Clearance(Sub[0] + Across * (F * PierHalf)), Below.Clearance(Sub[0] + Across * (F * PierHalf))) < 180.0;
						for (const float F : { -1.f, -0.5f, 0.f, 0.5f, 1.f }) // one that has a height of its own, far below
							for (const FSegGrid* Grid : { &Above, &Passing }) bInRoad |= Grid->RunsUnder(FVector(Sub[0] + Across * (F * PierHalf), SubZ[0]), 180.0);
						if (bInRoad) { Piers.Add(FVector(Sub[0], SubZ[0])); return; }
						MRMeshKit::Box(Secs[PierG], FVector(Sub[0], GroundZ - 50.f + Hgt * 0.5f), FRotationMatrix::MakeFromX(FVector(Tg, 0.f)).ToQuat(),
							FVector(bRail ? 150.f : 90.f, HalfW + (bRail ? 60.f : -100.f), Hgt * 0.5f + 50.f));
						Piers.Add(FVector(Sub[0], SubZ[0]));
					});
					for (int32 i = 0; i + 1 < Piers.Num(); ++i)
					{
						if (Piers[i].Z < -1e8f || Piers[i + 1].Z < -1e8f) continue;
						MRMeshKit::Bar(Secs[PierG], FVector(FVector2D(Piers[i]), Piers[i].Z - 75.f), FVector(FVector2D(Piers[i + 1]), Piers[i + 1].Z - 75.f),
							HalfW * 2.f + (bRail ? 120.f : -30.f), 80.f); // deck body / arch spandrel
					}
				}
				// Street lighting along roads OSM tags as lit (the lamp nodes themselves are sparse).
				bool bLit = false;
				R->TryGetBoolField(TEXT("lit"), bLit);
				bLit |= Kind == TEXT("residential") || ((Kind == TEXT("major") || Kind == TEXT("minor")) && Pts.Num() && !NoPavement(Pts[Pts.Num() / 2]) && Cls != TEXT("motorway") && Cls != TEXT("trunk")); // untagged streets
				if (bLit && (G == MajorRoad || G == MinorRoad) && Deck.Num() == 0)
				{
					int32 k = 0;
					Dashes(Pts, Deck, 1.0, 3200.0, [&](const TArray<FVector2D>& Sub, const TArray<float>&)
					{
						const FVector2D Tg = (Sub.Last() - Sub[0]).GetSafeNormal();
						if (Tg.IsNearlyZero()) return;
						const double Side = (k++ % 2) ? 1.0 : -1.0;
						const FVector2D Left(-Tg.Y, Tg.X);
						LampSpots.Add({ Sub[0] + Left * (Side * (HalfW + 70.0)), Left * -Side });
					});
				}
				using EML = AMRGeoWorld::EMapLine;
				const EML LineKind = G == MajorRoad ? EML::MajorRoad : G == MinorRoad ? EML::MinorRoad : G == CycleLane ? EML::Cycle
					: G == Water ? EML::Water : G == Rail ? EML::Rail : EML::Path;
				AddMapLine(MapLines, Pts, LineKind);
				}
			}
		}
		// Street-level detail is capped per cell; the densest estates (500 houses) mix full and simple houses.
#if WITH_EDITOR
		static const int32 MaxFrontBoxes = FParse::Param(FCommandLine::Get(), TEXT("MRNoFronts")) ? 0 : 1800; // to measure their cost
#else
		constexpr int32 MaxFrontBoxes = 1800;
#endif
		int32 FrontBoxes = 0; float Rich = 1.f;
		const TArray<TSharedPtr<FJsonValue>>* Buildings;
		if (Root->TryGetArrayField(TEXT("buildings"), Buildings))
		{
			// About 2 boxes for a simple house and 7 for a full one.
			if (Buildings->Num() > 160) Rich = FMath::Clamp((MaxFrontBoxes / float(Buildings->Num()) - 2.f) / 5.f, 0.15f, 0.99f);
			for (const TSharedPtr<FJsonValue>& V : *Buildings)
			{
				const TSharedPtr<FJsonObject>& B = V->AsObject();
				TArray<FVector2D> Ring = ReadPts(B->GetArrayField(TEXT("ring")));
				if (Ring.Num()>=3) { Occupied.Add(FBox2D(Ring)); Footprints.Emplace(FBox2D(Ring), Ring); }
				if (Ring.Num() < 3) continue;
				double H = 7.5, MinH = 0.0;
				B->TryGetNumberField(TEXT("h"), H);
				B->TryGetNumberField(TEXT("minH"), MinH);
				FString Style, Material, BType;
				B->TryGetStringField(TEXT("style"), Style);
				B->TryGetStringField(TEXT("material"), Material);
				B->TryGetStringField(TEXT("type"), BType);
				double FootM2 = 0.0;
				B->TryGetNumberField(TEXT("areaM2"), FootM2);
				// Open-sided roofs (petrol station and platform canopies, car ports) are a roof on posts, not a block.
				const bool bCanopy = BType == TEXT("roof") || BType == TEXT("canopy") || BType == TEXT("carport");
				// Untagged heights default to a two-storey house: far too tall for kiosks, substations and huts.
				const bool bSmallType = BType == TEXT("service") || BType == TEXT("kiosk") || BType == TEXT("container") || BType == TEXT("hut")
					|| BType == TEXT("toilets") || BType == TEXT("greenhouse") || BType == TEXT("bicycle_shed") || BType == TEXT("transformer_tower");
				if (H == 7.5 && (bSmallType || (FootM2 > 0.0 && FootM2 < 16.0))) H = 3.0;
				if (H == 7.5 && bCanopy) H = 4.8;
				if (H == 7.5)
				{
					FString Called;
					B->TryGetStringField(TEXT("name"), Called);
					H = LikelyHeight(Style, BType, Called, FootM2, RingCentroid(Ring), Hash01(Ring[0].X, Ring[0].Y, 71), Hash01(Cell.X, Cell.Y, 72));
				}
				// Sit on the terrain: walls start 1 m below the lowest ground point under the footprint
				// (no floating gaps on slopes) and the roof is measured from the lowest point too, but
				// never lower than 2.5 m above the highest point (so the uphill side isn't buried).
				float GMin = TNumericLimits<float>::Max(), GMax = -TNumericLimits<float>::Max();
				for (const FVector2D& Pt : Ring) { const float Gz = GroundAt(T, Pt.X, Pt.Y); GMin = FMath::Min(GMin, Gz); GMax = FMath::Max(GMax, Gz); }
				float Top = FMath::Max(GMin + static_cast<float>(FMath::Max(H, 2.0) * 100.0), GMax + 250.f);
				float Bottom = MinH > 0.0 ? GMin + static_cast<float>(MinH * 100.0) : GMin - 100.f;
				// A public street running through the footprint (untagged archways, buildings drawn across
				// a road): lift the building clear so the street stays open underneath.
				bool bOpenUnder = bCanopy && MinH <= 0.0;
				if (!bOpenUnder && MinH <= 0.0 && ThroughSamples.Num() > 0)
				{
					const FBox2D RB(Ring);
					int32 Inside = 0;
					for (const FVector2D& Q : ThroughSamples) if (InRing(Ring, RB, Q) && ++Inside >= 3) break;
					bOpenUnder = Inside >= 3;
				}
				if (bOpenUnder && !bCanopy) Bottom = FMath::Min(GMax + 450.f, Top - 250.f);
				if (bCanopy && MinH <= 0.0) Bottom = Top - 35.f;
				TArray<FArch> Arches;
				if (!bOpenUnder && MinH <= 0.0)
				{
					const FBox2D RB(Ring);
					for (const FPassage& P : Passages)
					{
						if (!RB.Intersect(FBox2D(P.Pts))) continue;
						float High = -TNumericLimits<float>::Max();
						for (int32 i = 0; i + 1 < P.Pts.Num(); ++i)
							for (const TPair<double, double>& Part : InsideParts(P.Pts[i], P.Pts[i + 1], Ring, RB))
								for (const double F : { Part.Key, Part.Value }) { const FVector2D Q = FMath::Lerp(P.Pts[i], P.Pts[i + 1], F); High = FMath::Max(High, GroundAt(T, Q.X, Q.Y)); }
						if (High < -1e8f) continue;
						Arches.Add({ P.Pts, P.HalfW + 40.0, High + P.Room });
						Top = FMath::Max(Top, High + P.Room + 90.f);
					}
				}
				if (!bOpenUnder && Dug.Num())
				{
					const FBox2D RB(Ring);
					for (const FArch& D : Dug)
						if (D.Head > Bottom && RB.Intersect(FBox2D(D.Pts).ExpandBy(D.HalfW)) && (InRing(Ring, RB, D.Pts[0]) || InRing(Ring, RB, D.Pts[1]) || InsideParts(D.Pts[0], D.Pts[1], Ring, RB).Num()))
						{
							Arches.Add(D);
							Top = FMath::Max(Top, D.Head + 90.f);
						}
				}
				// A building under a road bridge ends below the deck.
				{
					const FBox2D RB(Ring);
					float Deck = TNumericLimits<float>::Max();
					for (const FRoadSeg& Seg : Above.Segs)
					{
						FBox2D Reach(ForceInit); Reach += Seg.A; Reach += Seg.B;
						if (Seg.HalfW < 250.f || !RB.Intersect(Reach)) continue; // a footbridge may well lead into it
						for (const TPair<double, double>& Part : InsideParts(Seg.A, Seg.B, Ring, RB))
							for (const double F : { Part.Key, Part.Value })
							{
								const FVector2D Q = FMath::Lerp(Seg.A, Seg.B, F);
								const float Z = FMath::Lerp(Seg.Z, Seg.Z1, static_cast<float>(F));
								if (Z - GroundAt(T, Q.X, Q.Y) > 250.f) Deck = FMath::Min(Deck, Z);
							}
					}
					if (Deck < 1e8f)
					{
						Top = FMath::Min(Top, FMath::Max(Deck - 130.f, GMin + 150.f));
						if (bCanopy && MinH <= 0.0) Bottom = Top - 35.f; // still a roof on posts
						else if (Bottom > Top - 100.f) Bottom = GMin - 100.f;
					}
				}
				// A road on a ramp or a bridge that runs into it: up to a car park on its roof, or through an opening.
				if (MinH <= 0.0 && !bCanopy)
				{
					const FBox2D RB(Ring);
					TArray<FArch> Through;
					float Low = TNumericLimits<float>::Max(), Least = TNumericLimits<float>::Max(), Head = -TNumericLimits<float>::Max();
					for (const FSegGrid* Grid : { &Above, &Passing })
						for (const FRoadSeg& Seg : Grid->Segs)
						{
							FBox2D Box(ForceInit); Box += Seg.A; Box += Seg.B;
							if (Seg.HalfW < 150.f || !RB.Intersect(Box.ExpandBy(Seg.HalfW))) continue; // a footbridge may well lead into it
							float High = -TNumericLimits<float>::Max();
							const FVector2D Dir = (Seg.B - Seg.A).GetSafeNormal(), Left(-Dir.Y, Dir.X);
							for (const double Lane : { -0.6, 0.0, 0.6 }) // a corner of it may stand in one lane only
								for (const TPair<double, double>& Part : InsideParts(Seg.A + Left * (Seg.HalfW * Lane), Seg.B + Left * (Seg.HalfW * Lane), Ring, RB))
									for (const double F : { Part.Key, Part.Value })
									{
										const FVector2D Q = FMath::Lerp(Seg.A, Seg.B, F);
										const float Z = FMath::Lerp(Seg.Z, Seg.Z1, static_cast<float>(F));
										High = FMath::Max(High, Z); Low = FMath::Min(Low, Z); Least = FMath::Min(Least, Z - GroundAt(T, Q.X, Q.Y));
									}
							if (High < -1e8f) continue;
							Through.Add({ { Seg.A, Seg.B }, Seg.HalfW + 40.0, High + 450.f });
							Head = FMath::Max(Head, High + 450.f);
						}
					if (Through.Num())
					{
						if (Least > 280.f && Top < Head + 250.f) Top = FMath::Min(Top, FMath::Max(Low - 130.f, GMin + 150.f));
						else if (bOpenUnder) { Bottom = FMath::Max(Bottom, Head); Top = FMath::Max(Top, Bottom + 250.f); }
						else { Arches.Append(Through); Top = FMath::Max(Top, Head + 90.f); }
						if (Bottom > Top - 100.f) Bottom = GMin - 100.f;
					}
				}
				// Stadium sites: the modelled stadium replaces the OSM stand/outbuilding blocks.
				if (InStadium(RingCentroid(Ring))) continue;
				FString LandmarkName;
				B->TryGetStringField(TEXT("name"), LandmarkName);
				if (!LandmarkName.IsEmpty() && BuildNamedLandmark(Secs, T, LandmarkName, Ring, GMin))
				{
					const FVector2D First = Ring[0];
					Ring.Add(First);
					AddMapLine(MapLines, Ring, AMRGeoWorld::EMapLine::Building);
					continue;
				}
				const FVector2D Midpoint=RingCentroid(Ring);
				const bool TowerCluster=Midpoint.X>-58000 && Midpoint.X<-30000 && Midpoint.Y>68000 && Midpoint.Y<96000 && H>90;
				const bool MillQuarter=Midpoint.X>35000 && Midpoint.X<155000 && Midpoint.Y<-21000 && Midpoint.Y>-110000 &&
					(Style==TEXT("industrial") || Style==TEXT("warehouse")) && H<38;
				const int32 BG = TowerCluster ? Glass : MillQuarter ? Brick : BuildingGroup(Style, Material);
				FString Roof;
				B->TryGetStringField(TEXT("roof"), Roof);
				double AreaM2 = 0.0;
				B->TryGetNumberField(TEXT("areaM2"), AreaM2);
				const FVector2D Cen = Ring[0];
				const float R = Hash01(Cen.X, Cen.Y, 21);
				// On a slope the ground floor starts by the highest ground, so no window is half buried.
				const FWindows Windows(Secs[BG], Ring, bOpenUnder || MinH > 0.0 ? Bottom : FMath::Max(GMin, GMax - 90.f), Top);
				if (Arches.Num()) ExtrudeArched(Secs[BG], Ring, Bottom, Top, Arches, T, Windows);
				else Extrude(Secs[BG], Ring, Bottom, Top, &Windows);
				if (bOpenUnder)
				{
					FlatPolygon(Secs[BG], Ring, Bottom, false); // underside
					PadWindows(Secs[BG], NoWindow);
					if (bCanopy)
					{
						// Posts at up to eight corners, pulled in a little from the edge.
						const FVector2D Mid = RingCentroid(Ring);
						const int32 Step = FMath::Max(1, FMath::CeilToInt(Ring.Num() / 8.f));
						for (int32 i = 0; i < Ring.Num(); i += Step)
						{
							const FVector2D Q = Ring[i] + (Mid - Ring[i]).GetSafeNormal() * 40.0;
							if (Carriage.Clearance(Q) < 40.0) continue;
							const float Gz = GroundAt(T, Q.X, Q.Y);
							MRMeshKit::Box(Secs[PropMetal], FVector(Q.X, Q.Y, (Gz - 30.f + Bottom) * 0.5f), FQuat::Identity, FVector(8.f, 8.f, (Bottom - Gz + 30.f) * 0.5f));
						}
					}
				}
				// Real roof shapes on houses, terraces, churches and small buildings tagged gabled/hipped.
				const bool bPitched = !bOpenUnder && (Roof.Contains(TEXT("gabled")) || Roof.Contains(TEXT("hipped")) || Roof == TEXT("pyramidal"))
					&& BG != Glass && Style != TEXT("industrial") && Style != TEXT("retail") && Style != TEXT("garage") && (AreaM2 <= 0.0 || AreaM2 < 4000.0);
				if (bPitched) PitchedRoof(Secs[BG], Ring, Top, Roof.StartsWith(TEXT("hipped")) || Roof == TEXT("pyramidal"));
				PaintNewVerts(Secs[BG], BuildingColour(BG, Style, R), bPitched && Hash01(Cen.X, Cen.Y, 23) < (Style == TEXT("semi") || Style == TEXT("detached") || Style == TEXT("bungalow") ? 0.55f : 0.2f));
				// Follow the oriented footprint, keeping added details above street level.
				const bool Central=LandmarkName==TEXT("Manchester Central Convention Complex");
				const bool Station=LandmarkName==TEXT("Manchester Piccadilly");
				const bool Hall=LandmarkName==TEXT("Bridgewater Hall");
				if (!bOpenUnder && (Central || Station || Hall || TowerCluster || (MillQuarter && AreaM2>600)))
				{
					const FRect Foot=MinRect(Ring);
					const FQuat Facing=FRotationMatrix::MakeFromX(FVector(Foot.U,0)).ToQuat();
					auto Detail=[&](int Group,double X,double Y,double Z,double A,double B,double C,double Angle=0.){
						MRMeshKit::Box(Secs[Group],FVector(Foot.C,Top)+Facing.RotateVector(FVector(X,Y,Z)),
							Facing*FQuat(FVector::ForwardVector,Angle),FVector(A,B,C));
					};
					if(Central || Station)
					{
						// Barrel vault or twin station sheds with glazed alternating roof sections.
						const int Bays=Central?1:2;
						const double Radius=Foot.HB*.77/Bays;
						for (int Bay=0;Bay<Bays;Bay++) for(int Arc=-6;Arc<=6;Arc++)
						{
							const double Angle=Arc*.16;
							Detail(Arc%3==0?PropGlass:PropMetal,0,(2*Bay+1-Bays)*Radius+Radius*FMath::Sin(Angle),
								Radius*(FMath::Cos(Angle)-.50),Foot.HA*.82,Radius*.084,22,-Angle);
						}
					}
					else if(Hall)
					{
						Detail(Stone,0,0,430,Foot.HA*.65,Foot.HB*.62,430);
						Detail(PropGlass,0,0,940,Foot.HA*.60,Foot.HB*.58,80);
						Detail(PropMetal,0,0,1080,Foot.HA*.68,Foot.HB*.66,62);
					}
					else if(TowerCluster) Detail(PropGlass,0,0,170,Foot.HA*.81,Foot.HB*.81,175);
					else if(R>.63f)
					{
						Detail(PropBrick,Foot.HA*.45,0,420,94,94,420);
						Detail(PropMetal,Foot.HA*.45,0,844,103,103,20);
					}
				}
				if (!bOpenUnder && MinH <= 0.0 && !Central && !Station && !Hall && FrontBoxes < MaxFrontBoxes)
				{
					// District kits. Boundaries are approximate, in cm from the Town Hall.
					const bool bSpinningfields = Midpoint.X > -55000 && Midpoint.X < -22000 && Midpoint.Y > -30000 && Midpoint.Y < 15000;
					const bool bCentre = Midpoint.SizeSquared() < FMath::Square(130000.0);
					const bool bHome = Style == TEXT("terraced") || Style == TEXT("semi") || Style == TEXT("house") || Style == TEXT("detached")
						|| (!bCentre && Style == TEXT("generic") && AreaM2 > 35.0 && AreaM2 < 160.0 && H > 5.0 && H < 10.0);
					// A few end terraces are corner shops.
					const bool bCornerShop = Style == TEXT("terraced") && Hash01(Cen.X, Cen.Y, 44) < 0.05f;
					EFront Front = EFront::None;
					if (MillQuarter || Style == TEXT("mill")) Front = EFront::Mill;
					else if (bCornerShop || (BG != Glass && H < 26.0 && (Style == TEXT("retail") || (bCentre && Style == TEXT("commercial"))) && AreaM2 < 2500.0)) Front = EFront::Shop;
					else if (bHome && H < 14.0) Front = Style == TEXT("terraced") || (Style != TEXT("semi") && Style != TEXT("detached") && AreaM2 < 75.0) ? EFront::Terrace : EFront::Semi;
					else if (Style == TEXT("apartments") && H > 8.0 && H < 60.0 && Hash01(Cen.X, Cen.Y, 45) < 0.6f) Front = EFront::Flats;
					else if (BG == Glass && H > 18.0 && (bSpinningfields || TowerCluster)) Front = EFront::Tower;
					else if (bCentre && BG == Stone && Style != TEXT("stadium")) Front = EFront::Civic;
#if WITH_EDITOR
					static const bool bLogKits = FParse::Param(FCommandLine::Get(), TEXT("MRLogKits"));
					if (bLogKits && (bCornerShop || Front == EFront::Tower))
						UE_LOG(LogTemp, Display, TEXT("Kit %s at %.6f,%.6f height %.0f"), bCornerShop ? TEXT("corner shop") : TEXT("tower"), 53.47936 - Cen.Y / 11125000.0, -2.24484 + Cen.X / 6625000.0, H);
#endif
					if (Front != EFront::None) FrontBoxes += StreetFront(Secs, T, Ring, Front, Top, Carriage, MaxFrontBoxes - FrontBoxes, Rich, Windows.Base, Windows.Storey(Secs[BG]));
				}
				const FVector2D First = Ring[0];
				Ring.Add(First); // closed outline (copy first: adding an element of the same array asserts)
				AddMapLine(MapLines, Ring, AMRGeoWorld::EMapLine::Building);
			}
		}

		// Streets whose houses nobody has mapped get plausible ones: a third of the county's home streets.
		// Mapped estates are left alone, so real gaps between real houses stay gaps.
		{
			TArray<FVector2D> Mapped;
			for (const FBox2D& B : Occupied) Mapped.Add(B.GetCenter());
			auto Open = [&](const FVector2D& P) // ground a house could stand on
			{
				for (const FArea& Ar : AreaList) if (InRing(Ar.Ring, Ar.Bounds, P)) return false;
				return !InStadium(P);
			};
			const FVector2D Corner = FVector2D(Cell.X, Cell.Y) * CellSizeCm;
			int32 Homes = 0;
			for (const FLot& Lot : Lots)
			{
				if (Homes >= 260) break;
				if (Lot.Edge.SizeSquared() < FMath::Square(200000.0)) continue; // the city centre is fully mapped: its gaps are real
				// One kind of house per 120 m block, the way an estate is built.
				const double Bx = FMath::FloorToDouble(Lot.Edge.X / 12000.0), By = FMath::FloorToDouble(Lot.Edge.Y / 12000.0);
				const float Pick = Hash01(Bx, By, 81), Far = FMath::Clamp(float(Lot.Edge.Size() / 1200000.0), 0.f, 1.f);
				const int32 Type = Pick < 0.42f - 0.3f * Far ? 0 : Pick < 0.82f - 0.12f * Far ? 1 : Pick < 0.95f ? 2 : 3; // terrace, semi, detached, bungalow
				if (!Lot.bHomes && !Lot.bMain && Pick > 0.7f) continue; // through roads are built up only in part
				const bool bShops = Lot.bMain && Type == 0 && Hash01(Bx, By, 82) < 0.45f; // a parade of shops
				static const double HalfX[4] = { 1080.0, 640.0, 470.0, 560.0 }, HalfY[4] = { 420.0, 440.0, 450.0, 430.0 }, Set[4] = { 430.0, 760.0, 900.0, 820.0 }, Gap[4] = { 60.0, 190.0, 260.0, 300.0 }, High[4] = { 580.0, 560.0, 570.0, 290.0 };
				const double Hx = HalfX[Type], Hy = HalfY[Type];
				const FVector2D C = Lot.Edge + Lot.Out * (Set[Type] + Hy), Local = C - Corner;
				const double Rim = Hx + 120.0;
				if (Local.X < Rim || Local.Y < Rim || Local.X > CellSizeCm - Rim || Local.Y > CellSizeCm - Rim) continue;
				const FVector2D A = Lot.Along * Hx, B = Lot.Out * Hy;
				TArray<FVector2D> Outline{ C - A - B, C + A - B, C + A + B, C - A + B };
				// Clearance is capped at FSegGrid::Reach (4 m), so every limit here has to stay below that.
				bool bUnderBridge = false;
				for (int32 Gx = -1; Gx <= 1 && !bUnderBridge; ++Gx) for (int32 Gy = -1; Gy <= 1; ++Gy) bUnderBridge |= Above.Clearance(C + A * Gx + B * Gy) < 200.0;
				if (bUnderBridge) continue;
				if (Carriage.Clearance(C) < 380.0 || Outline.ContainsByPredicate([&](const FVector2D& Q) { return Carriage.Clearance(Q) < 230.0 || !Open(Q); }) || !Open(C)) continue;
				FBox2D Bounds(Outline);
				Bounds = Bounds.ExpandBy(Gap[Type]);
				if (Occupied.ContainsByPredicate([&](const FBox2D& O) { return Bounds.Intersect(O); })) continue;
				int32 Near = 0;
				for (const FVector2D& M : Mapped) if (FVector2D::DistSquared(M, C) < FMath::Square(4500.0) && ++Near >= 5) break;
				if (Near >= 5) continue;
				float Low = TNumericLimits<float>::Max(), Up = -Low;
				for (const FVector2D& Q : Outline) { const float Z = GroundAt(T, Q.X, Q.Y); Low = FMath::Min(Low, Z); Up = FMath::Max(Up, Z); }
				if (Up - Low > 190.f) continue; // too steep
				Occupied.Add(Bounds);
				Footprints.Emplace(FBox2D(Outline), Outline);
				const float Shade = Hash01(Bx, By, 23) * 0.7f + Hash01(C.X, C.Y, 23) * 0.3f, Top = Up + High[Type] + 40.f * Shade;
				const TCHAR* Style = Type == 0 ? TEXT("terraced") : Type == 1 ? TEXT("semi") : Type == 2 ? TEXT("detached") : TEXT("bungalow");
				const FWindows Windows(Secs[Brick], Outline, FMath::Max(Low, Up - 90.f), Top);
				Extrude(Secs[Brick], Outline, Low - 100.f, Top, &Windows);
				PitchedRoof(Secs[Brick], Outline, Top, Type != 0 && Hash01(Bx, By, 24) < 0.45f);
				PaintNewVerts(Secs[Brick], BuildingColour(Brick, Style, Shade), Hash01(Bx, By, 25) < (Type ? 0.5f : 0.2f));
				if (Type != 3 && FrontBoxes < MaxFrontBoxes)
					FrontBoxes += StreetFront(Secs, T, Outline, bShops ? EFront::Shop : Type == 0 ? EFront::Terrace : EFront::Semi, Top, Carriage, MaxFrontBoxes - FrontBoxes, FMath::Min(Rich, 0.6f), Windows.Base, Windows.Storey(Secs[Brick]));
				// A drive or front path, and a fence round the back garden where nothing is in its way.
				const double PathAt = Type == 0 ? 0.0 : Hx + (Type == 1 ? 20.0 : 90.0);
				const FVector2D FrontP = C - B + Lot.Along * PathAt, Kerb = Lot.Edge + Lot.Along * PathAt + Lot.Out * 40.0;
				if (Type != 0) Ribbon(Secs[Paving], { Kerb, FrontP + Lot.Out * (Hy * 1.2) }, {}, 2.7f, 3.f, T);
				const FVector2D Yard = Lot.Out * (Type == 0 ? 620.0 : 1050.0), Wide = Lot.Along * (Hx + (Type == 0 ? 0.0 : Gap[Type] * 0.5));
				const FVector2D Garden[4] = { C + B - Wide, C + B - Wide + Yard, C + B + Wide + Yard, C + B + Wide };
				bool bYard = true;
				for (const FVector2D& Q : Garden) bYard &= Carriage.Clearance(Q) > 260.0 && Open(Q);
				for (int32 k = 0; k < Occupied.Num() && bYard; ++k) bYard = Occupied[k] == Bounds || !Occupied[k].Intersect(FBox2D({ Garden[1], Garden[2], (Garden[0] + Garden[1]) * 0.5, (Garden[2] + Garden[3]) * 0.5 }));
				for (int32 k = 0; k < 3 && bYard; ++k) // no fence across a way, nor over a cutting
					for (double F = 0.0; F <= 1.0; F += 0.1)
					{
						const FVector2D Q = FMath::Lerp(Garden[k], Garden[k + 1], F);
						bYard &= Carriage.Clearance(Q) > 100.0 && Below.Clearance(Q) > 100.0 && Above.Clearance(Q) > 100.0;
					}
				if (bYard)
					for (int32 k = 0; k < 3; ++k)
					{
						const FVector U = At3(T, Garden[k], 0.f), W = At3(T, Garden[k + 1], 0.f);
						MRMeshKit::Bar(Secs[Type == 0 ? PropBrick : Bark], U + FVector(0, 0, 72), W + FVector(0, 0, 72), Type == 0 ? 11.f : 4.f, 165.f);
					}
				const FVector2D First = Outline[0];
				Outline.Add(First);
				AddMapLine(MapLines, Outline, AMRGeoWorld::EMapLine::Building);
				++Homes;
			}
			// Unmapped land behind the houses: back gardens and small greens have trees in them, and a shed here and there.
			int32 Garden = 0;
			if (Lots.Num() > 0 && FVector2D(Corner + FVector2D(CellSizeCm * 0.5)).SizeSquared() > FMath::Square(200000.0))
				for (double Y = Corner.Y + 700.0; Y < Corner.Y + CellSizeCm - 500.0 && Garden < 170; Y += 1450.0)
					for (double X = Corner.X + 700.0; X < Corner.X + CellSizeCm - 500.0 && Garden < 170; X += 1450.0)
					{
						const float Chance = Hash01(X, Y, 91);
						if (Chance > 0.5f) continue;
						const FVector2D P(X + (Hash01(X, Y, 92) - 0.5) * 1000.0, Y + (Hash01(X, Y, 93) - 0.5) * 1000.0);
						if (Carriage.Clearance(P) < 390.0 || Above.Clearance(P) < 200.0 || !Open(P)) continue;
						const FBox2D Room(P - FVector2D(330.0), P + FVector2D(330.0));
						if (Occupied.ContainsByPredicate([&](const FBox2D& O) { return Room.Intersect(O); })) continue;
						if (!Off(AllWays, P, 250.0)) continue;
						if (Chance < 0.43f) Tree(Secs, T, P, 0.55f + 0.5f * Hash01(X, Y, 94));
						else
						{
							const FQuat Turn(FVector::UpVector, Hash01(X, Y, 95) * PI);
							MRMeshKit::Box(Secs[Bark], At3(T, P, 95.f), Turn, FVector(120, 90, 115));
							MRMeshKit::Box(Secs[PropMetal], At3(T, P, 214.f), Turn, FVector(132, 102, 5));
						}
						++Garden;
					}
			if (Homes) UE_LOG(LogManchesterRide, Log, TEXT("Filled cell %d,%d: %d homes beside %d mapped buildings, %d garden trees and sheds"), Cell.X, Cell.Y, Homes, Mapped.Num(), Garden);
		}
		const bool Race = Cell==FIntPoint(-120,-11);
		if (Race || Cell==FIntPoint(84,-30))
		{
			const FVector2D Hub((Cell.X+0.5)*CellSizeCm,(Cell.Y+0.5)*CellSizeCm);
			TArray<FVector2D> Loop;
			for (int32 Step=0; Step<=96; ++Step)
			{
				const double Angle=Step*2.0*PI/96;
				Loop.Add(Hub+FVector2D(9400*FMath::Cos(Angle),6600*FMath::Sin(Angle)+1100*FMath::Sin(3*Angle)));
			}
			if (Race)
			{
				Ribbon(Secs[MinorRoad],Loop,{},10.f,5.f,T);
				AddMapLine(MapLines,Loop,AMRGeoWorld::EMapLine::MinorRoad);
				for (double Edge : {-460.,460.}) Ribbon(Secs[MarkWhite],OffsetLine(Loop,Edge),{},0.2f,8.f,T);
				Ribbon(Secs[MarkWhite],{Hub+FVector2D(8900,0),Hub+FVector2D(9900,0)}, {},0.7f,9.f,T);
			}
			else
			{
				// East park. Stream the entire circuit with its hub (furthest turn 360 m).
				// Build a continuous shoulder on each side of the riding surface.
				auto Trail = [&](const TArray<FVector2D>& Path, const TArray<double>& Lift,
					const TArray<double>& Bank, double Half)
				{
					FVector Prev[9];
					for (int32 I=0; I<Path.Num(); ++I)
					{
						const FVector2D Tangent=(Path[FMath::Min(I+1,Path.Num()-1)]-Path[FMath::Max(I-1,0)]).GetSafeNormal();
						const FVector2D Right(Tangent.Y,-Tangent.X);
						FVector Row[9];
						for (int32 K=0; K<9; ++K)
						{
							const double U=(K-4)*.25;
							const FVector2D Q=Path[I]+Right*(U*Half);
							const double Shoulder=FMath::SmoothStep(0.,.5,1.-FMath::Abs(U));
							const double Z=GroundAt(T,Q.X,Q.Y)+3.+Shoulder*(5.+Lift[I]+Bank[I]*FMath::Square(U+.5));
							Row[K]=FVector(Q,Z);
							if (I && K)
							{
								FSec& Surface=Secs[K==1 || K==8 ? Gravel : DirtPath];
								Tri(Surface,Prev[K-1],Prev[K],Row[K],FVector::UpVector);
								Tri(Surface,Prev[K-1],Row[K],Row[K-1],FVector::UpVector);
							}
						}
						for (int32 K=0; K<9; ++K) Prev[K]=Row[K];
					}
					AddMapLine(MapLines,Path,AMRGeoWorld::EMapLine::MinorRoad);
				};
				// Two straights, broad 90 m radius banked turns. The circuit clears the stream.
				TArray<FVector2D> Circuit;
				TArray<double> Elev, Banking;
				auto Sample=[&](double X,double Y,double H,double B){
					Circuit.Add(Hub+FVector2D(X,Y)); Elev.Add(H); Banking.Add(B);
				};
				for (int32 Side : {1,-1})
				{
					for(int32 I=0; I<500; ++I)
					{
						const double X=I*50.;
						const double Wave=Side>0 ? 48.*FMath::Square(FMath::Sin(X*PI/1250.)) : 0.;
						Sample(Side>0 ? X-25000. : -X,-Side*9000.,Wave,0.);
					}
					for(int32 I=0; I<240; ++I)
					{
						const double A=I*PI/240.;
						Sample((Side>0 ? 0. : -25000.)+Side*9000.*FMath::Sin(A),-Side*9000.*FMath::Cos(A),
							0.,175.*FMath::SmoothStep(0.,.45,FMath::Sin(A)));
					}
				}
				Sample(-25000.,-9000.,0.,0.);
				Trail(Circuit,Elev,Banking,900.);
				// Parallel progression lanes: rollers, short tables, long tables, paired lips.
				for(int32 Lane=0; Lane<4; ++Lane)
				{
					TArray<FVector2D> Line;
					TArray<double> Heights,Flat;
					const double Period=Lane==0 ? 1200. : Lane==1 ? 2400. : 4000.;
					for(int32 I=0; I<=560; ++I)
					{
						const double X=I*50.;
						const double U=FMath::Fmod(X,Period)/Period;
						const double Fade=FMath::SmoothStep(0.,2200.,FMath::Min(X,28000.-X));
						double H=0.;
						if(Lane==0) H=55.*FMath::Square(FMath::Sin(PI*U));
						else if(Lane<3) H=(Lane==1 ? 115. : 230.)*FMath::SmoothStep(.08,.38,U)*FMath::SmoothStep(.05,.39,1.-U);
						else H=285.*FMath::SmoothStep(.02,.32,U)*FMath::SmoothStep(.04,.32,1.-U)
							*(1.-.68*FMath::Square(FMath::Max(0.,1.-FMath::Square((U-.5)/.18))));
						const double Y=Lane<2 ? -6400.+Lane*2650. : 3750.+(Lane-2)*2650.;
						Line.Add(Hub+FVector2D(X-25500.,Y));
						Heights.Add(H*Fade); Flat.Add(0.);
					}
					Trail(Line,Heights,Flat,1100.);
				}
				FDirtTrails{ Secs, T, Hub, MapLines }.Build();
				// Gravel staging area and return paths around the retained skate plaza.
				for(double X : {-26600.,3600.})
					Ribbon(Secs[Gravel],{Hub+FVector2D(X,-8850),Hub+FVector2D(X,8850)}, {},14.f,6.f,T);
				Ribbon(Secs[Gravel],{Hub+FVector2D(-26600,0),Hub+FVector2D(-9200,0)}, {},8.f,7.f,T);
				Ribbon(Secs[Paving],{Hub-FVector2D(9200,0),Hub+FVector2D(6500,0)}, {},46.f,5.f,T);
				for (int32 Lane=-1; Lane<=1; ++Lane)
				{
					TArray<FVector2D> Run;
					TArray<float> Heights;
					for (int32 J=-24; J<=24; ++J)
					{
						const FVector2D Q=Hub+FVector2D(J*250,Lane*1350);
						Run.Add(Q);
						Heights.Add(10.f+(150.f+Lane*45.f)*FMath::Max(0.f,1.f-FMath::Abs(FMath::Abs(J)-12)/4.f));
					}
					Ribbon(Secs[Paving],Run,Heights,7.f,0.f,T,true);
				}
			}
		}
		// Stadiums: built once, by the cell that contains the pitch centre.
		for (const FStadium& St : Stadiums)
		{
			if (FMath::FloorToInt(St.C.X / CellSizeCm) == Cell.X && FMath::FloorToInt(St.C.Y / CellSizeCm) == Cell.Y) BuildStadium(Secs, T, St);
		}

		// Street furniture from OSM nodes, aligned to the nearest carriageway.
		TArray<FVector> LampLights;
		for (const TPair<FVector2D, FVector2D>& L : LampSpots)
			if (Carriage.Clearance(L.Key) >= 40.0 && Above.Clearance(L.Key) >= 100.0 && Passing.Clearance(L.Key) >= 100.0) LampLights.Add(StreetLamp(Secs, T, L.Key, L.Value)); // never in a side street's mouth
		// Signals stand at the stop lines worked out by the pipeline, on the driver's left. One-way
		// roads get a second post on the right.
		TArray<AMRGeoWorld::FSignalHead> SignalHeads;
		int32 BoxCount = 0;
		const TSharedPtr<const FMRSignals> Signals = FMRSignals::Get();
		if (Signals)
		{
			TArray<int32> Here;
			TArray<FMRSignals::FBox> Boxes;
			Signals->BoxesIn.MultiFind(Cell, Boxes);
			for (const FMRSignals::FBox& Box : Boxes) BoxCount += BoxJunction(Secs, T, Box, RoadSegs);
			Signals->StopsIn.MultiFind(Cell, Here);
			Here.Sort(); // the map's order is not stable between runs
			for (const int32 Index : Here)
			{
				const FMRSignals::FStop& Stop = Signals->Stops[Index];
				FVector2D Along(1, 0), Closest = Stop.P;
				const FRoadSeg* Seg = nullptr;
				if (!NearestRoad(RoadSegs, Stop.P, 400.0, Along, Closest, Seg)) continue;
				const FVector2D Left(Stop.Dir.Y, -Stop.Dir.X);
				const FVector2D LineEnd = Stop.P + Left * (Seg->HalfW - 20.f), LineStart = Stop.P - Left * (Stop.bOneWay ? Seg->HalfW - 20.f : -15.f);
				Ribbon(Secs[MarkWhite], { LineStart, LineEnd }, TArray<float>(), 0.3f, Seg->Z + 3.f, T);
				// Where the kerb line is inside another carriageway, slide back from the junction or further out.
				auto Place = [&](float Side)
				{
					for (const FVector2D& Spot : { FVector2D(0, 60), FVector2D(200, 60), FVector2D(450, 60), FVector2D(0, 180), FVector2D(200, 180), FVector2D(0, 320) })
					{
						const FVector2D Q = Stop.P - Stop.Dir * Spot.X + Left * (Side * (Seg->HalfW + Spot.Y));
						if (Carriage.Clearance(Q) < 30.0 || !Headroom(Q, 30.0, 450.f)) continue;
						SignalHeads.Add(SignalPost(Secs, T, Q, Stop));
						return true;
					}
					return false;
				};
				const bool bLeft = Place(1.f);
				if ((Stop.bOneWay || !bLeft) && !Place(-1.f) && !bLeft)
					UE_LOG(LogManchesterRide, Verbose, TEXT("No room for a signal post at %.0f,%.0f"), Stop.P.X, Stop.P.Y);
			}
		}
		// Nameplates and signs, on the reader's left. No-entry signs stand on both sides.
		TArray<AMRGeoWorld::FSignText> SignTexts;
		if (const TSharedPtr<const FMRSigns> Signs = FMRSigns::Get())
		{
			TArray<int32> Here;
			Signs->In.MultiFind(Cell, Here);
			Here.Sort();
			for (const int32 Index : Here)
			{
				using EKind = FMRSigns::EKind;
				const FMRSigns::FSign& Sign = Signs->Signs[Index];
				const FVector2D Left(Sign.Dir.Y, -Sign.Dir.X);
				const bool bPlate = Sign.Kind == EKind::Nameplate;
				auto Place = [&](double Side)
				{
					for (const double Out : { bPlate ? 185.0 : 50.0, bPlate ? 120.0 : 110.0 })
					{
						const FVector2D Q = Sign.P + Left * (Side * (Sign.HalfW + Out));
						if (Carriage.Clearance(Q) < (bPlate ? 90.0 : 25.0) || !Headroom(Q, 25.0, 350.f)) continue;
						const FVector2D Facing = bPlate ? Left * -Side : -Sign.Dir;
						const AMRGeoWorld::FSignText Text = SignPost(Secs, T, Q, Sign, Facing, bPlate ? Signs->Names[Sign.Name].Len() : 0);
						if (Text.Size > 0.f) SignTexts.Add(Text);
						return true;
					}
					return false;
				};
				const bool bLeft = Place(1.0);
				if (!bLeft || Sign.Kind == EKind::NoEntry) Place(-1.0);
				if (Sign.Kind == EKind::GiveWay)
				{
					FVector2D Along(1, 0), Closest = Sign.P;
					const FRoadSeg* Seg = nullptr;
					if (NearestRoad(RoadSegs, Sign.P, 100.0, Along, Closest, Seg)) GiveWayMarking(Secs, T, Sign, Seg->Z);
				}
			}
		}
		static const FStreetDetails Details;
		TArray<FVector> Vents;
		Details.Build(Cell,Secs,T,StreetDecks,Carriage,Vents);
		auto SignalControlled = [&](const FVector2D& P)
		{
			if (!Signals) return false;
			for (auto It = Signals->CrossingsIn.CreateConstKeyIterator(FMRSignals::CellOf(P)); It; ++It)
			{
				const FMRSignals::FCrossing& C = Signals->Crossings[It.Value()];
				if (C.Junction != INDEX_NONE && FVector2D::DistSquared(C.P, P) < 100.0) return true;
			}
			return false;
		};
		auto InBuilding = [&](const FVector2D& P)
		{
			return Footprints.ContainsByPredicate([&](const TPair<FBox2D, TArray<FVector2D>>& F) { return InRing(F.Value, F.Key, P); });
		};
		Canalside(Secs, T, Canals, Cell, [&](const FVector2D& P)
		{
			for (const FArea& Ar : AreaList) if (Ar.Group == Water && InRing(Ar.Ring, Ar.Bounds, P)) return true;
			return false;
		}, [&](const FVector2D& P, double Min) { return Carriage.Clearance(P) >= Min && Above.Clearance(P) >= 150.0 && !InBuilding(P); });
		const TArray<TSharedPtr<FJsonValue>>* PropsArr;
		TArray<FVector2D> Stops;
		int32 Stand = 0;
		if (Root->TryGetArrayField(TEXT("props"), PropsArr))
		{
			for (const TSharedPtr<FJsonValue>& V : *PropsArr)
			{
				FString Type;
				const TArray<TSharedPtr<FJsonValue>>* XY;
				if (V->AsObject()->TryGetStringField(TEXT("type"), Type) && Type == TEXT("bus_stop") && V->AsObject()->TryGetArrayField(TEXT("p"), XY) && XY->Num() >= 2)
					Stops.Emplace((*XY)[0]->AsNumber(), (*XY)[1]->AsNumber());
			}
			for (const TSharedPtr<FJsonValue>& V : *PropsArr)
			{
				const TSharedPtr<FJsonObject>& Pr = V->AsObject();
				FString Type;
				if (!Pr.IsValid() || !Pr->TryGetStringField(TEXT("type"), Type)) continue;
				const TArray<TSharedPtr<FJsonValue>>* XY;
				if (!Pr->TryGetArrayField(TEXT("p"), XY) || XY->Num() < 2) continue;
				const FVector2D P((*XY)[0]->AsNumber(), (*XY)[1]->AsNumber());
				FVector2D Along(1, 0), Closest = P;
				const FRoadSeg* Seg = nullptr;
				const bool bNear = NearestRoad(RoadSegs, P, 1500.0, Along, Closest, Seg);
				const FVector2D ToRoad = bNear && !(Closest - P).IsNearlyZero() ? (Closest - P).GetSafeNormal() : FVector2D(-Along.Y, Along.X);
				// Kerbside spot: just off the carriageway edge, on the prop's side.
				const FVector2D Kerb = bNear ? Closest - ToRoad * (Seg->HalfW + 80.f) : P;
				// Nothing solid is built on a carriageway (map nodes are often placed on the road's centre line).
				auto Clear = [&](const FVector2D& Q, double Min) { return Carriage.Clearance(Q) >= Min && Headroom(Q, Min, 350.f); };
				if (Type == TEXT("street_lamp")) { if (Clear(Kerb, 40.0) && Above.Clearance(Kerb) >= 100.0 && Passing.Clearance(Kerb) >= 100.0) LampLights.Add(StreetLamp(Secs, T, Kerb, ToRoad)); }
				else if (Type == TEXT("traffic_signals"))
				{
					if (bNear && !Signals) for (const float S : { -1.f, 1.f })
					{
						const FVector2D Q = Closest + FVector2D(-Along.Y, Along.X) * (S * (Seg->HalfW + 60.f));
						if (Clear(Q, 30.0)) TrafficSignal(Secs, T, Q, FVector2D(Along.Y, -Along.X) * S);
					}
				}
				else if (Type == TEXT("bus_stop")) { const FVector2D Q = Closest - ToRoad * ((bNear ? Seg->HalfW : 0.f) + 170.f); if (Clear(Q, 90.0))
				{
					// Four or more stops close together make an interchange: long lettered stands with marked bays.
					double Nearest = 6000.0; int32 Close = 0;
					for (const FVector2D& S : Stops)
						if (const double D = FVector2D::Distance(S, P); D > 1.0 && D < 6000.0) { ++Close; Nearest = FMath::Min(Nearest, D); }
					double Half = FMath::Min(620.0, Nearest * 0.5 - 60.0);
					bool bRoom = false;
					// Buses need a carriageway: footways and cycle tracks do not count.
					FVector2D BusAlong, BusClosest;
					const FRoadSeg* Bus = nullptr;
					if (Close >= 3 && NearestRoad(StreetDecks, P, 900.0, BusAlong, BusClosest, Bus) && (BusClosest - P).IsNearlyZero()) Bus = nullptr;
					const FVector2D ToBus = Bus ? (BusClosest - P).GetSafeNormal() : ToRoad;
					const FVector2D Stop = Bus ? BusClosest - ToBus * (Bus->HalfW + 170.f) : Q;
					if (Bus && Close >= 3 && Bus->HalfW >= 140.f)
						for (; !bRoom && Half >= 260.0; Half -= bRoom ? 0.0 : 60.0) // as long as fits between buildings and side roads
						{
							bRoom = true;
							for (int32 S = -4; bRoom && S <= 4; ++S)
							{
								const FVector2D E = Stop + BusAlong * (Half * S / 4.0);
								bRoom = Clear(E, 60.0) && !InBuilding(E) && !InBuilding(E - ToBus * 80.0);
							}
						}
					if (bRoom)
					{
						BusStand(Secs, T, Stop, BusAlong, ToBus, Half, BusClosest - ToBus * (Bus->HalfW > 250.f ? Bus->HalfW * 0.5f : 0.f), FMath::Min(125.0, Bus->HalfW * (Bus->HalfW > 250.f ? 0.42 : 0.8)), Bus->Z + 4.f, Stand++);
#if WITH_EDITOR
						static const bool bLog = FParse::Param(FCommandLine::Get(), TEXT("MRLogKits"));
						const FVector2D E = Stop + ToBus * 1300.0 - BusAlong * 900.0;
						if (bLog) UE_LOG(LogTemp, Display, TEXT("Kit bus stand: -ViewCam=%.6f,%.6f,4,%.0f,-6"), 53.47936 - E.Y / 11125000.0, -2.24484 + E.X / 6625000.0, FMath::RadiansToDegrees(FMath::Atan2(Stop.Y - E.Y, Stop.X - E.X)) + 90.0);
#endif
					}
					else BusShelter(Secs, T, Q, Along, ToRoad);
				} }
				else if (Type == TEXT("crossing")) 
				{
					if (!bNear || Seg->HalfW < 250.f || Seg->HalfW > 900.f) continue;
					if (SignalControlled(P)) CrossingStuds(Secs, T, Closest, Along, Seg->HalfW, Seg->Z);
					else Zebra(Secs, T, Closest, Along, Seg->HalfW, Seg->Z);
				}
				else if (Type == TEXT("bench")) { if (Clear(P, 100.0)) Bench(Secs, T, P, Along); }
				else if (Type == TEXT("post_box")) { if (Clear(P, 40.0)) PostBox(Secs, T, P); }
				else if (Type == TEXT("telephone")) { if (Clear(P, 60.0)) PhoneBox(Secs, T, P, Along); }
				else if (Type == TEXT("bicycle_parking")) { if (Clear(P, 100.0)) CycleStands(Secs, T, P, Along); }
			}
		}

		// Trees: dense in woodland, scattered in parks and greens, kept off roads and paths.
		{
			const double X0 = Cell.X * static_cast<double>(CellSizeCm), Y0 = Cell.Y * static_cast<double>(CellSizeCm);
			int32 Trees = 0;
			constexpr int32 MaxTrees = 450;
			for (const FArea& Ar : AreaList)
			{
				const bool bWood = Ar.Group == Woodland;
				const bool bPark = Ar.Group == Grass && Ar.Priority == 3 && !Ar.bScrub;
				if (!bWood && !bPark) continue;
				const double Step = bWood ? 900.0 : 1700.0;
				const float Chance = bWood ? 0.85f : 0.35f;
				const double Ax = FMath::Max(Ar.Bounds.Min.X, X0), Bx = FMath::Min(Ar.Bounds.Max.X, X0 + CellSizeCm);
				const double Ay = FMath::Max(Ar.Bounds.Min.Y, Y0), By = FMath::Min(Ar.Bounds.Max.Y, Y0 + CellSizeCm);
				for (double Y = FMath::FloorToDouble(Ay / Step) * Step; Y < By && Trees < MaxTrees; Y += Step)
					for (double X = FMath::FloorToDouble(Ax / Step) * Step; X < Bx && Trees < MaxTrees; X += Step)
					{
						if (Hash01(X, Y, 3) > Chance) continue;
						const FVector2D P(X + (Hash01(X, Y, 5) - 0.5) * Step * 0.8, Y + (Hash01(X, Y, 6) - 0.5) * Step * 0.8);
						if (P.X < X0 || P.X >= X0 + CellSizeCm || P.Y < Y0 || P.Y >= Y0 + CellSizeCm) continue; // each tree belongs to one cell
						if (!InRing(Ar.Ring, Ar.Bounds, P)) continue;
						if (!Off(AllWays, P, 250.0)) continue;
						Tree(Secs, T, P, bWood ? 1.f : 1.15f);
						++Trees;
					}
			}
		}

		// Countryside: hedges round the fields, with a tree here and there; scrub and boulders on open land nobody mapped.
		{
			const double X0 = Cell.X * static_cast<double>(CellSizeCm), Y0 = Cell.Y * static_cast<double>(CellSizeCm);
			// The dirt park's trails reach 800 m from its hub and plant their own trees; the race loop is 100 m across.
			const FVector2D Mid(X0 + CellSizeCm * 0.5, Y0 + CellSizeCm * 0.5), Park(84.5 * CellSizeCm, -29.5 * CellSizeCm), RaceHub(-119.5 * CellSizeCm, -10.5 * CellSizeCm);
			const bool bTrails = FVector2D::Distance(Mid, Park) < 100000.0 || FVector2D::Distance(Mid, RaceHub) < 20000.0;
			auto OffRoad = [&](const FVector2D& P, double Room)
			{
				if (bTrails && (FVector2D::Distance(P, Park) < 82000.0 || FVector2D::Distance(P, RaceHub) < 12500.0)) return false;
				return Off(Tracks, P, Room) && Off(AllWays, P, Room);
			};
			int32 Hedges = 0;
			for (const FArea& Ar : AreaList)
			{
				if (Ar.Group != Grass || Ar.Priority != 2) continue;
				for (int32 i = 0; i < Ar.Ring.Num(); ++i)
				{
					const FVector2D A = Ar.Ring[i], B = Ar.Ring[(i + 1) % Ar.Ring.Num()];
					// Outlines are clipped at the cell edge; that side is not the edge of a field.
					auto OnRim = [&](double U, double V, double From) { return FMath::Abs(U - V) < 2.0 && (FMath::Abs(U - From) < 2.0 || FMath::Abs(U - From - CellSizeCm) < 2.0); };
					if (OnRim(A.X, B.X, X0) || OnRim(A.Y, B.Y, Y0)) continue;
					const double Len = FVector2D::Distance(A, B);
					const int32 N = FMath::Max(1, FMath::RoundToInt32(Len / 900.0));
					for (int32 k = 0; k < N && Hedges < 420; ++k)
					{
						const FVector2D P = FMath::Lerp(A, B, double(k) / N), Q = FMath::Lerp(A, B, double(k + 1) / N), M = (P + Q) * 0.5;
						if (Hash01(M.X, M.Y, 61) < 0.07f || !OffRoad(P, 170.0) || !OffRoad(M, 170.0) || !OffRoad(Q, 170.0)) continue; // a gap or a gate
						const float High = 115.f + 55.f * Hash01(M.X, M.Y, 62);
						MRMeshKit::Bar(Secs[Foliage], At3(T, P, High * 0.5f - 12.f), At3(T, Q, High * 0.5f - 12.f), 95.f + 40.f * Hash01(M.X, M.Y, 63), High);
						if (Hash01(M.X, M.Y, 64) < 0.09f && OffRoad(M, 400.0)) Tree(Secs, T, M, 1.05f);
						++Hedges;
					}
				}
			}
			{
				const bool bFar = FVector2D(X0, Y0).SizeSquared() > FMath::Square(300000.0);
				int32 Wild = 0;
				for (double Y = Y0 + 600.0; Y < Y0 + CellSizeCm && Wild < 260; Y += 1250.0)
					for (double X = X0 + 600.0; X < X0 + CellSizeCm && Wild < 260; X += 1250.0)
					{
						const FVector2D P(X + (Hash01(X, Y, 65) - 0.5) * 900.0, Y + (Hash01(X, Y, 66) - 0.5) * 900.0);
						const float Pick = Hash01(X, Y, 67);
						if (Pick > 0.62f || Carriage.Clearance(P) < 390.0 || Above.Clearance(P) < 200.0 || !OffRoad(P, 300.0) || InStadium(P)) continue;
						const FArea* On = AreaList.FindByPredicate([&](const FArea& Ar) { return InRing(Ar.Ring, Ar.Bounds, P); });
						if (On ? !On->bScrub : !bFar || Hash01(X, Y, 69) > 0.35f) continue; // thick on the heath, thin on plain grass
						const FBox2D Room(P - FVector2D(900.0), P + FVector2D(900.0));
						if (Footprints.ContainsByPredicate([&](const TPair<FBox2D, TArray<FVector2D>>& F) { return Room.Intersect(F.Key); })) continue;
						const float Size = Hash01(X, Y, 68);
						if (Pick < 0.14f) Tree(Secs, T, P, 0.75f + 0.4f * Size);
						else if (Pick < 0.4f) MRMeshKit::Ellipsoid(Secs[Foliage], At3(T, P, 20.f), FVector(90 + 90 * Size, 80 + 70 * Size, 55 + 60 * Size), FQuat(FVector::UpVector, Size * PI), 8, 5);
						else MRMeshKit::Ellipsoid(Secs[PropConcrete], At3(T, P, 5.f), FVector(45 + 75 * Size, 40 + 50 * Size, 30 + 45 * Size), FQuat(FVector::UpVector, Size * PI), 6, 4);
						++Wild;
					}
			}
		}

		TSharedPtr<AMRGeoWorld::FCellBuild> Out = MakeShared<AMRGeoWorld::FCellBuild>();
		Out->Cell = Cell;
		if (PlatformCount || LaneCount)
			UE_LOG(LogManchesterRide,Log,TEXT("Transit cell %d,%d: %d platforms, %d bus lane pieces"),Cell.X,Cell.Y,PlatformCount,LaneCount);
		Out->MapLines = MoveTemp(MapLines);
		Out->LampLights = MoveTemp(LampLights);
		Out->Vents = MoveTemp(Vents); Out->BoxJunctions = BoxCount; Out->Sunk = MoveTemp(Sunk);
		Out->Signals = MoveTemp(SignalHeads);
		Out->SignTexts = MoveTemp(SignTexts);
		const FVector2D CellMid((Cell.X + 0.5) * CellSizeCm, (Cell.Y + 0.5) * CellSizeCm);
		for (int32 G = 0; G < Count; ++G)
		{
			// Filter in the worker, before splitting sections. Chaos cooks single-precision vertices.
			auto& Indices = Secs[G].T;
			const auto& Points = Secs[G].V;
			int32 WriteIndex = 0;
			for (int32 ReadIndex = 0; ReadIndex + 2 < Indices.Num(); ReadIndex += 3)
			{
				const int32 A = Indices[ReadIndex], B = Indices[ReadIndex+1], C = Indices[ReadIndex+2];
				if (!Points.IsValidIndex(A) || !Points.IsValidIndex(B) || !Points.IsValidIndex(C)) continue;
				const FVector3f P0(Points[A]), P1(Points[B]), P2(Points[C]);
				const float AreaSquared = FVector3f::CrossProduct(P1-P0, P2-P0).SizeSquared();
				if (!FMath::IsFinite(AreaSquared) || AreaSquared <= UE_SMALL_NUMBER) continue;
				Indices[WriteIndex++] = A;
				Indices[WriteIndex++] = B;
				Indices[WriteIndex++] = C;
			}
			Indices.SetNum(WriteIndex, EAllowShrinking::No);
			if (!WriteIndex) continue;
			if (!CastsShadow(G))
			{
				AMRGeoWorld::FSection S;
				S.Verts = MoveTemp(Secs[G].V);
				S.Tris = MoveTemp(Secs[G].T);
				S.Colors = MoveTemp(Secs[G].C);
				S.Group = G;
				Out->Sections.Add(MoveTemp(S));
				continue;
			}
			// Shadow casters are split into 3 x 3 pieces (~85 m): one cell-wide non-Nanite caster per group
			// overflows the virtual shadow map marking queue, and smaller pieces also finish in smaller steps.
			PadWindows(Secs[G], WorldWindows);
			const FSec& Src = Secs[G];
			const bool bColours = Src.C.Num() == Src.V.Num(), bWindows = Src.W.Num() == Src.V.Num();
			AMRGeoWorld::FSection Q[9];
			TArray<int32> Remap[9];
			for (int32 q = 0; q < 9; ++q) { Remap[q].Init(INDEX_NONE, Src.V.Num()); Q[q].Group = G; }
			for (int32 i = 0; i + 2 < Src.T.Num(); i += 3)
			{
				const FVector C = (Src.V[Src.T[i]] + Src.V[Src.T[i + 1]] + Src.V[Src.T[i + 2]]) / 3.0;
				const int32 qx = FMath::Clamp(FMath::FloorToInt((C.X - CellMid.X) / (CellSizeCm / 3.0) + 1.5), 0, 2), qy = FMath::Clamp(FMath::FloorToInt((C.Y - CellMid.Y) / (CellSizeCm / 3.0) + 1.5), 0, 2);
				const int32 q = qx + qy * 3;
				for (int32 k = 0; k < 3; ++k)
				{
					const int32 Vi = Src.T[i + k];
					if (Remap[q][Vi] == INDEX_NONE)
					{
						Remap[q][Vi] = Q[q].Verts.Num();
						Q[q].Verts.Add(Src.V[Vi]);
						if (bColours) Q[q].Colors.Add(Src.C[Vi]);
						if (bWindows) Q[q].Windows.Add(Src.W[Vi]);
					}
					Q[q].Tris.Add(Remap[q][Vi]);
				}
			}
			for (int32 q = 0; q < 9; ++q) if (Q[q].Tris.Num() > 0) Out->Sections.Add(MoveTemp(Q[q]));
		}
		const TArray<TSharedPtr<FJsonValue>>* PlacesArr;
		if (Root->TryGetArrayField(TEXT("places"), PlacesArr))
		{
			for (const TSharedPtr<FJsonValue>& V : *PlacesArr)
			{
				const TSharedPtr<FJsonObject>& P = V->AsObject();
				FString Name;
				if (!P->TryGetStringField(TEXT("name"), Name)) continue;
				const TArray<TSharedPtr<FJsonValue>>& XY = P->GetArrayField(TEXT("p"));
				if (XY.Num() >= 2) Out->Places.Add({ Name, FVector(XY[0]->AsNumber(), XY[1]->AsNumber(), GroundAt(T, XY[0]->AsNumber(), XY[1]->AsNumber())) });
			}
		}
		return Out;
	}
}

// ------------------------------------------------------------------ terrain

bool FMRTerrain::Load(const FString& Path)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 32) return false;
	if (FMemory::Memcmp(Bytes.GetData(), "MRTR", 4) != 0) return false;
	auto I32 = [&](int32 Off) { int32 V; FMemory::Memcpy(&V, Bytes.GetData() + Off, 4); return V; }; // file is little-endian, as are all our targets
	if (I32(4) != 1) return false;
	MinX = I32(8); MinY = I32(12); SpacingCm = I32(16); NX = I32(20); NY = I32(24);
	FMemory::Memcpy(&BaseHeightM, Bytes.GetData() + 28, 4);
	const int64 Count = static_cast<int64>(NX) * NY;
	if (NX < 2 || NY < 2 || SpacingCm <= 0 || Bytes.Num() < 32 + Count * 2) return false;
	Heights.SetNumUninitialized(Count);
	FMemory::Memcpy(Heights.GetData(), Bytes.GetData() + 32, Count * 2);
	return true;
}

float FMRTerrain::SampleRaw(double X, double Y) const
{
	const double GX = (X - MinX) / SpacingCm, GY = (Y - MinY) / SpacingCm;
	const int32 X0 = FMath::FloorToInt(GX), Y0 = FMath::FloorToInt(GY);
	const float FX = static_cast<float>(GX - X0), FY = static_cast<float>(GY - Y0);
	auto At = [this](int32 IX, int32 IY) { return Heights[FMath::Clamp(IY, 0, NY - 1) * NX + FMath::Clamp(IX, 0, NX - 1)] * 10.f; }; // dm -> cm
	return FMath::Lerp(FMath::Lerp(At(X0, Y0), At(X0 + 1, Y0), FX), FMath::Lerp(At(X0, Y0 + 1), At(X0 + 1, Y0 + 1), FX), FY);
}

float FMRTerrain::GroundZ(double X, double Y) const
{
	// Exactly the triangles BuildCell emits: lattice-aligned squares split on the (i+1,j)-(i,j+1) diagonal.
	const double I = FMath::FloorToDouble(X / LatticeCm), J = FMath::FloorToDouble(Y / LatticeCm);
	const double X0 = I * LatticeCm, Y0 = J * LatticeCm;
	const float FX = static_cast<float>((X - X0) / LatticeCm), FY = static_cast<float>((Y - Y0) / LatticeCm);
	const int32 Li = static_cast<int32>(I), Lj = static_cast<int32>(J);
	const float A = LatticeZ(Li, Lj), B = LatticeZ(Li + 1, Lj), C = LatticeZ(Li, Lj + 1);
	if (FX + FY <= 1.f) return A + (B - A) * FX + (C - A) * FY;
	const float D = LatticeZ(Li + 1, Lj + 1);
	return D + (C - D) * (1.f - FX) + (B - D) * (1.f - FY);
}

float FMRTerrain::LatticeZ(int32 I, int32 J) const
{
	const float Z = SampleRaw(I * LatticeCm, J * LatticeCm);
	const TArray<int16>* Block = Earthworks.Num() ? Earthworks.Find(FIntPoint(I >> 5, J >> 5)) : nullptr;
	return Block ? Z + (*Block)[(J & 31) * 32 + (I & 31)] : Z;
}

bool FMRTerrain::LoadEarthworks(const FString& Path)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 12 || FMemory::Memcmp(Bytes.GetData(), "MREW", 4) != 0) return false;
	auto I32 = [&](int64 Off) { int32 V; FMemory::Memcpy(&V, Bytes.GetData() + Off, 4); return V; };
	const int64 Num = I32(8);
	if (I32(4) != 1 || Num < 0 || Bytes.Num() != 12 + Num * 12) return false;
	for (int64 k = 0; k < Num; ++k)
	{
		const int32 I = I32(12 + k * 12), J = I32(16 + k * 12);
		TArray<int16>& Block = Earthworks.FindOrAdd(FIntPoint(I >> 5, J >> 5));
		if (Block.IsEmpty()) Block.SetNumZeroed(32 * 32);
		Block[(J & 31) * 32 + (I & 31)] = static_cast<int16>(FMath::Clamp(I32(20 + k * 12), -2000, 32000));
	}
	return true;
}

TSharedPtr<const FMRTerrain> AMRGeoWorld::GetTerrain()
{
	check(IsInGameThread());
	static TSharedPtr<const FMRTerrain> Cached;
	static bool bTried = false;
	if (!bTried)
	{
		bTried = true;
		TSharedPtr<FMRTerrain> T = MakeShared<FMRTerrain>();
		const FString Path = FPaths::Combine(GeoDataDir(), TEXT("terrain.bin"));
		if (T->Load(Path))
		{
			if (!T->LoadEarthworks(FPaths::Combine(GeoDataDir(), TEXT("earthworks.bin"))))
				UE_LOG(LogManchesterRide, Warning, TEXT("Terrain: earthworks.bin missing or damaged; bridge approaches will stand on walls (run Tools/geo_pipeline/raise_bridges.mjs)"));
			Cached = T;
			UE_LOG(LogManchesterRide, Log, TEXT("Terrain: %d x %d samples @ %d m, origin %.1f m above sea level"), T->NX, T->NY, T->SpacingCm / 100, T->BaseHeightM);
		}
		else
		{
			UE_LOG(LogManchesterRide, Warning, TEXT("Terrain: %s missing or invalid; the world will be flat (run Tools/geo_pipeline/fetch_terrain.mjs)"), *Path);
		}
	}
	return Cached;
}

bool AMRGeoWorld::GetGroundHeight(double X, double Y, float& OutZ)
{
	const TSharedPtr<const FMRTerrain> T = GetTerrain();
	if (!T) return false;
	OutZ = T->GroundZ(X, Y);
	return true;
}

bool AMRGeoWorld::IsGroundReadyAt(const FVector& Location) const
{
	const FLoadedCell* L = Loaded.Find(FIntPoint(FMath::FloorToInt(Location.X / CellSizeCm), FMath::FloorToInt(Location.Y / CellSizeCm)));
	return L && L->bGroundReady;
}

bool AMRGeoWorld::IsBelowStreet(const FVector& Location) const
{
	const FVector2D P(Location);
	const FIntPoint At(FMath::FloorToInt(P.X / CellSizeCm), FMath::FloorToInt(P.Y / CellSizeCm));
	for (int32 Dy = -1; Dy <= 1; ++Dy) // a piece is kept by the cell its first point is in
		for (int32 Dx = -1; Dx <= 1; ++Dx)
			if (const FLoadedCell* L = Loaded.Find(At + FIntPoint(Dx, Dy)))
				for (const FBox2D& B : L->Sunk) if (B.IsInside(P)) return true;
	return false;
}

AMRGeoWorld* AMRGeoWorld::Find(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!W) return nullptr;
	for (TActorIterator<AMRGeoWorld> It(W); It; ++It) return *It;
	return nullptr;
}

// ------------------------------------------------------------------ actor

AMRGeoWorld::AMRGeoWorld()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Tags.Add(TEXT("MRGround"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	BaseMaterial = MatFinder.Object;
	// Created by Tools/make_materials.bat; the flat BasicShapeMaterial is the fallback.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> GroundFinder(TEXT("/Game/MR/Materials/M_MRGround.M_MRGround"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FacadeFinder(TEXT("/Game/MR/Materials/M_MRFacade.M_MRFacade"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SurfaceFinder(TEXT("/Game/MR/Materials/M_MRSurface.M_MRSurface"));
	GroundMaterial = GroundFinder.Succeeded() ? GroundFinder.Object : BaseMaterial;
	FacadeMaterial = FacadeFinder.Succeeded() ? FacadeFinder.Object : BaseMaterial;
	SurfaceMaterial = SurfaceFinder.Succeeded() ? SurfaceFinder.Object : BaseMaterial;
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FoliageFinder(TEXT("/Game/MR/Materials/M_MRFoliage.M_MRFoliage"));
	FoliageMaterial = FoliageFinder.Succeeded() ? FoliageFinder.Object : nullptr;
}

FString AMRGeoWorld::GeoDataDir()
{
	return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("GeoData"));
}

bool AMRGeoWorld::HasGeoData()
{
	return IFileManager::Get().FileExists(*FPaths::Combine(GeoDataDir(), TEXT("manifest.json")));
}

void AMRGeoWorld::BeginPlay()
{
	Super::BeginPlay();
	if (!IsRunningDedicatedServer())
	{
		GetWorld()->SpawnActor<AMRCitySpots>();
		GetWorld()->SpawnActor<AMRGarage>();
	}
	bAlive = MakeShared<TAtomic<bool>>(true);
	Ready = MakeShared<FReadyQueue>();
	GConfig->GetBool(TEXT("/Script/ManchesterRide.MRGeoWorld"), TEXT("bFlipWinding"), GeoBuild::GFlipWinding, GGameIni);

	SurfaceMaterials.SetNum(static_cast<int32>(ESurface::Count));
	for (int32 i = 0; i < SurfaceMaterials.Num(); ++i)
	{
		UPhysicalMaterial* PM = NewObject<UPhysicalMaterial>(this);
		PM->SurfaceType = static_cast<EPhysicalSurface>(static_cast<int32>(SurfaceType1) + i);
		SurfaceMaterials[i] = PM;
	}
	GroupMaterials.SetNum(GeoBuild::Count);
	for (int32 G = 0; G < GeoBuild::Count; ++G)
	{
		using namespace GeoBuild;
		const bool bTree = (G == Foliage || G == Bark) && FoliageMaterial;
		UMaterialInterface* Parent = bTree ? FoliageMaterial.Get() : G <= Rail ? GroundMaterial.Get() : G >= Brick ? FacadeMaterial.Get() : SurfaceMaterial.Get();
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Parent ? Parent : BaseMaterial.Get(), this);
		MID->SetVectorParameterValue(TEXT("Color"), Groups[G].Color);
		if (G <= Rail)
		{
			// Photo texture per surface (M_MRGround Tex): 0 asphalt, 1 worn asphalt, 2 concrete flags, 3 setts,
			// 4 grass, 5 woodland floor, 6 dirt, 7 gravel / ballast, 8 water. Set 0 has yellow American
			// lane lines in the photo, so British roads use 1.
			static const float Pattern[] = { 2, 1, 1, 2, 1, 3, 7, 6, 4, 5, 8, 7 };
			static const float Rough[] = { 0.85f, 0.72f, 0.75f, 0.8f, 0.7f, 0.65f, 0.9f, 0.95f, 0.95f, 0.95f, 0.08f, 0.9f };
			MID->SetScalarParameterValue(TEXT("Tex"), Pattern[G]);
			MID->SetScalarParameterValue(TEXT("Roughness"), Rough[G]);
		}
		else if (G >= Brick)
		{
			// Glass share, storey height and window bay width per building type.
			const float GlassShare = G == GeoBuild::Glass ? 0.9f : G == Stone ? 0.2f : 0.f;
			MID->SetScalarParameterValue(TEXT("Glass"), GlassShare);
			// Wall photo texture: 0 red brick, 1 sandstone (render on pale buildings), 2 concrete, 3 corrugated steel.
			MID->SetScalarParameterValue(TEXT("Wall"), G == Brick ? 0.f : G == Stone ? 1.f : G == GeoBuild::Glass ? 2.f : 3.f);
			MID->SetScalarParameterValue(TEXT("FloorHeight"), FloorHeight(G));
			MID->SetScalarParameterValue(TEXT("BaySpacing"), BaySpacing(G));
			NightFacades.Add(MID);
		}
		else if (bTree)
		{
			MID->SetScalarParameterValue(TEXT("Pattern"), G == Bark ? 1.f : 0.f);
		}
		else
		{
			const bool bMetal = G == PropMetal || G == Ironwork;
			MID->SetScalarParameterValue(TEXT("Metallic"), bMetal ? 0.6f : 0.f);
			MID->SetScalarParameterValue(TEXT("Roughness"), G == PropGlass ? 0.05f : G == PropRed ? 0.35f : bMetal ? 0.45f : G <= MarkYellow ? 0.6f : 0.85f);
			if (G == LampHead) NightLamps.Add(MID);
		}
		GroupMaterials[G] = MID;
	}
	UpdateNightLighting();

	FString ManifestText;
	if (FFileHelper::LoadFileToString(ManifestText, *FPaths::Combine(GeoDataDir(), TEXT("manifest.json"))))
	{
		TSharedPtr<FJsonObject> M;
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ManifestText), M) && M.IsValid())
		{
			CellSizeCm = static_cast<float>(M->GetNumberField(TEXT("cellSizeM")) * 100.0);
			UE_LOG(LogManchesterRide, Log, TEXT("Geo world: %d cells of %.0f m"), static_cast<int32>(M->GetNumberField(TEXT("cellCount"))), CellSizeCm / 100.f);
		}
	}
	GetTerrain();

	// Build the ground under the spawn point (3 x 3 cells) synchronously, so the first rider
	// never spawns over a cell whose collision doesn't exist yet.
	if (!IsRunningDedicatedServer())
	{
		FMRRouteGraph::Get(); // starts loading alongside the first cells
		const FVector S = GetSpawnTransform(0).GetLocation();
		const FIntPoint C(FMath::FloorToInt(S.X / CellSizeCm), FMath::FloorToInt(S.Y / CellSizeCm));
		for (int32 DY = -1; DY <= 1; ++DY)
			for (int32 DX = -1; DX <= 1; ++DX) RequestCell(C + FIntPoint(DX, DY), true);
	}
	UpdateStreaming();
}

void AMRGeoWorld::EndPlay(const EEndPlayReason::Type Reason)
{
	if (bAlive) *bAlive = false; // in-flight worker results are dropped
	Super::EndPlay(Reason);
}

FTransform AMRGeoWorld::GetSpawnTransform(int32 PlayerIndex) const
{
	// Piccadilly Gardens (53.48099 N, 2.23697 W) = 522 m E, 181 m N of the Town Hall origin.
	FVector Base(52248.f - (PlayerIndex % 6) * 400.f, -18144.f + (PlayerIndex / 6) * 400.f, 0.f);
	// -StartLatLon=53.4420,-2.2770 starts somewhere else (testing / screenshots).
	FString LatLon;
	if (FParse::Value(FCommandLine::Get(), TEXT("StartLatLon="), LatLon, false)) // false: keep the comma
	{
		FString A, B;
		if (LatLon.Split(TEXT(","), &A, &B))
		{
			double X = 0, Y = 0;
			MRGeo::LocalToUnreal(MRGeo::ToLocal(MRGeo::FLatLon{ FCString::Atod(*A), FCString::Atod(*B) }), X, Y);
			Base.X = static_cast<float>(X) - (PlayerIndex % 6) * 400.f;
			Base.Y = static_cast<float>(Y) + (PlayerIndex / 6) * 400.f;
		}
	}
	float GroundZ = 0.f;
	GetGroundHeight(Base.X, Base.Y, GroundZ);
	Base.Z = GroundZ + 200.f;
	return FTransform(FRotator(0.f, 0.f, 0.f), Base);
}

FVector AMRGeoWorld::GetViewLocation() const
{
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (const APawn* P = PC->GetPawn()) return P->GetActorLocation();
		FVector Loc; FRotator Rot;
		PC->GetPlayerViewPoint(Loc, Rot);
		return Loc;
	}
	return GetSpawnTransform(0).GetLocation();
}

void AMRGeoWorld::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	TickCity(DeltaSeconds);
	TickSteam(DeltaSeconds);
	SignalTimer += DeltaSeconds;
	if (SignalTimer > 0.1f) { SignalTimer = 0.f; UpdateSignals(); }
	SignTextTimer += DeltaSeconds;
	if (SignTextTimer > 0.25f) { SignTextTimer = 0.f; UpdateSignTexts(); }
	StatTimer += DeltaSeconds; ++StatFrames;
	if (StatTimer > 5.f)
	{
		UE_LOG(LogManchesterRide, Verbose, TEXT("Geo stream: %.1f fps, %d cells loaded, %d pending, %d components"), StatFrames / StatTimer, Loaded.Num(), Pending.Num(), LiveComponents.Num());
		StatTimer = 0.f; StatFrames = 0;
	}
	NightTimer += DeltaSeconds;
	if (NightTimer > 2.f)
	{
		NightTimer = 0.f;
		UpdateNightLighting();
	}
	StreamTimer += DeltaSeconds;
	if (StreamTimer > 0.5f)
	{
		StreamTimer = 0.f;
		UpdateWetSurfaces();
		UpdateStreaming();
		UpdateLampPool();
	}
	// Turn worker results into components, a section at a time, within a frame budget.
	FinishPending(FPlatformTime::Seconds() + 0.006);
}

void AMRGeoWorld::UpdateStreaming()
{
	if (IsRunningDedicatedServer()) return; // no local viewer: the server needs no geometry (see header)
	const FVector View = GetViewLocation();
	const int32 R = FMath::CeilToInt(LoadRadiusCm / CellSizeCm);
	const FIntPoint Centre(FMath::FloorToInt(View.X / CellSizeCm), FMath::FloorToInt(View.Y / CellSizeCm));
	// The rider's own cell is built immediately if it's missing (e.g. after a long fast-travel), so
	// there is never a frame where the ground under them has no collision.
	if (Finishing.IsValid() && Finishing->Cell == Centre) FinishPending(0.0); // rider reached a half-finished cell: complete it now
	if (!Loaded.Contains(Centre))
	{
		Pending.Remove(Centre); // an in-flight async build of it is ignored when it lands (already loaded)
		RequestCell(Centre, true);
	}
	// Nearest cells first, so the ground ahead is ready before distant buildings.
	TArray<TPair<float, FIntPoint>> Wanted;
	for (int32 DY = -R; DY <= R; ++DY)
	{
		for (int32 DX = -R; DX <= R; ++DX)
		{
			const FIntPoint C(Centre.X + DX, Centre.Y + DY);
			const FVector2D CellCentre((C.X + 0.5f) * CellSizeCm, (C.Y + 0.5f) * CellSizeCm);
			const float D = FVector2D::Distance(CellCentre, FVector2D(View));
			if (D > LoadRadiusCm) continue;
			if (!Loaded.Contains(C) && !Pending.Contains(C)) Wanted.Add({ D, C });
		}
	}
	Wanted.Sort([](const TPair<float, FIntPoint>& A, const TPair<float, FIntPoint>& B) { return A.Key < B.Key; });
	for (const TPair<float, FIntPoint>& W : Wanted) RequestCell(W.Value);
	TArray<FIntPoint> ToUnload;
	for (const TPair<FIntPoint, FLoadedCell>& L : Loaded)
	{
		const FVector2D CellCentre((L.Key.X + 0.5f) * CellSizeCm, (L.Key.Y + 0.5f) * CellSizeCm);
		if (FVector2D::Distance(CellCentre, FVector2D(View)) > UnloadRadiusCm) ToUnload.Add(L.Key);
	}
	for (const FIntPoint& C : ToUnload) UnloadCell(C);
}

#if WITH_EDITOR
bool AMRGeoWorld::SettleStreaming(double TimeoutSeconds)
{
	const double Start = FPlatformTime::Seconds();
	UpdateStreaming();
	while (Pending.Num() || Finishing.IsValid() || !Ready->IsEmpty() || !FMRRouteGraph::Get())
	{
		if (FPlatformTime::Seconds() - Start > TimeoutSeconds) return false;
		FinishPending(FPlatformTime::Seconds() + 0.05);
		FPlatformProcess::Sleep(0.005f);
	}
	UE_LOG(LogManchesterRide, Display, TEXT("Streaming settled: %d cells in %.1f s"), Loaded.Num(), FPlatformTime::Seconds() - Start);
	return true;
}
#endif

void AMRGeoWorld::RequestCell(const FIntPoint& Cell, bool bSynchronous)
{
	const FString Path = FPaths::Combine(GeoDataDir(), FString::Printf(TEXT("cell_%d_%d.json"), Cell.X, Cell.Y));
	TSharedPtr<const FMRTerrain> Terrain = GetTerrain();
	const float Size = CellSizeCm;
	if (bSynchronous)
	{
		const double T0 = FPlatformTime::Seconds();
		TSharedPtr<FCellBuild> B = GeoBuild::BuildCell(Path, Cell, Size, Terrain);
		UE_LOG(LogManchesterRide, Verbose, TEXT("Cell %d,%d built synchronously in %.0f ms"), Cell.X, Cell.Y, (FPlatformTime::Seconds() - T0) * 1000.0);
		FinishCell(B);
		return;
	}
	Pending.Add(Cell);
	// The worker only touches the shared queue (never `this`), so the actor can be destroyed safely mid-build.
	TSharedPtr<FReadyQueue> Queue = Ready;
	TSharedPtr<TAtomic<bool>> Alive = bAlive;
	Async(EAsyncExecution::ThreadPool, [Queue, Alive, Path, Cell, Size, Terrain]()
	{
		TSharedPtr<FCellBuild> B = GeoBuild::BuildCell(Path, Cell, Size, Terrain);
		if (*Alive) Queue->Enqueue(B);
	});
}

bool AMRGeoWorld::BeginFinish(const TSharedPtr<FCellBuild>& Build)
{
	Pending.Remove(Build->Cell);
	if (Loaded.Contains(Build->Cell)) return false; // already built synchronously
	FLoadedCell& L = Loaded.FindOrAdd(Build->Cell);
	L.Places = MoveTemp(Build->Places);
	L.MapLines = MoveTemp(Build->MapLines);
	L.LampLights = MoveTemp(Build->LampLights);
	L.Vents = MoveTemp(Build->Vents); L.BoxJunctions = Build->BoxJunctions; L.Sunk = MoveTemp(Build->Sunk);
	L.Signals = MoveTemp(Build->Signals);
	L.SignTexts = MoveTemp(Build->SignTexts);
	return true;
}

void AMRGeoWorld::FinishSection(FLoadedCell& L, const FSection& S)
{
	const GeoBuild::FGroupDef& G = GeoBuild::Groups[S.Group];
	UProceduralMeshComponent* PMC = NewObject<UProceduralMeshComponent>(this);
	PMC->SetupAttachment(Root);
	// Ground, roads and paths cook collision immediately (the rider may be standing on them this frame);
	// trees, street furniture and buildings can cook in the background.
	PMC->bUseAsyncCooking = S.Group >= GeoBuild::Foliage;
	// Ground, roads, paths, grass, water and markings are near-flat sheets covering the whole cell: as
	// non-Nanite casters they flood the virtual shadow map marking queue ("Non-Nanite Marking Job Queue
	// overflow") while adding almost no visible shadow. Trees, street furniture and buildings cast
	// (in quarter-cell pieces, see BuildCell); everything receives.
	PMC->SetCastShadow(GeoBuild::CastsShadow(S.Group));
	TArray<FVector> Normals;
	Normals.Init(FVector::UpVector, S.Verts.Num());
	// Recompute per-vertex normals from the (already oriented) triangles
	for (int32 i = 0; i + 2 < S.Tris.Num(); i += 3)
	{
		const FVector& A = S.Verts[S.Tris[i]]; const FVector& B = S.Verts[S.Tris[i + 1]]; const FVector& C = S.Verts[S.Tris[i + 2]];
		FVector N = FVector::CrossProduct(B - C, A - C).GetSafeNormal();
		if (GeoBuild::GFlipWinding) N = -N;
		if (!N.IsNearlyZero()) Normals[S.Tris[i]] = Normals[S.Tris[i + 1]] = Normals[S.Tris[i + 2]] = N;
	}
	if (S.Colors.Num() == S.Verts.Num())
		PMC->CreateMeshSection(0, S.Verts, S.Tris, Normals, S.Windows, S.Colors, TArray<FProcMeshTangent>(), G.bCollide);
	else
		PMC->CreateMeshSection_LinearColor(0, S.Verts, S.Tris, Normals, S.Windows, TArray<FLinearColor>(), TArray<FProcMeshTangent>(), G.bCollide);
	PMC->SetMaterial(0, GroupMaterials[S.Group]);
	if (G.bCollide)
	{
		PMC->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		PMC->SetPhysMaterialOverride(SurfaceMaterials[static_cast<int32>(G.Surface)]);
	}
	else
	{
		PMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	if (S.Group <= GeoBuild::Rail) PMC->ComponentTags.Add(TEXT("MRGroundLayer"));
#if WITH_EDITOR
			PMC->ComponentTags.Add(FName(TEXT("MRGroup"), S.Group + 1)); // for the checks
#endif
	if (S.Group <= GeoBuild::MarkYellow) PMC->ComponentTags.Add(TEXT("MRKeepInPhoto")); // ground and road markings stay visible in photoreal mode
	if (G.bCollide) PMC->ComponentTags.Add(TEXT("MRCollide"));
	PMC->RegisterComponent();
	if (bPhotoMode) ApplyPhotoMode(PMC);
	L.Components.Add(PMC);
	LiveComponents.Add(PMC);
}

void AMRGeoWorld::ApplyPhotoMode(UProceduralMeshComponent* PMC) const
{
	// Hybrid photoreal: our crisp, photo-textured ground and road markings stay (you ride on them);
	// buildings, trees and street furniture are hidden so Google's scan shows instead, but keep their
	// collision: they stand on the same OSM footprints as the scanned buildings, so walls stay solid.
	if (!PMC) return;
	PMC->SetVisibility(!bPhotoMode || PMC->ComponentHasTag(TEXT("MRKeepInPhoto")));
}

void AMRGeoWorld::SetPhotoMode(bool bOn)
{
	if (bPhotoMode == bOn) return;
	bPhotoMode = bOn;
	for (UProceduralMeshComponent* C : LiveComponents) ApplyPhotoMode(C);
	UE_LOG(LogManchesterRide, Log, TEXT("Geo world photo mode %s"), bOn ? TEXT("on") : TEXT("off"));
}

void AMRGeoWorld::FinishCell(TSharedPtr<FCellBuild> Build)
{
	if (!BeginFinish(Build)) return;
	FLoadedCell& L = Loaded.FindChecked(Build->Cell);
	for (const FSection& S : Build->Sections) FinishSection(L, S);
	L.bGroundReady = true;
}

void AMRGeoWorld::FinishPending(double Deadline)
{
	// Sections are finished one at a time against a frame budget, so a dense cell (hundreds of trees,
	// lamps and buildings) never causes a single long frame. Sections are ordered ground first.
	while (FPlatformTime::Seconds() < Deadline || Deadline <= 0.0)
	{
		if (!Finishing.IsValid())
		{
			TSharedPtr<FCellBuild> B;
			if (!Ready->Dequeue(B)) return;
			// Ignore stale worker results after a teleport.
			const FVector2D Mid((B->Cell.X + .5) * CellSizeCm, (B->Cell.Y + .5) * CellSizeCm);
			if (FVector2D::Distance(Mid, FVector2D(GetViewLocation())) > UnloadRadiusCm)
			{
				Pending.Remove(B->Cell);
				continue;
			}
			if (!BeginFinish(B)) continue;
			Finishing = B;
			FinishingNext = 0;
		}
		FLoadedCell* L = Loaded.Find(Finishing->Cell);
		if (!L) { Finishing.Reset(); continue; } // unloaded while finishing
		if (FinishingNext >= Finishing->Sections.Num())
		{
			L->bGroundReady = true;
			Finishing.Reset();
			if (Deadline <= 0.0) return;
			continue;
		}
		const FSection& S = Finishing->Sections[FinishingNext++];
		if (GeoBuild::CastsShadow(S.Group)) L->bGroundReady = true; // all ground/road sections are in
		FinishSection(*L, S);
	}
}

void AMRGeoWorld::UnloadCell(const FIntPoint& Cell)
{
	if (FLoadedCell* L = Loaded.Find(Cell))
	{
		for (UProceduralMeshComponent* C : L->Components)
		{
			if (C) { LiveComponents.RemoveSwap(C); C->DestroyComponent(); }
		}
	}
	Loaded.Remove(Cell);
	if (Finishing.IsValid() && Finishing->Cell == Cell) Finishing.Reset();
}

float AMRGeoWorld::AppliedRoadWetness() const
{
	if (!GroupMaterials.IsValidIndex(GeoBuild::MajorRoad)) return 0;
	auto* Mat=Cast<UMaterialInstanceDynamic>(GroupMaterials[GeoBuild::MajorRoad]);
	return Mat?Mat->K2_GetScalarParameterValue(TEXT("RoadWetness")):0;
}

void AMRGeoWorld::UpdateWetSurfaces()
{
	using namespace GeoBuild;
	const auto* Env=AMRWorldEnvironment::Get(this);
	auto* PC=Cast<AMRPlayerController>(GetWorld()->GetFirstPlayerController());
	const auto* Profile=PC?PC->GetProfile():nullptr;
	if (!Env || !Profile || GroupMaterials.Num()<Count) return;
	const float Wet=Env->GetRoadWetness();
	for (auto Index:{MajorRoad,MinorRoad,CycleLane,Paving,Cobbles})
	{
		if (auto* Mat=Cast<UMaterialInstanceDynamic>(GroupMaterials[Index]))
		{
			Mat->SetScalarParameterValue(TEXT("RoadWetness"),Wet*(Index==Paving?.7f:1.f));
			Mat->SetScalarParameterValue(TEXT("PoolDetail"),Profile->WeatherDetail>=2?1.f:0.f);
		}
	}
}

void AMRGeoWorld::UpdateNightLighting()
{
	// 0 in daylight, 1 at night, easing through dusk (18:30-20:00) and dawn (6:00-7:30).
	float Night = 0.f;
	if (const AMRWorldEnvironment* Env = AMRWorldEnvironment::Get(this))
	{
		const float H = Env->GetTimeOfDayHours();
		Night = FMath::Max(1.f - FMath::SmoothStep(6.f, 7.5f, H), FMath::SmoothStep(18.5f, 20.f, H));
	}
	for (UMaterialInstanceDynamic* M : NightFacades) if (M) M->SetScalarParameterValue(TEXT("Night"), Night);
	for (UMaterialInstanceDynamic* M : NightLamps) if (M) M->SetScalarParameterValue(TEXT("Emissive"), 0.15f + Night * 12.f);
	CurrentNight = Night;
}

void AMRGeoWorld::UpdateSignals()
{
	if (IsRunningDedicatedServer()) return;
	const FVector View = GetViewLocation();
	const double Now = GetWorld()->GetTimeSeconds();
	struct FLit { const FSignalHead* Head; MRCity::ELight Light; };
	TArray<FLit> Lit;
	uint32 Hash = bPhotoMode ? 1u : 0u;
	if (!bPhotoMode) for (const TPair<FIntPoint, FLoadedCell>& C : Loaded)
		for (const FSignalHead& H : C.Value.Signals)
		{
			if (FVector::DistSquared2D(H.Lens, View) > FMath::Square(25000.0)) continue;
			const MRCity::ELight Light = MRCity::FSignalPlan{ H.Junction, H.bTwoPhase }.Light(H.Phase, Now);
			Lit.Add({ &H, Light });
			Hash += HashCombineFast(GetTypeHash(H.Lens), static_cast<uint32>(Light) + 1u); // independent of map order
		}
	LitHeads = Lit.Num();
	if (Hash == SignalHash && SignalLenses) return;
	SignalHash = Hash;
	if (!SignalLenses)
	{
		SignalLenses = NewObject<UProceduralMeshComponent>(this);
		SignalLenses->SetupAttachment(Root);
		SignalLenses->SetCastShadow(false);
		SignalLenses->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SignalLenses->RegisterComponent();
		const FLinearColor Colours[] = { { 1.f, 0.02f, 0.01f }, { 1.f, 0.3f, 0.f }, { 0.f, 0.9f, 0.35f } };
		for (int32 k = 0; k < 3; ++k)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(SurfaceMaterial, this);
			M->SetVectorParameterValue(TEXT("Color"), Colours[k]);
			M->SetScalarParameterValue(TEXT("Emissive"), 9.f);
			SignalLenses->SetMaterial(k, M);
		}
	}
	FMRMeshSection Lens[3];
	for (const FLit& L : Lit)
	{
		using MRCity::ELight;
		const bool bOn[3] = { L.Light == ELight::Red || L.Light == ELight::RedAmber, L.Light == ELight::Amber || L.Light == ELight::RedAmber, L.Light == ELight::Green };
		for (int32 k = 0; k < 3; ++k)
			if (bOn[k]) MRMeshKit::Disc(Lens[k], L.Head->Lens + FVector(0, 0, (1 - k) * 30.f), L.Head->Facing, 0.f, 10.f, 1.5f, 12);
	}
	for (int32 k = 0; k < 3; ++k)
	{
		if (!Lens[k].V.Num()) { SignalLenses->ClearMeshSection(k); continue; }
		SignalLenses->CreateMeshSection_LinearColor(k, Lens[k].V, Lens[k].T, Lens[k].N, TArray<FVector2D>(), TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
	}
}

void AMRGeoWorld::UpdateSignTexts()
{
	const TSharedPtr<const FMRSigns> Signs = FMRSigns::Get();
	if (IsRunningDedicatedServer() || !Signs) return;
	constexpr int32 PoolSize = 32;
	// The camera, not the bike: the free camera can be a long way from it.
	FVector View = GetViewLocation(); FRotator Turn;
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController()) PC->GetPlayerViewPoint(View, Turn);
	TArray<TPair<double, const FSignText*>> Near;
	if (!bPhotoMode) for (const TPair<FIntPoint, FLoadedCell>& C : Loaded)
		for (const FSignText& S : C.Value.SignTexts)
		{
			const double D = FVector::DistSquared(S.P, View);
			if (D < FMath::Square(8000.0) && ((View - S.P) | S.Facing) > 0.0) Near.Add({ D, &S }); // only signs seen from the front
		}
	Near.Sort([](const TPair<double, const FSignText*>& A, const TPair<double, const FSignText*>& B) { return A.Key < B.Key; });
	if (Near.Num() > PoolSize) Near.SetNum(PoolSize);
	SignPoolUsed = Near.Num();
	// Leave text that is still wanted alone: rebuilding it is the expensive part.
	TArray<int32> Free;
	for (int32 i = 0; i < SignPool.Num(); ++i)
	{
		const int32 Kept = Near.IndexOfByPredicate([&](const TPair<double, const FSignText*>& N) { return N.Value->P == SignPoolAt[i]; });
		if (Kept != INDEX_NONE && SignPool[i]->IsVisible()) Near.RemoveAtSwap(Kept);
		else Free.Add(i);
	}
	for (const TPair<double, const FSignText*>& N : Near)
	{
		const FSignText& S = *N.Value;
		int32 i = INDEX_NONE;
		if (Free.Num()) i = Free.Pop(EAllowShrinking::No);
		else
		{
			UTextRenderComponent* C = NewObject<UTextRenderComponent>(this);
			C->SetupAttachment(Root);
			C->SetHorizontalAlignment(EHTA_Center);
			C->SetVerticalAlignment(EVRTA_TextCenter);
			C->SetTextRenderColor(FColor(6, 6, 6));
			C->SetCastShadow(false);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->RegisterComponent();
			i = SignPool.Add(C);
			SignPoolAt.AddDefaulted();
		}
		UTextRenderComponent* C = SignPool[i];
		SignPoolAt[i] = S.P;
		C->SetXScale(1.f);
		C->SetWorldSize(S.Size);
		C->SetText(FText::FromString(Signs->Names.IsValidIndex(S.Name) ? Signs->Names[S.Name] : S.Mph ? FString::FromInt(S.Mph) : TEXT("GIVE WAY")));
		const float Width = C->GetTextLocalSize().Y;
		if (Width > S.MaxWidth) C->SetXScale(S.MaxWidth / Width);
		C->SetWorldLocationAndRotation(S.P, S.Facing.Rotation());
		C->SetVisibility(true);
	}
	for (const int32 i : Free) SignPool[i]->SetVisibility(false);
}

void AMRGeoWorld::UpdateLampPool()
{
	if (IsRunningDedicatedServer()) return;
	constexpr int32 PoolSize = 24;
	if (LampPool.Num() == 0)
	{
		for (int32 i = 0; i < PoolSize; ++i)
		{
			UPointLightComponent* L = NewObject<UPointLightComponent>(this);
			L->SetupAttachment(Root);
			L->SetMobility(EComponentMobility::Movable);
			L->SetIntensityUnits(ELightUnits::Candelas);
			L->SetIntensity(0.f);
			L->SetAttenuationRadius(2200.f);
			L->SetLightColor(FLinearColor(1.f, 0.8f, 0.55f));
			L->SetCastShadows(false);
			L->SetVisibility(false);
			L->RegisterComponent();
			LampPool.Add(L);
		}
	}
	const bool bOn = CurrentNight > 0.02f;
	TArray<TPair<double, FVector>> Near;
	if (bOn)
	{
		const FVector View = GetViewLocation();
		for (const TPair<FIntPoint, FLoadedCell>& C : Loaded)
			for (const FVector& P : C.Value.LampLights)
			{
				const double D = FVector::DistSquared2D(P, View);
				if (D < FMath::Square(15000.0)) Near.Add({ D, P });
			}
		Near.Sort([](const TPair<double, FVector>& A, const TPair<double, FVector>& B) { return A.Key < B.Key; });
	}
	for (int32 i = 0; i < LampPool.Num(); ++i)
	{
		UPointLightComponent* L = LampPool[i];
		if (!L) continue;
		const bool bUse = bOn && Near.IsValidIndex(i);
		L->SetVisibility(bUse);
		if (!bUse) continue;
		L->SetWorldLocation(Near[i].Value);
		L->SetIntensity(700.f * CurrentNight);
	}
}

void AMRGeoWorld::ForEachMapLine(const FBox2f& Area, TFunctionRef<void(const FMapLine&)> Fn) const
{
	for (const TPair<FIntPoint, FLoadedCell>& C : Loaded)
	{
		for (const FMapLine& L : C.Value.MapLines)
		{
			if (L.Bounds.Intersect(Area)) Fn(L);
		}
	}
}

FString AMRGeoWorld::GetNearestPlaceName(const FVector& Location) const
{
	FString Best;
	float BestD = TNumericLimits<float>::Max();
	for (const auto& Cell : Loaded)
	for (const TPair<FString, FVector>& P : Cell.Value.Places)
	{
		const float D = FVector::DistSquared2D(P.Value, Location);
		if (D < BestD) { BestD = D; Best = P.Key; }
	}
	return Best;
}
