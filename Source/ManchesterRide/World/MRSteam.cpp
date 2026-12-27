#include "World/MRGeoWorld.h"
#include "World/MRWorldEnvironment.h"
#include "Core/MRPlayerController.h"
#include "Core/MRSaveGame.h"
#include "Vehicles/MRMistBatch.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

// Steam from the nearest street covers. One mesh section with a fixed vertex count, at most
// 20 updates a second. Stronger on cold nights and in the wet, off with Basic weather detail.
void AMRGeoWorld::TickSteam(float Dt)
{
	constexpr int32 MaxVents=5, Puffs=7;
	if(IsRunningDedicatedServer()) return;
	SteamDelay-=Dt;
	if(SteamDelay>0) return;
	SteamDelay=.05f;
	const auto* PC=Cast<AMRPlayerController>(GetWorld()->GetFirstPlayerController());
	const auto* Profile=PC?PC->GetProfile():nullptr;
	const auto* Env=AMRWorldEnvironment::Get(this);
	ActiveVents.Reset();
	if(Profile && Env && PC->PlayerCameraManager && Profile->WeatherDetail>0 && !bPhotoMode)
	{
		const FVector View=PC->PlayerCameraManager->GetCameraLocation();
		for(const auto& Cell:Loaded)
			for(const FVector& Vent:Cell.Value.Vents)
				if(FVector::DistSquared(Vent,View)<FMath::Square(9000.)) ActiveVents.Add(Vent);
		ActiveVents.Sort([&](const FVector& A,const FVector& B){return FVector::DistSquared(A,View)<FVector::DistSquared(B,View);});
		if(ActiveVents.Num()>MaxVents) ActiveVents.SetNum(MaxVents);
	}
	if(ActiveVents.IsEmpty())
	{
		if(Steam && Steam->IsVisible()) Steam->SetVisibility(false);
		return;
	}
	const bool Create=!Steam;
	if(Create)
	{
		auto* Mat=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/MR/Materials/M_MRDamageMist.M_MRDamageMist"));
		if(!Mat) { SteamDelay=10; return; }
		Steam=NewObject<UProceduralMeshComponent>(this);
		Steam->SetupAttachment(Root);
		Steam->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Steam->SetCastShadow(false);
		Steam->SetMaterial(0,Mat);
		Steam->RegisterComponent();
	}
	const FQuat Q=PC->PlayerCameraManager->GetCameraRotation().Quaternion();
	const FVector Right=Q.GetRightVector(), Up=Q.GetUpVector();
	const float Time=GetWorld()->GetTimeSeconds();
	const float Strength=.10f+.17f*FMath::Max(CurrentNight,Env->RainLevel());
	const float Shade=FMath::Lerp(.52f,.13f,CurrentNight);
	FMRMistBatch Batch;
	Batch.Positions.Reserve(MaxVents*Puffs*FMRMistBatch::PuffVertices);
	Batch.Colors.Reserve(MaxVents*Puffs*FMRMistBatch::PuffVertices);
	for(int32 V=0;V<MaxVents;++V)
		for(int32 I=0;I<Puffs;++I)
		{
			if(!ActiveVents.IsValidIndex(V))
			{
				Batch.Puff(ActiveVents[0],FVector::ZeroVector,FVector::ZeroVector,FLinearColor::Transparent,Create);
				continue;
			}
			const float Seed=FMath::Frac(float(ActiveVents[V].X*.0137+ActiveVents[V].Y*.0071));
			const float Age=FMath::Frac(Time*.24f+float(I)/Puffs+Seed);
			const FVector Drift(38*Age*Age+9*FMath::Sin(I*2.1f+Time*.6f)*Age,24*Age*Age,8+165*Age);
			const float Radius=13+46*Age;
			const float Alpha=Strength*FMath::Sin(PI*FMath::Min(1.f,Age*1.02f))*(1-.45f*Age);
			Batch.Puff(ActiveVents[V]+Drift,Right*Radius,Up*Radius*1.2,FLinearColor(Shade,Shade,Shade*1.03f,Alpha),Create);
		}
	if(Create) Steam->CreateMeshSection_LinearColor(0,Batch.Positions,Batch.Indices,{},{},Batch.Colors,{},false);
	else Steam->UpdateMeshSection_LinearColor(0,Batch.Positions,{},{},Batch.Colors,{});
	if(!Steam->IsVisible()) Steam->SetVisibility(true);
}
