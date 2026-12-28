// Heroes & Villains: starting, controlling and drawing a match. The rules are in Sim/Heroes.h.
#include "Core/MRPlayerController.h"

#include "Core/MRHUD.h"
#include "Core/MRSaveGame.h"
#include "Input/MRInputConfig.h"
#include "Net/MRServerClient.h"
#include "Vehicles/MRRideVehicle.h"
#include "World/MRFighter.h"
#include "World/MRDriveByArena.h"
#include "World/MRGeoWorld.h"
#include "World/MRHeroMatch.h"
#include "Core/MRDriveBySave.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#include "Camera/CameraActor.h"
#include "Engine/Canvas.h"
#include "EnhancedPlayerInput.h"

bool AMRPlayerController::SetHeroes(int32 HeroId)
{
	if (HeroId < 0)
	{
		if (!HeroMatch) return true;
		HeroMatch->Destroy();
		HeroMatch = nullptr;
		AMRFighter::ClearCivilians(GetWorld());
		if (AMRRideVehicle* V = GetVehicle()) { V->SetGhost(false); SetViewTarget(V); }
		ApplyInputContexts();
		return true;
	}
	AMRRideVehicle* V = GetVehicle();
	UMRServerClient* Online = GetServer();
	if (Online && !Online->MayFight()) Online = nullptr;
	if (!V || (!IsOfflineSession() && !Online)) { LocalNotice(TEXT("On this server you ride. Find or host one for Heroes & Villains")); return false; }
	if (Online && HeroMatch && HeroMatch->GetPlayer() && HeroMatch->GetPlayer()->GetHeroId() == HeroId) return true;
	SetHeroes(-1);
	SetSoloDrive(false);
	bActivityActive = false;
	ResetTrainer();
	if (V->IsReplayPlaying()) V->ToggleReplay();
	if (V->IsOnFoot() || V->GetSimState().bCrashed || V->IsBlown()) V->RequestRespawn();
	if (Online)
	{
		// Start where the others are.
		const FMRServerRider* Near = nullptr;
		for (const auto& R : Online->GetRiders())
			if (R.Value.HeroId >= 0 && (!Near || FVector::DistSquared2D(R.Value.Fight.At, V->GetActorLocation()) < FVector::DistSquared2D(Near->Fight.At, V->GetActorLocation()))) Near = &R.Value;
		if (Near && FVector::Dist2D(Near->Fight.At, V->GetActorLocation()) > 6000.) V->TeleportRider(FVector2D(Near->Fight.At), V->GetActorRotation().Yaw);
	}
	const FVector Around = V->GetActorLocation();
	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags |= RF_Transient;
	auto* Started = GetWorld()->SpawnActor<AMRHeroMatch>(Spawn);
	if (!Started) return false;
	V->SetGhost(true); // out of the way before anyone looks for a free spot
	if (!Started->Begin(HeroId, Around, V->GetActorRotation().Yaw, Online))
	{
		Started->Destroy();
		V->SetGhost(false);
		LocalNotice(TEXT("There is no room for a fight here"));
		return false;
	}
	HeroMatch = Started;
	HeroLook = FRotator(-8.f, V->GetActorRotation().Yaw, 0.f);
	SetViewTarget(Started->GetCamera());
	ApplyInputContexts();
	return true;
}

