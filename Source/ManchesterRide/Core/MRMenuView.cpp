// Draws the menu pages. Measurements come from the approved 1920 x 1080 designs and scale with the screen. See docs/MENUS.md.
#include "Core/MRHUD.h"

#include "Core/MRMenuArt.h"
#include "Core/MRPlayerController.h"
#include "Core/MRSaveGame.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"

using MRMenuArt::EWeight;
using MRMenuArt::Colour;

namespace
{
	constexpr float Margin = 64.f, FooterTop = 104.f;
	const FLinearColor Lime = Colour(0xE0FF33), Ink = Colour(0x0B0C0E), Paper = Colour(0xFAFAFA);
	FLinearColor Shade(float Alpha) { return FLinearColor(1, 1, 1, Alpha); }

	enum class ELayout : uint8 { Home, Big, Column, Split, List, Map };
	struct FLook
	{
		ELayout Layout = ELayout::Column;
		float Width = 722.f, Row = 69.f, Pitch = 74.f, Text = 37.f, Value = 340.f;
		bool bChevrons = false;
	};

	FLook LookOf(EMRMenuScreen S)
	{
		switch (S)
		{
		case EMRMenuScreen::Main: return { ELayout::Home, 610.f, 84.f, 92.f, 45.f, 0.f };
		case EMRMenuScreen::MyGarage: case EMRMenuScreen::Heroes: case EMRMenuScreen::DriveBy: return { ELayout::Column, 760.f, 66.f, 70.f, 35.f, 400.f };
		case EMRMenuScreen::Multiplayer: return { ELayout::Big, 660.f, 84.f, 92.f, 42.f, 0.f };
		case EMRMenuScreen::Garage: return { ELayout::Column, 662.f, 70.f, 75.f, 36.f, 393.f, true };
		case EMRMenuScreen::Customise: case EMRMenuScreen::GunBench: case EMRMenuScreen::Workshop: case EMRMenuScreen::Designs: return { ELayout::Column, 662.f, 70.f, 75.f, 36.f, 330.f, true };
		case EMRMenuScreen::Rider: return { ELayout::Column, 638.f, 65.f, 70.f, 36.f, 296.f };
		case EMRMenuScreen::More: return { ELayout::Column, 722.f, 69.f, 74.f, 37.f, 266.f };
		case EMRMenuScreen::Map: return { ELayout::Map, 613.f, 70.f, 75.f, 36.f, 245.f };
		case EMRMenuScreen::Settings: case EMRMenuScreen::Controls: return { ELayout::Split, 0.f, 85.f, 85.f, 38.f, 340.f };
		case EMRMenuScreen::Trainer: case EMRMenuScreen::Codes: case EMRMenuScreen::Credits: return { ELayout::List, 1400.f, 70.f, 70.f, 33.f, 400.f };
		case EMRMenuScreen::Condition: return { ELayout::Column, 800.f, 62.f, 65.f, 32.f, 330.f, true };
		default: return { ELayout::Column, 790.f, 69.f, 74.f, 35.f, 340.f, true };
		}
	}
}

FString AMRHUD::KeyName(const FKey& K)
{
	if (!K.IsValid()) return FString();
	static const TMap<FKey, FString> Short = {
		{ EKeys::Gamepad_RightTriggerAxis, TEXT("RT") }, { EKeys::Gamepad_LeftTriggerAxis, TEXT("LT") }, { EKeys::Gamepad_RightTrigger, TEXT("RT") }, { EKeys::Gamepad_LeftTrigger, TEXT("LT") },
		{ EKeys::Gamepad_RightShoulder, TEXT("RB") }, { EKeys::Gamepad_LeftShoulder, TEXT("LB") }, { EKeys::Gamepad_LeftThumbstick, TEXT("L3") }, { EKeys::Gamepad_RightThumbstick, TEXT("R3") },
		{ EKeys::Gamepad_FaceButton_Bottom, TEXT("A") }, { EKeys::Gamepad_FaceButton_Right, TEXT("B") }, { EKeys::Gamepad_FaceButton_Left, TEXT("X") }, { EKeys::Gamepad_FaceButton_Top, TEXT("Y") },
		{ EKeys::Gamepad_Special_Right, TEXT("Menu") }, { EKeys::Gamepad_Special_Left, TEXT("View") }, { EKeys::Gamepad_RightX, TEXT("Right stick") }, { EKeys::Gamepad_LeftX, TEXT("Left stick") },
		{ EKeys::Gamepad_DPad_Up, TEXT("D-pad up") }, { EKeys::Gamepad_DPad_Down, TEXT("D-pad down") }, { EKeys::Gamepad_DPad_Left, TEXT("D-pad left") }, { EKeys::Gamepad_DPad_Right, TEXT("D-pad right") },
		{ EKeys::MouseScrollUp, TEXT("Scroll") }, { EKeys::Right, TEXT("\u2190 \u2192") }, { EKeys::LeftMouseButton, TEXT("Left click") }, { EKeys::RightMouseButton, TEXT("Right click") }, { EKeys::MiddleMouseButton, TEXT("Middle click") },
	};
	if (const FString* Known = Short.Find(K)) return *Known;
	return K.GetDisplayName().ToString();
}

const FMRMenuHit* AMRHUD::HitAt(const FVector2D& P) const
{
	for (int32 i = Hits.Num() - 1; i >= 0; --i) if (Hits[i].Area.IsInside(P)) return &Hits[i]; // last drawn is on top
	return nullptr;
}

// ---------------------------------------------------------------------------
// Primitives, in design units (M converts to pixels)
// ---------------------------------------------------------------------------

UTexture2D* AMRHUD::Art(const FString& Key, TFunctionRef<UTexture2D*()> Make)
{
	if (const TObjectPtr<UTexture2D>* Found = MenuArt.Find(Key)) return *Found;
	UTexture2D* Tex = Make();
	MenuArt.Add(Key, Tex);
	return Tex;
}

