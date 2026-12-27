#pragma once

#include "CoreMinimal.h"

// Both the UMG hit areas and Slate art use the same letterboxed canvas.
namespace AliveMenu
{
	constexpr float Width = 1280.f, Height = 720.f;
	constexpr float Left = 80.f, Top = 220.f, RowStep = 68.f;
	constexpr float CardWidth = 406.f, CardHeight = 58.f;
	constexpr float CardY(int32 Index) { return Top + Index * RowStep; }

	struct Game
	{
		const TCHAR* Name;
		const TCHAR* Hint;
	};

	constexpr Game Games[] = {
		{TEXT("BALANCE BASIN"), TEXT("COLLECT FIVE SECONDS IN THE CIRCLE")},
		{TEXT("HEADING GATES"), TEXT("TURN AND HOLD EACH HEADING")},
		{TEXT("PRECISION SURGEON"), TEXT("GUIDE THE BLADE TO THE MOVING TARGET")},
		{TEXT("TILT RHYTHM"), TEXT("MATCH THE PADS BEFORE TIME RUNS OUT")},
		{TEXT("BOMB DEFUSAL"), TEXT("FOLLOW THE SEQUENCE TO DISARM")},
		{TEXT("MOSSLIGHT"), TEXT("RUN AND JUMP TO REACH THE BEACON")}
	};
}