void AMRPlayerController::TickHeroes(float Dt)
{
	if (!HeroMatch) return;
	AMRRideVehicle* V = GetVehicle();
	AMRFighter* F = HeroMatch->GetPlayer();
	const UMRServerClient* Relay = GetServer();
	if (!V || !F || !(HeroMatch->IsOnline() ? Relay && Relay->MayFight() : IsOfflineSession())) { SetHeroes(-1); return; }
	const auto* Input = Cast<UEnhancedPlayerInput>(PlayerInput);
	const auto* C = UMRInputConfig::Get();
	const UMRSaveGame* P = GetProfile();
	const bool bPlaying = !IsMenuOpen() && !bChatOpen && !bMapOpen && Input && P;
	auto Axis = [&](const UInputAction* A) { return bPlaying ? Input->GetActionValue(A).Get<float>() : 0.f; };
	auto Held = [&](const UInputAction* A) { return bPlaying && Input->GetActionValue(A).Get<bool>(); };
	bPlayerListHeld = false;
	F->Want = FVector::ZeroVector;
	F->bFaceAim = true;
	const bool bFire = Held(C->DriveFire), bSecond = Held(C->DriveAim), bJump = Held(C->Hop), bSpawn = Held(C->DriveWheel);
	if (bPlaying)
	{
		const FVector2D Mouse = Input->GetActionValue(C->Look).Get<FVector2D>(), Pad = Input->GetActionValue(C->LookPad).Get<FVector2D>();
		const FVector2D Turn = (Mouse * .25f + Pad * 140.f * Dt) * P->CameraSensitivity;
		HeroLook.Yaw = FRotator::NormalizeAxis(HeroLook.Yaw + Turn.X);
		HeroLook.Pitch = FMath::Clamp(HeroLook.Pitch + Turn.Y, -75.f, 70.f);
		if (HeroMatch->Match.Over())
		{
			if (bFire && !bHeroFire && !HeroMatch->IsOnline() && HeroMatch->Match.Clock > HeroOverAt + 1.5f) HeroMatch->Restart();
		}
		else
		{
			const FRotationMatrix Way(F->IsFlying() ? HeroLook : FRotator(0.f, HeroLook.Yaw, 0.f));
			F->Want = Way.GetUnitAxis(EAxis::X) * (FMath::Clamp(Axis(C->Throttle), 0.f, 1.f) - FMath::Clamp(Axis(C->FrontBrake), 0.f, 1.f)) + Way.GetUnitAxis(EAxis::Y) * FMath::Clamp(Axis(C->Steer), -1.f, 1.f);
			if (F->IsFlying()) F->Want.Z += (bJump ? .9 : 0.) - (Axis(C->Clutch) > .5f ? .9 : 0.);
			F->Want = F->Want.GetClampedToMaxSize(1.);
			F->bSprint = Held(C->Wheelie) || Held(C->Stand);
			if (bJump && !bHeroJump && !F->IsFlying()) F->Jump();
		}
	}
	HeroMatch->View(Dt, HeroLook);
	F->bArmed = bPlaying && bFire && F->GetHero().Powers[0].Kind != MRHero::EKind::Swing;
	if (bPlaying && !F->IsDown() && !HeroMatch->Match.Over())
	{
		const int32 Before = F->State.Alive() ? HeroHits() : 0;
		if (Held(C->GearUp)) F->UsePower(2);
		if (bSecond) F->UsePower(1);
		if (bFire) F->UsePower(0);
		if (HeroHits() > Before) DriveHitFlash = FPlatformTime::Seconds() + .15;
		if (bSpawn && !bHeroSpawn) ShootNpc(HeroMatch->GetCamera()->GetActorLocation(), HeroLook.Vector(), F->GetHand(), 700.f);
	}
	bHeroFire = bFire; bHeroJump = bJump; bHeroSpawn = bSpawn;
	if (!HeroMatch->Match.Over()) HeroOverAt = HeroMatch->Match.Clock;
	if ((!IsMenuOpen() && !bMapOpen) || HeroMatch->IsOnline()) HeroMatch->Step(Dt);
	else for (AMRFighter* O : HeroMatch->GetFighters()) if (O) { O->Want = FVector::ZeroVector; O->bArmed = false; }
	// The unseen bike goes along, so the streets keep loading around the fight.
	V->FollowGhost(F->IsDown() ? F->GetChest() : F->GetActorLocation(), HeroLook.Yaw);
}

int32 AMRPlayerController::HeroHits() const
{
	int32 N = 0;
	if (HeroMatch) for (const AMRFighter* F : HeroMatch->GetFighters()) if (F && F != HeroMatch->GetPlayer() && F->LastHitBy.Get() == HeroMatch->GetPlayer()) N += F->Hits;
	return N;
}

