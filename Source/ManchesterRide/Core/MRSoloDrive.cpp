#include "Core/MRPlayerController.h"
#include "Core/MRDriveBySave.h"
#include "Core/MRSaveGame.h"
#include "Core/MRGameInstance.h"
#include "Input/MRInputConfig.h"
#include "Net/MRServerClient.h"
#include "Vehicles/MRRideVehicle.h"
#include "World/MRDriveByArena.h"
#include "EnhancedPlayerInput.h"
#include "Kismet/GameplayStatics.h"

bool AMRPlayerController::IsOfflineSession() const
{
	const auto* Server=GetServer();
	const auto* GI=GetMRGameInstance();
	return IsLocalController() && GetNetMode()==NM_Standalone && GI && !GI->IsSessionPending()
		&& Server && Server->GetState()==EMRServerState::Offline;
}

// The mode manager: one answer to "what is being played", and Sim/PlayMode.h says what that allows.
MRSim::EPlayMode AMRPlayerController::GetPlayMode() const
{
	using MRSim::EPlayMode;
	if (!IsOfflineSession()) return EPlayMode::Online;
	return bActivityActive?EPlayMode::TimedRoute:bSoloDrive?EPlayMode::DriveBy:EPlayMode::FreeRoam;
}

bool AMRPlayerController::CanPlaySolo() const { return GetRules().Trainer; }
bool AMRPlayerController::IsSoloDrive() const { return GetRules().Combat; }

bool AMRPlayerController::TrafficHidden() const
{
	const UMRSaveGame* P=GetProfile();
	return (bHideTraffic && CanPlaySolo()) || (P && !P->bTraffic);
}

void AMRPlayerController::SetSoloDrive(bool Enable)
{
	const bool Next=Enable && CanPlaySolo();
	if (Next==bSoloDrive) return;
	if (!Next) BankDriveRun();
	bSoloDrive=Next;
	bSelector=bAimHeld=bFireHeld=false;
	SetDriveSlow(false);
	DriveAssist={}; bDriveAssisted=false;
	if (auto* V=GetVehicle()) V->ClearPulse();
	if (Next)
	{
		DriveSave=Cast<UMRDriveBySave>(UGameplayStatics::LoadGameFromSlot(UMRDriveBySave::SlotName,0));
		if (!DriveSave) DriveSave=NewObject<UMRDriveBySave>(this);
		DriveTool=FMath::Clamp(DriveSave->Tool,0,MRDrive::ToolCount-1);
		FActorSpawnParameters Spawn;
		Spawn.ObjectFlags|=RF_Transient;
		Arena=GetWorld()->SpawnActor<AMRDriveByArena>(Spawn);
		if (Arena && !Arena->Sim.Unlocked(DriveTool,DriveSave->Career)) DriveTool=0;
	}
	else
	{
		if (Arena) Arena->Destroy();
		Arena=nullptr;
		DriveSave=nullptr;
	}
	ApplyInputContexts();
}

// Slow motion while focusing. The trainer's own time scale wins if it is in use.
void AMRPlayerController::SetDriveSlow(bool Slow)
{
	if (Slow==bDriveSlow) return;
	bDriveSlow=Slow;
	UGameplayStatics::SetGlobalTimeDilation(this,Slow?.45f:TuneTime);
}

void AMRPlayerController::BankDriveRun()
{
	if (!Arena || !DriveSave) return;
	const auto& Run=Arena->Sim;
	DriveSave->Tool=DriveTool;
	if (!bDriveAssisted && !bTrainerDirty)
	{
		DriveSave->Career=FMath::Min(1000000000,DriveSave->Career+Run.Score);
		DriveSave->BestScore=FMath::Max(DriveSave->BestScore,Run.Score);
		DriveSave->BestWave=FMath::Max(DriveSave->BestWave,Run.Wave);
		DriveSave->DronesCleared+=Run.Cleared;
	}
	UGameplayStatics::SaveGameToSlot(DriveSave,UMRDriveBySave::SlotName,0);
}

