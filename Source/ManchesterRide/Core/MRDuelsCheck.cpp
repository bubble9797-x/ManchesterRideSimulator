// Three real game clients on a throwaway loopback server: Anna and Ben meet in the server's Drive By place, Cat stays in
// free roam and must notice nothing, then hosts a Drive By server. Run by Tools/server/test_friends.ps1 -Check Duels.
#include "Core/MRPlayerController.h"

#include "Core/MRSaveGame.h"
#include "Net/MRServerClient.h"
#include "Vehicles/MRRideVehicle.h"
#include "World/MRDriveByArena.h"
#include "InputActionValue.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if WITH_EDITOR && SINGLE_PLAYER_OFFLINE
void AMRPlayerController::CheckDuels()
{
	UMRServerClient* SC = GetServer();
	UMRSaveGame* P = GetProfile();
	AMRRideVehicle* V = GetVehicle();
	if (CheckPhase < 0 || !SC || !P || !V) return;
	FString Who;
	FParse::Value(FCommandLine::Get(), TEXT("MRDuelsCheck="), Who);
	auto Report = [&](bool bPassed, const FString& Test)
	{
		if (bPassed) { UE_LOG(LogTemp, Display, TEXT("DuelsCheck PASS %s: %s"), *Who, *Test); }
		else { UE_LOG(LogTemp, Error, TEXT("DuelsCheck FAIL %s: %s"), *Who, *Test); }
	};
	auto Finish = [&]() { UE_LOG(LogTemp, Display, TEXT("DuelsCheck finished %s"), *Who); SC->Disconnect(); CheckPhase = -1; ConsoleCommand(TEXT("quit")); };
	const double Now = FPlatformTime::Seconds();
	auto Next = [&]() { ++CheckPhase; CheckSince = Now; };
	auto Waited = [&](double Seconds) { return Now - CheckSince > Seconds; };
	auto Find = [&](const TCHAR* Name) -> const FMRServerRider* { for (const auto& R : SC->GetRiders()) if (R.Value.Name == Name) return &R.Value; return nullptr; };
	auto Shot = [&](const TCHAR* Name) { if (FApp::CanEverRender()) FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), FString::Printf(TEXT("%s.png"), Name)), true, false); };
	auto Press = [&](const FString& Label)
	{
		RebuildMenu();
		const int32 Row = Items.IndexOfByPredicate([&](const FMRMenuItem& I) { return I.bEnabled && I.Label.ToString() == Label; });
		if (Row == INDEX_NONE) { Report(false, FString::Printf(TEXT("no row called %s"), *Label)); return; }
		Selected = Row;
		OnMenuConfirm(FInputActionValue());
	};

	const bool bLong = FParse::Param(FCommandLine::Get(), TEXT("MRDuelsLong")); // on to ten and into the next match

	if (CheckPhase == 0)
	{
		if (!SC->GetAddress().StartsWith(TEXT("127.0.0.1:")) || SC->HasSavedLogin()) { Report(false, TEXT("needs a fresh profile and a loopback server")); CheckPhase = -1; ConsoleCommand(TEXT("quit")); return; }
		SC->Connect(EMRLoginMode::Register, Who, FGuid::NewGuid().ToString(EGuidFormats::Digits), true);
		Next();
		return;
	}
	if (Waited(bLong ? 340. : 90.)) { Report(false, FString::Printf(TEXT("timed out at step %d"), CheckPhase)); Finish(); return; }

	if (Who == TEXT("Anna")) switch (CheckPhase)
	{
	case 1:
	{
		static double Together = 0.; // the slowest to load needs a moment to see Anna before she goes
		if (!SC->HasRooms() || !Find(TEXT("Ben")) || !Find(TEXT("Cat"))) { Together = 0.; return; }
		if (Together == 0.) Together = Now;
		if (Now - Together < 3.) return;
		Report(!HasDriveGuns() && !Arena && GetPlayMode() == MRSim::EPlayMode::Online, TEXT("no guns in free roam on the main server"));
		OpenMenu(EMRMenuScreen::DriveBy);
		Press(TEXT("Play online"));
		Next(); break;
	}
	case 2:
		if (!bDuel || !Waited(1.)) return;
		Report(SC->GetRoom().Name == TEXT("Drive By") && !SC->GetRoom().bMine && GetPlayMode() == MRSim::EPlayMode::DriveByOnline && Arena && Arena->Sim.Duel
			&& !CanPlaySolo() && !GetRules().Dismount && !IsMenuOpen(), TEXT("one press joins the server's own Drive By, on the bike and without the trainer"));
		Report(!ShootNpc(V->GetActorLocation(), V->GetActorForwardVector(), V->GetActorLocation(), 900.f) && DriveSlots() == MRDrive::ToolCount && Arena->Sim.Drones.empty(), TEXT("no passers-by and no drones between riders"));
		Next(); break;
	case 3:
	{
		const FMRServerRider* Ben = Find(TEXT("Ben"));
		if (!Ben || !Ben->bHasState || Ben->Drive.bDown || !Waited(6.5)) return;
		// Twelve metres from Ben, with nothing in between.
		const FVector At(Ben->LastState.Location);
		for (int32 I = 0; I < 16; ++I)
		{
			const FVector Side = FRotator(0, I * 22.5f, 0).Vector();
			FHitResult Wall;
			if (GetWorld()->LineTraceSingleByChannel(Wall, At + Side * 1200. + FVector(0, 0, 90), At + Side * 150. + FVector(0, 0, 90), ECC_Visibility)) continue;
			V->TeleportRider(FVector2D(At + Side * 1200.), float((-Side).Rotation().Yaw));
			break;
		}
		DriveTool = 0;
		Next(); break;
	}
	case 4:
	{
		const FMRServerRider* Ben = Find(TEXT("Ben"));
		if (!Ben || !Ben->Actor.IsValid() || !Waited(3.)) return;
		if (Ben->Drive.bDown)
		{
			if (SC->GetMyDrive().Beaten < Ben->Drive.Falls || Ben->Drive.Falls == 0) return; // the score is right behind
			if (SC->GetMyDrive().Beaten == 1) Report(SC->GetMyDrive().Beaten == 1 && Ben->Drive.Falls == 1 && SC->GetMyDrive().Shield == 100.f, TEXT("beating Ben counts once"));
			if (bLong) { UE_LOG(LogTemp, Display, TEXT("DuelsCheck: %d beaten"), SC->GetMyDrive().Beaten); }
				if (bLong && !SC->IsDriveOver()) { CheckPhase = 3; CheckSince = Now; return; }
			if (bLong) Report(SC->GetMyDrive().Beaten == MRDrive::DuelWin, TEXT("ten wins the match"));
			Next();
			return;
		}
		const FVector Eye = PlayerCameraManager->GetCameraLocation();
			if (Waited(9.)) // something is in the way: go round, as a rider would
			{
				FHitResult Wall;
				const bool bWall = GetWorld()->LineTraceSingleByChannel(Wall, Eye, Ben->Actor->GetActorLocation() + FVector(0, 0, 90), ECC_Visibility);
				UE_LOG(LogTemp, Display, TEXT("DuelsCheck moves: %d beaten, Ben %.0f m away with shield %.0f, in the way: %s"), SC->GetMyDrive().Beaten,
					FVector::Dist(Eye, Ben->Actor->GetActorLocation()) / 100., Ben->Drive.Shield, bWall ? *GetNameSafe(Wall.GetActor()) : TEXT("nothing"));
				CheckPhase = 3;
				CheckSince = Now;
				return;
			}
		const FRotator View = (Ben->Actor->GetActorLocation() + FVector(0, 0, 90) - Eye).Rotation();
		const bool bShot = Arena->Fire(DriveTool, Eye, View.Vector()) >= 0;
		V->FocusPulse(View, bShot);
		if (bShot) DuelShot(View);
		break;
	}
	case 5:
		if (!Find(TEXT("Ben")) || Find(TEXT("Ben"))->Drive.bDown || SC->IsDriveOver() || !Waited(bLong ? 14. : 9.)) return;
		if (bLong) Report(SC->GetMyDrive().Beaten == 0 && SC->GetDrivePlace() == 1 && FVector2D::Distance(FVector2D(V->GetActorLocation()), FVector2D(-70500, 52000)) < 45000., TEXT("the next match starts from nothing in Castlefield"));
		OpenMenu(EMRMenuScreen::DriveBy); Press(TEXT("Leave the match")); Next(); break;
	case 6:
		if (bDuel || !Find(TEXT("Cat")) || !Waited(1.)) return;
		Report(!Arena && !HasDriveGuns() && !SC->GetRoom().Id && GetRules().Dismount, TEXT("leaving puts the guns away and returns to free roam"));
		Next(); break;
	default: if (Waited(4.)) Finish(); break;
	}
	else if (Who == TEXT("Ben")) switch (CheckPhase)
	{
	case 1: if (!SC->HasRooms() || !Find(TEXT("Anna")) || !Waited(1.)) return; Next(); break;
	case 2: if (Find(TEXT("Anna"))) return; OpenMenu(EMRMenuScreen::Browser); Next(); break;
	case 3:
	{
		const FMRRoom* R = SC->GetRooms().FindByPredicate([](const FMRRoom& E) { return E.bOwn && E.Mode == 2; });
		if (!R || R->Riders != 1 || !Waited(2.)) return;
		Report(R->Name == TEXT("Drive By") && !R->bLocked, TEXT("the browser lists it with Anna in it"));
		Shot(TEXT("Duels-1-Browser"));
		Next(); break;
	}
	case 4: if (!Waited(1.)) return; Press(TEXT("Drive By")); Next(); break;
	case 5: if (!bDuel || !Find(TEXT("Anna")) || !Waited(4.)) return; Shot(TEXT("Duels-2-Riding")); Next(); break;
	case 6:
		if (SC->GetMyDrive().Shield > 80.f) return;
		Report(!V->GetSimState().bCrashed && Arena && Arena->Sim.Shield < 100.f, TEXT("a hit takes shield, not the ride"));
		if (const FMRServerRider* Anna = Find(TEXT("Anna")); Anna && Anna->Actor.IsValid()) // look back at her for the picture
			V->AddLookInput(FVector2D(FMath::FindDeltaAngleDegrees(PlayerCameraManager->GetCameraRotation().Yaw, (Anna->Actor->GetActorLocation() - V->GetActorLocation()).Rotation().Yaw), 0.));
		Next(); break;
	case 7: if (!Waited(.3)) return; Shot(TEXT("Duels-3-Hit")); Next(); break;
	case 8:
		if (!bDuelFallen) return;
		Report(SC->GetMyDrive().bDown && V->GetSimState().bCrashed && DuelBy == TEXT("Anna") && SC->GetMyDrive().Falls == 1, TEXT("an empty shield throws you off"));
		Next(); break;
	case 9:
		if (!Waited(1.5)) return;
		OnRespawn(FInputActionValue());
		if (!V->GetSimState().bCrashed) Report(false, TEXT("the respawn key does not beat the server"));
		Shot(TEXT("Duels-4-Down")); Next(); break;
	case 10:
		if (bDuelFallen || SC->GetMyDrive().bDown) return;
		Report(!V->GetSimState().bCrashed && SC->GetMyDrive().Shield == 100.f && !V->IsOnFoot(), TEXT("back on the bike with a full shield"));
		Next(); break;
	case 11: if (!Waited(2.)) return; OpenMenu(EMRMenuScreen::DriveBy); Next(); break;
	case 12: if (!Waited(1.)) return; Shot(TEXT("Duels-5-Menu")); Next(); break;
	case 13: if (bLong && !SC->IsDriveOver()) return; CloseMenu(); Next(); break;
	case 14: if (!Waited(2.)) return; if (bLong) Shot(TEXT("Duels-6-Over")); Next(); break;
	case 15:
		if (bLong && (SC->IsDriveOver() || !Waited(3.))) return;
		if (bLong) Report(SC->GetMyDrive().Falls == 0 && !V->GetSimState().bCrashed && SC->GetMyDrive().Shield == 100.f, TEXT("and the loser is back up for it"));
		Next(); break;
	default: if (Waited(bLong ? 15. : 3.)) Finish(); break; // Anna still needs him
	}
	else switch (CheckPhase) // Cat rides on in free roam
	{
	case 1: if (SC->HasRooms() && Find(TEXT("Anna")) && Find(TEXT("Ben"))) Next(); break;
	case 2: if (Find(TEXT("Anna")) || Find(TEXT("Ben"))) return; Report(!bDuel && !SC->GetRoom().Id, TEXT("free roam goes on without them")); Next(); break;
	case 3: if (Find(TEXT("Anna"))) Next(); break; // back from the match
	case 4:
		if (!Waited(4.)) return; // Anna looks for Cat before Cat goes
		Report(!HasDriveGuns() && SC->TakeDriveEvents().IsEmpty() && SC->GetMyDrive().Shield == 100.f && !V->GetSimState().bCrashed, TEXT("no shot reached free roam"));
		P->RoomMode = 2;
		RoomPassDraft = TEXT("hush");
		OpenMenu(EMRMenuScreen::HostRoom);
		Press(TEXT("Open my server"));
		Next(); break;
	case 5:
		if (!bDuel || !Waited(2.)) return;
		Report(SC->GetRoom().bMine && SC->GetRoom().Mode == 2, TEXT("a rider can host Drive By"));
		P->RoomMode = 0;
		OpenMenu(EMRMenuScreen::HostRoom);
		Press(TEXT("Save changes"));
		Next(); break;
	case 6: if (bDuel || !Waited(1.)) return; Report(SC->GetRoom().bMine && !Arena && !HasDriveGuns(), TEXT("and turn it back into free roam")); Next(); break;
	default: Finish(); break;
	}
}
#endif