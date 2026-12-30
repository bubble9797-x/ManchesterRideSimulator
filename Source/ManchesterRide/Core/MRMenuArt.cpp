#include "Core/MRMenuArt.h"

#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Fonts/CompositeFont.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

namespace MRMenuArt
{
namespace
{
	using FOutline = TArray<TArray<FVector2f>>;

	/** The part of the SVG path language the icons use: M L H V Q T C A Z, absolute and relative. */
	struct FPathReader
	{
		const TCHAR* At;
		FOutline Out;
		FVector2f Pen = FVector2f::ZeroVector, Start = FVector2f::ZeroVector, Control = FVector2f::ZeroVector;

		void Skip() { while (*At == ' ' || *At == ',') ++At; }
		bool More() { Skip(); return FChar::IsDigit(*At) || *At == '-' || *At == '.' || *At == '+'; }
		float Number()
		{
			Skip();
			const TCHAR* First = At;
			if (*At == '-' || *At == '+') ++At;
			bool bDot = false;
			while (FChar::IsDigit(*At) || (*At == '.' && !bDot)) { bDot |= *At == '.'; ++At; }
			return FCString::Atof(*FString::ConstructFromPtrSize(First, int32(At - First)));
		}
		FVector2f Point(bool bRelative)
		{
			const float X = Number(), Y = Number();
			return bRelative ? Pen + FVector2f(X, Y) : FVector2f(X, Y);
		}
		void Line(FVector2f P)
		{
			if (Out.IsEmpty()) Out.AddDefaulted_GetRef().Add(Pen);
			Out.Last().Add(P);
			Pen = P;
		}
		void Quad(FVector2f C, FVector2f P)
		{
			const FVector2f A = Pen;
			for (int32 i = 1; i <= 12; ++i)
			{
				const float T = i / 12.f, U = 1.f - T;
				Line(A * (U * U) + C * (2 * U * T) + P * (T * T));
			}
			Control = C;
		}
		void Arc(float R, bool bLarge, bool bSweep, FVector2f P)
		{
			const FVector2f A = Pen, Half = (A - P) * .5f;
			const float D2 = Half.SizeSquared();
			if (D2 < 1e-9f) return;
			R = FMath::Max(R, FMath::Sqrt(D2));
			const float K = (bLarge == bSweep ? -1.f : 1.f) * FMath::Sqrt(FMath::Max(0.f, R * R / D2 - 1.f));
			const FVector2f C = (A + P) * .5f + FVector2f(Half.Y, -Half.X) * K;
			const float From = FMath::Atan2(A.Y - C.Y, A.X - C.X);
			float Turn = FMath::Atan2(P.Y - C.Y, P.X - C.X) - From;
			if (bSweep && Turn < 0) Turn += 2 * PI;
			if (!bSweep && Turn > 0) Turn -= 2 * PI;
			for (int32 i = 1; i <= 24; ++i)
			{
				const float Q = From + Turn * i / 24.f;
				Line(i == 24 ? P : C + FVector2f(FMath::Cos(Q), FMath::Sin(Q)) * R);
			}
		}
		explicit FPathReader(const TCHAR* Path) : At(Path)
		{
			TCHAR Command = 0;
			TCHAR Last = 0;
			while (true)
			{
				Skip();
				if (!*At) break;
				if (FChar::IsAlpha(*At)) Command = *At++;
				else if (!More()) break;
				const bool bRel = FChar::IsLower(Command);
				const TCHAR Kind = FChar::ToUpper(Command);
				switch (Kind)
				{
				case 'M':
					Pen = Start = Point(bRel);
					Out.AddDefaulted_GetRef().Add(Pen);
					Command = bRel ? 'l' : 'L';
					break;
				case 'L': Line(Point(bRel)); break;
				case 'H': { const float X = Number(); Line(FVector2f(bRel ? Pen.X + X : X, Pen.Y)); break; }
				case 'V': { const float Y = Number(); Line(FVector2f(Pen.X, bRel ? Pen.Y + Y : Y)); break; }
				case 'Q': { const FVector2f C = Point(bRel), P = Point(bRel); Quad(C, P); break; }
				case 'T': { const FVector2f C = Last == 'Q' || Last == 'T' ? Pen * 2 - Control : Pen; Quad(C, Point(bRel)); break; }
				case 'C':
				{
					const FVector2f A = Pen, B = Point(bRel), C = Point(bRel), P = Point(bRel);
					for (int32 i = 1; i <= 16; ++i)
					{
						const float T = i / 16.f, U = 1 - T;
						Line(A * (U * U * U) + B * (3 * U * U * T) + C * (3 * U * T * T) + P * (T * T * T));
					}
					break;
				}
				case 'A':
				{
					const float R = Number(); Number(); Number();
					const bool bLarge = Number() > .5f, bSweep = Number() > .5f;
					Arc(R, bLarge, bSweep, Point(bRel));
					break;
				}
				case 'Z':
					Line(Start);
					Out.AddDefaulted_GetRef().Add(Start);
					Command = 0;
					break;
				default: return;
				}
				Last = Kind;
			}
		}
	};

