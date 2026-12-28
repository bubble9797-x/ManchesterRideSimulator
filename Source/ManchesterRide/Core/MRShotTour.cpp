// Editor only: -ShotTour=<file> visits many places in one launch and saves a picture of each, then quits.
// Lines: name,lat,lon,heightM,compassYaw,pitch[,clear]. With "ride" as the height the camera is the player's own behind the bike,
// and an eighth word "foot" gets off first. With "side" as the height the camera stands beside the rider: an eighth word
// "walk", "sprint" or "jump" is done on foot, and "bike:<id>:<kit 0-4>" shows that vehicle. Use a disposable -UserDir.
#include "Core/MRPlayerController.h"

#if WITH_EDITOR
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GeoProjection.h"
#include "Misc/FileHelper.h"
#include "Sim/Tuning.h"
#include "UnrealClient.h"
#include "Vehicles/MRRideVehicle.h"
#include "World/MRGeoWorld.h"
#include "World/MRCitySpots.h"
#include "EngineUtils.h"

bool AMRPlayerController::TickShotTour()
{
	static TArray<FString> Stops;
	static int32 At = -1, Wait = 0, BlastAt = -1, SideWay = 0;
	static bool bSideBike = false;
	static TWeakObjectPtr<ACameraActor> SideCam;
	static bool bTour = [&]()
	{
		FString File;
		return FParse::Value(FCommandLine::Get(), TEXT("ShotTour="), File) && FFileHelper::LoadFileToStringArray(Stops, *File);
	}();
	if (!bTour) return false;
	AMRRideVehicle* V = GetVehicle();
	AMRGeoWorld* Geo = AMRGeoWorld::Find(this);
	if (!V || !Geo || GetWorld()->GetTimeSeconds() < 3.f) return true;
	if (Wait > 0)
	{
		if (SideCam.IsValid() && GetViewTarget() == SideCam.Get())
		{
			const FVector Right = V->GetActorRightVector(), Look = V->GetActorLocation() + FVector(0, 0, bSideBike ? -8.f : 25.f);
			SideCam->SetActorLocationAndRotation(Look + Right * (bSideBike ? 270.f : 420.f) + FVector(0, 0, 45), (-Right * (bSideBike ? 270.f : 420.f) - FVector(0, 0, 45)).Rotation());
			V->WalkShow = Wait < 60 ? SideWay : 0; // 60 frames of it before the picture; a jump starts just before
			if (SideWay == 3) V->WalkShow = Wait > 16 && Wait < 60 ? 2 : Wait <= 16 ? 3 : 0;
		}
		if (--Wait == BlastAt) V->SelfDestruct();
		if (Wait == 4)
		{
			TArray<FString> W; Stops[At].ParseIntoArray(W, TEXT(","));
			FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), W[0] + TEXT(".png")), false, false);
		}
		return true;
	}
	do ++At; while (Stops.IsValidIndex(At) && Stops[At].TrimStartAndEnd().IsEmpty());
	if (!Stops.IsValidIndex(At))
	{
		FFileHelper::SaveStringToFile(TEXT("done"), *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("tour.done")));
		FPlatformMisc::RequestExit(false);
		return true;
	}
	TArray<FString> W; Stops[At].ParseIntoArray(W, TEXT(","));
	if (W.Num() < 6) { UE_LOG(LogTemp, Error, TEXT("Tour line %d is incomplete"), At); return true; }
	double X = 0, Y = 0;
	MRGeo::LocalToUnreal(MRGeo::ToLocal(MRGeo::FLatLon{ FCString::Atod(*W[1]), FCString::Atod(*W[2]) }), X, Y);
	const FRotator Aim(FCString::Atof(*W[5]), FCString::Atof(*W[4]) - 90.f, 0);
	const bool bRide = W[3] == TEXT("ride");
	if (V->IsBlown()) V->RequestRespawn();
	float Ground = 0;
	AMRGeoWorld::GetGroundHeight(X, Y, Ground);
	V->SetActorLocationAndRotation(FVector(X, Y, Ground + (bRide ? 120.f : 60.f)), FRotator(0, Aim.Yaw, 0), false, nullptr, ETeleportType::TeleportPhysics);
	if (W[3] == TEXT("side") && W.Num() > 7)
	{
		TArray<FString> B; W[7].ParseIntoArray(B, TEXT(":"));
		bSideBike = B[0] == TEXT("bike") && B.Num() > 1;
		SideWay = B[0] == TEXT("walk") ? 1 : B[0] == TEXT("sprint") ? 2 : B[0] == TEXT("jump") ? 3 : 0;
		if (bSideBike)
		{
			if (V->IsOnFoot()) V->ToggleOnFoot();
			V->InitVehicle(FName(*B[1]), FLinearColor(.02f, .16f, .42f), FLinearColor(.03f, .05f, .2f), FLinearColor::White);
			MRSim::FTune Tune;
			Tune.Kit = B.Num() > 2 ? FCString::Atoi(*B[2]) : 0;
			V->SetTune(int32(Tune.Code()));
		}
		if (!SideCam.IsValid()) SideCam = GetWorld()->SpawnActor<ACameraActor>();
		SideCam->GetCameraComponent()->SetFieldOfView(bSideBike ? 48.f : 55.f);
		SideCam->GetCameraComponent()->bConstrainAspectRatio = false;
		SetViewTarget(SideCam.Get());
	}
	else if (bRide) SetViewTarget(V);
	else
	{
		static TWeakObjectPtr<ACameraActor> Cam;
		if (!Cam.IsValid()) Cam = GetWorld()->SpawnActor<ACameraActor>();
		Cam->GetCameraComponent()->SetFieldOfView(70.f);
		Cam->GetCameraComponent()->bConstrainAspectRatio = false;
		Cam->SetActorLocationAndRotation(FVector(X, Y, Ground + FCString::Atof(*W[3]) * 100.f), Aim);
		if (W[0] == TEXT("poster"))
			for (TActorIterator<AMRCitySpots> It(GetWorld()); It; ++It)
				if (It->HasPoster()) Cam->SetActorTransform(It->PosterView());
		SetViewTarget(Cam.Get());
	}
	Geo->SettleStreaming(45.0);
	if (W.Num() > 7 && ((bRide && W[7] == TEXT("foot")) || (W[3] == TEXT("side") && !bSideBike)) && !V->IsOnFoot()) V->ToggleOnFoot();
	UE_LOG(LogTemp, Display, TEXT("Tour stop %d %s"), At, *W[0]);
	Wait = At == 0 ? 240 : 90; // let exposure and shaders settle
	BlastAt = W.Num() > 7 && W[7].StartsWith(TEXT("blast")) ? 4 + FCString::Atoi(*W[7].Mid(5)) : -1; // "blast20": blown up 20 frames before the picture
	return true;
}
#endif
