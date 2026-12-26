#include "Core/MRPlayerController.h"
#include "Vehicles/MRRideVehicle.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Kismet/GameplayStatics.h"

bool AMRPlayerController::IsFreeCamera() const
{
	return FreeCamera.IsValid();
}

void AMRPlayerController::StartFreeCamera(bool Photo)
{
#if SINGLE_PLAYER_OFFLINE
	auto* Ride=GetVehicle();
	if (!CanPlaySolo() || bSoloDrive || IsFreeCamera() || !Ride || !PlayerCameraManager ||
		Ride->IsReplayPlaying() || Ride->GetSimState().bCrashed) return;
	FActorSpawnParameters Params;
	Params.ObjectFlags|=RF_Transient;
	Params.Owner=this;
	auto* Cam=GetWorld()->SpawnActor<ACameraActor>(PlayerCameraManager->GetCameraLocation(),
		PlayerCameraManager->GetCameraRotation(),Params);
	if (!Cam) { LocalNotice(TEXT("Camera unavailable"));return; }
	if (IsMenuOpen()) CloseMenu();
	FreeCamera=Cam;
	bTrainerDirty=true;
	bPhotoCapture=Photo;
	BeforePhotoTime=TuneTime;
	if (Photo) ChangeClock(.1f);
	Cam->GetCameraComponent()->bConstrainAspectRatio=false;
	Cam->GetCameraComponent()->SetFieldOfView(72.f);
	SetViewTarget(Cam);
	ApplyInputContexts();
#endif
}

void AMRPlayerController::ExitFreeCamera()
{
#if SINGLE_PLAYER_OFFLINE
	if (!IsFreeCamera() && !bPhotoCapture) return;
	if (bPhotoCapture)
	{
		TuneTime=CanPlaySolo()?BeforePhotoTime:1.f;
		UGameplayStatics::SetGlobalTimeDilation(this,TuneTime);
	}
	bPhotoCapture=false;
	if (auto* Ride=GetVehicle()) SetViewTarget(Ride);
	if (auto* Cam=FreeCamera.Get()) Cam->Destroy();
	FreeCamera.Reset();
	ApplyInputContexts();
#endif
}

void AMRPlayerController::TickFreeCamera(float Dt)
{
#if SINGLE_PLAYER_OFFLINE
	auto* Cam=FreeCamera.Get();
	if (!Cam) return;
	auto* Ride=GetVehicle();
	if (!Ride || !CanPlaySolo() || GetViewTarget()!=Cam) {ExitFreeCamera(); return;}
	const float RealStep=FMath::Clamp(Dt/FMath::Max(.1f,TuneTime),0.f,.08f);
	auto Key=[this](FKey K){return IsInputKeyDown(K)?1.f:0.f;};
	auto Stick=[this](FKey K){const float A=GetInputAnalogKeyState(K); return FMath::Abs(A)>.15f?A:0.f;};
	float MX=0,MY=0; GetInputMouseDelta(MX,MY);
	FRotator R=Cam->GetActorRotation();
	R.Yaw+=MX*.18f+Stick(EKeys::Gamepad_RightX)*115.f*RealStep;
	R.Pitch=FMath::Clamp(R.Pitch+MY*.18f+Stick(EKeys::Gamepad_RightY)*90.f*RealStep,-85.,85.);
	R.Roll=0;
	Cam->SetActorRotation(R);
	auto* Lens=Cam->GetCameraComponent();
	const float Zoom=GetInputAnalogKeyState(EKeys::MouseWheelAxis)*3.f+
		(Key(EKeys::Gamepad_DPad_Up)-Key(EKeys::Gamepad_DPad_Down))*35.f*RealStep;
	Lens->SetFieldOfView(FMath::Clamp(Lens->FieldOfView-Zoom,24.f,115.f));
	const FVector Move=R.Vector()*(Key(EKeys::W)-Key(EKeys::S)+Stick(EKeys::Gamepad_LeftY))+
		Cam->GetActorRightVector()*(Key(EKeys::D)-Key(EKeys::A)+Stick(EKeys::Gamepad_LeftX))+
		FVector::UpVector*(Key(EKeys::E)-Key(EKeys::Q)+Key(EKeys::Gamepad_RightShoulder)-Key(EKeys::Gamepad_LeftShoulder));
	const FVector Start=Cam->GetActorLocation(), Anchor=Ride->GetActorLocation();
	const FVector Aim=Start+Move.GetClampedToMaxSize(1)*RealStep*(IsInputKeyDown(EKeys::LeftShift)?1900.:600.);
	const FVector End=Anchor+(Aim-Anchor).GetClampedToMaxSize(8000);
	if (End.Equals(Start,.01)) return;
	FHitResult Hit;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MRFreeCamera),false,Ride);
	const bool Blocked=GetWorld()->SweepSingleByChannel(Hit,Start,End,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(14.f),Query);
	Cam->SetActorLocation(Blocked?Hit.Location:End);
#endif
}
