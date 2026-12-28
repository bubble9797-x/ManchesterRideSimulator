// Three real game clients on a throwaway loopback server: Anna opens a Heroes & Villains server and fights Ben, Cat is on
// Anna's side and watches. Run by Tools/server/test_friends.ps1 -Check Fights.
#include "Core/MRPlayerController.h"

#include "Core/MRSaveGame.h"
#include "Net/MRServerClient.h"
#include "Vehicles/MRRideVehicle.h"
#include "World/MRFighter.h"
#include "World/MRHeroMatch.h"
#include "Camera/CameraActor.h"
#include "InputActionValue.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if WITH_EDITOR && SINGLE_PLAYER_OFFLINE
void AMRPlayerController::CheckFights()
{
	UMRServerClient* SC = GetServer();
	UMRSaveGame* P = GetProfile();
	if (CheckPhase < 0 || !SC || !P) return;
	FString Who;
	FParse::Value(FCommandLine::Get(), TEXT("MRFightsCheck="), Who);
	auto Report = [&](bool bPassed, const FString& Test)
	{
		if (bPassed) { UE_LOG(LogTemp, Display, TEXT("FightsCheck PASS %s: %s"), *Who, *Test); }
		else { UE_LOG(LogTemp, Error, TEXT("FightsCheck FAIL %s: %s"), *Who, *Test); }
	};
	auto Finish = [&]() { UE_LOG(LogTemp, Display, TEXT("FightsCheck finished %s"), *Who); SetHeroes(-1); SC->Disconnect(); CheckPhase = -1; ConsoleCommand(TEXT("quit")); };
	const double Now = FPlatformTime::Seconds();
	auto Next = [&]() { ++CheckPhase; CheckSince = Now; };
	auto Waited = [&](double Seconds) { return Now - CheckSince > Seconds; };
	auto Here = [&](const TCHAR* Name) { for (const auto& R : SC->GetRiders()) if (R.Value.Name == Name) return true; return false; };
	auto Shot = [&](const TCHAR* Name) { if (FApp::CanEverRender()) FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), FString::Printf(TEXT("%s.png"), Name)), true, false); };
	auto Fighter = [&](const TCHAR* Name) -> AMRFighter* { if (HeroMatch) for (AMRFighter* F : HeroMatch->GetFighters()) if (F && F->Label == Name) return F; return nullptr; };
	auto Press = [&](const FString& Label)
	{
		RebuildMenu();
		const int32 Row = Items.IndexOfByPredicate([&](const FMRMenuItem& I) { return I.bEnabled && I.Label.ToString() == Label; });
		if (Row == INDEX_NONE) { Report(false, FString::Printf(TEXT("no row called %s"), *Label)); return; }
		Selected = Row;
		OnMenuConfirm(FInputActionValue());
	};
	AMRFighter* Me = HeroMatch ? HeroMatch->GetPlayer() : nullptr;
	static float Lowest = 1.f;
	if (Me && !Me->IsDown()) Lowest = FMath::Min(Lowest, Me->State.Health / Me->GetHero().Health);

	if (CheckPhase == 0)
	{
		if (!SC->GetAddress().StartsWith(TEXT("127.0.0.1:")) || SC->HasSavedLogin()) { Report(false, TEXT("needs a fresh profile and a loopback server")); CheckPhase = -1; ConsoleCommand(TEXT("quit")); return; }
		SC->Connect(EMRLoginMode::Register, Who, FGuid::NewGuid().ToString(EGuidFormats::Digits), true);
		Next();
		return;
	}
	if (Waited(100.)) { Report(false, FString::Printf(TEXT("timed out at step %d"), CheckPhase)); Finish(); return; }

	if (Who == TEXT("Anna")) switch (CheckPhase)
	{
	case 1:
		if (!SC->HasRooms() || !Here(TEXT("Ben")) || !Here(TEXT("Cat")) || !Waited(2.)) return;
		Report(!SetHeroes(0), TEXT("no fighting on the main server"));
		P->RoomMode = 1;
		OpenMenu(EMRMenuScreen::HostRoom);
		Press(TEXT("Open my server"));
		Next(); break;
	case 2: if (Screen != EMRMenuScreen::Heroes || !Waited(1.)) return; Press(TEXT("Meridian")); Report(HeroMatch && HeroMatch->IsOnline() && HeroMatch->GetFighters().Num() == 1, TEXT("choosing a hero starts an online match without computer fighters")); Next(); break;
	case 3:
	{
		AMRFighter* Ben = Fighter(TEXT("Ben"));
		if (!Me || !Ben || !Fighter(TEXT("Cat")) || !Waited(4.)) return;
		Report(Ben->GetHeroId() == 6 && Fighter(TEXT("Cat"))->GetHeroId() == 1, TEXT("the others arrive as who they chose"));
		// Ten metres from Ben, with nothing in between.
		for (int32 I = 0; I < 16; ++I)
		{
			const FVector At = Ben->GetActorLocation() + FRotator(0, I * 22.5f, 0).Vector() * 1000. + FVector(0, 0, 60);
			FHitResult Wall;
			if (GetWorld()->LineTraceSingleByChannel(Wall, At, Ben->GetActorLocation() + FVector(0, 0, 60), ECC_Visibility)) continue;
			Me->SetActorLocation(At);
			break;
		}
		Next(); break;
	}
	case 4:
	{
		AMRFighter* Ben = Fighter(TEXT("Ben"));
		if (!Me || !Ben || Me->IsDown()) return;
		if (HeroMatch->Match.Score[0] > 0 && HeroMatch->Defeats > 0)
		{
			Report(HeroMatch->Defeats == 1 && HeroMatch->Match.Score[0] == 1 && HeroMatch->Match.Score[1] == 0, TEXT("beating Ben counts once"));
			Next();
			return;
		}
		HeroLook = (Ben->GetChest() - HeroMatch->GetCamera()->GetActorLocation()).Rotation();
		Me->Aim = (Ben->GetChest() - (Me->GetChest() + FVector(0, 0, 18))).Rotation();
		if (!Ben->IsDown() && Waited(2.)) Me->UsePower(0);
		break;
	}
	case 5: if (!Fighter(TEXT("Ben")) || Fighter(TEXT("Ben"))->IsDown()) return; Report(true, TEXT("Ben gets up again")); Next(); break;
	case 6: if (!Waited(2.)) return; SetHeroes(-1); Report(!HeroMatch && !GetVehicle()->IsHidden(), TEXT("leaving the fight puts you back on the bike")); Next(); break;
	default: if (Waited(8.)) Finish(); break;
	}
	else switch (CheckPhase)
	{
	case 1:
		if (!SC->HasRooms()) return;
		SC->AskForRooms();
		for (const FMRRoom& R : SC->GetRooms())
			if (R.Host == TEXT("Anna") && R.Mode == 1 && R.Riders > 0) { SC->JoinRoom(R.Id, FString()); Next(); return; }
		break;
	case 2: if (Screen != EMRMenuScreen::Heroes || !Waited(1.)) return; Shot(TEXT("Fights-1-Choose")); Next(); break;
	case 3: if (!Waited(1.)) return; Press(Who == TEXT("Ben") ? TEXT("Blackdamp") : TEXT("Quickstep")); Next(); break;
	case 4:
		if (!Fighter(TEXT("Anna")) || !Fighter(Who == TEXT("Ben") ? TEXT("Cat") : TEXT("Ben"))) return;
		Report(HeroMatch->GetFighters().Num() == 3 && Fighter(TEXT("Anna"))->GetHeroId() == 0, TEXT("all three are there"));
		Next(); break;
	case 5:
	{
		if (!Me) { Report(false, TEXT("the match ended by itself")); Finish(); return; }
		if (Who == TEXT("Ben"))
		{
			if (AMRFighter* Anna = Fighter(TEXT("Anna"))) HeroLook = (Anna->GetChest() - HeroMatch->GetCamera()->GetActorLocation()).Rotation();
			if (Lowest < .75f && !bCheckSettled) { bCheckSettled = true; Shot(TEXT("Fights-2-Hit")); }
			if (!Me->IsDown()) return;
			Report(HeroMatch->Falls == 1, TEXT("Anna's powers bring you down"));
		}
		else
		{
			if (!Fighter(TEXT("Ben")) || !Fighter(TEXT("Ben"))->IsDown()) return;
			Report(Lowest > .99f, TEXT("Ben falls here too, and a team mate is not hurt"));
		}
		Next(); break;
	}
	case 6: if (!Waited(1.)) return; Shot(TEXT("Fights-3-Down")); Report(HeroMatch && HeroMatch->Match.Score[0] == 1 && HeroMatch->News.Num() == 1, TEXT("the score and the news arrive")); Next(); break;
	case 7:
		if (Fighter(TEXT("Anna")) || !Here(TEXT("Anna"))) return;
		Report(Me && !Me->IsDown() && HeroMatch->GetFighters().Num() == 2, TEXT("Anna leaves the fight but not the server"));
		Next(); break;
	default: if (Waited(3.)) Finish(); break;
	}
}
#endif
