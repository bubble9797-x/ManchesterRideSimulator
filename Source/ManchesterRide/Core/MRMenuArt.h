#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"

class UTexture2D;

/**
 * Native drawing kit for the menus: line icons, the wordmark logo, rounded shapes and type.
 * Everything is rasterised from vector paths at the exact size it is shown, so it stays sharp at any resolution
 * and no image files ship with the game. See docs/MENUS.md.
 */
namespace MRMenuArt
{
	enum class EWeight : uint8 { Regular, Semibold, Bold };

	/** Menu typeface at a pixel size. Uses the Windows interface font where it is installed, otherwise Roboto from the engine. */
	FSlateFontInfo Font(EWeight Weight, float Pixels, float SpacingPixels = 0.f);
	FVector2D Measure(const FString& Text, const FSlateFontInfo& Font);

	/** White shape on transparent, for tinting. All return null only if the name is unknown. */
	UTexture2D* MakeIcon(const FString& Name, int32 Pixels, float Stroke);
	UTexture2D* MakeLogo(int32 Width, int32 Height, bool bStripes);
	UTexture2D* MakeDisc(int32 Radius, float Outline);
	/** A soft round light, brightest in the middle. */
	UTexture2D* MakeGlow(int32 Radius);
	UTexture2D* MakeCorner(int32 Radius); // the part outside a rounded corner, to mask a square picture

	/** sRGB hex colour with opacity. */
	FLinearColor Colour(uint32 Hex, float Alpha = 1.f);
}
