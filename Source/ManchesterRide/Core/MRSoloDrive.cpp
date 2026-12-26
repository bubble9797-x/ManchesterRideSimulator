#include "Core/MRPlayerController.h"
#include "Core/MRSaveGame.h"
#include "Core/MRGameInstance.h"
#include "Net/MRServerClient.h"
#include "Vehicles/MRRideVehicle.h"

bool AMRPlayerController::IsOfflineSession() const
{
	const auto* Server=GetServer();
	const auto* GI=GetMRGameInstance();
	return IsLocalController() && GetNetMode()==NM_Standalone && GI && !GI->IsSessionPending()
		&& Server && Server->GetState()==EMRServerState::Offline;
}

bool AMRPlayerController::CanPlaySolo() const
{
	return !bActivityActive && IsOfflineSession();
}

void AMRPlayerController::SetSoloDrive(bool Enable)
{
	const bool Next=Enable && CanPlaySolo();
	if (Next==bSoloDrive) return;
	bSoloDrive=Next; bWideRing=false;
	bSelector=bRingVisible=false;
	PulseSlot=RingScore=0;
	RingCooldown=RingFlash=RingTime=0;
	if (auto* V=GetVehicle()) V->ClearPulse();
}

void AMRPlayerController::TickSoloDrive(float Dt)
{
	if (!bSoloDrive) return;
	auto* V=GetVehicle();
	if (!CanPlaySolo() || !V || V->IsReplayPlaying() || V->IsOnFoot()) {SetSoloDrive(false);return;}
	bRingVisible=!IsMenuOpen() && !bChatOpen && !bMapOpen && !bWheelVisible && !bPlayerListHeld && !V->GetSimState().bCrashed;
	if (!bRingVisible) {bSelector=false; V->ClearPulse();return;}
	RingCooldown=FMath::Max(0.f,RingCooldown-Dt);
	RingFlash=FMath::Max(0.f,RingFlash-Dt);
	bSelector=IsInputKeyDown(EKeys::MiddleMouseButton);
	if (bSelector)
	{
		float X,Y; GetInputMouseDelta(X,Y);
		if (X*X+Y*Y>1.f) PulseSlot=(FMath::RoundToInt(FMath::Atan2(X,Y)*1.5f/PI)+3)%3;
		RingCooldown=.2f;
		return;
	}
	// Abstract screen-space targets. They never trace against actors, riders or traffic.
	RingTime+=Dt;
	RingOffset=FVector2D(125.f*FMath::Sin(RingTime*1.6f),65.f*FMath::Sin(RingTime*3.2f));
	if (!IsInputKeyDown(EKeys::RightMouseButton)) return;
	const bool Fire=RingCooldown<=0 && WasInputKeyJustPressed(EKeys::LeftMouseButton);
	V->FocusPulse(PlayerCameraManager->GetCameraRotation(),Fire);
	if (!Fire) return;
	constexpr float Wait[]={.36f,.65f,.95f};
	constexpr float Width[]={34,57,20};
	constexpr int Points[]={2,1,5};
	RingCooldown=Wait[PulseSlot];
	if (RingOffset.Size()>Width[PulseSlot]*(bWideRing?1.5f:1.f)) return;
	RingFlash=.25f;
	RingScore+=Points[PulseSlot];
	if (!bTrainerDirty) if (auto* P=GetProfile()) P->SoloRingBest=FMath::Max(P->SoloRingBest,RingScore);
}
