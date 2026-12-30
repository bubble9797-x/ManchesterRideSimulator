// Draws the phone: wallpaper, widgets, rounded app icons and the app pages. Its case is a mesh (MRHandsetView.cpp).
#include "Core/MRHUD.h"

#include "Core/MRPhoneLayout.h"
#include "Core/MRPlayerController.h"
#include "Core/MRSaveGame.h"
#include "Vehicles/MRRideVehicle.h"
#include "Vehicles/MRVehicleLibrary.h"
#include "World/MRWorldEnvironment.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"

void AMRHUD::DrawPhone(AMRPlayerController* PC, float Slide, bool Closing)
{
	using namespace MRHandset;
	using MRMenuArt::Colour;
	using MRMenuArt::EWeight;
	TGuardValue<float> ScaleGuard(M, S);
	TGuardValue<float> AlphaGuard(PageAlpha, 1.f);
	const float X0 = (Canvas->ClipX / S - Width) * .5f, Y0 = (Canvas->ClipY / S - Height) * .5f + Slide;
	const UMRSaveGame* Profile = PC->GetProfile();
	const bool Light = Profile && Profile->bPhoneLight;
	const FLinearColor LimeInk = Colour(0xE0FF33), DarkInk = Colour(0x0B0C0E), PaperInk = Colour(0xFAFBF7);
	const FLinearColor Fore = Light ? DarkInk : PaperInk;
	const FLinearColor Quiet = Light ? Colour(0x4A5250) : Colour(0xA9B0AE);
	const FLinearColor Card = Light ? Colour(0xFFFFFF, .74f) : Colour(0xFFFFFF, .11f);
	const FLinearColor Focus = Light ? DarkInk : LimeInk;
	auto Say = [&](const FString& Str, float X, float MidY, float Px, EWeight Weight, FLinearColor C, float Align = 0.f, float Max = 0.f)
	{
		return Word(Str, X0 + X, Y0 + MidY, Px, Weight, C, Align, Max);
	};
	auto Glow = [&](float X, float Y, float Size, FLinearColor C)
	{
		const int32 Px = FMath::Max(8, FMath::RoundToInt(Size * M));
		UTexture2D* Tex = Art(TEXT("phoneglow"), []() { return MRMenuArt::MakeGlow(128); });
		if (!Tex || !Tex->GetResource()) return;
		FCanvasTileItem T(FVector2D((X0 + X) * M, (Y0 + Y) * M), Tex->GetResource(), FVector2D(Px, Px), C);
		T.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(T);
	};

	// Bezel, screen and wallpaper.
	Box(X0 - 9, Y0 - 9, Width + 18, Height + 18, Corner + 8, Colour(0x050607));
	Box(X0, Y0, Width, Height, Corner, Light ? Colour(0xD8E0DC) : Colour(0x0D1113));
	Glow(8, 20, 462, Light ? Colour(0xF4FFB8, .95f) : Colour(0x1F6B5C, .55f));
	Glow(8, 380, 462, Light ? Colour(0x9FD8CB, .9f) : Colour(0x6E8A12, .42f));

	// Status bar and front camera.
	const AMRWorldEnvironment* Env = AMRWorldEnvironment::Get(this);
	const int32 Minutes = Env ? int32(Env->GetTimeOfDayHours() * 60) % 1440 : 0;
	const FString Clock = FString::Printf(TEXT("%02d:%02d"), Minutes / 60, Minutes % 60);
	Box(X0 + Width * .5f - 11, Y0 + 14, 22, 22, 11, FLinearColor::Black);
	Box(X0 + Width * .5f - 90, Y0 + Height - 17, 180, 5, 2.5f, Fore);
	if (Closing) return;
	Say(Clock, 34, 26, 18, EWeight::Semibold, Fore);
	Say(TEXT("5G"), Width - 74, 26, 16, EWeight::Semibold, Fore, 1.f);
	Box(X0 + Width - 66, Y0 + 19, 28, 14, 4, Fore, 1.6f);
	Box(X0 + Width - 63, Y0 + 22, 18, 8, 2, Fore);

	const TArray<FMRMenuItem>& Rows = PC->GetMenuItems();
	const int32 Picked = PC->GetMenuSelection();
	const AMRRideVehicle* V = PC->GetVehicle();
	const bool bHome = PC->PhoneHome();
	if (bHome && Rows.Num() == AppCount)
	{
		Say(Clock, Width * .5f, 112, 92, EWeight::Regular, Fore, .5f);
		const FString Sky = Env ? AMRWorldEnvironment::WeatherName(Env->GetWeather()).ToString() : FString();
		Say(TEXT("Manchester   ") + Sky, Width * .5f, 184, 21, EWeight::Semibold, Quiet, .5f, 420);

		// The ride: name, energy left, or how worn it is.
		Box(X0 + Left, Y0 + CardTop, CardW, CardH, 30, Card);
		Glyph(TEXT("bike"), X0 + Left + 20, Y0 + CardTop + 38, 34, Focus, 1.8f);
		FMRVehicleInfo Info;
		if (V && UMRVehicleLibrary::GetVehicleInfo(V->GetVehicleId(), Info))
		{
			Say(TEXT("My ride"), Left + 20, CardTop + 84, 16, EWeight::Semibold, Quiet);
			Say(Info.DisplayName.ToString(), Left + 20, CardTop + 110, 21, EWeight::Bold, Fore, 0, CardW - 40);
			const auto& P = V->GetParams();
			const bool bFuel = Info.bHasFuel, bEnergy = Info.bHasBattery || bFuel;
			const float Fraction = bFuel ? V->GetSimState().FuelLitres / FMath::Max(.1f, P.Powertrain.FuelLitres) : V->GetSimState().BatteryWh / FMath::Max(1.f, P.Powertrain.BatteryWh);
			const float At = CardTop + CardH - 30;
			if (bEnergy)
			{
				Say(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(100 * FMath::Clamp(Fraction, 0.f, 1.f))), Left + 20, At - 26, 25, EWeight::Bold, Fore);
				Box(X0 + Left + 20, Y0 + At, CardW - 40, 7, 3.5f, FLinearColor(Fore.R, Fore.G, Fore.B, .2f));
				Box(X0 + Left + 20, Y0 + At, FMath::Max(7.f, (CardW - 40) * FMath::Clamp(Fraction, 0.f, 1.f)), 7, 3.5f, Fraction < .15f ? Colour(0xFF5A45) : Focus);
			}
			else Say(TEXT("Pedal power"), Left + 20, At - 8, 19, EWeight::Semibold, Quiet);
		}
		// What the radio is doing.
		const float RX = Left + CardStep;
		Box(X0 + RX, Y0 + CardTop, CardW, CardH, 30, Light ? DarkInk : LimeInk);
		const FLinearColor On = Light ? LimeInk : DarkInk;
		Glyph(TEXT("radio"), X0 + RX + 20, Y0 + CardTop + 38, 34, On, 1.8f);
		Say(TEXT("Radio"), RX + 20, CardTop + 84, 16, EWeight::Semibold, On);
		Say(Rows[int32(EApp::Radio)].Value.ToString(), RX + 20, CardTop + 110, 21, EWeight::Bold, On, 0, CardW - 40);
		for (int32 i = 0; i < 14; ++i)
		{
			const bool bPlaying = Rows[int32(EApp::Radio)].Extra.Len() > 0;
			const float Wave = bPlaying ? .5f + .5f * FMath::Sin(FPlatformTime::Seconds() * (3.1 + i % 5) + i * 1.7) : .12f;
			const float H = 6 + 38 * Wave;
			Box(X0 + RX + 20 + i * 12, Y0 + CardTop + CardH - 42 - H * .5f, 6, H, 3, On);
		}

		static const TCHAR* Icons[AppCount] = { TEXT("bike"), TEXT("music"), TEXT("camera"), TEXT("users"), TEXT("map"), TEXT("globe"), TEXT("radio"), TEXT("settings") };
		static const uint32 Tones[AppCount] = { 0xE0FF33, 0xFF5C7A, 0xF4F5F2, 0x8C6BFF, 0x31C48D, 0x3E8BFF, 0xFFA02E, 0x59636B };
		Box(X0 + 16, Y0 + DockTop, Width - 32, DockH, 34, Card);
		for (int32 i = 0; i < AppCount; ++i)
		{
			const bool bDock = i >= Columns;
			const float U = IconX(i % Columns), W = bDock ? DockTop + (DockH - IconSize) * .5f : GridTop;
			if (i == Picked) Box(X0 + U - 6, Y0 + W - 6, IconSize + 12, IconSize + 12, 30, Focus, 3.f);
			Box(X0 + U, Y0 + W, IconSize, IconSize, 25, Colour(Tones[i]));
			const bool bPale = i == int32(EApp::Ride) || i == int32(EApp::Camera);
			Glyph(Icons[i], X0 + U + (IconSize - 42) * .5f, Y0 + W + IconSize * .5f, 42, bPale ? DarkInk : FLinearColor::White, 1.7f);
			if (!bDock) Say(Rows[i].Label.ToString(), U + IconSize * .5f, W + IconSize + 20, 16, EWeight::Semibold, Fore, .5f, StepX - 4);
		}
		if (Picked >= Columns) Say(Rows[Picked].Label.ToString(), Width * .5f, 660, 17, EWeight::Semibold, Quiet, .5f);
	}
	else
	{
		Say(PC->GetMenuTitle().ToString(), Left + 4, 112, 42, EWeight::Bold, Fore, 0, 400);
		for (int32 i = 0; i < Rows.Num(); ++i)
		{
			const bool bPicked = i == Picked && Rows[i].bEnabled;
			const float V0 = ListTop + i * RowH, Mid = V0 + (RowH - 8) * .5f;
			const FLinearColor Fg = bPicked ? (Light ? LimeInk : DarkInk) : Fore;
			Box(X0 + Left, Y0 + V0, Width - 2 * Left, RowH - 8, 20, bPicked ? Focus : Card);
			Say(Rows[i].Label.ToString(), Left + 20, Mid, 20, EWeight::Semibold, Fg, 0, 200);
			Say(Rows[i].Value.ToString(), Width - Left - 20, Mid, 18, EWeight::Regular, bPicked ? Fg : Quiet, 1.f, 180);
		}
	}
	if (PC->NoticeUntil > FPlatformTime::Seconds())
	{
		Box(X0 + 24, Y0 + 640, Width - 48, 46, 23, Focus);
		Say(PC->NoticeText, Width * .5f, 663, 17, EWeight::Semibold, Light ? LimeInk : DarkInk, .5f, Width - 80);
	}
	// Rain on the glass.
	if (Env && Env->RainLevel() > .1f && Profile && Profile->bRainStreaks && !bCovered)
		for (int32 J = 1; J <= 24; ++J)
		{
			const float V0 = FMath::Fmod(J * 151.f + float(FMath::Fmod(FPlatformTime::Seconds(), 80.)) * (10.5f + J % 3 * 10.5f), Height - 90.f) + 40;
			DrawRect(FLinearColor(1, 1, 1, .23f), (X0 + 8 + J * 157 % 460) * M, (Y0 + V0) * M, 2 * M, (5 + J % 7) * M);
		}
}