void AMRHUD::Hit(float X, float Y, float W, float H, EMRMenuPart Part, int32 Index)
{
	Hits.Add({ FBox2D(FVector2D(X, Y) * M, FVector2D(X + W, Y + H) * M), Part, Index });
}

float AMRHUD::Word(const FString& Str, float X, float MidY, float Px, EWeight Weight, FLinearColor C, float Align, float MaxWidth, float Spacing, bool bShadow)
{
	if (Str.IsEmpty()) return 0.f;
	FSlateFontInfo Info = MRMenuArt::Font(Weight, Px * M);
	// The canvas has its own letter spacing setting and ignores the one in the font.
	auto Extent = [&](const FString& Text) { FVector2D Out = MRMenuArt::Measure(Text, Info); Out.X += Spacing * M * Text.Len(); return Out; };
	FVector2D Size = Extent(Str);
	FString Shown = Str;
	if (MaxWidth > 0 && Size.X > MaxWidth * M)
	{
		// Shrink a little first, then shorten.
		const float Fit = FMath::Max(.72f, float(MaxWidth * M / Size.X));
		Info = MRMenuArt::Font(Weight, Px * M * Fit);
		Size = Extent(Shown);
		while (Size.X > MaxWidth * M && Shown.Len() > 4)
		{
			Shown = Shown.LeftChop(Shown.EndsWith(TEXT("\u2026")) ? 2 : 1).TrimEnd() + TEXT("\u2026");
			Size = Extent(Shown);
		}
	}
	C.A *= PageAlpha;
	const FVector2D At(FMath::RoundToFloat(X * M - Size.X * Align), FMath::RoundToFloat(MidY * M - Size.Y * .5f));
	FCanvasTextItem Item(At, FText::FromString(Shown), Info, C);
	Item.HorizSpacingAdjust = Spacing * M;
	if (bShadow) Item.EnableShadow(FLinearColor(0, 0, 0, .45f * C.A), FVector2D(0, FMath::Max(1.f, 2.f * M)));
	Canvas->DrawItem(Item);
	return Size.X / M;
}

float AMRHUD::Paragraph(const FString& Str, float X, float Y, float Width, float Px, FLinearColor C, bool bDraw)
{
	const FSlateFontInfo Info = MRMenuArt::Font(EWeight::Regular, Px * M);
	TArray<FString> Words, Lines;
	Str.ParseIntoArray(Words, TEXT(" "));
	FString Line;
	for (const FString& W : Words)
	{
		const FString Next = Line.IsEmpty() ? W : Line + TEXT(" ") + W;
		if (!Line.IsEmpty() && MRMenuArt::Measure(Next, Info).X > Width * M) { Lines.Add(Line); Line = W; }
		else Line = Next;
	}
	if (!Line.IsEmpty()) Lines.Add(Line);
	const float Step = Px * 1.42f;
	if (bDraw) for (int32 i = 0; i < Lines.Num(); ++i) Word(Lines[i], X, Y + Step * (i + .5f), Px, EWeight::Regular, C, 0.f, Width, 0.f, true);
	return Step * Lines.Num();
}

void AMRHUD::Box(float X, float Y, float W, float H, float Radius, FLinearColor C, float Outline)
{
	C.A *= PageAlpha;
	const FVector2D A(FMath::RoundToFloat(X * M), FMath::RoundToFloat(Y * M)), B(FMath::RoundToFloat((X + W) * M), FMath::RoundToFloat((Y + H) * M));
	const int32 R = FMath::Max(1, FMath::RoundToInt(FMath::Min(Radius * M, float(FMath::Min(B.X - A.X, B.Y - A.Y)) * .5f)));
	const float Line = Outline > 0 ? FMath::Max(1.f, FMath::RoundToFloat(Outline * M)) : 0.f;
	auto Fill = [&](FVector2D P, FVector2D Size) { if (Size.X > 0 && Size.Y > 0) { FCanvasTileItem T(P, GWhiteTexture, Size, C); T.BlendMode = SE_BLEND_Translucent; Canvas->DrawItem(T); } };
	if (Line > 0)
	{
		Fill(FVector2D(A.X + R, A.Y), FVector2D(B.X - A.X - 2 * R, Line)); Fill(FVector2D(A.X + R, B.Y - Line), FVector2D(B.X - A.X - 2 * R, Line));
		Fill(FVector2D(A.X, A.Y + R), FVector2D(Line, B.Y - A.Y - 2 * R)); Fill(FVector2D(B.X - Line, A.Y + R), FVector2D(Line, B.Y - A.Y - 2 * R));
	}
	else
	{
		Fill(FVector2D(A.X + R, A.Y), FVector2D(B.X - A.X - 2 * R, R)); Fill(FVector2D(A.X + R, B.Y - R), FVector2D(B.X - A.X - 2 * R, R));
		Fill(FVector2D(A.X, A.Y + R), FVector2D(B.X - A.X, B.Y - A.Y - 2 * R));
	}
	UTexture2D* Disc = Art(FString::Printf(TEXT("disc%d-%.0f"), R, Line), [&]() { return MRMenuArt::MakeDisc(R, Line); });
	if (!Disc || !Disc->GetResource()) return;
	for (int32 i = 0; i < 4; ++i)
	{
		const FVector2D Side(i & 1, i >> 1);
		FCanvasTileItem T(FVector2D(Side.X ? B.X - R : A.X, Side.Y ? B.Y - R : A.Y), Disc->GetResource(), FVector2D(R, R), Side * .5, Side * .5 + FVector2D(.5, .5), C);
		T.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(T);
	}
}

void AMRHUD::Glyph(const FString& Name, float X, float MidY, float Size, FLinearColor C, float Stroke)
{
	const int32 Px = FMath::RoundToInt(Size * M);
	if (Name.IsEmpty() || Px < 4) return;
	UTexture2D* Tex = Art(FString::Printf(TEXT("%s%d-%.2f"), *Name, Px, Stroke), [&]() { return MRMenuArt::MakeIcon(Name, Px, Stroke); });
	if (!Tex || !Tex->GetResource()) return;
	C.A *= PageAlpha;
	FCanvasTileItem T(FVector2D(FMath::RoundToFloat(X * M), FMath::RoundToFloat(MidY * M - Px * .5f)), Tex->GetResource(), FVector2D(Px, Px), C);
	T.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(T);
}

