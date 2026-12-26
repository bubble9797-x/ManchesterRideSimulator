#pragma once
#include "CoreMinimal.h"

// Logical screen pixels shared by canvas rendering and input.
namespace MRHandset
{
	enum class EPage : uint8 { Home, Radio, Vehicle, Settings, Web };
	constexpr float Width=478, Height=852, GridTop=240, StepX=216, StepY=165, Left=30;
	constexpr float CardW=202, CardH=150, ListTop=225, RowH=74;
	inline int Hit(float X,float Y,bool Home,int Count)
	{
		X-=Left;
		Y-=Home?GridTop:ListTop;
		if (X<0 || Y<0 || X>=Width-2*Left) return INDEX_NONE;
		const int Row=int(Y/(Home?StepY:RowH));
		const int Col=Home?int(X/StepX):0;
		if (Home && (X-Col*StepX>=CardW || Y-Row*StepY>=CardH)) return INDEX_NONE;
		if (!Home && Y-Row*RowH>=RowH-6) return INDEX_NONE;
		const int Index=Home?Row*2+Col:Row;
		return Index<Count?Index:INDEX_NONE;
	}
}