/** The NPC gun: a passer-by appears where the shot lands. */
bool AMRPlayerController::ShootNpc(const FVector& Eye, const FVector& Way, const FVector& Muzzle, float Least)
{
	if (!GetRules().Crowd || (HeroMatch && HeroMatch->IsOnline())) return false; // strangers exist in one game only
	FHitResult Hit;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MRNpcGun), false, GetVehicle());
	const FVector From = Eye + Way * 300.;
	FVector At = From + Way * 2500.;
	if (GetWorld()->LineTraceSingleByChannel(Hit, From, From + Way * 6000., ECC_Visibility, Query))
	{
		At = Hit.ImpactPoint;
		if (Hit.ImpactNormal.Z < .6) At += FVector(Hit.ImpactNormal.X, Hit.ImpactNormal.Y, 0.).GetSafeNormal() * 90.; // out from a wall
	}
	if (FVector::Dist2D(At, Muzzle) < Least * .3f) At = Muzzle + Way.GetSafeNormal2D() * Least * .5;
	FHitResult Floor;
	if (!GetWorld()->LineTraceSingleByChannel(Floor, At + FVector(0, 0, 60), At - FVector(0, 0, 6000), ECC_Visibility, Query)) return false;
	if (AMREffects* Fx = AMREffects::Get(this)) Fx->Beam(AMREffects::Glow2, Muzzle, Floor.ImpactPoint + FVector(0, 0, 90), 6.f, .2f);
	return AMRFighter::SpawnCivilian(GetWorld(), Floor.ImpactPoint, FMath::FRandRange(0.f, 360.f)) != nullptr;
}

