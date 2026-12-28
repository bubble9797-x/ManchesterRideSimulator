#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Sim/Heroes.h"
#include "MRHeroMatch.generated.h"

class ACameraActor;
class AMRFighter;
class UMRServerClient;

/**
 * One match of Heroes & Villains: three against three in the streets around the player, first side to
 * MRHero::WinScore. The first fighter is the player's; the others think for themselves. On a player server
 * in this mode the others are the riders who are there, and the server keeps the score (MRHeroOnline.cpp).
 */
UCLASS(NotPlaceable, Transient)
class MANCHESTERRIDE_API AMRHeroMatch : public AActor
{
	GENERATED_BODY()

public:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** With a server: fights the riders on it instead of the computer. */
	bool Begin(int32 HeroId, const FVector& Around, float Yaw, UMRServerClient* Server = nullptr);
	bool IsOnline() const { return bOnline; }
	void Restart();
	void Step(float Dt);
	/** Places the view behind the player's fighter and works out what they are aiming at. */
	void View(float Dt, const FRotator& Look);

	AMRFighter* GetPlayer() const { return Fighters.Num() ? Fighters[0].Get() : nullptr; }
	const TArray<TObjectPtr<AMRFighter>>& GetFighters() const { return Fighters; }
	ACameraActor* GetCamera() const { return Camera; }
	float BackIn(int32 Index) const { return Brains.IsValidIndex(Index) ? Brains[Index].Back : 0.f; }
	FVector GetAimPoint() const { return AimPoint; }

	MRHero::FMatch Match;
	struct FNews { FString By, Who; bool bVillainFell; double At; };
	TArray<FNews> News;
	int32 Defeats = 0, Falls = 0; // the player's own

	static constexpr float RespawnTime = 4.f;

private:
	struct FBrain
	{
		TWeakObjectPtr<AMRFighter> Target;
		float Think = 0, Side = 1, Wait = 0, Back = 0, Stuck = 0;
		FRotator Error = FRotator::ZeroRotator;
		bool bCounted = false;
	};
	bool FindSpot(const FVector& Near, float Least, float Most, FVector& Out) const;
	void Control(int32 Index, float Dt);
	void JoinOnline(UMRServerClient* Client);
	void SyncOnline(float Dt);
	AMRFighter* Find(uint16 Id) const;
	bool Company(FVector& Out) const;
	TWeakObjectPtr<UMRServerClient> Net;
	bool bOnline = false;
	float NextPose = 0;

	UPROPERTY(Transient) TArray<TObjectPtr<AMRFighter>> Fighters;
	UPROPERTY(Transient) TObjectPtr<ACameraActor> Camera;
	TArray<FBrain> Brains;
	FVector Home = FVector::ZeroVector, AimPoint = FVector::ZeroVector;
	float Boom = 380.f;
};
