#pragma once

#include "CoreMinimal.h"

/**
 * Street nameplates and regulatory signs (Content/GeoData/signs.bin, written by
 * Tools/geo_pipeline/make_signs.mjs). Unreal cm, +X east, +Y south. Read-only after loading, so
 * cell workers share it.
 */
struct FMRSigns
{
	enum class EKind : uint8 { Nameplate, GiveWay, SpeedLimit, NoEntry, Count };
	struct FSign
	{
		FVector2D P, Dir;     // on the road's centre line; the reader's direction of travel (nameplates: away from the junction)
		EKind Kind;
		bool bOneWay;
		uint8 Mph;            // speed limits only
		float HalfW;          // half the road's width
		int32 Name;           // index into Names, or INDEX_NONE
	};
	TArray<FString> Names;    // capitals, as on the plates
	TArray<FSign> Signs;
	TMultiMap<FIntPoint, int32> In; // 256 m cell -> index

	/** Loaded on first use, from any thread. Null if the file is missing or damaged. */
	static TSharedPtr<const FMRSigns> Get();
	bool Load(const FString& Path);
};
