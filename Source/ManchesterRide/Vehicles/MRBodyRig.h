#pragma once

#include "CoreMinimal.h"
#include "Vehicles/MRRiderBuilder.h"
#include "MRBodyRig.generated.h"

class UCapsuleComponent;
class UPhysicsConstraintComponent;
class UProceduralMeshComponent;

/**
 * A person thrown about by Chaos physics: fifteen capsules held together by limited joints, one for
 * each piece of the rider mesh. A joint can be torn apart, which leaves a wound on both ends. Used by
 * crashed riders, passers-by and heroes alike.
 */
USTRUCT()
struct FMRBodyRig
{
	GENERATED_BODY()

	UPROPERTY(Transient) TArray<TObjectPtr<UCapsuleComponent>> Bodies;   // in EMRRiderSeg order
	UPROPERTY(Transient) TArray<TObjectPtr<UPhysicsConstraintComponent>> Joints; // Joints[I - 1] holds Bodies[I]
	UPROPERTY(Transient) TArray<TObjectPtr<UProceduralMeshComponent>> Wounds;
	TArray<FTransform> Offsets;
	TSet<int32> Lost;   // pieces torn from their parent
	TSet<int32> Broken; // pieces with a bone showing
	float Time = 0.f;

	bool IsActive() const { return Bodies.Num() > 0; }
	bool Begin(AActor* Owner, const FMRRiderPose& Pose, float Scale, const FVector& Velocity, const FVector& Spin);
	void Clear();
	/** Moves the visible pieces with the bodies and lets wounds bleed. */
	void Tick(float DeltaSeconds, const TArray<TObjectPtr<USceneComponent>>& Pieces);
	/** Tears a piece off, with everything below it. False if it was already gone or cannot come off. */
	bool Sever(int32 Piece, const TArray<TObjectPtr<USceneComponent>>& Pieces, const FVector& Kick);
	/** A broken bone through the skin at a point on that piece. */
	bool Fracture(int32 Piece, const TArray<TObjectPtr<USceneComponent>>& Pieces, const FVector& At, const FVector& Out);
	/** Pushes every piece away from a point. */
	void Push(const FVector& From, float Speed);

	static int32 ParentOf(int32 Piece);
	/** Contact speed (cm/s) that tears this piece off. */
	static float TearSpeed(int32 Piece);

private:
	struct FBleed { TWeakObjectPtr<USceneComponent> On; FVector At, Way; float Left, Strength; };
	TArray<FBleed> Bleeding;
	float Size = 1.f, Drip = 0.f;
	TWeakObjectPtr<AActor> Body;
	void AddWound(USceneComponent* On, const FVector& At, const FVector& Way, float Radius, int32 Bones, bool bOpen);
};
