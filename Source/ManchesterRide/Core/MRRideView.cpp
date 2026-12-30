// What you see while riding, in the same type, colours and spacing as the menus (MRMenuView.cpp).
#include "Core/MRHUD.h"

#include "Core/MRGameInstance.h"
#include "Core/MRGameState.h"
#include "Core/MRPlayerController.h"
#include "Core/MRSaveGame.h"
#include "Input/MRInputConfig.h"
#include "Net/MRServerClient.h"
#include "Sim/RideCondition.h"
#include "Vehicles/MRRideVehicle.h"
#include "Vehicles/MRStunts.h"
#include "Vehicles/MRVehicleLibrary.h"
#include "World/MRWorldEnvironment.h"

#include "Engine/Canvas.h"
#include "GameFramework/PlayerState.h"

using MRMenuArt::EWeight;
using MRMenuArt::Colour;

namespace
{
	const FLinearColor RideLime = Colour(0xE0FF33), RidePaper = Colour(0xFAFBF7), RideQuiet = Colour(0xC2C6C1), RideWarn = Colour(0xFF5A45), RideInk = Colour(0x0B0C0E);
	constexpr float Edge = 48.f;
}

void AMRHUD::DrawRidingHUD(AMRPlayerController* PC, AMRRideVehicle* V)
{
	const MRSim::FRideState& Sim = V->GetSimState();
	const MRSim::FVehicleParams& P = V->GetParams();
	const UMRSaveGame* Profile = PC->GetProfile();
	const UMRInputConfig* Keys = UMRInputConfig::Get();
	TGuardValue<float> ScaleGuard(M, S);
	TGuardValue<float> AlphaGuard(PageAlpha, 1.f);
	const float VW = Canvas->ClipX / M, VH = Canvas->ClipY / M, CX = VW * .5f, CY = VH * .5f;
	auto Meter = [&](float X, float Y, float W, float Fraction, const FLinearColor& C)
	{
		DrawRect(FLinearColor(1, 1, 1, .26f), X * M, Y * M, W * M, 5 * M);
		DrawRect(C, X * M, Y * M, W * M * FMath::Clamp(Fraction, 0.f, 1.f), 5 * M);
	};
	Fade(0, VH - 250, VW, VH, Colour(0x080A0D, 0.f), Colour(0x080A0D, .74f), true);
	Fade(0, 0, VW, 150, Colour(0x080A0D, .5f), Colour(0x080A0D, 0.f), true);

	// ---- Freestyle ----
	if (auto* Relay = PC->GetServer(); Relay && Profile && Profile->bFreestyle && Relay->TopStyle())
		Word(FString::Printf(TEXT("Server %u     Leader %u"), Relay->Freestyle, Relay->TopStyle()), CX, VH - 88, 19, EWeight::Semibold, RideQuiet, .5f, 0, 0, true);
	if (PC->bWheelVisible)
	{
		for (int32 i = 0; i < 12; ++i)
		{
			const int32 Id = 1 + PC->WheelPage * 10 + i;
			const float A = PI * i / 6.f, X = CX + 345 * FMath::Sin(A), Y = CY - 232 * FMath::Cos(A);
			const bool bCan = i >= 10 || MRStunts::Available(Id, P.Category, Sim.bAirborne), bPicked = PC->Sector == i;
			Box(X - 92, Y - 25, 184, 50, 13, bPicked ? RideLime : Colour(0x0B0C0E, .84f));
			Word(i == 10 ? TEXT("Next page") : i == 11 ? (PC->WheelPage == 1 ? TEXT("Replay") : TEXT("Camera")) : MRStunts::List[Id].Label,
				X, Y - 1, 20, EWeight::Semibold, bPicked ? RideInk : bCan ? RidePaper : Colour(0x7D827F), .5f, 168);
		}
		Word(FString::Printf(TEXT("Freestyle %d / 3"), PC->WheelPage + 1), CX, CY - 18, 26, EWeight::Bold, RideLime, .5f, 0, 0, true);
		Word(PC->Sector < 0 ? TEXT("Release to cancel") : TEXT("Release to select"), CX, CY + 16, 21, EWeight::Semibold, RidePaper, .5f, 0, 0, true);
	}
	if (PC->FeedbackLeft > 0 || V->StuntId)
		Word(PC->FeedbackLeft > 0 ? PC->StyleFeedback : FString(MRStunts::List[V->StuntId].Label), CX, VH - 176, 32, EWeight::Bold, RideLime, .5f, 0, 0, true);
	if (Profile && Profile->bFreestyle && PC->StyleCount)
		Word(FString::Printf(TEXT("%d tricks     %d points     x%d     Best %d"), PC->StyleCount, PC->StyleScore, FMath::Max(1, PC->Combo), Profile->BestStyle), CX, VH - 134, 21, EWeight::Semibold, RidePaper, .5f, 0, 0, true);

	// ---- Bottom right: speed and energy, or the runner's stamina ----
	const float R = VW - Edge, MeterW = 330.f, MX = R - MeterW;
	const bool bFoot = V->IsOnFoot();
	const float SpeedAt = VH - 148;
	if (!bFoot)
	{
		Word(TEXT("mph"), R, SpeedAt + 30, 30, EWeight::Semibold, RideLime, 1.f, 0, 0, true);
		Word(FString::Printf(TEXT("%d km/h"), FMath::RoundToInt(FMath::Abs(Sim.Speed) * 3.6f)), R, SpeedAt - 18, 20, EWeight::Semibold, RideQuiet, 1.f, 0, 0, true);
		Word(FString::Printf(TEXT("%d"), FMath::RoundToInt(FMath::Abs(Sim.Speed) * 2.23694f)), R - 92, SpeedAt, 124, EWeight::Bold, RidePaper, 1.f, 0, -3, true);
		using MRSim::EPowertrain;
		const float LineY = VH - 80, TextY = VH - 48;
		if (P.Powertrain.Type == EPowertrain::Combustion)
		{
			const float Rpm = Sim.EngineRpm / P.Powertrain.RedlineRpm, Fuel = Sim.FuelLitres / FMath::Max(.1f, P.Powertrain.FuelLitres);
			Meter(MX, LineY, MeterW, Rpm, Rpm > .9f ? RideWarn : RideLime);
			const float Gear = Word(Sim.Gear > 0 ? FString::Printf(TEXT("%d"), Sim.Gear) : TEXT("N"), MX, TextY, 28, EWeight::Bold, RidePaper, 0, 0, 0, true);
			Word(Sim.ClutchEngage < .5f ? FString(TEXT("Clutch in")) : FString::Printf(TEXT("%d rpm"), FMath::RoundToInt(Sim.EngineRpm / 100.f) * 100), MX + Gear + 14, TextY, 21, EWeight::Semibold, RideQuiet, 0, 0, 0, true);
			Word(FString::Printf(TEXT("Fuel %.1f L"), Sim.FuelLitres), R, TextY, 21, EWeight::Semibold, Fuel < .15f ? RideWarn : RidePaper, 1.f, 0, 0, true);
		}
		else if (P.Powertrain.Type != EPowertrain::Pedal)
		{
			const float Charge = Sim.BatteryWh / FMath::Max(1.f, P.Powertrain.BatteryWh);
			static const TCHAR* Levels[] = { TEXT("Eco"), TEXT("Tour"), TEXT("Sport"), TEXT("Turbo") };
			Meter(MX, LineY, MeterW, Charge, Charge < .15f ? RideWarn : RideLime);
			Word(FString::Printf(TEXT("Battery %d%%"), FMath::RoundToInt(Charge * 100.f)), MX, TextY, 21, EWeight::Semibold, RidePaper, 0, 0, 0, true);
			Word((P.Powertrain.Type == EPowertrain::PedalAssist && Profile ? FString(Levels[FMath::Clamp(Profile->AssistLevel, 0, 3)]) + TEXT("   ") : FString()) + FString::Printf(TEXT("%d W"), FMath::RoundToInt(Sim.MotorPowerW)), R, TextY, 21, EWeight::Semibold, RideQuiet, 1.f, 0, 0, true);
		}
		else
		{
			Meter(MX, LineY, MeterW, 0.f, RideLime);
			Word(TEXT("Pedal power"), R, TextY, 21, EWeight::Semibold, RideQuiet, 1.f, 0, 0, true);
		}
	}
	if (Profile && Profile->bStamina && PC->CanPlaySolo() && (bFoot || PC->Stamina.Level < .995f))
	{
		const float Level = PC->Stamina.Level, Y = bFoot ? VH - 80 : VH - 238;
		const bool bLow = PC->Stamina.Winded || Level < .25f;
		Meter(MX, Y, MeterW, Level, bLow ? RideWarn : RidePaper);
		Word(PC->Stamina.Winded ? TEXT("Winded") : TEXT("Stamina"), R, Y + (bFoot ? 32 : -20), 21, EWeight::Semibold, bLow ? RideWarn : RidePaper, 1.f, 0, 0, true);
	}

	// ---- Bottom left: what you ride, or how to get back on it ----
	FMRVehicleInfo Info;
	UMRVehicleLibrary::GetVehicleInfo(V->GetVehicleId(), Info);
	const MRSim::FTrickTracker& T = V->GetTricks();
	if (bFoot)
	{
		Word(TEXT("On foot"), Edge, VH - 118, 38, EWeight::Bold, RidePaper, 0, 0, 0, true);
		const FString Offer = PC->GarageOffer();
		if (!Offer.IsEmpty())
		{
			const FKey Key = PC->IsMenuPad() ? Keys->GetGamepadKey(TEXT("Dismount")) : Keys->GetKeyboardKey(TEXT("Dismount"));
			const float Cap = KeyCap(KeyName(Key), Edge, VH - 62, 22, 40, RideLime, 260);
			Word(Offer, Edge + Cap + 16, VH - 62, 24, EWeight::Semibold, RidePaper, 0, 700, 0, true);
		}
		else if (V->HasParkedBike())
		{
			const float Metres = FVector::Dist2D(V->GetActorLocation(), V->GetParkedLocation()) * .01f;
			const FKey Key = PC->IsMenuPad() ? Keys->GetGamepadKey(TEXT("Dismount")) : Keys->GetKeyboardKey(TEXT("Dismount"));
			if (Metres <= 3.5f && Key.IsValid())
			{
				const float Cap = KeyCap(KeyName(Key), Edge, VH - 62, 22, 40, RideLime, 260);
				Word(TEXT("Get back on"), Edge + Cap + 16, VH - 62, 24, EWeight::Semibold, RidePaper, 0, 0, 0, true);
			}
			else Word(FString::Printf(TEXT("%s is parked %.0f m away"), *Info.DisplayName.ToString(), Metres), Edge, VH - 62, 22, EWeight::Semibold, RideQuiet, 0, 620, 0, true);
		}
	}
	else
	{
		Word(Info.DisplayName.ToString(), Edge, VH - 124, 34, EWeight::Bold, RidePaper, 0, 560, 0, true);
		Word(Info.Category.ToString(), Edge, VH - 86, 21, EWeight::Semibold, RideQuiet, 0, 560, 0, true);
		if (T.IsWheelieActive())
		{
			const float Balance = MRSim::WheelieBalanceAngle(P);
			Word(FString::Printf(TEXT("Wheelie  %.1f m   %.1f s"), T.CurrentWheelieDistance(), T.CurrentWheelieTime()), Edge, VH - 170, 28, EWeight::Bold, RideLime, 0, 0, 0, true);
			Meter(Edge, VH - 50, 360, Sim.Pitch / (Balance * 1.3f), FMath::Abs(Sim.Pitch - Balance * .82f) < .08f ? RideLime : RidePaper);
		}
		else Word(FString::Printf(TEXT("Best wheelie %.1f m     Score %d"), T.BestWheelieDistance(), T.TotalScore()), Edge, VH - 48, 21, EWeight::Semibold, RidePaper, 0, 0, 0, true);
		if (T.ComboCount() > 0) Word(FString::Printf(TEXT("Combo x%d   %d points"), T.ComboCount(), T.ComboPoints()), Edge, VH - 206, 24, EWeight::Bold, RideLime, 0, 0, 0, true);
	}

	// ---- Trick names, top centre ----
	float Y = 190;
	for (const FMRTrickPopup& Pop : V->GetTrickPopups())
	{
		FLinearColor C = Pop.Points < 0 ? RideWarn : RideLime;
		C.A = FMath::Clamp(3.f - Pop.TimeShown, 0.f, 1.f);
		Word(FString::Printf(TEXT("%s  %+d"), *Pop.Label, Pop.Points), CX, Y, 32, EWeight::Bold, C, .5f, 0, 0, true);
		Y += 42;
	}
}

