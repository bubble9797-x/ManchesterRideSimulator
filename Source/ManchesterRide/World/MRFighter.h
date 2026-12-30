#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/MRRiderLook.h"
#include "Net/MRNetTypes.h"
#include "Sim/Heroes.h"
#include "Vehicles/MRBodyRig.h"
#include "World/MREffects.h"
#include "MRFighter.generated.h"

class UCapsuleComponent;
class UProceduralMeshComponent;

/** One attack, in Unreal units. Everyone it reaches is hurt, knocked about and, if it is hard enough, torn. */
struct FMRStrike
{
	FVector From = FVector::ZeroVector, Way = FVector::ForwardVector;
	float Range = 5000.f, Cone = 2.f; // cm, degrees either side
	float Damage = 1.f, Force = 300.f; // points, cm/s
	int32 Most = 1;
	bool bRound = false;              // everyone within Range of From
	int32 Side = -1;                  // spares this side; -1 spares nobody
	const AActor* By = nullptr;
};

/**
 * A person on their own two feet: a passer-by from the NPC gun, or a hero or villain. Walks, runs,
 * jumps and flies with the riders' body and joints, and falls as a Chaos ragdoll. Each game has its own
 * copy; online, another rider's fighter (bRemote) follows the poses their game sends.
 */
UCLASS(NotPlaceable, Transient)
class MANCHESTERRIDE_API AMRFighter : public AActor
{
	GENERATED_BODY()

public:
	AMRFighter();
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** A stranger with random clothes. */
	void MakeCivilian(int32 Seed);
	void MakeHero(int32 Index);

	/** Hits everyone the strike reaches. Returns how many. */
	static int32 Strike(UWorld* World, const FMRStrike& S);
	/** Passers-by near a loud noise run from it. */
	static void Scare(UWorld* World, const FVector& From, float Range);
	/** Puts a stranger on the ground there; the oldest leaves when there are too many. */
	static AMRFighter* SpawnCivilian(UWorld* World, const FVector& Ground, float Yaw);
	static void ClearCivilians(UWorld* World);
	static constexpr int32 MostCivilians = 12;

	bool IsHero() const { return HeroId >= 0; }
	int32 GetHeroId() const { return HeroId; }
	const MRHero::FHero& GetHero() const { return MRHero::Hero(HeroId); }
	int32 GetSide() const { return IsHero() ? int32(GetHero().Villain) : -1; }
	bool IsDown() const { return Rig.IsActive(); }
	float DownFor() const { return Rig.Time; }
	bool IsFlying() const { return bFlying; }
	bool IsGrounded() const { return bGrounded; }
	const FMRBodyRig& GetRig() const { return Rig; }
	FVector GetChest() const;
	FVector GetHand() const;
	float GetPace() const { return float(Velocity.Size2D()) / 100.f; }

	// What whoever is in charge wants, set every frame.
	FVector Want = FVector::ZeroVector; // direction to go, up to length 1
	FRotator Aim = FRotator::ZeroRotator;
	bool bSprint = false, bFaceAim = false, bArmed = false;
	void Jump();
	void SetFlying(bool bOn);
	/** Uses a power. False if it is not ready. */
	bool UsePower(int32 Index, bool bEcho = false); // an echo only shows it: another game has done the work
	void Hurt(float Damage, const FVector& Point, const FVector& Push);
	void Knock(const FVector& Push) { Velocity += Push; bGrounded = false; }
	/** Falls as a ragdoll, and comes apart if the last hit was hard enough. */
	void Fall(const FVector& Push, float Overkill, const FVector& Point);
	/** Back on their feet, healed, somewhere else. */
	void Rise(const FVector& Ground, float Yaw);

	// Online
	bool bRemote = false;
	uint16 NetId = 0;
	FString Label;
	void Follow(const FMRFightPose& P);
	FMRFightPose GetPose() const;
	TFunction<void(float Damage, const FVector& Point, const FVector& Push)> OnStruck; // you hit another rider's fighter
	TFunction<void(int32 Power)> OnPower;

	MRHero::FState State;
	TWeakObjectPtr<AActor> LastHitBy;
	int32 Hits = 0;

	static constexpr float Middle = 95.f; // actor centre above the soles

private:
	struct FStyle
	{
		FMRRiderLook Look;
		FLinearColor Top = FLinearColor::Gray, Mask = FLinearColor::Black, Glow = FLinearColor::White;
		uint32 Extras = 0;
		bool bHero = false;
	};
	void Build(const FStyle& Style);
	void Move(float Dt);
	void Drift(float Dt);
	void StepFeet(float Pace, float Dt);
	FMRFightPose Told;
	float ToldAge = 0;
	void Pose(float Dt);
	void Wander(float Dt);

	UPROPERTY(VisibleAnywhere) TObjectPtr<UCapsuleComponent> Body;
	UPROPERTY(Transient) TArray<TObjectPtr<USceneComponent>> Pieces;
	UPROPERTY(Transient) TArray<TObjectPtr<UProceduralMeshComponent>> Meshes;
	UPROPERTY(Transient) FMRBodyRig Rig;
	UPROPERTY() TObjectPtr<UMaterialInterface> Surface;
	UPROPERTY() TObjectPtr<UMaterialInterface> Skin;
	FMRRiderDims Dims;
	FMRRiderPose LastPose; // world space
	FVector Velocity = FVector::ZeroVector;
	int32 HeroId = -1;
	bool bGrounded = false, bFlying = false;
	float Phase = 0, Landed = 1, Swing = 1, FlyBlend = 0, Reach = 0;
	int32 SwingArm = 1;
	// Strangers only.
	float Think = 0, Panic = 0, Yaw = 0;
	FRandomStream Mind;
};
