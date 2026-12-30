#include "World/MRGarage.h"

#include "Core/MRGameInstance.h"
#include "Core/MRSaveGame.h"
#include "Sim/Tuning.h"
#include "Vehicles/MRRideVehicle.h"
#include "Vehicles/MRVehicleLibrary.h"
#include "Vehicles/MRVehicleMeshBuilder.h"
#include "World/MRGeoWorld.h"

#include "Components/PointLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "ImageUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace MRGarageKit
{
	constexpr float Yaw = 120.f, InU = AMRGarage::HalfU - 30.f, InV = AMRGarage::HalfV - 30.f, H = AMRGarage::Storey, Slab = 25.f;
	constexpr float StairEnd = 100.f, HoleEnd = -400.f, StairV0 = 450.f, RampV0 = 610.f;
	constexpr float DoorHalf = 200.f, DoorH = 300.f, Panel = 60.f;
	enum EMat { Clad, Inner, Floor, Step, Metal, Dark, Lime, Glow, Wood, Rubber, Red, Count };

	struct FOpening { float A, B, Low, High; bool bFrame = true; };

	void Slabs(FMRMeshSection& S, float U0, float U1, float V0, float V1, float Z0, float Z1)
	{
		MRMeshKit::Box(S, FVector((U0 + U1) * .5f, (V0 + V1) * .5f, (Z0 + Z1) * .5f), FQuat::Identity, FVector((U1 - U0) * .5f, (V1 - V0) * .5f, (Z1 - Z0) * .5f));
	}

	/** One storey of wall with openings in it. bAlongU: runs along X at Y = Side * HalfV. */
	void Wall(FMRMeshSection (&S)[Count], FMRMeshSection& Stops, bool bAlongU, float Side, float Z, float Top, TArray<FOpening> Holes)
	{
		const float Half = bAlongU ? AMRGarage::HalfU : AMRGarage::HalfV, Face = bAlongU ? AMRGarage::HalfV : AMRGarage::HalfU;
		auto Piece = [&](FMRMeshSection& Into, float A, float B, float D0, float D1, float Z0, float Z1)
		{
			const float P0 = FMath::Min(Side * D0, Side * D1), P1 = FMath::Max(Side * D0, Side * D1);
			if (B - A < .5f || Z1 - Z0 < .5f) return;
			if (bAlongU) Slabs(Into, A, B, P0, P1, Z0, Z1); else Slabs(Into, P0, P1, A, B, Z0, Z1);
		};
		auto Solid = [&](float A, float B, float Z0, float Z1)
		{
			Piece(S[Clad], A, B, Face - 18.f, Face, Z0, Z1);
			// Inside corners meet at the inner faces.
			Piece(S[Inner], FMath::Max(A, -Half + 18.f), FMath::Min(B, Half - 18.f), Face - 30.f, Face - 18.f, Z0, Z1);
			for (float R = FMath::CeilToFloat((A + 6.f) / 45.f) * 45.f; R < B - 6.f; R += 45.f) Piece(S[Clad], R - 5.f, R + 5.f, Face, Face + 5.f, Z0, Z1); // ribs
		};
		Holes.Sort([](const FOpening& A, const FOpening& B) { return A.A < B.A; });
		float At = -Half;
		for (const FOpening& O : Holes)
		{
			Solid(At, O.A, Z, Top);
			Solid(O.A, O.B, Z, Z + O.Low);
			Solid(O.A, O.B, Z + O.High, Top);
			At = O.B;
			const float Z0 = Z + O.Low, Z1 = Z + O.High;
			// Reveal all round, then the bars of a workshop window.
			Piece(S[Dark], O.A - 5.f, O.A + 4.f, Face - 33.f, Face + 7.f, Z0, Z1);
			Piece(S[Dark], O.B - 4.f, O.B + 5.f, Face - 33.f, Face + 7.f, Z0, Z1);
			Piece(S[Dark], O.A - 5.f, O.B + 5.f, Face - 33.f, Face + 7.f, Z1 - 4.f, Z1 + 5.f);
			if (!O.bFrame) continue;
			Piece(S[Dark], O.A - 5.f, O.B + 5.f, Face - 36.f, Face + 9.f, Z0 - 5.f, Z0 + 4.f);
			const int32 Across = FMath::Max(2, FMath::RoundToInt((O.B - O.A) / 85.f)), Up = FMath::Max(1, FMath::RoundToInt((Z1 - Z0) / 70.f));
			for (int32 I = 1; I < Across; ++I) { const float X = FMath::Lerp(O.A, O.B, float(I) / Across); Piece(S[Dark], X - 1.8f, X + 1.8f, Face - 17.f, Face - 12.f, Z0, Z1); }
			for (int32 I = 1; I < Up; ++I) { const float Y = FMath::Lerp(Z0, Z1, float(I) / Up); Piece(S[Dark], O.A, O.B, Face - 17.f, Face - 12.f, Y - 1.8f, Y + 1.8f); }
			Piece(Stops, O.A, O.B, Face - 20.f, Face - 10.f, Z0, Z1);
		}
		Solid(At, Half, Z, Top);
	}

	/** A handrail between two points at floor level. */
	void Rail(FMRMeshSection (&S)[Count], FMRMeshSection& Stops, const FVector& A, const FVector& B)
	{
		using namespace MRMeshKit;
		const FVector Up(0, 0, 1);
		Tube(S[Lime], A + Up * 100.f, B + Up * 100.f, 2.4f, 2.4f, 10);
		for (const float Height : { 35.f, 68.f }) Tube(S[Metal], A + Up * Height, B + Up * Height, 1.4f, 1.4f, 8);
		const int32 Posts = FMath::Max(1, FMath::RoundToInt(FVector::Dist2D(A, B) / 130.f));
		for (int32 I = 0; I <= Posts; ++I) { const FVector P = FMath::Lerp(A, B, float(I) / Posts); Tube(S[Dark], P, P + Up * 100.f, 2.2f, 2.2f, 10); }
		Bar(Stops, A + Up * 50.f, B + Up * 50.f, 5.f, 100.f);
	}
}

