#include "Core/MRPlayerController.h"
#include "Core/MRDriveBySave.h"
#include "Core/MRSaveGame.h"
#include "Core/MRGameInstance.h"
#include "Input/MRInputConfig.h"
#include "Net/MRServerClient.h"
#include "Vehicles/MRRideVehicle.h"
#include "World/MRDriveByArena.h"
#include "World/MRFighter.h"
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
	if (HeroMatch) return EPlayMode::Heroes; // alone, or on a player server in that mode
	if (!IsOfflineSession()) return bDuel?EPlayMode::DriveByOnline:EPlayMode::Online;
	return bActivityActive?EPlayMode::TimedRoute:bSoloDrive?EPlayMode::DriveBy:EPlayMode::FreeRoam;
}

bool AMRPlayerController::CanPlaySolo() const { return GetRules().Trainer; }
bool AMRPlayerController::HasDriveGuns() const { return GetRules().Combat; }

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
	if (Next) TakeOutGuns(); else PutAwayGuns();
	ApplyInputContexts();
}

void AMRPlayerController::TakeOutGuns()
{
	DriveSave=Cast<UMRDriveBySave>(UGameplayStatics::LoadGameFromSlot(UMRDriveBySave::SlotName,0));
	if (!DriveSave) DriveSave=NewObject<UMRDriveBySave>(this);
	DriveTool=FMath::Clamp(DriveSave->Tool,0,MRDrive::ToolCount);
	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags|=RF_Transient;
	Arena=GetWorld()->SpawnActor<AMRDriveByArena>(Spawn);
	if (Arena)
	{
		DriveSave->GunParts.SetNumZeroed(MRDrive::ToolCount);
		for (int32 I=0;I<MRDrive::ToolCount;++I) Arena->Sim.Mods[I]=DriveSave->GunParts[I]&=63;
		if (DriveTool<MRDrive::ToolCount && !Arena->Sim.Unlocked(DriveTool,DriveSave->Career)) DriveTool=0;
	}
}

void AMRPlayerController::PutAwayGuns()
{
	if (Arena) { Arena->Destroy(); AMRFighter::ClearCivilians(GetWorld()); }
	Arena=nullptr;
	DriveSave=nullptr;
}

// The six guns that are unlocked, then the NPC gun when playing alone.
void AMRPlayerController::StepDriveTool(int32 Dir)
{
	if (!Arena || !DriveSave) return;
	const int32 Slots=DriveSlots();
	for (int32 N=1;N<=Slots;++N)
	{
		const int32 I=((DriveTool+Dir*N)%Slots+Slots)%Slots;
		if (I==MRDrive::ToolCount || Arena->Sim.Unlocked(I,DriveSave->Career)) { DriveTool=I; return; }
	}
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
	const bool bNpc=DriveTool==MRDrive::ToolCount;
	V->SetBlaster(DriveTool,bNpc?0:Run.Mods[DriveTool]);
	if (Screen==EMRMenuScreen::GunBench) { bSelector=false; SetDriveSlow(false); V->FocusPulse(V->GetActorRotation(),false); return; }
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
	TurnGunWheel();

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
	const FVector Eye=PlayerCameraManager->GetCameraLocation();
	NpcWait-=Dt;
	if (bNpc)
	{
		const bool Shoot=Trigger && NpcWait<=0;
		if (Shoot) { NpcWait=.35f; ShootNpc(Eye,View.Vector(),V->GetMuzzle(),900.f); }
		V->FocusPulse(View,Shoot);
		return;
	}
	int32 Hits=Trigger?Arena->Fire(DriveTool,PlayerCameraManager->GetCameraLocation(),View.Vector()):-1;
	V->FocusPulse(View,Hits>=0);
	if (Hits>=0)
	{
		// The same shot reaches anyone the NPC gun has put in the way.
		const auto T=Run.Fitted(DriveTool);
		FMRStrike Shot;
		Shot.From=Eye; Shot.Way=View.Vector(); Shot.By=V;
		Shot.Range=T.Range*100; Shot.Cone=FMath::Min(180.f,T.Cone*Run.Assist.Assist);
		Shot.Damage=T.Damage; Shot.Force=300+T.Damage*170; Shot.Most=T.Targets;
		Hits+=AMRFighter::Strike(GetWorld(),Shot);
	}
	if (Hits>0) DriveHitFlash=FPlatformTime::Seconds()+.15;
}

void AMRPlayerController::TurnGunWheel()
{
	const auto* Input=Cast<UEnhancedPlayerInput>(PlayerInput);
	const auto* C=UMRInputConfig::Get();
	if (bSelector && Input && Arena && DriveSave)
	{
		const FVector2D Mouse=Input->GetActionValue(C->Look).Get<FVector2D>(), Pad=Input->GetActionValue(C->LookPad).Get<FVector2D>();
		ToolCursor+=Mouse*.045;
		if (ToolCursor.Size()>1) ToolCursor.Normalize();
		if (Pad.Size()>.35) ToolCursor=Pad;
		if (ToolCursor.Size()>.35)
		{
			const int32 Slots=DriveSlots(), Pick=(FMath::RoundToInt(FMath::Atan2(ToolCursor.X,ToolCursor.Y)*Slots/(2*PI))+Slots)%Slots;
			if (Pick==MRDrive::ToolCount || Arena->Sim.Unlocked(Pick,DriveSave->Career)) DriveTool=Pick;
		}
	}
	else ToolCursor=FVector2D::ZeroVector;
}
