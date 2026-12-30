// Drive By with other riders: a game type of its own, on the Manchester server's Drive By place or a player server
// opened as one. You stay on your bike and everyone plays for themselves. The server decides which hits count
// (Server/drive.go); this aims, fires and shows it. Free roam servers have none of this.
#include "Core/MRPlayerController.h"

#include "Core/MRDriveBySave.h"
#include "Core/MRGameInstance.h"
#include "Core/MRHUD.h"
#include "Core/MRMenuArt.h"
#include "Core/MRSaveGame.h"
#include "Core/MRSaves.h"
#include "Input/MRInputConfig.h"
#include "Net/MRServerClient.h"
#include "Vehicles/MRRideVehicle.h"
#include "World/MRDriveByArena.h"
#include "World/MREffects.h"
#include "Engine/Canvas.h"
#include "EnhancedPlayerInput.h"
#include "Kismet/GameplayStatics.h"

namespace MRDuel
{
	// Where matches are ridden, one after another. The server only sends the number.
	struct FPlace { const TCHAR* Name; FVector2D At; };
	static const FPlace Places[] = { { TEXT("Piccadilly Gardens"), { 52248, -18144 } }, { TEXT("Castlefield"), { -70500, 52000 } }, { TEXT("the Northern Quarter"), { 58000, -46000 } }, { TEXT("Deansgate"), { -29600, 13000 } } };
	static const FPlace& Place(int32 I) { return Places[FMath::Clamp(I, 0, int32(UE_ARRAY_COUNT(Places)) - 1)]; }
	constexpr double Edge = 45000., Limit = 65000.; // cm from the middle: a warning, then back you go
	constexpr float ChestUp = 90.f;
	static MRDrive::FVec Metres(const FVector& V) { return { V.X * .01, V.Y * .01, V.Z * .01 }; }
}

void AMRPlayerController::SetDuel(bool bOn)
{
	if (bOn == bDuel) return;
	AMRRideVehicle* V = GetVehicle();
	if (bOn)
	{
		SetSoloDrive(false);
		SetHeroes(-1);
		bActivityActive = false;
		ResetTrainer();
		if (V && V->IsReplayPlaying()) V->ToggleReplay();
		if (V && V->IsOnFoot()) V->RequestRespawn(); // back on the bike
		DriveAssist = {};
		TakeOutGuns();
		if (!Arena || !DriveSave) { PutAwayGuns(); return; }
		Arena->Sim.Duel = Arena->Sim.Assist.AllTools = true; // every gun for everyone
		if (DriveTool >= MRDrive::ToolCount) DriveTool = 0;
	}
	else
	{
		if (DriveSave)
		{
			DriveSave->Tool = DriveTool; // the score stays on the server
			MRSaves::Save(DriveSave, UMRDriveBySave::SlotName);
		}
		PutAwayGuns();
		if (V) V->ClearPulse();
	}
	bDuel = bOn;
	bSelector = bAimHeld = bFireHeld = bDuelFallen = false;
	DuelSlowUntil = DuelAway = 0;
	DuelNews.Reset(); DuelBy.Reset();
	SetDriveSlow(false);
	ApplyInputContexts();
	if (bOn) GoToDuel();
}

// A clear road near the middle, as far from the others as a few tries find.
void AMRPlayerController::GoToDuel()
{
	const UMRServerClient* SC = GetServer();
	if (!SC || !GetVehicle()) return;
	const FVector2D Middle = MRDuel::Place(SC->GetDrivePlace()).At;
	FVector2D Best = Middle;
	double Room = -1.;
	for (int32 I = 0; I < 8; ++I)
	{
		const FVector2D Try = Middle + FVector2D(FMath::VRand().GetSafeNormal2D()) * FMath::FRandRange(3000., 14000.);
		double Near = 20000.;
		for (const auto& R : SC->GetRiders())
			if (R.Value.bHasState) Near = FMath::Min(Near, FVector2D::Distance(Try, FVector2D(R.Value.LastState.Location.X, R.Value.LastState.Location.Y)));
		if (Near > Room) { Room = Near; Best = Try; }
	}
	if (!ArriveNear(Best, false)) ArriveNear(Middle, false);
}

