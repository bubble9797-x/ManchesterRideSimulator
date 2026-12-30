#pragma once
#include "CoreMinimal.h"

// Logical screen pixels shared by canvas rendering and input. Tools/browser/RideBrowser.cs docks to the same screen.
namespace MRHandset
{
	enum class EPage : uint8 { Home, Radio, Vehicle, Settings, Web };
	/** Home screen order: four apps on the page, then four in the dock. */
	enum class EApp : uint8 { Ride, Music, Camera, Friends, Map, Web, Radio, Settings, Count };
	constexpr float Width=478, Height=852, Corner=46, Left=26, IconSize=78;
	constexpr int Columns=4, AppCount=int(EApp::Count);
	constexpr float StepX=(Width-2*Left)/Columns;
	constexpr float CardTop=236, CardW=205, CardH=214, CardStep=221;  // the ride and radio widgets
	constexpr float GridTop=498, GridH=118;                            // icon and name
	constexpr float DockTop=700, DockH=112;
	constexpr float ListTop=170, RowH=74;
	inline float IconX(int Column) { return Left+Column*StepX+(StepX-IconSize)*.5f; }
	inline int Hit(float X,float Y,bool Home,int Count)
	{
		int Index=INDEX_NONE;
		if (X<Left || X>=Width-Left) return INDEX_NONE;
		if (Home)
		{
			const int Column=int((X-Left)/StepX);
			const float In=X-Left-Column*StepX;
			const bool OnIcon=In>=6 && In<StepX-6;
			if (Y>=CardTop && Y<CardTop+CardH) Index=X<Left+CardW?int(EApp::Ride):X>=Left+CardStep?int(EApp::Radio):INDEX_NONE;
			else if (Y>=GridTop && Y<GridTop+GridH && OnIcon) Index=Column;
			else if (Y>=DockTop && Y<DockTop+DockH && OnIcon) Index=Columns+Column;
		}
		else if (Y>=ListTop)
		{
			const int Row=int((Y-ListTop)/RowH);
			if (Y-ListTop-Row*RowH<RowH-8) Index=Row;
		}
		return Index<Count?Index:INDEX_NONE;
	}
}
