#include "World/MRRouter.h"

#include "ManchesterRide.h"
#include "World/MRGeoWorld.h"
#include "Sim/TrafficRules.h"

#include "Algo/Reverse.h"
#include "Async/Async.h"
#include "Async/ParallelFor.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	FCriticalSection GRouteLock;
	TSharedPtr<const FMRRouteGraph> GRoutes;
	bool GRoutesRequested = false;
	TAtomic<bool> GRoutesMissing{ false };

	float SegDist(const FVector2f& A, const FVector2f& B, const FVector2f& P, float& OutT)
	{
		const FVector2f D = B - A;
		const float L2 = D.SizeSquared();
		OutT = L2 > 1e-6f ? FMath::Clamp(FVector2f::DotProduct(P - A, D) / L2, 0.f, 1.f) : 0.f;
		return FVector2f::Distance(A + D * OutT, P);
	}
}

TSharedPtr<const FMRRouteGraph> FMRRouteGraph::Get()
{
	FScopeLock Lock(&GRouteLock);
	if (!GRoutesRequested)
	{
		GRoutesRequested = true;
		const FString Path = FPaths::Combine(AMRGeoWorld::GeoDataDir(), TEXT("routes.bin"));
		TSharedPtr<const FMRTerrain> Ground = IsInGameThread() ? AMRGeoWorld::GetTerrain() : nullptr;
		// Own thread: the pool may hold dozens of cell builds, which delayed traffic and sat-nav on busy PCs.
		Async(EAsyncExecution::Thread, [Path, Ground]()
		{
			TSharedPtr<FMRRouteGraph> G = MakeShared<FMRRouteGraph>();
			const double T0 = FPlatformTime::Seconds();
			if (G->Load(Path))
			{
				TSharedPtr<const FMRTerrain> T = Ground;
				if (!T) // first asked for by a worker, which may not use the shared copy
				{
					TSharedPtr<FMRTerrain> Own = MakeShared<FMRTerrain>();
					if (Own->Load(FPaths::Combine(AMRGeoWorld::GeoDataDir(), TEXT("terrain.bin")))) { Own->LoadEarthworks(FPaths::Combine(AMRGeoWorld::GeoDataDir(), TEXT("earthworks.bin"))); T = Own; }
				}
				if (T) G->Even(*T);
				UE_LOG(LogManchesterRide, Log, TEXT("Road network: %d junctions, %d roads (%.1f s)"), G->Nodes.Num(), G->Edges.Num(), FPlatformTime::Seconds() - T0);
				FScopeLock L(&GRouteLock);
				GRoutes = G;
			}
			else
			{
				GRoutesMissing = true;
				UE_LOG(LogManchesterRide, Warning, TEXT("Road network missing (%s): run Tools/geo_pipeline/make_routes.mjs"), *Path);
			}
		});
	}
	return GRoutes;
}

TSharedPtr<const FMRRouteGraph> FMRRouteGraph::Wait(double Seconds)
{
	const double Until = FPlatformTime::Seconds() + Seconds;
	TSharedPtr<const FMRRouteGraph> G = Get();
	while (!G && !GRoutesMissing && FPlatformTime::Seconds() < Until) { FPlatformProcess::Sleep(0.01f); G = Get(); }
	return G;
}