void AMRHUD::Fade(float X0, float Y0, float X1, float Y1, FLinearColor A, FLinearColor B, bool bDown)
{
	const FVector2D P[4] = { FVector2D(X0, Y0) * M, FVector2D(X1, Y0) * M, FVector2D(X1, Y1) * M, FVector2D(X0, Y1) * M };
	const FLinearColor C[4] = { A, bDown ? A : B, B, bDown ? B : A };
	TArray<FCanvasUVTri> Tris;
	for (const auto& T : { FIntVector(0, 1, 2), FIntVector(0, 2, 3) })
	{
		FCanvasUVTri& Tri = Tris.AddDefaulted_GetRef();
		Tri.V0_Pos = P[T.X]; Tri.V1_Pos = P[T.Y]; Tri.V2_Pos = P[T.Z];
		Tri.V0_Color = C[T.X]; Tri.V1_Color = C[T.Y]; Tri.V2_Color = C[T.Z];
	}
	FCanvasTriangleItem Item(Tris, GWhiteTexture);
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

float AMRHUD::KeyCap(const FString& Label, float X, float MidY, float Px, float Height, FLinearColor C, float MaxWidth)
{
	const float Text = FMath::Min(MaxWidth > 0 ? MaxWidth - 26.f : 1e9f, float(MRMenuArt::Measure(Label, MRMenuArt::Font(EWeight::Semibold, Px * M)).X) / M);
	const float W = FMath::Max(Height * 1.2f, Text + (Height > 44.f ? 34.f : 28.f));
	Box(X, MidY - Height * .5f, W, Height, 9.f, C, 2.f);
	Word(Label, X + W * .5f, MidY - 1.f, Px, EWeight::Semibold, C, .5f, W - 20.f);
	return W;
}

// ---------------------------------------------------------------------------
// The page
// ---------------------------------------------------------------------------

void AMRHUD::DrawMenu(AMRPlayerController* PC)
{
	Hits.Reset();
	MapArea = FBox2D(ForceInit);
	if (PC->GetMenuScreen() == EMRMenuScreen::Phone) { DrawPhone(PC, PC->PhoneSlide()); return; }

	const UMRSaveGame* Profile = PC->GetProfile();
	const bool bMotion = !Profile || Profile->bMenuMotion;
	const float TextSize = Profile ? FMath::Clamp(Profile->MenuTextSize, 80, 140) / 100.f : 1.f;
	M = FMath::Min(Canvas->ClipX / 1920.f, Canvas->ClipY / 1080.f) * TextSize;
	const float VW = Canvas->ClipX / M, VH = Canvas->ClipY / M;
	const EMRMenuScreen Screen = PC->GetMenuScreen();
	const FLook Look = LookOf(Screen);
	const TArray<FMRMenuItem>& Items = PC->GetMenuItems();
	const int32 Selected = PC->GetMenuSelection();
	const double Now = FPlatformTime::Seconds();
	const float Dt = FMath::Clamp(float(Now - MenuDrawn), 0.f, .1f);
	const bool bNewPage = Screen != ShownScreen || PC->GetMenuTab() != ShownTab || GFrameCounter > MenuFrame + 2; // frames, not time: a slow frame is not a new page
	if (bNewPage) { ShownScreen = Screen; ShownTab = PC->GetMenuTab(); PageOpened = Now; MenuScroll = -1.f; SelectionY = -1.f; PC->NoteScroll = 0.f; }
	MenuDrawn = Now;
	MenuFrame = GFrameCounter;
	const float In = bMotion ? FMath::Clamp(float(Now - PageOpened) / .16f, 0.f, 1.f) : 1.f;
	const float Eased = 1.f - FMath::Square(1.f - In);

	// ---- Backdrop: the live game, shaded so the text always reads ----
	PageAlpha = 1.f;
	if (Look.Layout == ELayout::Map)
	{
		// The map itself, then the page around it.
		const float X0 = Margin + Look.Width + 28.f, Y0 = 225.f, X1 = VW - Margin, Y1 = VH - 198.f;
		MapArea = FBox2D(FVector2D(X0, Y0) * M, FVector2D(X1, Y1) * M);
		if (PC->HubCmPerPixel <= 0.f) { PC->HubCmPerPixel = FMath::Max(6388000.f / float(MapArea.GetSize().X), 3646000.f / float(MapArea.GetSize().Y)); PC->HubCentre = FVector2D(-477000, -130000); }
		S = M;
		DrawMapArea(PC, MapArea, PC->HubCentre, PC->HubCmPerPixel);
		const FLinearColor Dark = Colour(0x090A0C);
		auto Cover = [&](float L, float T, float R, float B) { DrawRect(Dark, L * M, T * M, (R - L) * M, (B - T) * M); };
		Cover(0, 0, VW, Y0); Cover(0, Y1, VW, VH); Cover(0, Y0, X0, Y1); Cover(X1, Y0, VW, Y1);
		const int32 R = FMath::RoundToInt(17.f * M);
		if (UTexture2D* Corner = Art(FString::Printf(TEXT("corner%d"), R), [&]() { return MRMenuArt::MakeCorner(R); }); Corner && Corner->GetResource())
			for (int32 i = 0; i < 4; ++i)
			{
				const FVector2D Side(i & 1, i >> 1);
				FCanvasTileItem T(FVector2D(Side.X ? MapArea.Max.X - R : MapArea.Min.X, Side.Y ? MapArea.Max.Y - R : MapArea.Min.Y), Corner->GetResource(), FVector2D(R, R), Side, FVector2D(1, 1) - Side, Dark);
				T.BlendMode = SE_BLEND_Translucent;
				Canvas->DrawItem(T);
			}
	}
	else if (Look.Layout == ELayout::Split || Look.Layout == ELayout::List)
	{
		const FLinearColor D = Colour(0x08090A);
		auto A = [&](float Alpha) { return FLinearColor(D.R, D.G, D.B, Alpha); };
		Fade(0, 0, VW * .4f, VH, A(.98f), A(.88f), false);
		Fade(VW * .4f, 0, VW, VH, A(.88f), A(.62f), false);
		Fade(0, VH * .6f, VW, VH, A(0.f), A(.9f), true);
		Fade(0, 0, VW, VH * .4f, A(.35f), A(0.f), true);
	}
	else
	{
		const FLinearColor D = Ink;
		auto A = [&](float Alpha) { return FLinearColor(D.R, D.G, D.B, Alpha); };
		// The shade follows the menu column, so an ultrawide picture stays clear on the right.
		const float W = FMath::Max(1920.f * FMath::Min(1.f, VW / 1920.f), (Margin + Look.Width) / .45f);
		const float Stops[][2] = { {0.f, .99f}, {.22f, .96f}, {.31f, .90f}, {.40f, .60f}, {.57f, .09f}, {.66f, 0.f} };
		for (int32 i = 0; i + 1 < UE_ARRAY_COUNT(Stops); ++i) Fade(W * Stops[i][0], 0, W * Stops[i + 1][0], VH, A(Stops[i][1]), A(Stops[i + 1][1]), false);
		Fade(0, VH * .79f, VW, VH, A(0.f), A(.87f), true);
		Fade(0, 0, VW, VH * .19f, A(.57f), A(0.f), true);
	}

	// ---- Header ----
	{
		const int32 LogoW = FMath::RoundToInt(134.f * M), LogoH = FMath::RoundToInt(52.f * M);
		for (int32 i = 0; i < 2; ++i)
			if (UTexture2D* Logo = Art(FString::Printf(TEXT("logo%d-%d"), i, LogoW), [&]() { return MRMenuArt::MakeLogo(LogoW, LogoH, i == 1); }); Logo && Logo->GetResource())
			{
				FCanvasTileItem T(FVector2D(FMath::RoundToFloat(Margin * M), FMath::RoundToFloat(35.f * M)), Logo->GetResource(), FVector2D(LogoW, LogoH), i ? Lime : FLinearColor::White);
				T.BlendMode = SE_BLEND_Translucent;
				Canvas->DrawItem(T);
			}
		DrawRect(Shade(.7f), 240.f * M, 42.f * M, FMath::Max(1.f, 2.f * M), 39.f * M);
		Word(TEXT("MANCHESTER RIDE SIMULATOR"), 272.f, 62.f, 23.f, EWeight::Semibold, Paper, 0.f, 0.f, 3.6f);
		const float W = Word(PC->GetMenuStatus(), VW - Margin, 62.f, 27.f, EWeight::Semibold, Paper, 1.f, VW * .4f, 0.f, true);
		Glyph(PC->GetMenuStatusIcon(), VW - Margin - W - 22.f - 36.f, 61.f, 36.f, Paper);
	}

	// ---- Footer ----
	{
		const float Mid = VH - 58.f;
		DrawRect(Shade(.61f), Margin * M, (VH - FooterTop) * M, (VW - 2 * Margin) * M, FMath::Max(1.f, 1.5f * M));
		const bool bPad = PC->IsMenuPad();
		float X = Margin;
		auto Left = [&](const FString& Key, const FString& Label, EMRMenuPart Part)
		{
			const float From = X;
			X += KeyCap(Key, X, Mid, 23.f, 41.f, Paper) + 17.f;
			X += Word(Label, X, Mid, 26.f, EWeight::Semibold, Paper);
			Hit(From, Mid - 30.f, X - From, 60.f, Part, 0);
			X += 48.f;
		};
		Left(bPad ? TEXT("A") : TEXT("Enter"), PC->GetConfirmHint(), EMRMenuPart::Confirm);
		Left(bPad ? TEXT("B") : TEXT("Esc"), PC->GetBackHint(), EMRMenuPart::Back);
		float R = VW - Margin;
		const TArray<FMRMenuHint>& Hints = PC->GetMenuHints();
		for (int32 i = Hints.Num() - 1; i >= 0; --i)
		{
			const FMRMenuHint& H = Hints[i];
			const FString Key = bPad ? KeyName(H.Pad) : H.Icon.IsEmpty() ? KeyName(H.Key) : FString();
			const float To = R;
			R -= Word(H.Label, R, Mid, 26.f, EWeight::Semibold, Paper, 1.f) + 17.f;
			if (!Key.IsEmpty())
			{
				const float W = FMath::Max(49.f, float(MRMenuArt::Measure(Key, MRMenuArt::Font(EWeight::Semibold, 23.f * M)).X) / M + 28.f);
				R -= W;
				KeyCap(Key, R, Mid, 23.f, 41.f, Paper);
			}
			else if (!bPad && !H.Icon.IsEmpty()) { R -= 36.f; Glyph(H.Icon, R, Mid, 36.f, Paper); }
			if (H.Run) Hit(R, Mid - 30.f, To - R, 60.f, EMRMenuPart::Hint, i);
			R -= 48.f;
			if (R < X) break; // never over the left side
		}
	}

	// ---- Title, tabs and sections ----
	PageAlpha = Eased;
	const float Slide = (1.f - Eased) * -18.f;
	const float AX = Margin + Slide;
	const TArray<FString>& Tabs = PC->GetMenuTabs();
	const int32 Tab = PC->GetMenuTab();
	float Top = 249.f, X = AX, W = Look.Width;
	const float Bottom = VH - FooterTop - 22.f;
	if (Look.Layout == ELayout::Home) Top = 188.f;
	else
	{
		const bool bWide = Look.Layout == ELayout::Split || Look.Layout == ELayout::List;
		const float Px = bWide ? 84.f : Look.Layout == ELayout::Map ? 67.f : 76.f;
		float TX = AX;
		if (Screen == EMRMenuScreen::Rider) { Glyph(TEXT("helmet"), AX, 173.f, 69.f, Paper); TX += 95.f; }
		Word(PC->GetMenuTitle().ToString(), TX, bWide ? 182.f : 174.f, Px, EWeight::Bold, Paper, 0.f, bWide ? VW - 2 * Margin : FMath::Max(Look.Width, 640.f), -Px * .033f);
		if (bWide) Top = 288.f;
		if (Look.Layout == ELayout::Map) Top = 241.f;
	}
	if (Look.Layout == ELayout::Split)
	{
		const float Step = FMath::Min(77.f, (Bottom - Top) / FMath::Max(1, Tabs.Num()));
		for (int32 i = 0; i < Tabs.Num(); ++i)
		{
			const float Mid = Top + 34.f + i * Step;
			if (i == Tab) DrawRect(FLinearColor(Lime.R, Lime.G, Lime.B, PageAlpha), AX * M, (Mid - 26.f) * M, 9.f * M, 52.f * M);
			Word(Tabs[i], AX + 38.f, Mid, 34.f, i == Tab ? EWeight::Bold : EWeight::Semibold, i == Tab ? Paper : Colour(0xE6E6E6), 0.f, 285.f, 0.f, true);
			Hit(AX, Mid - Step * .5f, 330.f, Step, EMRMenuPart::Tab, i);
		}
		DrawRect(Shade(.35f * PageAlpha), (AX + 331.f) * M, Top * M, FMath::Max(1.f, 2.f * M), (Bottom - Top) * M);
		X = AX + 375.f;
		W = VW - Margin - 12.f - Margin - 375.f;
	}
	else if (Tabs.Num())
	{
		float TX = AX + 18.f;
		for (int32 i = 0; i < Tabs.Num(); ++i)
		{
			const float Wide = Word(Tabs[i], TX, 267.f, 32.f, i == Tab ? EWeight::Bold : EWeight::Regular, Paper, 0.f, 0.f, 0.f, true);
			if (i == Tab) DrawRect(Shade(PageAlpha), TX * M, 298.f * M, Wide * M, 5.f * M);
			Hit(TX - 20.f, 240.f, Wide + 40.f, 66.f, EMRMenuPart::Tab, i);
			TX += Wide + 62.f;
		}
		Top = 328.f;
	}
	if (Look.Layout == ELayout::List) W = FMath::Min(Look.Width, VW - 2 * Margin - 30.f);
	if (const FString Intro = PC->GetMenuFooter().ToString(); !Intro.IsEmpty()) Top += Paragraph(Intro, X + 10.f, Top - 12.f, W, 26.f, Colour(0xD8D8D8)) + 8.f;

	// Column headings for the control table
	if (Items.ContainsByPredicate([](const FMRMenuItem& I) { return I.bKeys && I.OnConfirm; }))
	{
		const float Mid = Top + 30.f;
		Word(TEXT("Action"), X + 26.f, Mid, 37.f, EWeight::Bold, Paper);
		Word(TEXT("Keyboard"), X + 26.f + (W - 52.f) * .43f, Mid, 37.f, EWeight::Bold, Paper);
		Word(TEXT("Controller"), X + 26.f + (W - 52.f) * .73f, Mid, 37.f, EWeight::Bold, Paper);
		DrawRect(Colour(0xAAAAAA, PageAlpha), X * M, (Top + 67.f) * M, W * M, FMath::Max(1.f, 2.f * M));
		Top += 69.f;
	}

	// ---- Rows ----
	const bool bTable = Look.Layout == ELayout::Split || Look.Layout == ELayout::List;
	const bool bHelp = Look.Layout != ELayout::Home && Items.ContainsByPredicate([](const FMRMenuItem& I) { return !I.Help.IsEmpty(); });
	const bool bLongHelp = Items.ContainsByPredicate([](const FMRMenuItem& I) { return I.Help.Len() > 70; }); // two lines
	const float HelpRoom = Look.Layout == ELayout::Big ? 118.f : bLongHelp ? 96.f : bHelp ? 62.f : 0.f;
	struct FPlace { float Y, H; };
	TArray<FPlace> Places;
	float Total = 0.f;
	auto IsHero = [&](const FMRMenuItem& I) { return Screen == EMRMenuScreen::Garage && I.Icon == TEXT("play"); };
	for (const FMRMenuItem& I : Items)
	{
		if (I.bRule) Total += Look.Layout == ELayout::Map ? 20.f : 34.f;
		if (IsHero(I)) Total += 12.f;
		float H = IsHero(I) ? 81.f : Look.Row;
		if (!I.bEnabled && !I.bKeys) H = !I.Value.IsEmpty() ? (bTable ? 62.f : 50.f) : Paragraph(I.Label.ToString(), 0, 0, W - 20.f, bTable ? 28.f : 26.f, Paper, false) + 14.f;
		if (I.EditText && I.Icon == TEXT("search")) H = 67.f;
		Places.Add({ Total, H });
		Total += H + (Look.Pitch - Look.Row);
	}
	const float Room = FMath::Max(60.f, Bottom - Top - HelpRoom);
	const float Squeeze = Look.Layout == ELayout::Home || Look.Layout == ELayout::Big ? FMath::Clamp(Room / FMath::Max(1.f, Total), .62f, 1.f) : 1.f; // keep the short pages whole
	if (Squeeze < 1.f) { for (FPlace& P : Places) { P.Y *= Squeeze; P.H *= Squeeze; } Total *= Squeeze; }
	const float MaxScroll = FMath::Max(0.f, Total - Room);
	if (Places.IsValidIndex(Selected))
	{
		// Keep the selected row in view with its neighbours, and show the very top and bottom at the ends.
		float Want = FMath::Max(0.f, MenuScroll);
		const FPlace& P = Places[Selected];
		Want = FMath::Clamp(Want, P.Y + P.H + Look.Pitch * .9f - Room, FMath::Max(P.Y - Look.Pitch * .9f, 0.f));
		const bool bLast = !Items.ContainsByPredicate([&](const FMRMenuItem& I) { return I.bEnabled && &I > &Items[Selected]; });
		const bool bFirst = !Items.ContainsByPredicate([&](const FMRMenuItem& I) { return I.bEnabled && &I < &Items[Selected]; });
		if (bLast && !bFirst) Want = FMath::Min(MaxScroll, P.Y);
		if (bFirst && !bLast) Want = FMath::Max(0.f, P.Y + P.H - Room);
		Want = FMath::Clamp(Want, 0.f, MaxScroll);
		MenuScroll = MenuScroll < 0.f || !bMotion ? Want : FMath::FInterpTo(MenuScroll, Want, Dt, 16.f);
		const float SelY = P.Y;
		SelectionY = SelectionY < 0.f || !bMotion ? SelY : FMath::FInterpTo(SelectionY, SelY, Dt, 24.f);
	}
	if (!Items.ContainsByPredicate([](const FMRMenuItem& I) { return I.bEnabled; })) MenuScroll = PC->NoteScroll = FMath::Min(PC->NoteScroll, MaxScroll);
	const float Scroll = FMath::Clamp(MenuScroll, 0.f, MaxScroll);
	auto RowY = [&](int32 i) { return Top + Places[i].Y - Scroll; };
	auto Visible = [&](int32 i) { return RowY(i) >= Top - 2.f && RowY(i) + Places[i].H <= Top + Room + 2.f; };

	// The bright bar behind the selected row
	const bool bBar = Items.IsValidIndex(Selected) && Items[Selected].bEnabled && !Items[Selected].EditText;
	if (bBar)
	{
		const float Y = Top + SelectionY - Scroll;
		if (Y >= Top - 6.f && Y + Places[Selected].H <= Top + Room + 6.f) Box(X, Y, W, Places[Selected].H, 13.f, Lime);
	}

	for (int32 i = 0; i < Items.Num(); ++i)
	{
		const FMRMenuItem& I = Items[i];
		const float Y = RowY(i), H = Places[i].H, Mid = Y + H * .5f - 1.f;
		if (I.bRule && Y - 20.f > Top && Y <= Top + Room) DrawRect(Shade(.35f * PageAlpha), (X + 9.f) * M, (Y - (Look.Layout == ELayout::Map ? 14.f : 20.f)) * M, (W - 18.f) * M, FMath::Max(1.f, 2.f * M));
		if (!Visible(i)) continue;
		const bool bSel = i == Selected && bBar;
		const FLinearColor C = bSel ? Ink : Paper;
		const float Px = (IsHero(I) ? 41.f : Look.Text) * FMath::Lerp(1.f, Squeeze, .6f);
		if (bTable && !bSel) DrawRect(Shade(.35f * PageAlpha), X * M, (Y + H - 1.f) * M, W * M, 1.f);

		// Notes
		if (!I.bEnabled && !I.bKeys)
		{
			const FLinearColor Note = I.Extra == TEXT("!") ? Colour(0xFF9A8A) : Colour(0xE2E2E2);
			if (I.Value.IsEmpty()) Paragraph(I.Label.ToString(), X + (bTable ? 26.f : 10.f), Y + 4.f, W - 20.f, bTable ? 28.f : 26.f, Note);
			else
			{
				const float VX = X + W - (bTable ? 26.f : 22.f);
				Word(I.Label.ToString(), X + (bTable ? 26.f : 22.f), Mid, bTable ? 32.f : 28.f, EWeight::Regular, Colour(0xC9C9C9), 0.f, W * .55f, 0.f, true);
				Word(I.Value.ToString(), VX, Mid, bTable ? 32.f : 28.f, EWeight::Semibold, Paper, 1.f, W * .42f, 0.f, true);
			}
			continue;
		}

		Hit(X, Y, W, H, EMRMenuPart::Row, i);
		float LX = X + (bTable ? 26.f : 22.f);

		// Text boxes
		if (I.EditText)
		{
			const bool bFocus = i == Selected;
			const bool bSearch = I.Icon == TEXT("search");
			const float BX = bSearch ? X : X + W * .42f, BW = X + W - BX;
			if (!bSearch) Word(I.Label.ToString(), LX, Mid, Px, EWeight::Semibold, Paper, 0.f, W * .42f - 40.f, -Px * .018f, true);
			const float BY = Y + (bSearch ? 0.f : 4.f), BH = H - (bSearch ? 0.f : 8.f);
			Box(BX, BY, BW, BH, 13.f, FLinearColor(.003f, .003f, .003f, .55f));
			Box(BX, BY, BW, BH, 13.f, bFocus ? Lime : Shade(.82f), bFocus ? 3.f : 2.f);
			float TX = BX + 22.f;
			if (bSearch) { Glyph(TEXT("search"), TX, Mid, 36.f, Paper); TX += 59.f; }
			const FString Shown = I.bPassword ? FString::ChrN(I.EditText->Len(), TEXT('\u2022')) : *I.EditText;
			const float Max = BX + BW - 26.f - TX;
			float Used = 0.f;
			if (Shown.IsEmpty()) Word(I.Value.ToString(), TX + (bFocus ? 6.f : 0.f), Mid, 31.f, EWeight::Regular, Colour(bFocus ? 0xB4B4B4 : 0xEDEDED), 0.f, Max);
			else
			{
				// A long entry shows its end, where the typing happens.
				FString Part = Shown;
				const FSlateFontInfo Info = MRMenuArt::Font(EWeight::Regular, 31.f * M);
				while (Part.Len() > 1 && MRMenuArt::Measure(Part, Info).X > Max * M) Part.RightChopInline(1);
				Used = Word(Part, TX, Mid, 31.f, EWeight::Regular, Paper);
			}
			if (bFocus && FMath::Fmod(Now, 1.) < .55) DrawRect(Lime, (TX + Used + 2.f) * M, (Mid - 17.f) * M, FMath::Max(2.f, 3.f * M), 36.f * M);
			continue;
		}

		if (!I.Icon.IsEmpty())
		{
			const float Size = (Look.Layout == ELayout::Home || Look.Layout == ELayout::Big ? 51.f : 46.f) * Squeeze;
			Glyph(I.Icon, LX, Mid + 1.f, Size, C, bSel ? 1.95f : 1.55f);
			LX += Size + (Look.Layout == ELayout::Home || Look.Layout == ELayout::Big ? 38.f : 33.f);
		}

		// Control rows: two key caps
		if (I.bKeys)
		{
			const float K1 = X + 26.f + (W - 52.f) * .43f, K2 = X + 26.f + (W - 52.f) * .73f, End = X + W - 20.f;
			Word(I.Label.ToString(), LX, Mid, Px, bSel ? EWeight::Bold : EWeight::Semibold, C, 0.f, K1 - LX - 20.f, -.6f, !bSel);
			const bool bWaiting = PC->IsAwaitingKey() && bSel;
			if (bWaiting) Word(I.Value.ToString(), K1, Mid, 33.f, EWeight::Bold, C, 0.f, End - K1);
			else
			{
				if (!I.Value.IsEmpty()) KeyCap(I.Value.ToString(), K1, Mid, 27.f, 49.f, C, K2 - K1 - 16.f);
				if (!I.Extra.IsEmpty())
				{
					if (I.bEnabled || I.Extra.Len() < 12) KeyCap(I.Extra, K2, Mid, 27.f, 49.f, C, End - K2);
					else Word(I.Extra, K2, Mid, 27.f, EWeight::Regular, C, 0.f, End - K2);
				}
				else if (I.bEnabled) Word(TEXT("Not set"), K2, Mid, 27.f, EWeight::Regular, bSel ? Ink : Colour(0xBDBDBD));
			}
			continue;
		}

		// The value and its arrows
		const FString Value = I.Value.ToString();
		float RightEdge = X + W - (bTable ? 26.f : 22.f);
		if (I.OnAdjust)
		{
			const float VW2 = Look.Layout == ELayout::Split ? 420.f : Look.Value;
			const float Centre = Look.Layout == ELayout::Split ? X + W * .818f : RightEdge - VW2 * .5f;
			const float TextW = FMath::Min(VW2 - 76.f, float(MRMenuArt::Measure(Value, MRMenuArt::Font(EWeight::Semibold, 32.f * M)).X) / M);
			// Table arrows hug the value; column arrows line up down the page.
			const float Half = bTable ? TextW * .5f + 46.f : VW2 * .5f;
			Glyph(TEXT("prev"), Centre - Half, Mid + 1.f, 28.f, C, 2.1f);
			Glyph(TEXT("next"), Centre + Half - 28.f, Mid + 1.f, 28.f, C, 2.1f);
			Word(Value, Centre, Mid, bTable ? 35.f : 32.f, EWeight::Semibold, C, .5f, VW2 - 76.f, -.5f, !bSel);
			Hit(Centre - Half - 24.f, Y, 72.f, H, EMRMenuPart::Less, i);
			Hit(Centre + Half - 52.f, Y, 76.f, H, EMRMenuPart::More, i);
			RightEdge = Centre - Half - 16.f;
		}
		else
		{
			const bool bAlways = (Look.Layout == ELayout::Map && !I.Point.IsSet() && !I.bOpens) || (Screen == EMRMenuScreen::Rider && I.OnConfirm);
			if (bSel || bAlways) { Glyph(TEXT("arrow"), RightEdge - 43.f, Mid + 1.f, 43.f, C, 2.1f); RightEdge -= 62.f; }
			else if (I.bOpens && Look.bChevrons) { Glyph(TEXT("next"), RightEdge - 28.f, Mid + 1.f, 28.f, C, 2.1f); RightEdge -= 46.f; }
			if (!Value.IsEmpty()) RightEdge -= Word(Value, RightEdge, Mid, 28.f, EWeight::Regular, C, 1.f, W * .42f, 0.f, !bSel) + 18.f;
		}
		const float LabelW = Word(I.Label.ToString(), LX, Mid, Px, bSel ? EWeight::Bold : EWeight::Semibold, C, 0.f, RightEdge - LX, -Px * .02f, !bSel);
		if (!I.Extra.IsEmpty() && RightEdge - LX - LabelW > 90.f) Word(I.Extra, LX + LabelW + 32.f, Mid + 1.f, 26.f, EWeight::Regular, C, 0.f, RightEdge - LX - LabelW - 40.f, 0.f, !bSel);
	}

	if (MaxScroll > 1.f)
	{
		const float TX = X + W + 16.f, TH = Room, BarH = FMath::Max(40.f, TH * Room / Total);
		Box(TX, Top, 9.f, TH, 5.f, Shade(.25f));
		Box(TX, Top + (TH - BarH) * Scroll / MaxScroll, 9.f, BarH, 5.f, FLinearColor::White);
	}

	// ---- One sentence about the selected row ----
	if (Items.IsValidIndex(Selected) && HelpRoom > 0.f)
	{
		const FMRMenuItem& I = Items[Selected];
		const float Y = Top + FMath::Min(Total, Room);
		if (Look.Layout == ELayout::Big)
		{
			DrawRect(Shade(.35f * PageAlpha), (X + 9.f) * M, (Y + 12.f) * M, (W - 18.f) * M, FMath::Max(1.f, 2.f * M));
			Word(I.Label.ToString().ToUpper(), X + 10.f, Y + 50.f, 23.f, EWeight::Bold, Paper, 0.f, W, 3.f, true);
			Paragraph(I.Help, X + 10.f, Y + 70.f, W + 60.f, 28.f, Paper);
		}
		else if (!I.Help.IsEmpty()) Paragraph(I.Help, X + (bTable ? 26.f : 10.f), Y + 12.f, W - 20.f, 26.f, Paper);
	}

	// ---- Colour swatches beside the preview ----
	const int32 Sw = PC->SwatchRow();
	if (Items.IsValidIndex(Sw))
	{
		const FMRMenuItem& I = Items[Sw];
		const float Step = 59.f, Right = VW - 75.f, Space = Right - (X + W) - 190.f;
		const int32 PerRow = FMath::Clamp(FMath::FloorToInt(Space / Step), 4, 16), Rows = FMath::DivideAndRoundUp(I.Swatches.Num(), PerRow);
		float LeftEdge = Right;
		for (int32 n = 0; n < I.Swatches.Num(); ++n)
		{
			const int32 Row = n / PerRow, InRow = FMath::Min(PerRow, I.Swatches.Num() - Row * PerRow);
			const float SX = Right - (InRow - n % PerRow) * Step + 18.f, SY = VH - 185.f - (Rows - 1 - Row) * 62.f;
			LeftEdge = FMath::Min(LeftEdge, SX);
			if (n == I.Swatch) Box(SX - 8.f, SY - 8.f, 57.f, 57.f, 28.5f, Lime, 3.f);
			Box(SX, SY, 41.f, 41.f, 20.5f, FLinearColor::White);
			FLinearColor Fill = I.Swatches[n]; Fill.A = 1.f;
			Box(SX + 3.f, SY + 3.f, 35.f, 35.f, 17.5f, Fill);
			Hit(SX - 9.f, SY - 9.f, Step, 59.f, EMRMenuPart::Swatch, n);
		}
		Word(I.PointName.IsEmpty() ? I.Label.ToString() : I.PointName, LeftEdge - 26.f, VH - 165.f - (Rows - 1) * 31.f, 27.f, EWeight::Semibold, Paper, 1.f, 0.f, 0.f, true);
	}

	// ---- Over the map ----
	if (Look.Layout == ELayout::Map)
	{
		const float X0 = float(MapArea.Min.X) / M, Y0 = float(MapArea.Min.Y) / M, X1 = float(MapArea.Max.X) / M, Y1 = float(MapArea.Max.Y) / M;
		for (int32 Pass = 0; Pass < 2; ++Pass)
			for (int32 i = 0; i < Items.Num(); ++i)
			{
				const FMRMenuItem& I = Items[i];
				if (!I.Point.IsSet() || (i == Selected) != (Pass == 1) || (Pass == 0 && !I.bPinned)) continue;
				const FVector2D P = (MapArea.GetCenter() + (*I.Point - PC->HubCentre) / PC->HubCmPerPixel) / M;
				const float TagW = 80.f + float(MRMenuArt::Measure(I.PointName, MRMenuArt::Font(EWeight::Bold, 26.f * M)).X) / M;
				if (P.X < X0 || P.X > X1 || P.Y < Y0 || P.Y > Y1) continue;
				const float TX = FMath::Clamp(float(P.X) - TagW * .5f, X0 + 14.f, X1 - TagW - 14.f), TY = FMath::Clamp(float(P.Y) - (I.bAbove ? 92.f : 28.f), Y0 + 14.f, Y1 - 71.f);
				if (I.bAbove && P.Y > TY + 57.f) Box(float(P.X) - 2.5f, TY + 50.f, 5.f, float(P.Y) - TY - 50.f, 2.f, Pass ? Lime : Colour(0x171A21));
				Box(TX, TY, TagW, 57.f, 11.f, Pass ? Lime : Colour(0x171A21));
				Glyph(I.Icon, TX + 17.f, TY + 28.f, 33.f, Pass ? Ink : Paper);
				Word(I.PointName, TX + 63.f, TY + 28.f, 26.f, EWeight::Bold, Pass ? Ink : Paper);
				Hit(TX, TY, TagW, 57.f, EMRMenuPart::Row, i);
			}
		for (int32 i = 0; i < 2; ++i)
		{
			const float BX = X1 - 84.f, BY = Y1 - 172.f + i * 69.f;
			Box(BX, BY, 60.f, 59.f, 12.f, Colour(0x15171B));
			Glyph(i ? TEXT("minus") : TEXT("add"), BX + 16.f, BY + 30.f, 28.f, Paper, 2.f);
			Hit(BX, BY, 60.f, 59.f, i ? EMRMenuPart::ZoomOut : EMRMenuPart::ZoomIn, 0);
		}
		FString Note = TEXT("Click the map or choose a place to set a waypoint.");
		if (PC->HasWaypoint())
		{
			const float Km = PC->GetRouteRemainingCm() / 100000.f;
			Note = PC->IsRouteFailed() ? FString(TEXT("No road route found. Follow the marker."))
				: PC->GetRoute().Num() < 2 ? FString(TEXT("Finding a route."))
				: FString::Printf(TEXT("%.1f km by road, about %d min at 20 km/h."), Km, FMath::Max(1, FMath::RoundToInt(Km * 3.f)));
		}
		Word(Note, X0 + 1.f, Y1 + 36.f, 25.f, EWeight::Regular, Paper, 0.f, X1 - X0 - 400.f);
		Word(TEXT("Map data \u00A9 OpenStreetMap contributors"), X1, Y1 + 37.f, 20.f, EWeight::Regular, Colour(0xDBDBDB), 1.f);
	}
	PageAlpha = 1.f;
}

void AMRHUD::DrawNotice(const FString& Str, float FromBottom)
{
	M = FMath::Min(Canvas->ClipX / 1920.f, Canvas->ClipY / 1080.f);
	PageAlpha = 1.f;
	const float VW = Canvas->ClipX / M, VH = Canvas->ClipY / M;
	const float W = FMath::Min(VW - 80.f, float(MRMenuArt::Measure(Str, MRMenuArt::Font(EWeight::Semibold, 28.f * M)).X) / M + 64.f);
	Box((VW - W) * .5f, VH - FromBottom - 62.f, W, 62.f, 13.f, Colour(0x0B0C0E, .93f));
	Box((VW - W) * .5f, VH - FromBottom - 62.f, W, 62.f, 13.f, FLinearColor(Lime.R, Lime.G, Lime.B, .9f), 2.f);
	Word(Str, VW * .5f, VH - FromBottom - 32.f, 28.f, EWeight::Semibold, Paper, .5f, W - 40.f);
}