void AMRHUD::DrawHeroes(AMRPlayerController* PC)
{
	using MRMenuArt::Colour;
	using MRMenuArt::EWeight;
	const AMRHeroMatch* Match = PC->HeroMatch;
	const AMRFighter* Me = Match ? Match->GetPlayer() : nullptr;
	if (!Me) return;
	const FLinearColor Bright = Colour(0xE0FF33), Pale = Colour(0xFAFBF7), Quiet = Colour(0xC2C6C1), Foe = Colour(0xFF5A45);
	TGuardValue<float> ScaleGuard(M, S);
	TGuardValue<float> AlphaGuard(PageAlpha, 1.f);
	const float VW = Canvas->ClipX / M, VH = Canvas->ClipY / M, CX = VW * .5f, CY = VH * .5f;
	auto Strip = [&](float X, float Y, float W, float H, float Fraction, const FLinearColor& C)
	{
		DrawRect(FLinearColor(0, 0, 0, .45f), X * M, Y * M, W * M, H * M);
		DrawRect(C, X * M, Y * M, W * M * FMath::Clamp(Fraction, 0.f, 1.f), H * M);
	};
	Fade(0, VH - 260, VW, VH, Colour(0x080A0D, 0.f), Colour(0x080A0D, .78f), true);
	Fade(0, 0, VW, 150, Colour(0x080A0D, .55f), Colour(0x080A0D, 0.f), true);

	// ---- Everyone else: a name and their strength ----
	for (const AMRFighter* F : Match->GetFighters())
	{
		if (!F || F == Me || F->IsDown()) continue;
		const FVector At = Project(F->GetActorLocation() + FVector(0, 0, 122));
		if (At.Z <= 0) continue;
		const bool bFoe = F->GetSide() != Me->GetSide();
		const float X = At.X / M, Y = At.Y / M;
		if (X < 20 || X > VW - 20 || Y < 20 || Y > VH - 20) continue;
		Word(F->Label.IsEmpty() ? FString(UTF8_TO_TCHAR(F->GetHero().Name)) : F->Label, X, Y - 16, 19, EWeight::Bold, bFoe ? Foe : Bright, .5f, 0, 0, true);
		Strip(X - 42, Y, 84, 5, F->State.Health / F->GetHero().Health, bFoe ? Foe : Bright);
	}

	// ---- Score ----
	Word(TEXT("Heroes"), CX - 88, 44, 26, EWeight::Bold, Pale, 1.f, 0, 0, true);
	Word(TEXT("Villains"), CX + 88, 44, 26, EWeight::Bold, Pale, 0.f, 0, 0, true);
	Word(FString::FromInt(Match->Match.Score[0]), CX - 24, 42, 52, EWeight::Bold, Me->GetSide() ? Foe : Bright, 1.f, 0, -1, true);
	Word(FString::FromInt(Match->Match.Score[1]), CX + 24, 42, 52, EWeight::Bold, Me->GetSide() ? Bright : Foe, 0.f, 0, -1, true);
	Word(FString::Printf(TEXT("First to %d"), MRHero::WinScore), CX, 86, 18, EWeight::Semibold, Quiet, .5f, 0, 0, true);
	const double Now = GetWorld()->GetTimeSeconds();
	float Line = 130;
	bool bAlone = Match->IsOnline();
	for (const AMRFighter* F : Match->GetFighters()) bAlone &= !F || F->GetSide() == Me->GetSide();
	if (bAlone) { Word(TEXT("Nobody is on the other side yet"), CX, Line, 22, EWeight::Semibold, Pale, .5f, 0, 0, true); Line += 32; }
	for (const auto& N : Match->News)
		if (Now - N.At < 6.)
		{
			Word(N.By.IsEmpty() ? N.Who + TEXT(" is down") : N.By + TEXT(" beat ") + N.Who, CX, Line, 20, EWeight::Semibold, N.bVillainFell == (Me->GetSide() == 0) ? Bright : Foe, .5f, 0, 0, true);
			Line += 28;
		}

	// ---- You: bottom left ----
	const MRHero::FHero& H = Me->GetHero();
	Word(UTF8_TO_TCHAR(H.Name), 48, VH - 148, 40, EWeight::Bold, Pale, 0, 0, -.5f, true);
	Word(UTF8_TO_TCHAR(H.Title), 48, VH - 112, 20, EWeight::Semibold, Quiet, 0, 0, 0, true);
	const float Health = Me->State.Health / H.Health;
	Strip(48, VH - 86, 380, 12, Health, Health < .3f ? Foe : Bright);
	Strip(48, VH - 66, 380, 6, Me->State.Energy / 100.f, Pale);
	Word(FString::Printf(TEXT("%d"), FMath::CeilToInt(Me->State.Health)), 442, VH - 80, 22, EWeight::Bold, Pale, 0, 0, 0, true);
	Word(FString::Printf(TEXT("%d beaten   %d falls%s"), Match->Defeats, Match->Falls, Me->IsFlying() ? TEXT("   Flying: Space up, Ctrl down") : H.Fly > 0 ? TEXT("   Space twice to fly") : TEXT("")), 48, VH - 40, 19, EWeight::Semibold, Quiet, 0, 0, 0, true);

	// ---- Powers: bottom right ----
	const UMRInputConfig* Keys = UMRInputConfig::Get();
	const TCHAR* Actions[] = { TEXT("DriveFire"), TEXT("DriveAim"), TEXT("GearUp") };
	for (int32 I = 0; I < 3; ++I)
	{
		const MRHero::FPower& P = H.Powers[I];
		const float W = 208, X = VW - 48 - (3 - I) * (W + 12) + 12, Y = VH - 126;
		const bool bReady = Me->State.Ready(H, I);
		Box(X, Y, W, 78, 13, Colour(0x0B0C0E, .8f));
		if (Me->State.Wait[I] > 0.f && P.Wait > .8f) DrawRect(FLinearColor(1, 1, 1, .10f), X * M, Y * M, W * M * FMath::Clamp(1.f - Me->State.Wait[I] / P.Wait, 0.f, 1.f), 78 * M);
		Word(UTF8_TO_TCHAR(P.Name), X + 16, Y + 26, 22, EWeight::Bold, bReady ? Pale : Colour(0x7D827F), 0, W - 28);
		Word(KeyName(PC->IsMenuPad() ? Keys->GetGamepadKey(Actions[I]) : Keys->GetKeyboardKey(Actions[I])), X + 16, Y + 54, 18, EWeight::Semibold, bReady ? Bright : Colour(0x7D827F), 0, W - 80);
		Word(FString::Printf(TEXT("%.0f"), P.Cost), X + W - 16, Y + 54, 18, EWeight::Semibold, Me->State.Energy < P.Cost ? Foe : Quiet, 1.f);
	}
	if (!Match->IsOnline()) Word(FString::Printf(TEXT("%s: NPC gun"), *KeyName(PC->IsMenuPad() ? Keys->GetGamepadKey("DriveWheel") : Keys->GetKeyboardKey("DriveWheel"))), VW - 48, VH - 28, 18, EWeight::Semibold, Quiet, 1.f, 0, 0, true);

	// ---- Sight, falls and the result ----
	if (Match->Match.Over())
	{
		const bool bWon = Match->Match.HeroesWon() == (Me->GetSide() == 0);
		Fade(0, CY - 210, VW, CY + 170, Colour(0x080A0D, .82f), Colour(0x080A0D, .55f), true);
		Word(Match->Match.HeroesWon() ? TEXT("HEROES WIN") : TEXT("VILLAINS WIN"), CX, CY - 90, 104, EWeight::Bold, bWon ? Bright : Foe, .5f, 0, -2);
		Word(FString::Printf(TEXT("You beat %d and fell %d times"), Match->Defeats, Match->Falls), CX, CY + 10, 28, EWeight::Semibold, Pale, .5f);
		if (Match->IsOnline()) Word(TEXT("The next match starts in a moment"), CX, CY + 64, 22, EWeight::Semibold, Quiet, .5f);
		else Word(FString::Printf(TEXT("%s for a rematch"), *KeyName(PC->IsMenuPad() ? Keys->GetGamepadKey("DriveFire") : Keys->GetKeyboardKey("DriveFire"))), CX, CY + 64, 22, EWeight::Semibold, Quiet, .5f);
		return;
	}
	if (Me->IsDown())
	{
		Word(TEXT("YOU'RE DOWN"), CX, CY - 30, 72, EWeight::Bold, Foe, .5f, 0, -1.5f, true);
		Word(FString::Printf(TEXT("Back in %.0f"), FMath::CeilToFloat(FMath::Max(0.f, Match->BackIn(0)))), CX, CY + 34, 26, EWeight::Semibold, Pale, .5f, 0, 0, true);
		return;
	}
	const bool bHit = PC->DriveHitFlash > FPlatformTime::Seconds();
	const FLinearColor Sight = bHit ? Bright : Pale;
	DrawRect(Sight, (CX - 2.5f) * M, (CY - 2.5f) * M, 5 * M, 5 * M);
	for (int32 I = 0; I < 4; ++I)
	{
		const float A = I * PI * .5f + PI * .25f, R0 = bHit ? 11.f : 15.f, R1 = R0 + 9.f;
		DrawLine((CX + R0 * FMath::Cos(A)) * M, (CY + R0 * FMath::Sin(A)) * M, (CX + R1 * FMath::Cos(A)) * M, (CY + R1 * FMath::Sin(A)) * M, Sight, 2.4f * M);
	}
	if (Me->State.SinceHit < .35f) // edges flash when you are hurt
	{
		const float A = .5f * (1.f - Me->State.SinceHit / .35f);
		Fade(0, 0, 170, VH, Colour(0xFF3020, A), Colour(0xFF3020, 0.f), false);
		Fade(VW - 170, 0, VW, VH, Colour(0xFF3020, 0.f), Colour(0xFF3020, A), false);
	}
}

