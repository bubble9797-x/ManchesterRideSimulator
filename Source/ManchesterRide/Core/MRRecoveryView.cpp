// Local overlay only. The simulation owns recovery, score and input.
#include "Core/MRHUD.h"
#include "Core/MRPlayerController.h"
#include "Core/MRDriveBySave.h"
#include "Core/MRSaveGame.h"
#include "Input/MRInputConfig.h"
#include "Vehicles/MRRideVehicle.h"
#include "World/MRDriveByArena.h"
#include "Net/MRServerClient.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "CanvasItem.h"

bool AMRHUD::DrawRecovery(AMRPlayerController* PC, AMRRideVehicle* V)
{
	using MRMenuArt::Colour;
	using MRMenuArt::EWeight;

	const bool bCrash = V && V->GetSimState().bCrashed && !V->IsReplayPlaying();
	const bool bFinished = PC->HasDriveGuns() && PC->Arena && PC->DriveSave && PC->Arena->Sim.Over;
	const double Now = GetWorld()->GetTimeSeconds();
	if (!bFinished) RunEndedAt = -1.;
	else if (RunEndedAt < 0.) RunEndedAt = Now;
	if ((!bCrash && !bFinished) || PC->IsMenuOpen() || PC->IsMapOpen() ||
		PC->IsChatOpen() || PC->IsPlayerListHeld() || PC->bWheelVisible || (V && V->IsReplayPlaying())) return false;
	const UMRServerClient* Relay = UMRServerClient::Get(this);
	if (Relay && Relay->GetState() == EMRServerState::Updating) return false;

	const UMRSaveGame* Profile = PC->GetProfile();
	const bool bMotion = !Profile || (Profile->bMenuMotion && Profile->CameraEffects > 0);
	const float Size = Profile ? FMath::Clamp(Profile->MenuTextSize, 80, 140) * .01f : 1.f;
	const float T = bCrash ? V->GetCrashElapsed() : float(Now - RunEndedAt);
	const float Left = FMath::Max(0.f, AMRRideVehicle::CrashRespawnDelay - T);
	auto Ease = [&](float Start, float Duration)
	{
		return bMotion ? FMath::SmoothStep(Start, Start + Duration, T) : 1.f;
	};

	// Reserve the middle of the frame for the live fall. Fade before the camera resets.
	const float Exit = (bCrash && bMotion) ? FMath::SmoothStep(0.f, .24f, Left) : 1.f;
	TGuardValue<float> ScaleGuard(M, FMath::Min(Canvas->ClipX / 1920.f, Canvas->ClipY / 1080.f));
	TGuardValue<float> OpacityGuard(PageAlpha, Exit);
	const float W = Canvas->ClipX / M, H = Canvas->ClipY / M;
	const float EdgeGap = W * .052f;
	const float FloorY = H * .863f;
	const float Heading = FloorY - 245.f;
	const float Shade = Exit * Ease(0.f, .28f);
	const FLinearColor Dark = Colour(0x080A0D, Shade * .92f);
	const FLinearColor Clear = Colour(0x080A0D, 0.f);
	const FLinearColor LimeInk = Colour(0xE0FF33);
	const FLinearColor PaperInk = Colour(0xFAFBF7);
	const FLinearColor Mid = Colour(0x080A0D, Shade * .65f);
	Fade(0, 0, EdgeGap + 480, H, Dark, Mid, false);
	Fade(EdgeGap + 480, 0, EdgeGap + 825, H, Mid, Clear, false);
	Fade(0, H * .72f, W, H * .88f, Clear, Dark, true);
	DrawRect(Dark, 0, H * .88f * M, W * M, H * .12f * M);
	Fade(0, 0, W, H * .24f, Colour(0x080A0D, Shade * .47f), Clear, true);

	const float Brand = Ease(.05f, .25f);
	const int32 LogoW = FMath::Max(1, FMath::RoundToInt(146.f * M));
	const int32 LogoH = FMath::Max(1, FMath::RoundToInt(56.f * M));
	for (int32 Layer = 0; Layer < 2; ++Layer)
	{
		UTexture2D* Logo = Art(FString::Printf(TEXT("logo%d-%d"), Layer, LogoW),
			[&]() { return MRMenuArt::MakeLogo(LogoW, LogoH, Layer == 1); });
		if (!Logo || !Logo->GetResource()) continue;
		FLinearColor Tint = Layer ? LimeInk : PaperInk;
		Tint.A = Exit * Brand;
		FCanvasTileItem Tile(FVector2D(EdgeGap * M, H * .074f * M), Logo->GetResource(),
			FVector2D(LogoW, LogoH), Tint);
		Tile.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Tile);
	}
	// Fixed type sizes avoid generating new glyph atlases during the entrance.
	const float A = Ease(.10f, .31f), B = Ease(.19f, .36f);
	PageAlpha = A * Exit;
	Word(bCrash ? TEXT("RIDER") : TEXT("RUN"), EdgeGap - 9 - 86 * (1-A), Heading - 90, 158,
		EWeight::Bold, PaperInk, 0, 705, -4);
	PageAlpha = B * Exit;
	Word(bCrash ? TEXT("DOWN") : TEXT("OVER"), EdgeGap - 9 - 112 * (1-B), Heading + 45, 176,
		EWeight::Bold, LimeInk, 0, 735, -5);

	const float Detail = Ease(.36f, .29f);
	PageAlpha = Exit * Detail;
	const float Baseline = FloorY + 64 + 20 * (1-Detail);
	const float Track = W - 2 * EdgeGap;
	const float Progress = bCrash ? Left / AMRRideVehicle::CrashRespawnDelay : 1.f;
	const float Span = Track * Ease(.21f, .44f);
	DrawRect(Colour(0xFFFFFF, .26f * PageAlpha), EdgeGap * M, FloorY * M, Span * M, 5 * M);
	DrawRect(Colour(0xE0FF33, PageAlpha), EdgeGap * M, FloorY * M, Span * Progress * M, 5 * M);

	const auto* Keys = UMRInputConfig::Get();
	const FName Action = bCrash ? TEXT("Respawn") : TEXT("DriveFire");
	const FKey Key = PC->IsMenuPad() ? Keys->GetGamepadKey(Action) : Keys->GetKeyboardKey(Action);
	if (Key.IsValid() && !(bCrash && PC->bDuelFallen))
	{
		const float Cap = KeyCap(KeyName(Key), EdgeGap, Baseline, 25 * Size, 46 * Size, PaperInk, 340);
		Word(bCrash ? TEXT("Respawn now") : TEXT("Ride again"), EdgeGap + Cap + 20, Baseline,
			30 * Size, EWeight::Semibold, PaperInk, 0, 435);
	}
	if (bCrash)
	{
		if (PC->bDuelFallen) Word(FString::Printf(TEXT("%s broke your shield"), *PC->DuelBy), EdgeGap, FloorY - 55, 27 * Size, EWeight::Semibold, PaperInk, 0, Track * .53f);
		const int32 Tenths = FMath::Max(1, FMath::CeilToInt(Left * 10.f));
		Word(TEXT("Auto respawn"), W - EdgeGap - 96 * Size, Baseline, 28 * Size,
			EWeight::Semibold, PaperInk, 1);
		Word(FString::Printf(TEXT("%d.%ds"), Tenths/10, Tenths%10), W - EdgeGap, Baseline,
			34 * Size, EWeight::Bold, LimeInk, 1);
	}
	else
	{
		const auto& Run = PC->Arena->Sim;
		const FString Summary = FString::Printf(TEXT("Wave %d    /    %d pts    /    Best %d"), Run.Wave, Run.Score, PC->DriveSave->BestScore);
		Word(Summary, W - EdgeGap, Baseline, 30 * Size, EWeight::Semibold, PaperInk, 1, Track * .48f);
		Word(PC->bDriveAssisted || PC->bTrainerDirty ? TEXT("Shield down   /   Assisted run, score not saved") : TEXT("Shield down"),
			EdgeGap, FloorY - 55, 27 * Size, EWeight::Semibold, PaperInk, 0, Track * .53f);
	}
	return true;
}
