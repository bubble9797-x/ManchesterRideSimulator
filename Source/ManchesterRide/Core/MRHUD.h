#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "Core/MRMenuArt.h"
#include "MRHUD.generated.h"

class AMRPlayerController;
class AMRRideVehicle;
class UTexture2D;

enum class EMRMenuScreen : uint8;
/** What a click on part of a menu page does. */
enum class EMRMenuPart : uint8 { Row, Less, More, Tab, Swatch, Hint, Confirm, Back, ZoomIn, ZoomOut };
struct FMRMenuHit { FBox2D Area; EMRMenuPart Part; int32 Index; };

/**
 * Canvas-drawn HUD and menus. Drawing in C++ keeps the project free of binary
 * UMG assets during early milestones; the layout is resolution-independent
 * (scaled from a 1920x1080 reference). A UMG skin can replace it later without
 * changing the menu model in AMRPlayerController.
 */
UCLASS()
class MANCHESTERRIDE_API AMRHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
	/** Everything clickable on the menu page, as last drawn, in pixels. */
	const FMRMenuHit* HitAt(const FVector2D& P) const;
	const TArray<FMRMenuHit>& GetHits() const { return Hits; }
	FBox2D MapArea = FBox2D(ForceInit);
	static FString KeyName(const FKey& K);

private:
	void DrawPhone(AMRPlayerController* PC,float Slide,bool Closing=false);
	void DrawMenu(AMRPlayerController* PC);
	float CoverProbe=0;
	bool bCovered=false;
	void DrawWeather(AMRPlayerController* PC);
	void DrawRidingHUD(AMRPlayerController* PC, AMRRideVehicle* V);
	bool DrawRecovery(AMRPlayerController* PC, AMRRideVehicle* V);
	double RunEndedAt = -1.;
	void DrawNameTags(AMRRideVehicle* Self);
	void DrawDuel(AMRPlayerController* PC);
	void DrawMinimap(AMRRideVehicle* Self);
	void DrawFullMap(AMRPlayerController* PC);
	/** The county map in part of the screen. Lines may run past the edge, so draw the surround afterwards. */
	void DrawMapArea(AMRPlayerController* PC, const FBox2D& Area, const FVector2D& Centre, float CmPerPixel);
	void DrawNotice(const FString& Str, float FromBottom);

	// Menu pages (MRMenuView.cpp), in design units
	float Word(const FString& Str, float X, float MidY, float Px, MRMenuArt::EWeight Weight, FLinearColor C, float Align = 0.f, float MaxWidth = 0.f, float Spacing = 0.f, bool bShadow = false);
	float Paragraph(const FString& Str, float X, float Y, float Width, float Px, FLinearColor C, bool bDraw = true);
	void Box(float X, float Y, float W, float H, float Radius, FLinearColor C, float Outline = 0.f);
	void Glyph(const FString& Name, float X, float MidY, float Size, FLinearColor C, float Stroke = 1.55f);
	void Fade(float X0, float Y0, float X1, float Y1, FLinearColor A, FLinearColor B, bool bDown);
	float KeyCap(const FString& Label, float X, float MidY, float Px, float Height, FLinearColor C, float MaxWidth = 0.f);
	void Hit(float X, float Y, float W, float H, EMRMenuPart Part, int32 Index);
	UTexture2D* Art(const FString& Key, TFunctionRef<UTexture2D*()> Make);
	UPROPERTY(Transient) TMap<FString, TObjectPtr<UTexture2D>> MenuArt;
	TArray<FMRMenuHit> Hits;
	float M = 1.f, PageAlpha = 1.f, MenuScroll = -1.f, SelectionY = -1.f;
	double MenuDrawn = 0, PageOpened = 0;
	uint64 MenuFrame = 0;
	EMRMenuScreen ShownScreen = EMRMenuScreen(0);
	int32 ShownTab = -1;
	void DrawPlayerList();
	void DrawCompetition();
	void DrawSessionInfo(AMRPlayerController* PC);
	void DrawIntro();
	// Dedicated server
	void DrawChat(AMRPlayerController* PC);
	void DrawVoice();
	void DrawDriveBy(class AMRPlayerController* PC);
	void DrawHeroes(class AMRPlayerController* PC);
	int32 RiderPage = 0;
	void DrawServerPlayerList();
	void DrawUpdate();

	void Text(const FString& S, float X, float Y, const FLinearColor& C, float Scale = 1.f, bool bRightAlign = false, bool bCenter = false, UFont* Font = nullptr);
	void Panel(float X, float Y, float W, float H, const FLinearColor& C);
	void Bar(float X, float Y, float W, float H, float Fraction, const FLinearColor& Fill);

	/** Logo for the opening screen, loaded from Content/Brand/Logo.png (a loose file, see DefaultGame.ini). */
	UPROPERTY(Transient) TObjectPtr<UTexture2D> LogoTexture;
	bool bLogoTried = false;

	float S = 1.f; // UI scale relative to 1080p
};
