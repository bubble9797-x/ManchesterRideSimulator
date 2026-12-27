#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MRCitySpots.generated.h"

/**
 * One-off places made by hand rather than from map data: the memorial in Piccadilly Gardens and the
 * poster on a building nearby. They look the same for everyone and are built once the ground is there.
 */
UCLASS()
class MANCHESTERRIDE_API AMRCitySpots : public AActor
{
	GENERATED_BODY()

public:
	AMRCitySpots();
	virtual void Tick(float DeltaSeconds) override;
	bool HasMemorial() const { return bMemorial; }
	bool HasPoster() const { return bPoster; }
	/** Where to stand, and which way to look, to see the poster. */
	FTransform PosterView() const { return View; }
	static FVector2D MemorialAt();

private:
	void BuildMemorial(float Ground);
	bool BuildPoster();
	class UTextRenderComponent* Letters(const FString& Text, const FVector& At, const FRotator& Facing, float Size, FColor Colour);

	UPROPERTY() TObjectPtr<class UMaterialInterface> Surface;
	UPROPERTY() TObjectPtr<class UMaterialInterface> Picture;
	UPROPERTY(Transient) TObjectPtr<class UTexture2D> Poster;
	FTransform View;
	int32 PosterTries = 0;
	bool bMemorial = false, bPoster = false;
};