	UTexture2D* Bake(int32 W, int32 H, TFunctionRef<float(float, float)> Coverage)
	{
		UTexture2D* Tex = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
		if (!Tex) return nullptr;
		Tex->SRGB = false;
		Tex->Filter = TF_Bilinear;
		Tex->AddressX = Tex->AddressY = TA_Clamp;
		Tex->NeverStream = true;
		FByteBulkData& Bulk = Tex->GetPlatformData()->Mips[0].BulkData;
		FColor* Px = static_cast<FColor*>(Bulk.Lock(LOCK_READ_WRITE));
		for (int32 y = 0; y < H; ++y)
			for (int32 x = 0; x < W; ++x)
				Px[y * W + x] = FColor(255, 255, 255, uint8(FMath::RoundToInt(255.f * FMath::Clamp(Coverage(x + .5f, y + .5f), 0.f, 1.f))));
		Bulk.Unlock();
		Tex->UpdateResource();
		return Tex;
	}

	/** Coverage of a point by the outline: a stroked line of the given width, or the filled shape when Stroke is 0. */
	float Cover(const FOutline& Shape, FVector2f P, float Stroke)
	{
		float Best = 1e9f;
		int32 Winding = 0;
		for (const TArray<FVector2f>& Part : Shape)
			for (int32 i = 0; i + 1 < Part.Num(); ++i)
			{
				const FVector2f A = Part[i], B = Part[i + 1], D = B - A;
				const float L = D.SizeSquared();
				const float T = L > 0 ? FMath::Clamp(FVector2f::DotProduct(P - A, D) / L, 0.f, 1.f) : 0.f;
				Best = FMath::Min(Best, (A + D * T - P).SizeSquared());
				if ((A.Y <= P.Y) != (B.Y <= P.Y))
				{
					const float Cross = D.X * (P.Y - A.Y) - (P.X - A.X) * D.Y;
					if (B.Y > A.Y ? Cross > 0 : Cross < 0) Winding += B.Y > A.Y ? 1 : -1;
				}
			}
		const float Distance = FMath::Sqrt(Best);
		return Stroke > 0 ? Stroke * .5f - Distance + .5f : (Winding ? Distance : -Distance) + .5f;
	}