void AMRHUD::DrawSessionInfo(AMRPlayerController* PC)
{
	const UMRGameInstance* GI = PC->GetMRGameInstance();
	const UMRServerClient* SC = UMRServerClient::Get(this);
	TGuardValue<float> ScaleGuard(M, S);
	TGuardValue<float> AlphaGuard(PageAlpha, 1.f);
	FString Title, Detail;
	if (SC && SC->IsOnline())
	{
		Title = SC->GetPlaceName();
		Detail = FString::Printf(TEXT("%s riders   %d ms   T chat   V talk   Tab riders"), *SC->RiderCount(), SC->GetPingMs());
	}
	else if (GI && GI->IsInMultiplayer())
	{
		const AMRGameState* GS = GetWorld()->GetGameState<AMRGameState>();
		const APlayerState* PS = PC->PlayerState;
		Title = GS ? GS->SessionName : FString();
		Detail = FString::Printf(TEXT("%d / %d riders%s"), GS ? GS->PlayerArray.Num() : 0, GS ? GS->MaxPlayers : 0,
			(PS && !GI->IsHosting()) ? *FString::Printf(TEXT("   %d ms"), FMath::RoundToInt(PS->GetPingInMilliseconds())) : TEXT("   You are hosting"));
	}
	else
	{
		const auto Mode = PC->GetPlayMode();
		Title = Mode == MRSim::EPlayMode::Heroes ? TEXT("Heroes & Villains") : PC->HasDriveGuns() ? TEXT("Drive By") : Mode == MRSim::EPlayMode::TimedRoute ? TEXT("Timed route") : TEXT("Free roam");
		Detail = TEXT("Esc menu");
	}
	if (const AMRWorldEnvironment* Env = AMRWorldEnvironment::Get(this))
	{
		const float H = Env->GetTimeOfDayHours();
		Detail = FString::Printf(TEXT("%02d:%02d   %s%s   "), FMath::FloorToInt(H), FMath::FloorToInt(FMath::Frac(H) * 60.f), *AMRWorldEnvironment::WeatherName(Env->GetWeather()).ToString(),
			Env->GetRoadWetness() > .05f ? *FString::Printf(TEXT(", roads %d%% wet"), FMath::RoundToInt(Env->GetRoadWetness() * 100.f)) : TEXT("")) + Detail;
	}
	Word(Title, Edge, 46, 26, EWeight::Bold, RidePaper, 0, 700, 0, true);
	Word(Detail, Edge, 80, 19, EWeight::Semibold, RideQuiet, 0, 900, 0, true);
	const float Mid = Canvas->ClipX / M * .5f;
	if (PC->IsMenuOpen()) return;
	if (GI && GI->GetLastError() != EMRConnectError::None)
		Word(GI->GetLastErrorText().ToString(), Mid, 76, 21, EWeight::Semibold, RideWarn, .5f, 900, 0, true);
	else if (SC && SC->GetState() == EMRServerState::Failed && !SC->GetErrorText().IsEmpty())
		Word(SC->GetErrorText().ToString().Left(150), Mid, 76, 21, EWeight::Semibold, RideWarn, .5f, 900, 0, true);
	else if (SC && SC->IsReturning() && !SC->IsOnline())
		Word(SC->GetStatusText().ToString().Left(150), Mid, 76, 21, EWeight::Semibold, RideWarn, .5f, 900, 0, true);
}