AMRGarage::AMRGarage()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SurfaceFinder(TEXT("/Game/MR/Materials/M_MRSurface.M_MRSurface"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PictureFinder(TEXT("/Game/MR/Materials/M_MRPicture.M_MRPicture"));
	Surface = SurfaceFinder.Object;
	Picture = PictureFinder.Object;
}

AMRGarage* AMRGarage::Find(const UObject* WorldContext)
{
	static TWeakObjectPtr<AMRGarage> Known;
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World) return nullptr;
	if (Known.IsValid() && Known->GetWorld() == World) return Known.Get();
	for (TActorIterator<AMRGarage> It(World); It; ++It) { Known = *It; return *It; }
	return nullptr;
}

FVector2D AMRGarage::Entrance()
{
	const FVector Out = FRotator(0.f, MRGarageKit::Yaw, 0.f).RotateVector(FVector(HalfU + 800.f, DoorV, 0.f));
	return Plot() + FVector2D(Out);
}

bool AMRGarage::Inside(const FVector& World, float Margin) const
{
	if (!bBuilt) return false;
	const FVector P = GetActorTransform().InverseTransformPosition(World);
	return FMath::Abs(P.X) < HalfU + Margin && FMath::Abs(P.Y) < HalfV + Margin && P.Z > -100.f && P.Z < Storey * Floors + Margin;
}

FTransform AMRGarage::BayPose(int32 Bay) const
{
	const FVector Foot(-1050.f + 300.f * (Bay % PerFloor), -790.f, Storey * (Bay / PerFloor));
	return FTransform(FRotator(0.f, 90.f, 0.f), Foot) * GetActorTransform();
}

int32 AMRGarage::BayNear(const FVector& World, float Reach) const
{
	int32 Best = INDEX_NONE;
	float Nearest = Reach;
	for (int32 I = 0; I < Bikes.Num(); ++I)
	{
		if (!Bikes[I]) continue;
		const FTransform Pose = BayPose(I);
		const FVector Middle = Pose.TransformPosition(FVector(60.f, 0.f, 90.f));
		if (FMath::Abs(Middle.Z - World.Z) > 170.f) continue;
		const float Far = FVector::Dist2D(Middle, World);
		if (Far < Nearest) { Nearest = Far; Best = I; }
	}
	return Best;
}

bool AMRGarage::AtBench(const FVector& World) const
{
	if (!bBuilt) return false;
	const FVector P = GetActorTransform().InverseTransformPosition(World);
	return FMath::Abs(P.X - 1010.f) < 300.f && P.Y > 560.f && P.Y < HalfV && P.Z > -50.f && P.Z < 250.f;
}

FLinearColor AMRGarage::PaintFor(const UMRSaveGame* P, FName Id)
{
	if (const FLinearColor* Saved = P ? P->PaintPerVehicle.Find(Id) : nullptr) return *Saved;
	static const FLinearColor Colours[] = { { .62f, .03f, .03f }, { .02f, .10f, .42f }, { .55f, .72f, .02f }, { .70f, .70f, .68f }, { .02f, .26f, .13f }, { .85f, .30f, .02f }, { .03f, .03f, .035f }, { .30f, .05f, .42f } };
	return Colours[GetTypeHash(Id.ToString()) % UE_ARRAY_COUNT(Colours)];
}

void AMRGarage::Stock(UMRSaveGame* P)
{
	if (!P) return;
	P->GarageBays.SetNum(Bays);
	if (P->bGarageStocked) return;
	P->bGarageStocked = true;
	using MRSim::EVehicleCategory;
	// Heavy ones on the ground floor, electric ones above, pedal bikes at the top.
	const struct { EVehicleCategory Kind; int32 Floor, Most; } Shares[] = {
		{ EVehicleCategory::Motorcycle, 0, 3 }, { EVehicleCategory::DirtBike, 0, 2 }, { EVehicleCategory::EBike, 1, 3 }, { EVehicleCategory::EScooter, 1, 3 },
		{ EVehicleCategory::MountainBike, 2, 1 }, { EVehicleCategory::BMX, 2, 1 }, { EVehicleCategory::RoadBike, 2, 1 }, { EVehicleCategory::DownhillBike, 2, 1 } };
	auto Put = [P](int32 Floor, FName Id)
	{
		if (P->GarageBays.Contains(Id)) return false;
		for (int32 I = Floor * PerFloor; I < (Floor + 1) * PerFloor; ++I) if (P->GarageBays[I].IsNone()) { P->GarageBays[I] = Id; return true; }
		return false;
	};
	for (const auto& Share : Shares)
	{
		int32 Left = Share.Most;
		// What this rider has already painted comes first, then a spread of the catalogue.
		for (const auto& Own : P->PaintPerVehicle)
			if (const auto* V = UMRVehicleLibrary::FindParams(Own.Key); V && V->Category == Share.Kind && Left > 0) Left -= Put(Share.Floor, Own.Key);
		TArray<FName> All;
		for (const auto& Info : UMRVehicleLibrary::GetAllVehicles())
			if (const auto* V = UMRVehicleLibrary::FindParams(Info.Id); V && V->Category == Share.Kind) All.Add(Info.Id);
		for (int32 I = 0; I < All.Num() && Left > 0; ++I) Left -= Put(Share.Floor, All[(I * 7) % All.Num()]);
	}
}

