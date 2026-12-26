#include "World/MRSigns.h"

#include "ManchesterRide.h"
#include "World/MRGeoWorld.h"
#include "World/MRSignals.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

TSharedPtr<const FMRSigns> FMRSigns::Get()
{
	static FCriticalSection Guard;
	static TSharedPtr<const FMRSigns> Shared;
	static bool bTried = false;
	FScopeLock Lock(&Guard);
	if (!bTried)
	{
		bTried = true;
		TSharedPtr<FMRSigns> New = MakeShared<FMRSigns>();
		if (New->Load(FPaths::Combine(AMRGeoWorld::GeoDataDir(), TEXT("signs.bin"))))
		{
			Shared = New;
			UE_LOG(LogManchesterRide, Log, TEXT("Street signs: %d signs, %d street names"), New->Signs.Num(), New->Names.Num());
		}
		else
		{
			UE_LOG(LogManchesterRide, Warning, TEXT("Street signs missing or invalid: run Tools/geo_pipeline/make_signs.mjs"));
		}
	}
	return Shared;
}

bool FMRSigns::Load(const FString& Path)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 16 || FMemory::Memcmp(Bytes.GetData(), "MRSN", 4) != 0) return false;
	int64 O = 4;
	auto Read = [&](auto& Out) { FMemory::Memcpy(&Out, Bytes.GetData() + O, sizeof(Out)); O += sizeof(Out); };
	uint32 Version = 0, Count = 0;
	Read(Version); Read(Count);
	if (Version != 1 || Count > uint32(Bytes.Num())) return false;
	Names.Reserve(Count);
	for (uint32 i = 0; i < Count; ++i)
	{
		uint16 Len = 0;
		if (O + 2 > Bytes.Num()) return false;
		Read(Len);
		if (O + Len > Bytes.Num()) return false;
		const FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(Bytes.GetData() + O), Len);
		Names.Add(FString(Text.Length(), Text.Get()).ToUpper());
		O += Len;
	}
	if (O + 4 > Bytes.Num()) return false;
	Read(Count);
	if (O + int64(Count) * 24 != Bytes.Num()) return false;
	Signs.Reserve(Count);
	for (uint32 i = 0; i < Count; ++i)
	{
		FSign S;
		int32 X = 0, Y = 0; float DX = 0.f, DY = 0.f; uint8 Kind = 0; uint16 Half = 0;
		Read(X); Read(Y); Read(DX); Read(DY); Read(Kind); Read(S.Mph); Read(Half); Read(S.Name);
		S.bOneWay = (Kind & 128) != 0;
		Kind &= 127;
		if (Kind >= uint8(EKind::Count) || !FMath::IsFinite(DX) || !FMath::IsFinite(DY)) return false;
		S.Kind = static_cast<EKind>(Kind);
		if (S.Kind == EKind::Nameplate && !Names.IsValidIndex(S.Name)) return false;
		S.P = FVector2D(X, Y); S.Dir = FVector2D(DX, DY).GetSafeNormal(); S.HalfW = Half;
		In.Add(FMRSignals::CellOf(S.P), i);
		Signs.Add(S);
	}
	return true;
}