bool FMRRouteGraph::Load(const FString& Path)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 20) return false;
	int64 O = 0;
	auto U32 = [&]() -> uint32 { uint32 V = 0; if (O + 4 <= Bytes.Num()) FMemory::Memcpy(&V, Bytes.GetData() + O, 4); O += 4; return V; };
	auto I32 = [&]() -> int32 { return static_cast<int32>(U32()); };
	auto F32 = [&]() -> float { const uint32 V = U32(); float F; FMemory::Memcpy(&F, &V, 4); return F; };
	if (FMemory::Memcmp(Bytes.GetData(), "MRRT", 4) != 0) return false;
	O = 4;
	if (U32() != 1) return false;

	const uint32 NN = U32();
	if (O + int64(NN) * 8 > Bytes.Num()) return false;
	Nodes.SetNumUninitialized(NN);
	for (uint32 i = 0; i < NN; ++i) { const float X = static_cast<float>(I32()); Nodes[i] = FVector2f(X, static_cast<float>(I32())); }
	const uint32 NP = U32();
	if (O + int64(NP) * 8 > Bytes.Num()) return false;
	Points.SetNumUninitialized(NP);
	for (uint32 i = 0; i < NP; ++i) { const float X = static_cast<float>(I32()); Points[i] = FVector2f(X, static_cast<float>(I32())); }
	const uint32 NE = U32();
	if (O + int64(NE) * 28 > Bytes.Num()) return false;
	Edges.SetNumUninitialized(NE);
	for (uint32 i = 0; i < NE; ++i)
	{
		FEdge& E = Edges[i];
		E.A = I32(); E.B = I32(); E.First = I32(); E.Num = I32(); E.Len = F32(); E.Cost = F32(); E.Flags = U32();
		if (E.A < 0 || E.B < 0 || E.A >= int32(NN) || E.B >= int32(NN) || E.First < 0 || E.Num < 2 || int64(E.First) + E.Num > NP ||
			!FMath::IsFinite(E.Len) || !FMath::IsFinite(E.Cost) || E.Len < 0 || E.Cost < 0) return false;
	}

	// Optional extension. Legacy graphs end immediately after the edge records.
	DeckZ.Reset();
	Stray.Reset();
	if (O<Bytes.Num())
	{
		if (O+8>Bytes.Num() || FMemory::Memcmp(Bytes.GetData()+O,"MRDZ",4)!=0) return false;
		O+=4;
		const uint32 Count=U32();
		if (Count>NP || O+int64(Count)*8!=Bytes.Num()) return false;
		for (uint32 i=0;i<Count;++i)
		{
			const uint32 Point=U32();
			const float Z=F32();
			if (Point>=NP || !FMath::IsFinite(Z)) return false;
			DeckZ.Add(Point,Z);
		}
	}
	UE_LOG(LogTemp,Display,TEXT("Street network: %d deck heights"),DeckZ.Num());
	// Adjacency (CSR)
	AdjStart.Init(0, NN + 1);
	for (const FEdge& E : Edges) { ++AdjStart[E.A + 1]; if (!(E.Flags & 1)) ++AdjStart[E.B + 1]; }
	for (uint32 i = 0; i < NN; ++i) AdjStart[i + 1] += AdjStart[i];
	Adj.SetNumUninitialized(AdjStart[NN]);
	TArray<int32> Fill = AdjStart;
	for (int32 e = 0; e < Edges.Num(); ++e)
	{
		Adj[Fill[Edges[e].A]++] = e * 2 + 1;
		if (!(Edges[e].Flags & 1)) Adj[Fill[Edges[e].B]++] = e * 2;
	}

	// Main network: the largest connected piece (private estates and car parks that never join a
	// public road are left out of snapping, so a waypoint never lands somewhere unreachable).
	TArray<int32> Parent; Parent.SetNumUninitialized(NN);
	for (uint32 i = 0; i < NN; ++i) Parent[i] = i;
	auto Find = [&](int32 X) { while (Parent[X] != X) { Parent[X] = Parent[Parent[X]]; X = Parent[X]; } return X; };
	for (const FEdge& E : Edges) { const int32 Ra = Find(E.A), Rb = Find(E.B); if (Ra != Rb) Parent[Ra] = Rb; }
	TMap<int32, int32> Sizes;
	int32 Main = 0, MainSize = 0;
	for (uint32 i = 0; i < NN; ++i) { const int32 R = Find(i); const int32 S = ++Sizes.FindOrAdd(R); if (S > MainSize) { MainSize = S; Main = R; } }

	// Snapping grid
	FBox2f Box(ForceInit);
	for (const FVector2f& P : Nodes) Box += P;
	GridMin = Box.Min;
	GridW = FMath::Max(1, FMath::CeilToInt((Box.Max.X - Box.Min.X) / BucketCm) + 1);
	GridH = FMath::Max(1, FMath::CeilToInt((Box.Max.Y - Box.Min.Y) / BucketCm) + 1);
	Buckets.SetNum(GridW * GridH);
	for (int32 e = 0; e < Edges.Num(); ++e)
	{
		const FEdge& E = Edges[e];
		if (Find(E.A) != Main) { Stray.Add(e); continue; }
		TSet<int32> Seen;
		for (int32 i = 0; i < E.Num; ++i)
		// Straights can be mapped as two points far apart: visit every bucket on the way.
		for (int32 k = 0, N = i + 1 < E.Num ? FMath::Max(1, FMath::CeilToInt32(FVector2f::Distance(Points[E.First + i], Points[E.First + i + 1]) / (BucketCm * 0.25f))) : 1; k < N; ++k)
		{
			const FVector2f P = k ? FMath::Lerp(Points[E.First + i], Points[E.First + i + 1], float(k) / N) : Points[E.First + i];
			const int32 X = FMath::Clamp(FMath::FloorToInt((P.X - GridMin.X) / BucketCm), 0, GridW - 1);
			const int32 Y = FMath::Clamp(FMath::FloorToInt((P.Y - GridMin.Y) / BucketCm), 0, GridH - 1);
			const int32 B = Y * GridW + X;
			if (!Seen.Contains(B)) { Seen.Add(B); Buckets[B].Add(e); }
		}
	}
	return Nodes.Num() > 0 && Edges.Num() > 0;
}