void AMRPlayerController::TickSoloDrive(float Dt)
{
	if (!bSoloDrive) return;
	auto* V=GetVehicle();
	if (!CanPlaySolo() || !V || !Arena || !DriveSave || V->IsReplayPlaying() || V->IsOnFoot()) { SetSoloDrive(false); return; }
	auto& Run=Arena->Sim;
	Run.Assist=DriveAssist;
	bDriveAssisted|=DriveAssist.FullCharge || DriveAssist.Shielded || DriveAssist.AllTools || DriveAssist.Assist>1;
	const bool Playing=!IsMenuOpen() && !bChatOpen && !bMapOpen && !bWheelVisible && !bPlayerListHeld && !V->GetSimState().bCrashed;
	const auto* Input=Cast<UEnhancedPlayerInput>(PlayerInput);
	const auto* C=UMRInputConfig::Get();
	auto Held=[&](const UInputAction* A){ return Playing && Input && Input->GetActionValue(A).Get<bool>(); };
	const double Demo=bDriveDemo?GetWorld()->GetTimeSeconds():0; // scripted pictures: aim and fire, then the wheel
	const bool Aim=Held(C->DriveAim) || (Demo>5 && Demo<20), Trigger=Held(C->DriveFire) || (Demo>11.9 && Demo<20), Pressed=Trigger && !bFireHeld;
	bFireHeld=Trigger; bAimHeld=Aim;
	if (!Playing) { bSelector=false; SetDriveSlow(false); V->ClearPulse(); return; }

	if (Run.Over)
	{
		SetDriveSlow(false);
		if (!bRunBanked) { BankDriveRun(); bRunBanked=true; }
		if (Pressed) { Arena->Restart(); bRunBanked=false; bDriveAssisted=false; }
		Arena->Step(Dt,V->GetActorLocation(),FVector::ZeroVector,false,DriveSave->Effects);
		return;
	}
	bRunBanked=false;

	bSelector=Held(C->DriveWheel) || Demo>=22;
	if (bSelector)
	{
		const FVector2D Mouse=Input->GetActionValue(C->Look).Get<FVector2D>(), Pad=Input->GetActionValue(C->LookPad).Get<FVector2D>();
		ToolCursor+=Mouse*.045;
		if (ToolCursor.Size()>1) ToolCursor.Normalize();
		if (Pad.Size()>.35) ToolCursor=Pad;
		if (ToolCursor.Size()>.35)
		{
			const int32 Pick=(FMath::RoundToInt(FMath::Atan2(ToolCursor.X,ToolCursor.Y)*MRDrive::ToolCount/(2*PI))+MRDrive::ToolCount)%MRDrive::ToolCount;
			if (Run.Unlocked(Pick,DriveSave->Career)) DriveTool=Pick;
		}
	}
	else ToolCursor=FVector2D::ZeroVector;

	const bool Slow=DriveSave->bSlowFocus && TuneTime==1 && Run.Focusing(Held(C->DriveFocus) || bSelector);
	SetDriveSlow(Slow);
	Arena->Step(Dt,V->GetActorLocation(),V->GetActorForwardVector()*V->GetSpeedMps(),Slow,DriveSave->Effects);
	if (bSelector || !Aim) return;
	FRotator View=PlayerCameraManager->GetCameraRotation();
#if WITH_EDITOR
	if (bDriveDemo && !Run.Drones.empty())
	{
		const auto& D=Run.Drones[0].Pos;
		View=(FVector(D.X,D.Y,D.Z)*100-PlayerCameraManager->GetCameraLocation()).Rotation();
	}
#endif
	const int32 Hits=Trigger?Arena->Fire(DriveTool,PlayerCameraManager->GetCameraLocation(),View.Vector()):-1;
	V->FocusPulse(View,Hits>=0);
	if (Hits>0) DriveHitFlash=FPlatformTime::Seconds()+.15;
}