void AMRPlayerController::DuelShot(const FRotator& View)
{
	UMRServerClient* SC = GetServer();
	AMRRideVehicle* V = GetVehicle();
	const FVector Eye = PlayerCameraManager->GetCameraLocation(), Mine = V->GetActorLocation() + FVector(0, 0, MRDuel::ChestUp);
	std::vector<MRDrive::FVec> At;
	TArray<uint16> Ids, Hits;
	for (const auto& R : SC->GetRiders())
	{
		AMRRideVehicle* Other = R.Value.Actor.Get();
		if (!Other || R.Value.Drive.bDown) continue;
		const FVector Chest = Other->GetActorLocation() + FVector(0, 0, MRDuel::ChestUp);
		FHitResult Wall;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(MRDuelShot), false, V);
		Query.AddIgnoredActor(Other);
		if (GetWorld()->LineTraceSingleByChannel(Wall, Mine, Chest, ECC_Visibility, Query)) continue;
		At.push_back(MRDuel::Metres(Chest));
		Ids.Add(R.Key);
	}
	for (const int I : MRDrive::FArena::Reach(Arena->Sim.Fitted(DriveTool), MRDuel::Metres(Eye), { View.Vector().X, View.Vector().Y, View.Vector().Z }, At, .9)) Hits.Add(Ids[I]);
	SC->SendDriveShot(DriveTool, Arena->Sim.Mods[DriveTool], View, Hits);
}

void AMRPlayerController::TickDuel(float Dt)
{
	UMRServerClient* SC = GetServer();
	AMRRideVehicle* V = GetVehicle();
	if (SC && SC->IsGoingOnline()) SC->AskForRooms();
	const bool bWant = SC && V && SC->InDriveBy();
	if (bWant != bDuel) SetDuel(bWant);
	if (!bDuel || !V || !Arena || !DriveSave) return;
	const double Now = GetWorld()->GetTimeSeconds();
	const FMRDriveRider& Me = SC->GetMyDrive();
	auto Called = [&](uint16 Id) { const FMRServerRider* R = SC->GetRiders().Find(Id); return Id == SC->GetMyId() ? SC->GetMyName() : R ? R->Name : FString(TEXT("Someone")); };

	if (const float Slow = SC->TakeDriveSlow(); Slow > 0.f) DuelSlowUntil = FMath::Max(DuelSlowUntil, Now + Slow);
	for (const FMRDriveEvent& E : SC->TakeDriveEvents())
	{
		const bool bMine = E.Who == SC->GetMyId();
		if (E.Kind == FMRDriveEvent::EKind::NewMatch)
		{
			DuelNews.Reset();
			Arena->Sim.Charge = 100.f; Arena->Sim.Cooldown = 0.f;
			bDuelFallen = false;
			if (V->GetSimState().bCrashed) V->RequestRespawn();
			GoToDuel();
			LocalNotice(FString::Printf(TEXT("New match at %s"), MRDuel::Place(SC->GetDrivePlace()).Name));
		}
		else if (E.Kind == FMRDriveEvent::EKind::Fell)
		{
			DuelNews.Insert({ FString::Printf(TEXT("%s beat %s"), *Called(E.By), *Called(E.Who)), Now, bMine || E.By == SC->GetMyId() }, 0);
			if (DuelNews.Num() > 5) DuelNews.SetNum(5);
			if (bMine) { bDuelFallen = true; DuelBy = Called(E.By); V->KnockOff(); }
		}
		else
		{
			if (bMine) { if (E.Hits.Num()) DriveHitFlash = FPlatformTime::Seconds() + .2; }
			else if (const FMRServerRider* R = SC->GetRiders().Find(E.Who)) if (AMRRideVehicle* Other = R->Actor.Get())
			{
				Other->SetBlaster(E.Tool, E.Parts);
				Other->FocusPulse(E.Aim, true);
			}
			AMREffects* Fx = AMREffects::Get(this);
			for (const uint16 Id : E.Hits)
			{
				const FMRServerRider* R = SC->GetRiders().Find(Id);
				const AMRRideVehicle* Hit = Id == SC->GetMyId() ? V : R ? R->Actor.Get() : nullptr;
				if (Fx && Hit) Fx->Burst(AMREffects::Spark, Hit->GetActorLocation() + FVector(0, 0, MRDuel::ChestUp), FVector(0, 0, 120), 320.f, FMath::RoundToInt(14 * DriveSave->Effects), 4.f, .5f);
			}
		}
	}
	Arena->Sim.Shield = Me.Shield;
	if (bDuelFallen && !V->GetSimState().bCrashed && !Me.bDown) // up again, away from whoever did it
	{
		bDuelFallen = false;
		Arena->Sim.Charge = 100.f;
		GoToDuel();
	}

	// The match stays in one part of town.
	const double Far = FVector2D::Distance(FVector2D(V->GetActorLocation()), MRDuel::Place(SC->GetDrivePlace()).At);
	DuelAway = Far > MRDuel::Edge ? Far : 0.;
	if (Far > MRDuel::Limit && !V->GetSimState().bCrashed) GoToDuel();

	const auto* Input = Cast<UEnhancedPlayerInput>(PlayerInput);
	const auto* C = UMRInputConfig::Get();
	const bool bPlaying = !IsMenuOpen() && !bChatOpen && !bMapOpen && !bWheelVisible && !bPlayerListHeld && !V->GetSimState().bCrashed && !Me.bDown;
	auto Held = [&](const UInputAction* A) { return bPlaying && Input && Input->GetActionValue(A).Get<bool>(); };
	const bool bTrigger = Held(C->DriveFire);
	bAimHeld = Held(C->DriveAim); bFireHeld = bTrigger;
	V->SetBlaster(DriveTool, Arena->Sim.Mods[DriveTool]);
	Arena->Step(Dt, V->GetActorLocation(), V->GetActorForwardVector() * V->GetSpeedMps(), false, DriveSave->Effects);
	if (Screen == EMRMenuScreen::GunBench) { bSelector = false; V->FocusPulse(V->GetActorRotation(), false); return; }
	if (!bPlaying) { bSelector = false; V->ClearPulse(); return; }
	bSelector = Held(C->DriveWheel);
	TurnGunWheel();
	if (bSelector || !bAimHeld) return;
	const FRotator View = PlayerCameraManager->GetCameraRotation();
	const bool bShot = bTrigger && Arena->Fire(DriveTool, PlayerCameraManager->GetCameraLocation(), View.Vector()) >= 0;
	V->FocusPulse(View, bShot);
	if (bShot) DuelShot(View);
}