void FMRRouteGraph::Even(const FMRTerrain& T)
{
	// The line of a motorway is filled in from below until it climbs no harder than Grade and bends no harder than a circle of this
	// radius: dips and the foot of each slope become long curves. It is never lowered, so the ground cannot come through.
	constexpr double Radius = 50000.0, Bend = 0.5 / Radius, Reach = 8000.0, Bucket = 1600.0; // Reach: Radius times the change from Grade up to Grade down
	constexpr float Grade = .08f, Room = 500.f; // Room: from its surface to that of a bridge over it
	struct FLink { int32 A, B; float D; int32 Edge; };
	struct FPoint { FVector2D P, Dir; float Half; };
	TArray<FPoint> At; TArray<float> Low, H; // the line as mapped, and what it has to clear
	TArray<FLink> Links;
	TMap<int32, int32> AtNode;
	TMap<int32, int32> FirstOf; TArray<int32> Ids; // per edge its samples
	auto Smooth = [&](const FEdge& E) { return E.Motorway() && !MRCity::FRoad{ E.Flags }.Sunk(); };
	auto Put = [&](const FVector2D& P, const FVector2D& Dir, float Half, float Z, int32 Node)
	{
		int32 S = INDEX_NONE;
		if (int32* Has = Node == INDEX_NONE ? nullptr : AtNode.Find(Node)) S = *Has;
		else { S = At.Add({ P, Dir, Half }); Low.Add(Z); H.Add(Z); if (Node != INDEX_NONE) AtNode.Add(Node, S); }
		Low[S] = FMath::Max(Low[S], Z);
		H[S] = FMath::Max(H[S], Z);
		return S;
	};
	for (int32 e = 0; e < Edges.Num(); ++e)
	{
		const FEdge& E = Edges[e];
		if (!Smooth(E)) continue;
		const float Half = MRCity::FRoad{ E.Flags }.Width() * .5f;
		FirstOf.Add(e, Ids.Num());
		int32 Last = INDEX_NONE;
		for (int32 i = 0; i + 1 < E.Num; ++i)
		{
			const FVector2D A(Points[E.First + i]), B(Points[E.First + i + 1]), Dir = (B - A).GetSafeNormal();
			const float* Za = DeckZ.Find(E.First + i); const float* Zb = DeckZ.Find(E.First + i + 1);
			const float Ga = T.GroundZ(A.X, A.Y), Gb = T.GroundZ(B.X, B.Y), Ha = Za ? *Za : Ga, Hb = Zb ? *Zb : Gb;
			const bool bDeck = (Za && Zb) || FMath::Max(Ha - Ga, Hb - Gb) >= 60.f; // a height at one end only: it lies on the ground
			const double Len = FVector2D::Distance(A, B);
			const int32 N = FMath::Max(1, FMath::CeilToInt32(Len / EvenCm));
			for (int32 k = i ? 1 : 0; k <= N; ++k)
			{
				const double F = double(k) / N;
				const FVector2D P = FMath::Lerp(A, B, F);
				const float G = T.GroundZ(P.X, P.Y), Z = bDeck ? FMath::Max(G, FMath::Lerp(Ha, Hb, float(F))) : G;
				const int32 S = Put(P, Dir, Half, Z, i == 0 && k == 0 ? E.A : i + 2 == E.Num && k == N ? E.B : INDEX_NONE);
				if (Last != INDEX_NONE) Links.Add({ Last, S, float(Len / N), e });
				Ids.Add(Last = S);
			}
		}
	}
	const int32 Real = H.Num(), RealLinks = Links.Num();
	TMap<FIntPoint, TArray<int32>> Near; // links by place
	auto Square = [&](const FVector2D& P) { return FIntPoint(FMath::FloorToInt32(P.X / Bucket), FMath::FloorToInt32(P.Y / Bucket)); };
	for (int32 l = 0; l < RealLinks; ++l) Near.FindOrAdd(Square((At[Links[l].A].P + At[Links[l].B].P) * 0.5)).Add(l);
	auto Beside = [&](const FVector2D& P, TFunctionRef<void(const FLink&, double, float)> Fn) // the pieces around P: how far away, and how far along
	{
		const FIntPoint C = Square(P);
		for (int32 Y = -1; Y <= 1; ++Y) for (int32 X = -1; X <= 1; ++X)
			if (const TArray<int32>* L = Near.Find(C + FIntPoint(X, Y)))
				for (const int32 l : *L)
				{
					const FVector2D A = At[Links[l].A].P, D = At[Links[l].B].P - A;
					const double F = FMath::Clamp(((P - A) | D) / FMath::Max(1.0, D.SizeSquared()), 0.0, 1.0);
					Fn(Links[l], FVector2D::Distance(P, A + D * F), float(F));
				}
	};
	// Bridges over it keep their room.
	TArray<float> Cap; Cap.Init(1e9f, Real);
	if (DeckZ.Num())
		for (const FEdge& E : Edges)
		{
			if (MRCity::FRoad{ E.Flags }.Sunk()) continue;
			for (int32 i = 0; i + 1 < E.Num; ++i)
			{
				const float* Za = DeckZ.Find(E.First + i); const float* Zb = DeckZ.Find(E.First + i + 1);
				if (!Za || !Zb) continue;
				const FVector2D A(Points[E.First + i]), B(Points[E.First + i + 1]);
				const double Under = MRCity::FRoad{ E.Flags }.Width() * .5 + 250.0;
				for (int32 k = 0, N = FMath::Max(1, FMath::CeilToInt32(FVector2D::Distance(A, B) / 300.0)); k <= N; ++k)
				{
					const FVector2D P = FMath::Lerp(A, B, double(k) / N);
					const float Z = FMath::Lerp(*Za, *Zb, float(k) / N);
					Beside(P, [&](const FLink& L, double D, float F)
					{
						if (D < Under && Z - FMath::Lerp(Low[L.A], Low[L.B], F) > 300.f) // nearer in height it is the same road, further along
							for (const int32 S : { L.A, L.B }) Cap[S] = FMath::Min(Cap[S], FMath::Max(Low[S], Z - Room));
					});
				}
			}
		}
	TMap<int32, FIntPoint> Joins; // node -> motorway edges, other roads
	for (const FEdge& E : Edges)
		for (const int32 N : { E.A, E.B }) if (AtNode.Contains(N)) { FIntPoint& J = Joins.FindOrAdd(N, FIntPoint::ZeroValue); if (Smooth(E)) ++J.X; else if (MRCity::FRoad{ E.Flags }.Kind() <= 3) ++J.Y; }
	TArray<int32> Start, To; TArray<float> Far;
	auto Index = [&]
	{
		Start.Init(0, H.Num() + 1);
		for (const FLink& L : Links) { ++Start[L.A + 1]; ++Start[L.B + 1]; }
		for (int32 i = 0; i < H.Num(); ++i) Start[i + 1] += Start[i];
		To.SetNumUninitialized(Links.Num() * 2); Far.SetNumUninitialized(Links.Num() * 2);
		TArray<int32> Fill = Start;
		for (const FLink& L : Links) { To[Fill[L.A]] = L.B; Far[Fill[L.A]++] = L.D; To[Fill[L.B]] = L.A; Far[Fill[L.B]++] = L.D; }
	};
	Index();
	// Everything within Max of S along the road, with how far it is.
	struct FStep { int32 At, From; float D; };
	auto Around = [&](int32 S, float Max, auto&& Fn)
	{
		TArray<FStep, TInlineAllocator<64>> Open{ { S, INDEX_NONE, 0.f } };
		int32 Guard = 0;
		while (Open.Num() && ++Guard < 2000)
		{
			const FStep C = Open.Pop(EAllowShrinking::No);
			Fn(C.At, C.D);
			for (int32 k = Start[C.At]; k < Start[C.At + 1]; ++k) if (To[k] != C.From && C.D + Far[k] <= Max) Open.Add({ To[k], C.At, C.D + Far[k] });
		}
	};
	for (const TPair<int32, FIntPoint>& J : Joins)
	{
		const int32 S = AtNode[J.Key];
		if (J.Value.Y) { H[S] = Low[S]; Cap[S] = Low[S]; } // it meets another road at the height that one has
		if (J.Value.X != 1) continue;
		// Where it ends, at a roundabout or the edge of the map, it is taken to go on as it came.
		float Best = 0.f, Z = H[S];
		Around(S, 2000.f, [&](int32 Q, float D) { if (D > Best) { Best = D; Z = Low[Q]; } });
		const float Slope = Best > 0.f ? FMath::Clamp((H[S] - Z) / Best, -Grade, Grade) : 0.f;
		int32 Last = S;
		for (int32 k = 1; k <= int32(Reach / EvenCm); ++k) { const int32 Next = H.Add(H[S] + Slope * EvenCm * k); Links.Add({ Last, Next, EvenCm, INDEX_NONE }); Last = Next; }
	}
	Index();
	// Raises V until nothing falls away faster than Grade, however far that goes.
	auto Spread = [&](TArray<float>& V)
	{
		struct FTop { float Z; int32 S; };
		auto Higher = [](const FTop& A, const FTop& B) { return A.Z > B.Z; };
		TArray<FTop> Heap; Heap.Reserve(V.Num() * 2);
		for (int32 S = 0; S < V.Num(); ++S) Heap.Add({ V[S], S });
		Heap.Heapify(Higher);
		while (Heap.Num())
		{
			FTop C; Heap.HeapPop(C, Higher, EAllowShrinking::No);
			if (C.Z < V[C.S]) continue;
			for (int32 k = Start[C.S]; k < Start[C.S + 1]; ++k)
				if (const float Z = C.Z - Grade * Far[k]; Z > V[To[k]] + .01f) { V[To[k]] = Z; Heap.HeapPush({ Z, To[k] }, Higher); }
		}
	};
	// What it may not pass comes down to a bridge or another road on a slope as well.
	TArray<float> Top; Top.Init(-1e9f, H.Num());
	for (int32 S = 0; S < Real; ++S) if (Cap[S] < 1e8f) Top[S] = -Cap[S];
	Spread(Top);
	for (int32 S = 0; S < H.Num(); ++S) Top[S] = S < Real ? FMath::Max(Low[S], -Top[S]) : 1e9f;
	TArray<float> Need = H, Over, Line;
	Spread(Need);
	for (int32 S = 0; S < Real; ++S) Need[S] = FMath::Min(Need[S], Top[S]);
	Over = Line = Need;
	ParallelFor(H.Num(), [&](int32 S) { float V = -1e9f; Around(S, Reach, [&](int32 Q, float D) { V = FMath::Max(V, Need[Q] - float(Bend * D * D)); }); Over[S] = V; }, EParallelForFlags::Unbalanced);
	ParallelFor(Real, [&](int32 S) { float V = 1e9f; Around(S, Reach, [&](int32 Q, float D) { V = FMath::Min(V, Over[Q] + float(Bend * D * D)); }); Line[S] = FMath::Max(Low[S], FMath::Min(V, Top[S])); }, EParallelForFlags::Unbalanced);
	int32 Lifted[4] = { 0, 0, 0, 0 }; float Highest = 0.f;
	for (int32 S = 0; S < Real; ++S) { const float U = Line[S] - Low[S]; Lifted[0] += U > 2.f; Lifted[1] += U > 50.f; Lifted[2] += U > 150.f; Lifted[3] += U > 400.f; Highest = FMath::Max(Highest, U); }
	EvenAt.Reset(); EvenZ.Reset();
	for (const TPair<int32, int32>& Of : FirstOf)
	{
		const FEdge& E = Edges[Of.Key];
		int32 Count = 1; float High = 0.f;
		TArray<int32, TInlineAllocator<32>> Ends{ 0 };
		for (int32 i = 0; i + 1 < E.Num; ++i) Ends.Add((Count += FMath::Max(1, FMath::CeilToInt32(FVector2D::Distance(FVector2D(Points[E.First + i]), FVector2D(Points[E.First + i + 1])) / EvenCm))) - 1);
		auto Up = [&](int32 k) { const int32 S = Ids[Of.Value + k]; return Line[S] - Low[S]; };
		for (int32 k = 0; k < Count; ++k) High = FMath::Max(High, Up(k));
		if (High <= 2.f) continue;
		EvenAt.Add(Of.Key, EvenZ.Num());
		for (int32 k = 0; k < Count; ++k) EvenZ.Add(Line[Ids[Of.Value + k]]);
		// Traffic far away goes from point to point.
		for (int32 i = 0; i + 1 < E.Num; ++i)
		{
			float Here = 0.f;
			for (int32 k = Ends[i]; k <= Ends[i + 1]; ++k) Here = FMath::Max(Here, Up(k));
			if (Here > 2.f) for (const int32 j : { i, i + 1 }) DeckZ.Add(E.First + j, Line[Ids[Of.Value + Ends[j]]]);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("Motorways: %d points looked at; raised %d, over 50 cm %d, over 150 cm %d, over 4 m %d, most %.0f cm; %d roads"), Real, Lifted[0], Lifted[1], Lifted[2], Lifted[3], Highest, EvenAt.Num());
#if WITH_EDITOR
	if (FParse::Param(FCommandLine::Get(), TEXT("MRProbe")))
		for (int32 S = 0; S < Real; ++S) if (Line[S] - Low[S] > 400.f && S % 10 == 0) UE_LOG(LogTemp, Display, TEXT("Motorways: %.0f cm up at (%.0f, %.0f)"), Line[S] - Low[S], At[S].P.X, At[S].P.Y);
#endif
}

bool FMRRouteGraph::EvenPieces(int32 Edge, TFunctionRef<void(const FVector2D&, const FVector2D&, float, float)> Fn) const
{
	const int32* At = EvenAt.Find(Edge);
	if (!At) return false;
	const FEdge& E = Edges[Edge];
	int32 Z = *At;
	for (int32 i = 0; i + 1 < E.Num; ++i)
	{
		const FVector2D A(Points[E.First + i]), B(Points[E.First + i + 1]);
		const int32 N = FMath::Max(1, FMath::CeilToInt32(FVector2D::Distance(A, B) / EvenCm));
		for (int32 k = 0; k < N; ++k, ++Z) Fn(FMath::Lerp(A, B, double(k) / N), FMath::Lerp(A, B, double(k + 1) / N), EvenZ[Z], EvenZ[Z + 1]);
	}
	return true;
}

bool FMRRouteGraph::Snap(const FVector2D& P, float MaxCm, FSnap& Out, bool bMotorways) const
{
	if (GridW == 0) return false;
	const FVector2f Pf(P);
	const int32 CX = FMath::FloorToInt((Pf.X - GridMin.X) / BucketCm), CY = FMath::FloorToInt((Pf.Y - GridMin.Y) / BucketCm);
	const int32 R = FMath::CeilToInt(MaxCm / BucketCm);
	float Best = MaxCm;
	bool bFound = false;
	TSet<int32> Tried;
	for (int32 Y = CY - R; Y <= CY + R; ++Y)
	{
		if (Y < 0 || Y >= GridH) continue;
		for (int32 X = CX - R; X <= CX + R; ++X)
		{
			if (X < 0 || X >= GridW) continue;
			for (const int32 e : Buckets[Y * GridW + X])
			{
				if (Tried.Contains(e)) continue;
				Tried.Add(e);
				const FEdge& E = Edges[e];
				if (!bMotorways && E.Motorway()) continue;
				float Along = 0.f;
				for (int32 i = 0; i + 1 < E.Num; ++i)
				{
					const FVector2f& A = Points[E.First + i];
					const FVector2f& B = Points[E.First + i + 1];
					float T;
					const float D = SegDist(A, B, Pf, T);
					if (D < Best)
					{
						Best = D; bFound = true;
						Out.Edge = e; Out.Seg = i; Out.T = T; Out.P = A + (B - A) * T;
						Out.Along = Along + FVector2f::Distance(A, B) * T;
					}
					Along += FVector2f::Distance(A, B);
				}
			}
		}
	}
	return bFound;
}

bool FMRRouteGraph::FindRoute(const FVector2D& From, const FVector2D& To, TArray<FVector2f>& OutPts, float& OutLenCm, float MaxSnapCm, bool bMotorways) const
{
	OutPts.Reset();
	OutLenCm = 0.f;
	FSnap S, G;
	if (!Snap(From, MaxSnapCm, S, bMotorways) || !Snap(To, MaxSnapCm, G, bMotorways)) return false;
	const FEdge& SE = Edges[S.Edge];
	const FEdge& GE = Edges[G.Edge];
	const bool bSOneWay = (SE.Flags & 1) != 0, bGOneWay = (GE.Flags & 1) != 0;

	// Same road piece: ride straight along it if the direction is allowed.
	if (S.Edge == G.Edge && (G.Along >= S.Along || !bSOneWay))
	{
		OutPts.Add(S.P);
		if (G.Along >= S.Along) for (int32 i = S.Seg + 1; i <= G.Seg; ++i) OutPts.Add(Points[SE.First + i]);
		else for (int32 i = S.Seg; i > G.Seg; --i) OutPts.Add(Points[SE.First + i]);
		OutPts.Add(G.P);
		OutLenCm = FMath::Abs(G.Along - S.Along);
		return true;
	}

	// A* over junctions. Cost = length x road cost factor; heuristic = straight line x the cheapest factor.
	const int32 NN = Nodes.Num();
	TArray<float> Gc; Gc.Init(TNumericLimits<float>::Max(), NN);
	TArray<int32> Prev; Prev.Init(INDEX_NONE, NN); // edge*2+dir used to arrive (or -2 for a start node)
	struct FOpen { float F; int32 N; };
	TArray<FOpen> Heap;
	auto Less = [](const FOpen& A, const FOpen& B) { return A.F < B.F; };
	const FVector2f Goal = G.P;
	const float MinFactor = bMotorways ? 0.6f : 0.9f;
	auto H = [&](int32 N) { return FVector2f::Distance(Nodes[N], Goal) * MinFactor; };
	auto Push = [&](int32 N, float Cost, int32 Via)
	{
		if (Cost >= Gc[N]) return;
		Gc[N] = Cost; Prev[N] = Via;
		Heap.HeapPush({ Cost + H(N), N }, Less);
	};
	Push(SE.B, (SE.Len - S.Along) * SE.Cost, -2);            // leave forward, towards B
	if (!bSOneWay) Push(SE.A, S.Along * SE.Cost, -3);         // leave backward, towards A
	float Best = TNumericLimits<float>::Max();
	int32 BestNode = INDEX_NONE;
	// Finishing: from GE.A ride forward to the goal point; from GE.B ride backward (two-way only).
	auto Finish = [&](int32 N) -> float
	{
		float C = TNumericLimits<float>::Max();
		if (N == GE.A) C = FMath::Min(C, G.Along * GE.Cost);
		if (N == GE.B && !bGOneWay) C = FMath::Min(C, (GE.Len - G.Along) * GE.Cost);
		return C;
	};
	int32 Expanded = 0;
	while (Heap.Num() > 0)
	{
		FOpen Top;
		Heap.HeapPop(Top, Less);
		if (Top.F >= Best) break;
		const int32 N = Top.N;
		if (Top.F > Gc[N] + H(N) + 1.f) continue; // stale
		if (++Expanded > 2000000) break;
		const float Fin = Finish(N);
		if (Fin < TNumericLimits<float>::Max() && Gc[N] + Fin < Best) { Best = Gc[N] + Fin; BestNode = N; }
		for (int32 k = AdjStart[N]; k < AdjStart[N + 1]; ++k)
		{
			const int32 Code = Adj[k];
			const FEdge& E = Edges[Code >> 1];
			if (!bMotorways && E.Motorway()) continue;
			const int32 To2 = (Code & 1) ? E.B : E.A;
			Push(To2, Gc[N] + E.Len * E.Cost, Code);
		}
	}
	if (BestNode == INDEX_NONE) return false;

	// Walk back to the start, then emit points forwards.
	TArray<int32> Chain; // edge codes from the first junction to BestNode
	int32 N = BestNode;
	int32 StartVia = -2;
	for (int32 Guard = 0; Guard < NN; ++Guard)
	{
		const int32 Via = Prev[N];
		if (Via < 0) { StartVia = Via; break; }
		Chain.Add(Via);
		const FEdge& E = Edges[Via >> 1];
		N = (Via & 1) ? E.A : E.B;
	}
	Algo::Reverse(Chain);

	OutPts.Add(S.P);
	if (StartVia == -2) for (int32 i = S.Seg + 1; i < SE.Num; ++i) OutPts.Add(Points[SE.First + i]);
	else for (int32 i = S.Seg; i >= 0; --i) OutPts.Add(Points[SE.First + i]);
	for (const int32 Code : Chain)
	{
		const FEdge& E = Edges[Code >> 1];
		if (Code & 1) for (int32 i = 1; i < E.Num; ++i) OutPts.Add(Points[E.First + i]);
		else for (int32 i = E.Num - 2; i >= 0; --i) OutPts.Add(Points[E.First + i]);
	}
	if (BestNode == GE.A) // finish forward along the goal road
		for (int32 i = 1; i <= G.Seg; ++i) OutPts.Add(Points[GE.First + i]);
	else
		for (int32 i = GE.Num - 2; i > G.Seg; --i) OutPts.Add(Points[GE.First + i]);
	OutPts.Add(G.P);
	for (int32 i = 0; i + 1 < OutPts.Num(); ++i) OutLenCm += FVector2f::Distance(OutPts[i], OutPts[i + 1]);
	return true;
}

float MRDistanceToPolyline(const TArray<FVector2f>& Pts, const FVector2D& P, int32 FirstSeg, int32 LastSeg, int32& OutSeg, float& OutT)
{
	float Best = TNumericLimits<float>::Max();
	OutSeg = FMath::Clamp(FirstSeg, 0, FMath::Max(0, Pts.Num() - 2));
	OutT = 0.f;
	const FVector2f Pf(P);
	for (int32 i = FMath::Max(0, FirstSeg); i <= FMath::Min(LastSeg, Pts.Num() - 2); ++i)
	{
		float T;
		const float D = SegDist(Pts[i], Pts[i + 1], Pf, T);
		if (D < Best) { Best = D; OutSeg = i; OutT = T; }
	}
	return Best;
}