	const TMap<FString, const TCHAR*>& Paths()
	{
		static const TMap<FString, const TCHAR*> Map = {
			{ TEXT("play"), TEXT("M5 3 21 12 5 21Z") },
			{ TEXT("users"), TEXT("M16 20v-2a5 5 0 0 0-5-5H7a5 5 0 0 0-5 5v2z M13 7a4 4 0 1 1-8 0 4 4 0 1 1 8 0 M16 3a4 4 0 0 1 0 8 M17 13q5 0 5 5v2h-3") },
			{ TEXT("map"), TEXT("M2 6l6-3 8 3 6-3v15l-6 3-8-3-6 3z M8 3v15 M16 6v15") },
			{ TEXT("garage"), TEXT("M2 21V8l10-6 10 6v13h-4V10H6v11z M7 14h10 M7 18h10") },
			{ TEXT("helmet"), TEXT("M2 16c0-8 4-13 11-13 6 0 10 4 9 11l-3 4-16 3z M3 12l14-3 5 3 M2 16l11-2 4-5") },
			{ TEXT("settings"), TEXT("M9 4l1-2h4l1 2 2 1 2-.5 2 3-1 2 .5 1.5L23 12l-1 3-2 1-1 2 .5 2-3 2-2-1H10l-2 1-3-2 .5-2-1-2-2-1-1-3 2.5-1L4 9.5l-1-2 2-3 2 .5z M16 12a4 4 0 1 1-8 0 4 4 0 1 1 8 0") },
			{ TEXT("more"), TEXT("M4 12a1.4 1.4 0 1 0 .01 0 M12 12a1.4 1.4 0 1 0 .01 0 M20 12a1.4 1.4 0 1 0 .01 0") },
			{ TEXT("arrow"), TEXT("M2 12h19m-7-7 7 7-7 7") },
			{ TEXT("next"), TEXT("M9 5l7 7-7 7") },
			{ TEXT("prev"), TEXT("M15 5l-7 7 7 7") },
			{ TEXT("search"), TEXT("M17 10a7 7 0 1 1-14 0 7 7 0 1 1 14 0 M15 15l7 7") },
			{ TEXT("cloud"), TEXT("M7 19h11a5 5 0 0 0 0-10 7 7 0 0 0-13 1 4.5 4.5 0 0 0 2 9Z") },
			{ TEXT("layers"), TEXT("M12 2l10 5-10 5L2 7z M2 12l10 5 10-5 M2 17l10 5 10-5") },
			{ TEXT("tune"), TEXT("M2 5h5m4 0h11M2 12h12m4 0h4M2 19h5m4 0h11M11 5a2 2 0 1 1-4 0 2 2 0 1 1 4 0M18 12a2 2 0 1 1-4 0 2 2 0 1 1 4 0M11 19a2 2 0 1 1-4 0 2 2 0 1 1 4 0") },
			{ TEXT("shirt"), TEXT("M8 3q4 6 8 0l6 4-3 6-3-2v10H8V11l-3 2-3-6z") },
			{ TEXT("legs"), TEXT("M6 3h12l2 18h-6l-2-12-2 12H4z M6 6h12") },
			{ TEXT("glove"), TEXT("M6 14V5a1.5 1.5 0 0 1 3 0v6-8a1.5 1.5 0 0 1 3 0v8-7a1.5 1.5 0 0 1 3 0v7-5a1.5 1.5 0 0 1 3 0v10l-3 6H8L2 12q0-3 4 2Z") },
			{ TEXT("shoe"), TEXT("M3 6h6l2 5 10 4v4H3z M4 16h17") },
			{ TEXT("bag"), TEXT("M5 21V10a7 7 0 0 1 14 0v11z M8 21v-7h8v7 M10 3V1h4v2 M10 9h4") },
			{ TEXT("visor"), TEXT("M3 8h18v5q-1 4-5 4-3 0-4-3-1 3-4 3-4 0-5-4z") },
			{ TEXT("flag"), TEXT("M4 22V3m0 1q4-3 9 0t8-1v10q-4 3-8 1t-9 0") },
			{ TEXT("park"), TEXT("M2 18h20V6h-4q0 10-6 10T6 6H2z") },
			{ TEXT("home"), TEXT("M3 11 12 3l9 8 M5 9v12h14V9 M9 21v-7h6v7") },
		{ TEXT("pin"), TEXT("M20 10q0 5-8 12-8-7-8-12a8 8 0 1 1 16 0 M15 10a3 3 0 1 0-6 0 3 3 0 1 0 6 0") },
			{ TEXT("cross"), TEXT("M9 3h6v6h6v6h-6v6H9v-6H3V9h6z") },
			{ TEXT("timer"), TEXT("M20 14a8 8 0 1 1-16 0 8 8 0 1 1 16 0 M12 2v4 M9 2h6 M12 14l4-4 M18 7l2-2") },
			{ TEXT("globe"), TEXT("M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0 M2 12h20 M12 2q-9 10 0 20 9-10 0-20") },
			{ TEXT("server"), TEXT("M2 3h20v7H2z M2 14h20v7H2z M6 6v1m3-1v1m-3 10v1m3-1v1") },
			{ TEXT("link"), TEXT("M10 14l4-4 M11 6l2-2a5 5 0 0 1 7 7l-3 3q-3 3-6 1 M13 18l-2 2a5 5 0 0 1-7-7l3-3q3-3 6-1") },
			{ TEXT("list"), TEXT("M7 5h15M7 12h15M7 19h15M2 5h1M2 12h1M2 19h1") },
			{ TEXT("mic"), TEXT("M8 6a4 4 0 0 1 8 0v5a4 4 0 0 1-8 0z M5 11a7 7 0 0 0 14 0M12 18v4M9 22h6") },
			{ TEXT("wrench"), TEXT("M21 4a6 6 0 0 1-7 8L6 21a2 2 0 0 1-3-3l9-8a6 6 0 0 1 7-8l-4 4 3 2z") },
			{ TEXT("phone"), TEXT("M6 4q0-2 2-2h8q2 0 2 2v16q0 2-2 2H8q-2 0-2-2z M11 18h2") },
			{ TEXT("road"), TEXT("M6 4 2 21M18 4l4 17M12 4v3m0 4v3m0 4v3") },
			{ TEXT("dumbbell"), TEXT("M2 10v4m20-4v4M4 7h3v10H4zM17 7h3v10h-3z M7 12h10") },
			{ TEXT("star"), TEXT("M12 2l3 7 7 1-5 5 1 7-6-4-6 4 1-7-5-5 7-1z") },
			{ TEXT("exit"), TEXT("M13 4H3v16h10 M9 12h13l-5-5m5 5-5 5") },
			{ TEXT("mouse"), TEXT("M5 9a7 7 0 0 1 14 0v6a7 7 0 0 1-14 0z M5 10h14M12 2v8") },
			// Drawn to match, for pages the design pack does not show.
			{ TEXT("add"), TEXT("M12 4v16M4 12h16") },
			{ TEXT("minus"), TEXT("M4 12h16") },
			{ TEXT("check"), TEXT("M4 13l5 5L20 6") },
			{ TEXT("close"), TEXT("M5 5l14 14M19 5 5 19") },
			{ TEXT("bell"), TEXT("M5 18h14l-2-3v-5a5 5 0 0 0-10 0v5z M10 21h4 M12 5V2") },
			{ TEXT("block"), TEXT("M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0 M5 5l14 14") },
			{ TEXT("lock"), TEXT("M4 11h16v11H4z M8 11V7a4 4 0 0 1 8 0v4 M12 15v3") },
			{ TEXT("dice"), TEXT("M3 3h18v18H3z M8 8v.1M16 16v.1M12 12v.1") },
			{ TEXT("save"), TEXT("M4 3h13l4 4v14H4z M8 3v6h8V3 M8 21v-7h9v7") },
			{ TEXT("bike"), TEXT("M10 16a4 4 0 1 1-8 0 4 4 0 1 1 8 0 M22 16a4 4 0 1 1-8 0 4 4 0 1 1 8 0 M6 16l3-7h6l3 7 M9 9l3.5 7L15 9 M8 6h3 M15 9l-1-4h3") },
			{ TEXT("music"), TEXT("M9 18V5l11-2v13 M9 18a3 3 0 1 1-6 0 3 3 0 1 1 6 0 M20 16a3 3 0 1 1-6 0 3 3 0 1 1 6 0") },
			{ TEXT("camera"), TEXT("M3 7h4l2-3h6l2 3h4v13H3z M16 13a4 4 0 1 1-8 0 4 4 0 1 1 8 0") },
			{ TEXT("radio"), TEXT("M3 9h18v12H3z M6 9 17 3 M11 15a3 3 0 1 1-6 0 3 3 0 1 1 6 0 M14 13h4M14 17h4") },
			{ TEXT("chat"), TEXT("M3 4h18v13H11l-5 4v-4H3z M8 9h8M8 12h5") },
		};
		return Map;
	}
}

FLinearColor Colour(uint32 Hex, float Alpha)
{
	FLinearColor C = FLinearColor::FromSRGBColor(FColor(uint8(Hex >> 16), uint8(Hex >> 8), uint8(Hex)));
	C.A = Alpha;
	return C;
}

FSlateFontInfo Font(EWeight Weight, float Pixels, float SpacingPixels)
{
	// The canvas only draws type that belongs to a font object, so each face gets one for the life of the game.
	static const TArray<UFont*> Faces = []()
	{
		TArray<UFont*> Loaded;
#if PLATFORM_WINDOWS
		// The player's own copy of the Windows interface font. Nothing is copied into the game.
		const FString Folder = FPlatformMisc::GetEnvironmentVariable(TEXT("WINDIR")) / TEXT("Fonts");
		const TCHAR* Files[] = { TEXT("segoeui.ttf"), TEXT("seguisb.ttf"), TEXT("segoeuib.ttf") };
		for (const TCHAR* File : Files)
		{
			const FString Full = Folder / File;
			if (!IFileManager::Get().FileExists(*Full)) { Loaded.Reset(); break; }
			UFont* Face = NewObject<UFont>(GetTransientPackage(), NAME_None, RF_Transient);
			Face->AddToRoot();
			Face->FontCacheType = EFontCacheType::Runtime;
			Face->CompositeFont.DefaultTypeface.AppendFont(TEXT("Default"), Full, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
			Loaded.Add(Face);
		}
#endif
		return Loaded;
	}();
	const int32 Index = int32(Weight);
	const float Points = FMath::Max(4.f, Pixels) * .75f; // Slate sizes are points at 96 dpi
	FSlateFontInfo Info = Faces.IsValidIndex(Index) ? FSlateFontInfo(Faces[Index], Points)
		: FSlateFontInfo(GEngine->GetMediumFont(), Points, Index == 0 ? TEXT("Regular") : TEXT("Bold"));
	Info.LetterSpacing = FMath::RoundToInt(1000.f * SpacingPixels / FMath::Max(1.f, Pixels));
	return Info;
}

FVector2D Measure(const FString& Text, const FSlateFontInfo& Info)
{
	if (!FSlateApplication::IsInitialized()) return FVector2D::ZeroVector;
	return FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Info));
}