void AMRPlayerController::PlayOnline(uint8 Mode)
{
	UMRServerClient* SC = GetServer();
	const UMRGameInstance* GI = GetMRGameInstance();
	if (!SC || !GI) return;
	if (GI->IsInMultiplayer() || GI->IsSessionPending()) { LocalNotice(TEXT("Leave the session first")); return; }
	if (!SC->IsOnline())
	{
		SetSoloDrive(false);
		SetHeroes(-1);
		ResetTrainer();
	}
	SC->PlayOnline(Mode);
	if (SC->IsOnline() || SC->IsBusy()) { LocalNotice(TEXT("Joining")); CloseMenu(); }
	else OpenMenu(EMRMenuScreen::Server); // log in, then it carries on by itself
}

void AMRPlayerController::BuildDriveMenu()
{
	UMRSaveGame* P = GetProfile();
	UMRServerClient* SC = GetServer();
	auto Add = [this](const TCHAR* Icon, const TCHAR* Label, const TCHAR* Help, TFunction<void()> Confirm) -> FMRMenuItem&
	{
		FMRMenuItem& I = Items.AddDefaulted_GetRef();
		I.Icon = Icon; I.Label = FText::FromString(Label); I.Help = Help; I.OnConfirm = MoveTemp(Confirm);
		return I;
	};
	Title = FText::FromString(TEXT("Drive By"));
	StatusText = bDuel ? FString::Printf(TEXT("%s  /  first to %d"), *SC->GetRoom().Name, MRDrive::DuelWin) : FString(bSoloDrive ? TEXT("Solo") : TEXT("On your bike, with guns you build yourself"));
	if (bDuel)
	{
		Add(TEXT("play"), TEXT("Back to the match"), TEXT("Everyone for themselves. Break the other riders' shields."), [this]() { CloseMenu(); });
		Add(TEXT("exit"), TEXT("Leave the match"), TEXT("Back to free roam on the main server."), [this, SC]() { SC->LeaveRoom(); CloseMenu(); });
	}
	else
	{
		Add(TEXT("users"), TEXT("Play online"), TEXT("Against other riders on the Manchester server. Everyone for themselves, first to ten."), [this]() { PlayOnline(2); });
		Add(TEXT("list"), TEXT("Find a server"), TEXT("Drive By servers other riders are hosting are in the server browser."), [this]() { OpenMenu(EMRMenuScreen::Browser); }).bOpens = true;
		Add(TEXT("server"), TEXT("Host your own"), TEXT("Opens the page for your own server with Drive By chosen."), [this, P]() { P->RoomMode = 2; OpenMenu(EMRMenuScreen::HostRoom); }).bOpens = true;
		FMRMenuItem& Solo = Add(TEXT("road"), bSoloDrive ? TEXT("Leave solo Drive By") : TEXT("Solo"), TEXT("Clear waves of drones on your own. Points unlock more guns for it."), [this]()
		{
			AMRRideVehicle* Ride = GetVehicle();
			if (!Ride || !IsOfflineSession()) { LocalNotice(TEXT("Leave the server first to play alone")); return; }
			SetHeroes(-1);
			if (!bSoloDrive)
			{
				bActivityActive = false;
				if (Ride->IsReplayPlaying()) Ride->ToggleReplay();
				if (Ride->IsOnFoot()) Ride->RequestRespawn(); // back on the bike: the mode is ridden
			}
			SetSoloDrive(!bSoloDrive);
			CloseMenu();
		});
		Solo.bRule = true;
		if (!IsOfflineSession()) Solo.Extra = TEXT("Offline");
	}
	if (HasDriveGuns()) Add(TEXT("wrench"), TEXT("Gun bench"), TEXT("Barrels, power cells and cores for each gun."), [this]() { OpenMenu(EMRMenuScreen::GunBench); }).bOpens = true;
}