bool AMRGarage::Keep(UMRSaveGame* P, FName Id)
{
	if (!P || !UMRVehicleLibrary::FindParams(Id)) return false;
	Stock(P);
	if (P->GarageBays.Contains(Id)) return true;
	const int32 Free = P->GarageBays.IndexOfByKey(FName());
	if (Free == INDEX_NONE) return false;
	P->GarageBays[Free] = Id;
	return true;
}

void AMRGarage::Build(float Ground)
{
	using namespace MRMeshKit;
	using namespace MRGarageKit;
	bBuilt = true;
	SetActorLocationAndRotation(FVector(Plot(), Ground), FRotator(0.f, Yaw, 0.f));
	FMRMeshSection S[Count], Stops;
	const FVector Up(0, 0, 1);
	const float Roof = Storey * Floors;

	// ---- Floors: the ground, two with an opening over the ramp, and the roof ----
	Slabs(S[Floor], -HalfU - 12.f, HalfU + 12.f, -HalfV - 12.f, HalfV + 12.f, -90.f, 0.f);
	for (int32 F = 1; F < Floors; ++F)
	{
		const float Z = Storey * F;
		Slabs(S[Floor], -InU, InU, -InV, StairV0, Z - Slab, Z);
		Slabs(S[Floor], RampTop, InU, StairV0, InV, Z - Slab, Z);
		Slabs(S[Floor], -InU, HoleEnd, StairV0, InV, Z - Slab, Z);
		Slabs(S[Floor], HoleEnd, StairEnd, StairV0, RampV0 - 10.f, Z - Slab, Z);
		Rail(S, Stops, FVector(StairEnd, StairV0 - 5.f, Z), FVector(RampTop, StairV0 - 5.f, Z));
		Rail(S, Stops, FVector(StairEnd - 5.f, StairV0 - 5.f, Z), FVector(StairEnd - 5.f, RampV0 - 12.f, Z));
		Rail(S, Stops, FVector(HoleEnd - 5.f, RampV0 - 12.f, Z), FVector(StairEnd - 5.f, RampV0 - 12.f, Z));
		Rail(S, Stops, FVector(HoleEnd - 5.f, RampV0 - 12.f, Z), FVector(HoleEnd - 5.f, InV - 5.f, Z));
	}
	Slabs(S[Dark], -HalfU, HalfU, -HalfV, HalfV, Roof, Roof + Slab);
	for (const float Side : { -1.f, 1.f })
	{
		Slabs(S[Clad], -HalfU - 5.f, HalfU + 5.f, Side * HalfV - 12.f, Side * HalfV + 12.f, Roof, Roof + 85.f);
		Slabs(S[Clad], Side * HalfU - 12.f, Side * HalfU + 12.f, -HalfV - 5.f, HalfV + 5.f, Roof, Roof + 85.f);
		Slabs(S[Metal], -HalfU - 9.f, HalfU + 9.f, Side * HalfV - 16.f, Side * HalfV + 16.f, Roof + 85.f, Roof + 90.f);
		Slabs(S[Metal], Side * HalfU - 16.f, Side * HalfU + 16.f, -HalfV - 9.f, HalfV + 9.f, Roof + 85.f, Roof + 90.f);
	}

	// ---- Walls ----
	for (int32 F = 0; F < Floors; ++F)
	{
		const float Z = Storey * F, Top = Z + Storey;
		TArray<FOpening> Tall, High, Front;
		for (int32 I = 0; I < 4; ++I)
		{
			Tall.Add({ -750.f + I * 420.f, -510.f + I * 420.f, 95.f, 295.f });
			High.Add({ -1130.f + I * 620.f, -730.f + I * 620.f, 235.f, 325.f });
		}
		if (F == 0) Front = { { DoorV - DoorHalf, DoorV + DoorHalf, 0.f, DoorH, false }, { 130.f, 560.f, 95.f, 295.f } };
		else Front = Tall;
		Wall(S, Stops, false, 1.f, Z, Top, Front);
		Wall(S, Stops, false, -1.f, Z, Top, F ? Tall : TArray<FOpening>());
		Wall(S, Stops, true, -1.f, Z, Top, High);
		if (F == 0) High.Pop(); // the workbench wall
		Wall(S, Stops, true, 1.f, Z, Top, High);
	}
	// A bright line round the building over the door, and round the door itself.
	for (const float Side : { -1.f, 1.f })
	{
		Slabs(S[Lime], -HalfU - 7.f, HalfU + 7.f, Side * (HalfV + 4.f) - 4.f, Side * (HalfV + 4.f) + 4.f, Storey - 34.f, Storey - 26.f);
		Slabs(S[Lime], Side * (HalfU + 4.f) - 4.f, Side * (HalfU + 4.f) + 4.f, -HalfV - 7.f, HalfV + 7.f, Storey - 34.f, Storey - 26.f);
		Slabs(S[Glow], HalfU + 5.f, HalfU + 9.f, DoorV + Side * (DoorHalf + 14.f) - 3.f, DoorV + Side * (DoorHalf + 14.f) + 3.f, 0.f, DoorH + 17.f);
	}
	Slabs(S[Glow], HalfU + 5.f, HalfU + 9.f, DoorV - DoorHalf - 17.f, DoorV + DoorHalf + 17.f, DoorH + 11.f, DoorH + 17.f);

	// ---- The way out to the street ----
	const FTransform Here = GetActorTransform();
	const FVector Kerb = Here.TransformPosition(FVector(HalfU + 520.f, DoorV, 0.f));
	float KerbZ = Ground;
	AMRGeoWorld::GetGroundHeight(Kerb.X, Kerb.Y, KerbZ);
	const FVector A0(HalfU + 5.f, DoorV, -1.f), A1(HalfU + 520.f, DoorV, FMath::Min(-1.f, KerbZ - Ground - 1.f));
	const FQuat Tip = FRotationMatrix::MakeFromXZ(A1 - A0, Up).ToQuat();
	Box(S[Floor], (A0 + A1) * .5f - Tip.RotateVector(Up) * 30.f, Tip, FVector(FVector::Dist(A0, A1) * .5f, DoorHalf + 60.f, 30.f));

	// ---- Ramps and stairs, side by side, between each pair of floors ----
	for (int32 F = 0; F + 1 < Floors; ++F)
	{
		const float Z = Storey * F;
		const FVector High(RampTop, (RampV0 + InV) * .5f, Z + Storey), Low(RampFoot, (RampV0 + InV) * .5f, Z);
		const FQuat Lean = FRotationMatrix::MakeFromXZ(High - Low, Up).ToQuat();
		const FVector Out = Lean.RotateVector(Up);
		const float Long = FVector::Dist(High, Low);
		Box(S[Floor], (High + Low) * .5f - Out * 9.f, Lean, FVector(Long * .5f, (InV - RampV0) * .5f, 9.f));
		for (int32 I = 1; I < 26; ++I) // grip bars, flush enough to ride over
			Box(S[Step], FMath::Lerp(Low, High, I / 26.f), Lean, FVector(3.f, (InV - RampV0) * .5f - 14.f, .35f));
		for (const float V : { RampV0 + 4.f, InV - 4.f }) Box(S[Lime], (High + Low) * .5f + FVector(0, V - (RampV0 + InV) * .5f, 0), Lean, FVector(Long * .5f, 4.f, .5f));
		Rail(S, Stops, FVector(RampFoot + 180.f, RampV0 - 4.f, Z + 180.f * Storey / (RampTop - RampFoot)), FVector(RampTop, RampV0 - 4.f, Z + Storey));
		constexpr int32 Steps = 21;
		const float Rise = Storey / Steps, Tread = 28.f;
		for (int32 I = 1; I < Steps; ++I)
		{
			const float X1 = RampTop - Tread * (I - 1), T = Z + Storey - Rise * I;
			Slabs(S[Step], X1 - Tread - 3.f, X1, StairV0 + 2.f, RampV0 - 12.f, T - 14.f, T);
			Slabs(S[Lime], X1 - Tread - 3.2f, X1 - Tread, StairV0 + 2.f, RampV0 - 12.f, T - 4.f, T + .2f);
		}
		for (const float V : { StairV0 + 4.f, RampV0 - 15.f }) // stringers
			Bar(S[Dark], FVector(RampTop, V, Z + Storey - 26.f), FVector(RampTop - Tread * (Steps - 1), V, Z - 4.f), 5.f, 26.f);
	}

	// ---- Bays: painted lines, a wheel stop and a light over each row ----
	for (int32 F = 0; F < Floors; ++F)
	{
		const float Z = Storey * F;
		for (int32 I = 0; I <= PerFloor; ++I) Slabs(S[Lime], -1202.f + I * 300.f, -1198.f + I * 300.f, -InV, -590.f, Z - 1.f, Z + .4f);
		Slabs(S[Lime], -1202.f, 1202.f, -594.f, -590.f, Z - 1.f, Z + .4f);
		for (int32 I = 0; I < PerFloor; ++I)
		{
			const float U = -1050.f + I * 300.f;
			Slabs(S[Rubber], U - 45.f, U + 45.f, -InV, -InV + 12.f, Z, Z + 14.f);
			Slabs(S[Dark], U - 95.f, U + 95.f, -InV - 1.f, -InV + 2.f, Z + 172.f, Z + 204.f);
		}
		for (const float V : { -560.f, 120.f }) for (int32 I = 0; I < 5; ++I)
		{
			const float U = -1040.f + I * 520.f;
			Slabs(S[Dark], U - 118.f, U + 118.f, V - 12.f, V + 12.f, Z + Storey - Slab - 12.f, Z + Storey - Slab);
			Slabs(S[Glow], U - 112.f, U + 112.f, V - 8.f, V + 8.f, Z + Storey - Slab - 14.f, Z + Storey - Slab - 11.f);
		}
	}

	// ---- Ground floor: the workbench under the ramp ----
	{
		const float B = 1010.f, V = InV;
		Slabs(S[Wood], B - 250.f, B + 250.f, V - 72.f, V, 86.f, 93.f);
		for (const float U : { B - 242.f, B - 80.f, B + 80.f, B + 242.f }) for (const float D : { 66.f, 8.f }) Slabs(S[Dark], U - 4.f, U + 4.f, V - D - 4.f, V - D + 4.f, 0.f, 86.f);
		Slabs(S[Dark], B - 240.f, B + 240.f, V - 66.f, V, 22.f, 26.f);
		Slabs(S[Red], B + 85.f, B + 235.f, V - 64.f, V - 4.f, 26.f, 84.f);
		for (int32 I = 0; I < 4; ++I) Slabs(S[Metal], B + 100.f, B + 220.f, V - 68.f, V - 64.f, 34.f + I * 13.f, 37.f + I * 13.f);
		Slabs(S[Dark], B - 235.f, B + 235.f, V - 4.f, V, 118.f, 222.f); // tool board
		for (int32 I = 0; I < 9; ++I) // spanners, small to large
		{
			const FVector P(B - 215.f + I * 15.f, V - 6.f, 205.f);
			const float L = 18.f + I * 4.f, R = 1.2f + I * .16f;
			Tube(S[Metal], P, P - Up * L, R * .7f, R * .7f, 8);
			Torus(S[Metal], P - Up * (L + R * 1.6f), FVector::RightVector, R * 1.7f, R * .7f, 16, 6);
			Torus(S[Metal], P + Up * R * 1.6f, FVector::RightVector, R * 1.7f, R * .7f, 16, 6);
		}
		for (int32 I = 0; I < 6; ++I) // screwdrivers
		{
			const FVector P(B - 60.f + I * 13.f, V - 7.f, 205.f);
			Tube(S[I % 2 ? Red : Lime], P, P - Up * 11.f, 1.9f, 1.6f, 10);
			Tube(S[Metal], P - Up * 11.f, P - Up * (24.f + I * 2.f), .5f, .5f, 6);
		}
		for (int32 I = 0; I < 3; ++I) Torus(S[Metal], FVector(B + 70.f + I * 50.f, V - 7.f, 175.f), FVector::RightVector, 13.f + I * 3.f, 1.f, 36, 6); // sprockets
		// Vice, stool and a paddock stand.
		Slabs(S[Red], B - 190.f, B - 160.f, V - 78.f, V - 40.f, 93.f, 106.f);
		Slabs(S[Metal], B - 194.f, B - 156.f, V - 74.f, V - 66.f, 106.f, 116.f);
		Slabs(S[Metal], B - 194.f, B - 156.f, V - 58.f, V - 50.f, 106.f, 116.f);
		Tube(S[Metal], FVector(B - 175.f, V - 100.f, 100.f), FVector(B - 175.f, V - 60.f, 100.f), 1.6f, 1.6f, 10);
		Disc(S[Red], FVector(B - 20.f, V - 125.f, 62.f), Up, 0.f, 19.f, 6.f, 28);
		for (int32 I = 0; I < 4; ++I) { const float A = PI * .25f + I * PI * .5f; Tube(S[Metal], FVector(B - 20.f + FMath::Cos(A) * 12.f, V - 125.f + FMath::Sin(A) * 12.f, 60.f), FVector(B - 20.f + FMath::Cos(A) * 22.f, V - 125.f + FMath::Sin(A) * 22.f, 0.f), 1.4f, 1.4f, 8); }
	}
	// Tyres in the back corner of every floor, and somewhere to sit upstairs.
	for (int32 F = 0; F < Floors; ++F)
		for (int32 I = 0; I < 5 + F; ++I) Torus(S[Rubber], FVector(-1270.f + (I % 2) * 2.f, 330.f, Storey * F + 7.f + I * 13.f), Up, 27.f, 6.8f, 36, 10);
	for (int32 F = 1; F < Floors; ++F)
	{
		const float Z = Storey * F, U = -120.f, V = 150.f;
		Slabs(S[F == 1 ? Red : Dark], U - 120.f, U + 120.f, V - 45.f, V + 45.f, Z + 14.f, Z + 44.f);
		Slabs(S[F == 1 ? Red : Dark], U - 120.f, U + 120.f, V + 25.f, V + 50.f, Z + 44.f, Z + 88.f);
		for (const float Side : { -1.f, 1.f }) Slabs(S[F == 1 ? Red : Dark], U + Side * 120.f - 12.f, U + Side * 120.f + 12.f, V - 45.f, V + 50.f, Z + 14.f, Z + 64.f);
		Slabs(S[Wood], U - 60.f, U + 60.f, V - 150.f, V - 95.f, Z + 34.f, Z + 39.f);
		for (const float A : { -54.f, 54.f }) for (const float B : { -145.f, -100.f }) Slabs(S[Metal], U + A - 2.f, U + A + 2.f, V + B - 2.f, V + B + 2.f, Z, Z + 34.f);
		Tube(S[Lime], FVector(U - 25.f, V - 125.f, Z + 39.f), FVector(U - 25.f, V - 125.f, Z + 49.f), 4.f, 4.2f, 18);
		for (int32 I = 0; I < 3; ++I) // lockers along the back wall
		{
			const float L = -120.f + I * 62.f;
			Slabs(S[Dark], -InU, -InU + 48.f, L, L + 58.f, Z, Z + 88.f);
			Slabs(S[Lime], -InU + 48.f, -InU + 49.f, L + 44.f, L + 48.f, Z + 40.f, Z + 56.f);
		}
	}

	// ---- Components and materials ----
	struct FLook { FLinearColor Colour; float Metal, Rough, Shine; };
	const FLook Looks[Count] = {
		{ { .028f, .031f, .036f }, .5f, .5f, 0.f }, { { .50f, .51f, .49f }, 0.f, .85f, 0.f }, { { .15f, .155f, .16f }, 0.f, .42f, 0.f },
		{ { .09f, .092f, .095f }, 0.f, .8f, 0.f }, { { .55f, .56f, .58f }, 1.f, .3f, 0.f }, { { .02f, .021f, .024f }, .2f, .5f, 0.f },
		{ { .62f, .85f, .03f }, 0.f, .45f, .25f }, { { 1.f, .96f, .88f }, 0.f, .4f, 7.f }, { { .30f, .17f, .075f }, 0.f, .55f, 0.f },
		{ { .02f, .02f, .02f }, 0.f, .85f, 0.f }, { { .48f, .03f, .025f }, 0.f, .4f, 0.f } };
	auto Paint = [this](const FLook& L)
	{
		auto* M = UMaterialInstanceDynamic::Create(Surface, this);
		M->SetVectorParameterValue(TEXT("Color"), L.Colour);
		M->SetScalarParameterValue(TEXT("Metallic"), L.Metal);
		M->SetScalarParameterValue(TEXT("Roughness"), L.Rough);
		M->SetScalarParameterValue(TEXT("Emissive"), L.Shine);
		return M;
	};
	auto Mesh = [this](bool bSolid)
	{
		auto* C = NewObject<UProceduralMeshComponent>(this);
		C->SetupAttachment(RootComponent);
		C->bUseAsyncCooking = false; // nobody may ride through the floor while it cooks
		C->SetCollisionProfileName(bSolid ? TEXT("BlockAll") : TEXT("NoCollision"));
		C->RegisterComponent();
		return C;
	};
	auto* Hard = Mesh(true);
	auto* Soft = Mesh(false);
	for (int32 I = 0; I < Count; ++I)
	{
		const bool bSolid = I == Clad || I == Inner || I == Floor || I == Wood || I == Red || I == Dark;
		// The grip bars and steps share a look, but only the steps are stood on: both are solid.
		auto* C = bSolid || I == Step ? Hard : Soft;
		C->CreateMeshSection_LinearColor(I, S[I].V, S[I].T, S[I].N, {}, {}, {}, bSolid || I == Step);
		C->SetMaterial(I, Paint(Looks[I]));
	}
	auto* Unseen = Mesh(true);
	Unseen->CreateMeshSection_LinearColor(0, Stops.V, Stops.T, Stops.N, {}, {}, {}, true);
	Unseen->SetVisibility(false);

	for (int32 I = 0; I < 5; ++I) // the door, in sections
	{
		FMRMeshSection Leaf, Line, Grip;
		Box(Leaf, FVector::ZeroVector, FQuat::Identity, FVector(3.f, DoorHalf + 2.f, Panel * .5f - .6f));
		for (int32 K = 0; K < 4; ++K) Box(Leaf, FVector(3.2f, -150.f + K * 100.f, 0.f), FQuat::Identity, FVector(1.f, 42.f, 20.f));
		if (I == 2) Box(Line, FVector(4.4f, 0, 0), FQuat::Identity, FVector(.6f, DoorHalf, 5.f));
		if (I == 0) Box(Line, FVector(-1.f, 0, -Panel * .5f + 2.f), FQuat::Identity, FVector(4.f, DoorHalf + 2.f, 2.f));
		auto* C = Mesh(true);
		C->CreateMeshSection_LinearColor(0, Leaf.V, Leaf.T, Leaf.N, {}, {}, {}, true);
		C->SetMaterial(0, Paint(Looks[Metal]));
		if (Line.T.Num()) { C->CreateMeshSection_LinearColor(1, Line.V, Line.T, Line.N, {}, {}, {}, false); C->SetMaterial(1, Paint(Looks[Lime])); }
		DoorPanels.Add(C);
	}

	auto Words = [this](const FString& Text, const FVector& At, float Turn, float Size, FColor Colour)
	{
		auto* C = NewObject<UTextRenderComponent>(this);
		C->SetupAttachment(RootComponent);
		C->SetRelativeLocationAndRotation(At, FRotator(0.f, Turn, 0.f));
		C->SetHorizontalAlignment(EHTA_Center);
		C->SetVerticalAlignment(EVRTA_TextCenter);
		C->SetTextRenderColor(Colour);
		C->SetWorldSize(Size);
		C->SetText(FText::FromString(Text));
		C->SetCastShadow(false);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->RegisterComponent();
		return C;
	};
	const FColor Bright(224, 255, 51), Pale(236, 238, 232), Ink(20, 22, 26);
	Words(TEXT("MR//"), FVector(HalfU + 9.f, DoorV, Storey + 46.f), 0.f, 92.f, Bright);
	NameSign = Words(FString(), FVector(HalfU + 9.f, 345.f, 330.f), 0.f, 34.f, Pale);
	Words(TEXT("WORKSHOP"), FVector(1010.f, InV - 1.f, 262.f), -90.f, 44.f, Ink);
	for (int32 I = 0; I < Bays; ++I) BaySigns.Add(Words(FString(), FVector(-1050.f + 300.f * (I % PerFloor), -InV + 2.6f, Storey * (I / PerFloor) + 188.f), 90.f, 13.f, Pale));
	for (int32 F = 0; F < Floors; ++F)
	{
		Words(FString::Printf(TEXT("%d"), F), FVector(-InU + 1.f, -420.f, Storey * F + 215.f), 0.f, 120.f, Ink);
		// Hung at mid height: close to the ceiling they would burn white spots into it.
		for (int32 I = 0; I < 6; ++I)
		{
			auto* L = NewObject<UPointLightComponent>(this);
			L->SetupAttachment(RootComponent);
			L->SetRelativeLocation(FVector(-850.f + (I % 3) * 850.f, I < 3 ? -330.f : 400.f, Storey * F + 190.f));
			L->SetMobility(EComponentMobility::Movable);
			L->SetIntensityUnits(ELightUnits::Lumens);
			L->SetIntensity(2300.f);
			L->SetAttenuationRadius(1100.f);
			L->SetSourceRadius(40.f);
			L->SetSpecularScale(.12f);
			L->SetLightColor(FLinearColor(1.f, .95f, .86f));
			L->SetCastShadows(false);
			L->SetVisibility(false);
			L->RegisterComponent();
			Lamps.Add(L);
		}
	}
	if (Picture) // a framed print on the top floor
	{
		Poster = FImageUtils::ImportFileAsTexture2D(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Brand"), TEXT("Poster.png")));
		if (Poster)
		{
			const FVector C(-InU + 2.f, 420.f, Storey * 2 + 190.f), Out(0, 62, 0), Tall(0, 0, 93), N(1, 0, 0);
			auto* P = Mesh(false);
			P->CreateMeshSection_LinearColor(0, { C + Tall - Out, C + Tall + Out, C - Tall + Out, C - Tall - Out }, { 0, 1, 2, 0, 2, 3 }, { N, N, N, N }, { { 1, 0 }, { 0, 0 }, { 0, 1 }, { 1, 1 } }, {}, {}, false);
			auto* M = UMaterialInstanceDynamic::Create(Picture, this);
			M->SetTextureParameterValue(TEXT("Picture"), Poster);
			M->SetScalarParameterValue(TEXT("Glow"), .5f);
			P->SetMaterial(0, M);
		}
	}
	Bikes.SetNum(Bays);
	ShownIds.SetNum(Bays);
	ShownKeys.SetNum(Bays);
	Door = 1.f;
	MoveDoor(0.f, nullptr);
	int32 Tris = 0;
	for (const auto& Part : S) Tris += Part.T.Num() / 3;
	UE_LOG(LogTemp, Display, TEXT("Garage built on Faraday Street: %d triangles, street %.0f cm below the floor"), Tris, Ground - KerbZ);
}

void AMRGarage::DropBike(int32 Bay)
{
	if (Bikes[Bay]) Bikes[Bay]->DestroyComponent();
	Bikes[Bay] = nullptr;
	ShownIds[Bay] = FName();
	ShownKeys[Bay].Reset();
	BaySigns[Bay]->SetText(FText::GetEmpty());
}

void AMRGarage::BuildBike(int32 Bay, FName Id, const UMRSaveGame* P)
{
	const MRSim::FVehicleParams* Found = UMRVehicleLibrary::FindParams(Id);
	if (!Found) return;
	const MRSim::FVehicleParams Params = MRSim::ApplyTune(*Found, MRSim::FTune::FromCode(uint32(P->VehicleTune.FindRef(Id))));
	const FMRVehicleVisual Vis = MRBuildVehicleVisual(Params, Id.ToString());
	const float Span = Params.Wheelbase * 100.f, RF = Params.WheelRadiusFront * 100.f, RR = Params.WheelRadiusRear * 100.f;
	const FTransform Stand = FTransform(FRotator(0.f, 0.f, -9.f)) * BayPose(Bay).GetRelativeTransform(GetActorTransform()); // on its side stand
	FMRMeshSection S[int32(EMRVisMat::Count)];
	auto Add = [&](const FMRPartMesh& Part, const FVector& At)
	{
		for (int32 M = 0; M < int32(EMRVisMat::Count); ++M)
		{
			const int32 First = S[M].V.Num();
			for (const FVector& V : Part.S[M].V) S[M].V.Add(Stand.TransformPosition(V + At));
			for (const FVector& N : Part.S[M].N) S[M].N.Add(Stand.TransformVectorNoScale(N));
			for (const int32 T : Part.S[M].T) S[M].T.Add(T + First);
		}
	};
	Add(Vis.Body, FVector::ZeroVector);
	Add(Vis.Steer, FVector(Span, 0, 0));
	Add(Vis.FrontLowers, FVector(Span, 0, RF));
	Add(Vis.FrontWheel, FVector(Span, 0, RF));
	Add(Vis.RearWheel, FVector(0, 0, RR));
	if (Vis.bHasSwingarm) Add(Vis.Swingarm, Vis.SwingPivot);
	if (Vis.bHasCranks)
	{
		Add(Vis.Crank, Vis.BB);
		Add(Vis.Pedal[0], Vis.BB + FVector(-Vis.CrankLength, -Vis.PedalY, 0));
		Add(Vis.Pedal[1], Vis.BB + FVector(Vis.CrankLength, Vis.PedalY, 0));
	}
	auto* C = NewObject<UProceduralMeshComponent>(this);
	C->SetupAttachment(RootComponent);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetBoundsScale(1.f);
	C->RegisterComponent();
	int32 Section = 0;
	for (int32 M = 0; M < int32(EMRVisMat::Count); ++M)
	{
		if (!S[M].T.Num()) continue;
		C->CreateMeshSection_LinearColor(Section, S[M].V, S[M].T, S[M].N, {}, {}, {}, false);
		C->SetMaterial(Section++, AMRRideVehicle::MakeBikeMaterial(this, Surface, EMRVisMat(M), PaintFor(P, Id), P->RimColor, P->PlasticColor, Id));
	}
	Bikes[Bay] = C;
	FMRVehicleInfo Info;
	UMRVehicleLibrary::GetVehicleInfo(Id, Info);
	FString Name = Info.DisplayName.ToString();
	if (Name.Len() > 24) Name = Name.Left(23) + TEXT("...");
	BaySigns[Bay]->SetText(FText::FromString(Name));
}

void AMRGarage::MoveDoor(float DeltaSeconds, const AMRRideVehicle* Me)
{
	using namespace MRGarageKit;
	bool bWanted = false;
	const FVector Way = GetActorTransform().TransformPosition(FVector(HalfU, DoorV, 100.f));
	if (Me) bWanted = FVector::DistSquared(Me->GetActorLocation(), Way) < FMath::Square(1300.f);
	const float New = FMath::FInterpConstantTo(Door, bWanted ? 1.f : 0.f, DeltaSeconds, 1.15f);
	if (New == Door && DeltaSeconds > 0.f) return;
	Door = New;
	const float Lift = FMath::SmoothStep(0.f, 1.f, Door) * (DoorH + 8.f);
	for (int32 I = 0; I < DoorPanels.Num(); ++I)
	{
		const float Along = Panel * (I + .5f) + Lift, Bend = FMath::Clamp((Along - DoorH + 20.f) / 40.f, 0.f, 1.f);
		const FVector Up(InU - 6.f, DoorV, FMath::Min(Along, DoorH + 8.f)), Back(InU - 6.f - FMath::Max(0.f, Along - DoorH), DoorV, DoorH + 16.f);
		DoorPanels[I]->SetRelativeLocationAndRotation(FMath::Lerp(Up, Back, Bend), FRotator(Bend * 90.f, 0.f, 0.f));
		DoorPanels[I]->SetCollisionEnabled(Door < .3f ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	}
}

void AMRGarage::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const AMRRideVehicle* Me = PC ? Cast<AMRRideVehicle>(PC->GetPawn()) : nullptr;
	if (!Me) return;
	const double Far = FVector2D::Distance(FVector2D(Me->GetActorLocation()), Plot());
	if (!bBuilt)
	{
		if ((Slow -= DeltaSeconds) > 0.f || Far > 90000.) return;
		Slow = .5f;
		// The floor goes over the highest corner of the plot.
		float Ground = -1e9f;
		const FTransform Frame(FRotator(0.f, MRGarageKit::Yaw, 0.f), FVector(Plot(), 0.));
		for (const float U : { -1.f, -.5f, 0.f, .5f, 1.f }) for (const float V : { -1.f, 0.f, 1.f })
		{
			const FVector P = Frame.TransformPosition(FVector(U * HalfU, V * HalfV, 0.));
			float Z = 0.f;
			if (AMRGeoWorld::GetGroundHeight(P.X, P.Y, Z)) Ground = FMath::Max(Ground, Z);
		}
		Build((Ground > -1e8f ? Ground : 0.f) + 9.f);
		return;
	}
	if (Far > 30000.)
	{
		if (ShownCount()) for (int32 I = 0; I < Bays; ++I) DropBike(I);
		if (Lamps[0]->IsVisible()) for (auto& L : Lamps) L->SetVisibility(false);
		return;
	}
	MoveDoor(DeltaSeconds, Me);
	if (Far > 12000.) return;
	if (!Lamps[0]->IsVisible()) for (auto& L : Lamps) L->SetVisibility(true);

	const UMRGameInstance* Game = GetGameInstance<UMRGameInstance>();
	UMRSaveGame* P = Game ? Game->GetProfile() : nullptr;
	if (!P) return;
	if (!P->bGarageStocked || P->GarageBays.Num() != Bays) Stock(P);
	const FString Whose = P->PlayerName.ToUpper() + TEXT("'S GARAGE");
	if (NameSign->Text.ToString() != Whose) NameSign->SetText(FText::FromString(Whose));
	// One bike at a time, so arriving never stutters. The one being ridden leaves its bay empty.
	BikeWait -= DeltaSeconds;
	for (int32 I = 0; I < Bays; ++I)
	{
		const FName Id = P->GarageBays[I] == Me->GetVehicleId() ? FName() : P->GarageBays[I];
		const FString Key = Id.IsNone() ? FString() : FString::Printf(TEXT("%s|%d|%s|%s|%s"), *Id.ToString(), P->VehicleTune.FindRef(Id), *PaintFor(P, Id).ToString(), *P->RimColor.ToString(), *P->PlasticColor.ToString());
		if (Key == ShownKeys[I]) continue;
		if (!Id.IsNone() && BikeWait > 0.f) continue;
		DropBike(I);
		if (Id.IsNone()) continue;
		BuildBike(I, Id, P);
		ShownIds[I] = Id;
		ShownKeys[I] = Key;
		BikeWait = .12f;
	}
	// Everyone has their own garage: whoever is inside theirs is not in this one.
	for (TActorIterator<AMRRideVehicle> It(GetWorld()); It; ++It)
	{
		if (*It == Me) continue;
		const bool bIn = Inside(It->GetActorLocation(), -20.f);
		if (bIn == Hidden.Contains(*It)) continue;
		if (bIn) Hidden.Add(*It); else Hidden.Remove(*It);
		It->SetActorHiddenInGame(bIn);
		It->SetActorEnableCollision(!bIn);
	}
}
