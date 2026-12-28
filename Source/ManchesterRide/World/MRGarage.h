#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MRGarage.generated.h"

class AMRRideVehicle;
class UMRSaveGame;
class UProceduralMeshComponent;
class UMaterialInterface;

/**
 * The rider's own garage on Faraday Street: three floors of bikes and scooters, a ramp beside the
 * stairs and a roll-up door. The building stands in the same place for everyone, but what is inside
 * comes from the profile on this computer, and other riders who are inside theirs are not shown.
 * Local frame: +X out of the door, +Y towards the ramp, origin on the ground floor in the middle.
 */
UCLASS(NotPlaceable, Transient)
class MANCHESTERRIDE_API AMRGarage : public AActor
{
	GENERATED_BODY()

public:
	static constexpr int32 Floors = 3;
	static constexpr int32 PerFloor = 8;
	static constexpr int32 Bays = Floors * PerFloor;
	static constexpr float HalfU = 1350.f; // along X
	static constexpr float HalfV = 900.f;
	static constexpr float Storey = 380.f;
	static constexpr float RampTop = 700.f;
	static constexpr float RampFoot = -824.f;
	static constexpr float DoorV = -300.f;

	AMRGarage();
	virtual void Tick(float DeltaSeconds) override;

	static AMRGarage* Find(const UObject* WorldContext);
	static FVector2D Plot() { return FVector2D(87048., -34344.); }
	/** In the road outside the door. */
	static FVector2D Entrance();

	bool IsBuilt() const { return bBuilt; }
	bool Inside(const FVector& World, float Margin = 0.f) const;
	/** Where the back wheel stands, facing out of the bay. */
	FTransform BayPose(int32 Bay) const;
	/** The closest bay with a bike in it, or none. */
	int32 BayNear(const FVector& World, float Reach) const;
	bool AtBench(const FVector& World) const;
	bool Shown(int32 Bay) const { return Bikes.IsValidIndex(Bay) && Bikes[Bay] != nullptr; }
	FName ShownId(int32 Bay) const { return ShownIds.IsValidIndex(Bay) ? ShownIds[Bay] : FName(); }
	int32 ShownCount() const { int32 N = 0; for (const auto& B : Bikes) N += B != nullptr; return N; }
	float DoorOpen() const { return Door; }

	/** Gives a new profile its first few bikes. */
	static void Stock(UMRSaveGame* P);
	/** Puts a vehicle in a free bay. False when it is full. True if it is there already. */
	static bool Keep(UMRSaveGame* P, FName Id);
	static FLinearColor PaintFor(const UMRSaveGame* P, FName Id);
	static FString BayName(int32 Bay) { return FString::Printf(TEXT("Floor %d, bay %d"), Bay / PerFloor, Bay % PerFloor + 1); }

private:
	void Build(float Ground);
	void BuildBike(int32 Bay, FName Id, const UMRSaveGame* P);
	void DropBike(int32 Bay);
	void MoveDoor(float DeltaSeconds, const AMRRideVehicle* Me);

	UPROPERTY() TObjectPtr<UMaterialInterface> Surface;
	UPROPERTY() TObjectPtr<UMaterialInterface> Picture;
	UPROPERTY(Transient) TObjectPtr<class UTexture2D> Poster;
	UPROPERTY(Transient) TArray<TObjectPtr<UProceduralMeshComponent>> Bikes;
	UPROPERTY(Transient) TArray<TObjectPtr<UProceduralMeshComponent>> DoorPanels;
	UPROPERTY(Transient) TArray<TObjectPtr<class UPointLightComponent>> Lamps;
	UPROPERTY(Transient) TArray<TObjectPtr<class UTextRenderComponent>> BaySigns;
	UPROPERTY(Transient) TObjectPtr<class UTextRenderComponent> NameSign;
	TArray<FName> ShownIds;
	TArray<FString> ShownKeys;
	TSet<TWeakObjectPtr<AMRRideVehicle>> Hidden;
	float Door = 0.f, Slow = 0.f, BikeWait = 0.f;
	bool bBuilt = false;
};