void AMRHUD::DrawDuel(AMRPlayerController* PC)
{
	using MRMenuArt::Colour;
	using MRMenuArt::EWeight;
	const UMRServerClient* SC = UMRServerClient::Get(this);
	if (!SC) return;
	const FLinearColor Bright = Colour(0xE0FF33), Pale = Colour(0xFAFBF7), Quiet = Colour(0xC2C6C1), Foe = Colour(0xFF5A45);
	TGuardValue<float> ScaleGuard(M, S);
	TGuardValue<float> AlphaGuard(PageAlpha, 1.f);
	const float VW = Canvas->ClipX / M, VH = Canvas->ClipY / M, CX = VW * .5f;
	const double Now = GetWorld()->GetTimeSeconds();

	// ---- Shields above the others (their names are already there) ----
	struct FRow { FString Name; int32 Beaten, Falls; bool bMe; };
	TArray<FRow> Rows;
	Rows.Add({ SC->GetMyName(), SC->GetMyDrive().Beaten, SC->GetMyDrive().Falls, true });
	for (const auto& R : SC->GetRiders())
	{
		const FMRDriveRider& D = R.Value.Drive;
		Rows.Add({ R.Value.Name, D.Beaten, D.Falls, false });
		const AMRRideVehicle* Other = R.Value.Actor.Get();
		if (!Other || D.bDown) continue;
		const FVector At = Project(Other->GetActorLocation() + FVector(0, 0, 190)); // just above the name
		const float X = At.X / M, Y = At.Y / M - 14;
		if (At.Z <= 0 || X < 20 || X > VW - 20 || Y < 20 || Y > VH - 20) continue;
		DrawRect(FLinearColor(0, 0, 0, .5f), (X - 42) * M, Y * M, 84 * M, 6 * M);
		DrawRect(D.Shield < 35.f ? Foe : Bright, (X - 42) * M, Y * M, 84 * M * FMath::Clamp(D.Shield * .01f, 0.f, 1.f), 6 * M);
	}

	// ---- Score ----
	Rows.Sort([](const FRow& A, const FRow& B) { return A.Beaten != B.Beaten ? A.Beaten > B.Beaten : A.Falls != B.Falls ? A.Falls < B.Falls : A.Name < B.Name; });
	if (SC->IsDriveOver())
	{
		Word(Rows[0].bMe ? FString(TEXT("You win")) : Rows[0].Name + TEXT(" wins"), CX, 170, 72, EWeight::Bold, Rows[0].bMe ? Bright : Pale, .5f, VW * .7f, -1, true);
		Word(TEXT("The next match starts in a moment"), CX, 222, 24, EWeight::Semibold, Quiet, .5f, 0, 0, true);
	}
	const float Left = VW * .026f;
	float Y = 134;
	Word(FString::Printf(TEXT("First to %d"), MRDrive::DuelWin), Left, Y, 18, EWeight::Semibold, Quiet, 0, 0, 0, true);
	for (int32 I = 0; I < Rows.Num(); ++I)
	{
		if (I >= 5 && !Rows[I].bMe) continue;
		Y += 29;
		Word(FString::FromInt(Rows[I].Beaten), Left + 26, Y, 24, EWeight::Bold, Rows[I].bMe ? Bright : Pale, 1.f, 0, 0, true);
		Word(Rows[I].Name, Left + 40, Y, 22, EWeight::Semibold, Rows[I].bMe ? Bright : Pale, 0, 260, 0, true);
	}
	if (Rows.Num() == 1) Word(TEXT("Nobody else is here yet"), CX, 60, 24, EWeight::Semibold, Pale, .5f, 0, 0, true);
	float Line = 96;
	for (const auto& N : PC->DuelNews)
		if (Now - N.At < 6. && !SC->IsDriveOver()) { Word(N.Text, CX, Line, 22, EWeight::Semibold, N.bMine ? Bright : Pale, .5f, 0, 0, true); Line += 28; }
	if (PC->DuelAway > 0.) Word(FString::Printf(TEXT("Turn back to %s, %.0f m"), MRDuel::Place(SC->GetDrivePlace()).Name, PC->DuelAway * .01), CX, VH * .3f, 30, EWeight::Bold, Foe, .5f, 0, 0, true);
	if (Now < PC->DuelSlowUntil) Word(TEXT("Slowed"), CX, VH - 162, 22, EWeight::Bold, Colour(0x7FE3FF), .5f, 0, 0, true);
}