UTexture2D* MakeIcon(const FString& Name, int32 Pixels, float Stroke)
{
	const TCHAR* const* Path = Paths().Find(Name);
	if (!Path || Pixels < 4) return nullptr;
	const float Scale = Pixels / 24.f;
	FOutline Shape = FPathReader(*Path).Out;
	for (auto& Part : Shape) for (FVector2f& P : Part) P *= Scale;
	const bool bSolid = Name == TEXT("play") || Name == TEXT("more");
	const float Width = bSolid ? 0.f : FMath::Max(1.25f, Stroke * Scale);
	return Bake(Pixels, Pixels, [&](float X, float Y) { return Cover(Shape, FVector2f(X, Y), Width); });
}

UTexture2D* MakeLogo(int32 Width, int32 Height, bool bStripes)
{
	// On the 1024 px grid of Tools/installer/art/logo-source.png. The lane dashes run the other way round, which cuts them out.
	const TCHAR* Path = bStripes ? TEXT("M842 346H885L774 677H730ZM905 346H948L837 677H793Z")
		: TEXT("M188 346H275L301 507 435 346H522L410 677H327L384 507 247 664 217 507 160 677H76ZM208 387L191 436H203L219 387ZM178 477L158 534H170L189 477ZM144 576L122 642H133L155 576Z")
		  TEXT("M507 460H584L511 677H433ZM545 346H740C776 346 796 365 796 397C796 445 757 535 685 557L721 677H611L574 527 586 491H665C690 491 701 460 701 446C701 437 696 431 685 431H516Z");
	FOutline Shape = FPathReader(Path).Out;
	const float Scale = FMath::Min((Width - 2) / 872.f, (Height - 2) / 331.f);
	for (auto& Part : Shape) for (FVector2f& P : Part) P = FVector2f(1.f, 1.f) + (P - FVector2f(76.f, 346.f)) * Scale;
	return Bake(Width, Height, [&](float X, float Y) { return Cover(Shape, FVector2f(X, Y), 0.f); });
}

UTexture2D* MakeDisc(int32 Radius, float Outline)
{
	const FVector2f C(Radius, Radius);
	return Bake(Radius * 2, Radius * 2, [&](float X, float Y)
	{
		const float D = (FVector2f(X, Y) - C).Size();
		const float Outer = Radius - D + .5f;
		return Outline > 0 ? FMath::Min(Outer, D - (Radius - Outline) + .5f) : Outer;
	});
}

UTexture2D* MakeGlow(int32 Radius)
{
	return Bake(Radius * 2, Radius * 2, [&](float X, float Y)
	{
		const float D = FMath::Clamp((FVector2f(X, Y) - FVector2f(Radius, Radius)).Size() / (Radius - 1.f), 0.f, 1.f);
		return FMath::Square(1.f - D * D);
	});
}

UTexture2D* MakeCorner(int32 Radius)
{
	return Bake(Radius, Radius, [&](float X, float Y) { return (FVector2f(X, Y) - FVector2f(Radius, Radius)).Size() - Radius + .5f; });
}
}
