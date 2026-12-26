#include "World/MRSignals.h"

#include "ManchesterRide.h"
#include "World/MRGeoWorld.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

TSharedPtr<const FMRSignals> FMRSignals::Get()
{
	static FCriticalSection Guard;
	static TSharedPtr<const FMRSignals> Shared;
	static bool bTried = false;
	FScopeLock Lock(&Guard);
	if (!bTried)
	{
		bTried = true;
		TSharedPtr<FMRSignals> New = MakeShared<FMRSignals>();
		if (New->Load(FPaths::Combine(AMRGeoWorld::GeoDataDir(), TEXT("signals.bin"))))
		{
			Shared = New;
			UE_LOG(LogManchesterRide, Log, TEXT("Traffic signals: %d stop lines, %d crossings"), New->Stops.Num(), New->Crossings.Num());
		}
		else
		{
			UE_LOG(LogManchesterRide, Warning, TEXT("Traffic signals missing or invalid: run Tools/geo_pipeline/make_signals.mjs"));
		}
	}
	return Shared;
}

bool FMRSignals::Load(const FString& Path)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 24 || FMemory::Memcmp(Bytes.GetData(), "MRSG", 4) != 0) return false;
	int64 O = 4;
	auto Read = [&](auto& Out) { FMemory::Memcpy(&Out, Bytes.GetData() + O, sizeof(Out)); O += sizeof(Out); };
	uint32 Version = 0, Count = 0;
	Read(Version); Read(GraphPoints); Read(GraphEdges); Read(Count);
	if (Version != 1 || O + int64(Count) * 32 + 4 > Bytes.Num()) return false;
	TMap<int32, bool> TwoPhase;
	Stops.Reserve(Count);
	for (uint32 i = 0; i < Count; ++i)
	{
		FStop S;
		uint32 Bits = 0; int32 X = 0, Y = 0; float DX = 0.f, DY = 0.f;
		Read(S.Edge); Read(S.S); Read(S.Junction); Read(Bits); Read(X); Read(Y); Read(DX); Read(DY);
		if (S.Edge < 0 || uint32(S.Edge) >= GraphEdges || !FMath::IsFinite(S.S) || !FMath::IsFinite(DX) || !FMath::IsFinite(DY)) return false;
		S.bForward = (Bits & 1) != 0; S.Phase = (Bits >> 1) & 1; S.bTwoPhase = (Bits & 4) != 0; S.bOneWay = (Bits & 8) != 0;
		S.P = FVector2D(X, Y); S.Dir = FVector2D(DX, DY).GetSafeNormal();
		TwoPhase.Add(S.Junction, S.bTwoPhase);
		StopsOn.Add(S.Edge, i);
		StopsIn.Add(CellOf(S.P), i);
		Stops.Add(S);
	}
	Read(Count);
	if (O + int64(Count) * 20 != Bytes.Num()) return false;
	Crossings.Reserve(Count);
	for (uint32 i = 0; i < Count; ++i)
	{
		FCrossing C;
		int32 X = 0, Y = 0;
		Read(C.Edge); Read(C.S); Read(C.Junction); Read(X); Read(Y);
		if (C.Edge < 0 || uint32(C.Edge) >= GraphEdges || !FMath::IsFinite(C.S)) return false;
		C.P = FVector2D(X, Y);
		C.bTwoPhase = TwoPhase.FindRef(C.Junction);
		CrossingsOn.Add(C.Edge, i);
		CrossingsIn.Add(CellOf(C.P), i);
		Crossings.Add(C);
	}
	return true;
}