#if WITH_EDITOR && SINGLE_PLAYER_OFFLINE
// -MRHeroCheck: gun parts, the NPC gun and a whole match, with pictures when there is a screen.
void AMRPlayerController::CheckHeroes()
{
	AMRRideVehicle* V = GetVehicle();
	static const bool bLine = FParse::Param(FCommandLine::Get(), TEXT("MRHeroLine")); // only the line-up picture
	if (bLine && CheckPhase == 4) CheckPhase = 536;
	const int32 Phase = CheckPhase++;
	auto Check = [](bool bPassed, const TCHAR* Test)
	{
		if (bPassed) { UE_LOG(LogTemp, Display, TEXT("HeroCheck PASS %s"), Test); }
		else { UE_LOG(LogTemp, Error, TEXT("HeroCheck FAIL %s"), Test); }
	};
	auto Shot = [](const TCHAR* Name) { if (FApp::CanEverRender()) FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), FString(Name) + TEXT(".png")), true, false); };
	auto People = [this](bool bDown) { int32 N = 0; for (TActorIterator<AMRFighter> It(GetWorld()); It; ++It) N += !It->IsHero() && It->IsDown() == bDown; return N; };
	static FVector Start;
	static AMRFighter* Victim = nullptr;
	static int32 Walked = 0;
	const FRotator Ahead(-3.f, V->GetActorRotation().Yaw, 0.f);
	if (Phase > 6 && Phase < 130 && bSoloDrive && !IsMenuOpen()) V->FocusPulse(Ahead, Phase == 40);
	static bool bRoseFoe = false, bRoseMe = false;
	if (Phase > 345 && Phase < 500 && HeroMatch)
	{
		bRoseFoe |= !HeroMatch->GetFighters()[4]->IsDown();
		bRoseMe |= !HeroMatch->GetPlayer()->IsDown();
	}
	switch (Phase)
	{
	case 0: if (AMRGeoWorld* Geo = AMRGeoWorld::Find(this)) Geo->SettleStreaming(120); break;
	case 4:
		Check(!ShootNpc(V->GetActorLocation(), V->GetActorForwardVector(), V->GetActorLocation(), 900.f), TEXT("no NPC gun in free roam"));
		SetSoloDrive(true);
		Check(Arena && DriveSave, TEXT("drive by starts"));
		DriveTool = 0;
		OpenMenu(EMRMenuScreen::GunBench);
		Check(Items.Num() > 7 && Items[1].OnAdjust, TEXT("gun bench has its rows"));
		Selected = 1; OnMenuRight(FInputActionValue());
		Selected = 2; OnMenuRight(FInputActionValue()); OnMenuRight(FInputActionValue());
		Selected = 3; OnMenuLeft(FInputActionValue());
		Check(Arena->Sim.Mods[0] == (1 | 2 << 2 | 3 << 4) && Arena->Sim.Fitted(0).Range > 80.f, TEXT("parts go on the gun"));
		break;
	case 34: Shot(TEXT("gunbench")); break;
	case 38:
	{
		CloseMenu();
		const auto* Saved = Cast<UMRDriveBySave>(UGameplayStatics::LoadGameFromSlot(UMRDriveBySave::SlotName, 0));
		Check(Saved && Saved->GunParts.Num() == MRDrive::ToolCount && Saved->GunParts[0] == Arena->Sim.Mods[0], TEXT("gun parts are saved"));
		break;
	}
	case 60: Shot(TEXT("gun-pulse")); break;
	case 62: DriveTool = MRDrive::ToolCount; break;
	case 66:
		for (int32 I = -1; I <= 1; ++I) ShootNpc(V->GetActorLocation() + FVector(0, 0, 60), (Ahead + FRotator(-6.f, I * 14.f, 0.f)).Vector(), V->GetMuzzle(), 900.f);
		Check(People(false) == 3, TEXT("the NPC gun puts people in the street"));
		break;
	case 84:
		Shot(TEXT("gun-npc"));
		for (int32 I = 0; I < 14; ++I) AMRFighter::SpawnCivilian(GetWorld(), V->GetActorLocation() + FRotator(0, I * 25.f, 0).Vector() * 900. - FVector(0, 0, 60), I * 25.f);
		break;
	case 86: Check(People(false) == AMRFighter::MostCivilians, TEXT("never too many people")); break;
	case 100:
	{
		Walked = 0;
		for (TActorIterator<AMRFighter> It(GetWorld()); It; ++It) { Walked += It->GetPace() > .5f; if (!Victim && !It->IsHero()) Victim = *It; }
		Check(Walked > 4, TEXT("people walk about"));
		FMRStrike Hit;
		Hit.From = V->GetActorLocation() + FVector(0, 0, 60); Hit.Way = Victim->GetChest() - Hit.From; Hit.Range = 6000.f; Hit.Cone = 3.f; Hit.Damage = 6.f; Hit.Force = 1100.f; Hit.By = V;
		AMRFighter::Strike(GetWorld(), Hit);
		Check(People(true) >= 1, TEXT("a shot reaches them and they fall"));
		break;
	}
	case 104: Shot(TEXT("npc-fall")); break;
	case 128: Shot(TEXT("npc-down")); break;
	case 130:
		SetSoloDrive(false);
		Start = V->GetActorLocation();
		break;
	case 132:
		Check(People(true) + People(false) == 0, TEXT("leaving drive by clears them"));
		Check(SetHeroes(0) && GetPlayMode() == MRSim::EPlayMode::Heroes && !CanPlaySolo() && !HasDriveGuns(), TEXT("heroes mode starts"));
		Check(HeroMatch && HeroMatch->GetFighters().Num() == 6 && V->IsHidden() && V->IsGhost(), TEXT("six fighters, no bike"));
		break;
	case 165: Shot(TEXT("hero-start")); break;
	case 170: HeroMatch->GetPlayer()->UsePower(0); break;
	case 171: Shot(TEXT("hero-beam")); break;
	case 200:
		HeroMatch->GetPlayer()->Jump();
		HeroMatch->GetPlayer()->SetFlying(true);
		Check(HeroMatch->GetPlayer()->IsFlying(), TEXT("a flyer flies"));
		break;
	case 225: Shot(TEXT("hero-fly")); break;
	case 330:
	{
		int32 Hits = 0;
		for (const AMRFighter* F : HeroMatch->GetFighters()) Hits += F->Hits;
		UE_LOG(LogTemp, Display, TEXT("Hero check: %d hits so far, score %d to %d"), Hits, HeroMatch->Match.Score[0], HeroMatch->Match.Score[1]);
		Check(Hits > 3, TEXT("the others fight"));
		Shot(TEXT("hero-fight"));
		break;
	}
	case 332:
	{
		AMRFighter* Foe = HeroMatch->GetFighters()[4];
		Walked = HeroMatch->Match.Score[0] + (Foe->IsDown() ? 0 : 1);
		if (!Foe->IsDown()) { Foe->LastHitBy = HeroMatch->GetPlayer(); Foe->Hurt(5000.f, Foe->GetChest(), FVector(900, 0, 300)); }
		Check(Foe->IsDown(), TEXT("a finishing blow puts a villain down"));
		break;
	}
	case 335: Check(HeroMatch->Match.Score[0] >= Walked && HeroMatch->News.Num() > 0, TEXT("it counts for the heroes")); break;
	case 340: SelfDestruct(); Check(HeroMatch->GetPlayer()->IsDown() && !V->IsBlown(), TEXT("self-destruct works in a match")); break;
	case 352: Shot(TEXT("hero-down")); break;
	case 500: Check(bRoseFoe, TEXT("the fallen come back")); Check(bRoseMe, TEXT("you come back")); break;
	case 502: HeroMatch->Match.Score[0] = MRHero::WinScore; break;
	case 520: Check(HeroMatch->Match.Over(), TEXT("the match ends at the score")); Shot(TEXT("hero-end")); break;
	case 524: HeroMatch->Restart(); Check(HeroMatch->Match.Score[0] == 0 && !HeroMatch->GetPlayer()->IsDown(), TEXT("rematch")); break;
	case 530: SetHeroes(-1); break;
	case 534:
	{
		int32 Left = 0;
		for (TActorIterator<AMRFighter> It(GetWorld()); It; ++It) ++Left;
		Check(!HeroMatch && !Left && !V->IsHidden() && !V->IsGhost() && GetPlayMode() == MRSim::EPlayMode::FreeRoam && GetViewTarget() == V, TEXT("leaving puts you back on the bike"));
		Check(FVector::Dist2D(V->GetActorLocation(), Start) < 300., TEXT("where you left it"));
		break;
	}
	case 540: // the whole cast side by side, seen from the front and then from behind
	case 580:
	{
		for (TActorIterator<AMRFighter> It(GetWorld()); It; ++It) It->Destroy();
		SetSoloDrive(false);
		V->SetCameraMode(EMRCameraMode::ThirdPerson);
		const FVector Eye = PlayerCameraManager->GetCameraLocation(), Way = V->GetActorForwardVector(), Side = V->GetActorRightVector();
		for (int32 I = 0; I < MRHero::Count; ++I)
		{
			const FVector At = V->GetActorLocation() + Way * (620. + (I / 5) * 190.) + Side * ((I % 5 - 2) * 170. + (I / 5) * 85. + 40.);
			FActorSpawnParameters Spawn;
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const float Yaw = Phase == 540 ? float((Eye - At).Rotation().Yaw) : float(Way.Rotation().Yaw);
			if (auto* F = GetWorld()->SpawnActor<AMRFighter>(At, FRotator(0, Yaw, 0), Spawn)) F->MakeHero(I);
		}
		break;
	}
	case 575: Shot(TEXT("cast-front")); break;
	case 610: Shot(TEXT("cast-back")); break;
	case 616: UE_LOG(LogTemp, Display, TEXT("HeroCheck finished")); ConsoleCommand(TEXT("quit")); break;
	default: break;
	}
}
#endif
