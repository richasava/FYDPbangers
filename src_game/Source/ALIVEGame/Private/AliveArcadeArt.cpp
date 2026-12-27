#include "AliveGameHubWidget.h"

#include "Components/Button.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

namespace
{
using Color = FLinearColor;
const Color Night(0.009f, 0.014f, 0.048f);
const Color Ink(0.02f, 0.036f, 0.095f);
const Color Plum(0.25f, 0.12f, 0.55f);
const Color Violet(0.58f, 0.39f, 1.f);
const Color Mint(0.16f, 1.f, 0.68f);
const Color Ice(0.42f, 0.78f, 1.f);
const Color Gold(1.f, 0.6f, 0.12f);
const Color Coral(1.f, 0.16f, 0.24f);
const Color White(0.93f, 0.98f, 1.f);

// Virtual pixel canvas. Snap edges after scaling to keep neighboring tiles flush.
struct PixelCanvas
{
	const FGeometry& Geo;
	FSlateWindowElementList& Out;
	int32 Layer;
	float X, Y, Unit;
	const FSlateBrush* Brush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));

	void Rect(float x, float y, float w, float h, Color c) const
	{
		if (w <= 0 || h <= 0) return;
		const FVector2f Start(FMath::RoundToFloat(X + x * Unit), FMath::RoundToFloat(Y + y * Unit));
		const FVector2f End(FMath::RoundToFloat(X + (x+w) * Unit), FMath::RoundToFloat(Y + (y+h) * Unit));
		FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(End - Start, FSlateLayoutTransform(Start)),
			Brush, ESlateDrawEffect::None, c);
	}

	void Label(float x, float y, const FString& Text, int Size, Color c) const
	{
		const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(TEXT("BoldItalic"), Size);
		FSlateDrawElement::MakeText(Out, Layer, Geo.ToPaintGeometry(FVector2f(600, 70),
			FSlateLayoutTransform(FVector2f(X + x * Unit, Y + y * Unit))), Text, Font, ESlateDrawEffect::None, c);
	}

	void Disc(int x, int y, int radius, Color c, float ratio = 1.f) const
	{
		const int height = FMath::Max(1, FMath::RoundToInt(radius * ratio));
		for (int j = -height; j <= height; ++j)
		{
			const int extent = FMath::RoundToInt(radius * FMath::Sqrt(1.f - float(j*j) / (height*height)));
			Rect(x-extent, y+j, extent*2+1, 1, c);
		}
	}

	void Spark(int x, int y, Color c) const
	{
		Rect(x-2,y,5,1,c);
		Rect(x,y-2,1,5,c);
	}

	void Forest(float scroll, float t) const
	{
		Rect(0,0,320,180,Night);
		for (int j=0; j<16; ++j)
			Rect(0,j*10,320,10, FMath::Lerp(Night, Color(.06f,.29f,.27f), j/15.f));
		Disc(239,42,23,Color(.13f,.24f,.38f));
		Disc(239,42,18,Ice);
		Disc(244,38,15,Color(.14f,.26f,.42f));
		for (int i=0; i<64; ++i)
		{
			const int x = (i*73+4217-int(scroll*.13f))%316;
			const int y = 4+(i*i*7)%99;
			if (i%11==0) Spark(x+2,y,Ice);
			else Rect(x,y,1,1,Ice*(.55f+.35f*FMath::Sin(t*2+i)));
		}
		for (int k=0;k<2;++k)
		{
			const Color Pine = k==0 ? Color(.036f,.145f,.19f) : Color(.014f,.078f,.11f);
			const int offset = int(scroll*(k==0?.24f:.55f));
			for (int n=offset/32; n<=offset/32+10;++n)
			{
				const int x = 16+n*32-offset;
				const int y = 46+k*30+(n*n*31+7)%42;
				Rect(x-2,y,4,147-y,Pine);
				for (int j=0;j<14;++j)
				{
					const int w = 2+j+(j%5);
					Rect(x-w,y+j*3,2*w,3,Pine);
				}
			}
		}
		Rect(0,146,320,34,Ink);
		Rect(0,146,320,3,Mint);
		Rect(0,149,320,4,Color(.04f,.37f,.31f));
		for (int j=0;j<41;++j)
		{
			const int n = int(scroll)/8+j;
			const int x = n*8-int(scroll);
			Rect(x,153,5,2+(n*13)%9,Color(.035f,.17f,.2f));
			Rect(x+2,165+n%8,3,2,Plum*.55f);
			if (n%3==0) Rect(x,143,2,3,Mint);
			if (n%7==0) Spark(x,133+FMath::RoundToInt(4*FMath::Sin(t+n)),Gold);
		}
	}

	void Run(const alive::Runner& State, float t) const
	{
		const int scroll = FMath::Clamp(int(State.x)-85,0,int(State.Finish)-245);
		Forest(scroll,t);
		unsigned bit = 1;
		for (int h : State.Hazards)
		{
			const int x = h-scroll;
			if (x>=-10 && x<330)
			{
				for (int j=-1;j<=1;++j)
				{
					Rect(x+j*6-3,142,6,4,Plum);
					Rect(x+j*6-2,139,4,5,Coral);
					Rect(x+j*6-1,135,2,6,Gold);
				}
				if (!(State.collected & bit))
				{
					const int y = 111+FMath::RoundToInt(2*FMath::Sin(t*4+h));
					Disc(x,y,4,Violet);
					Spark(x,y,White);
				}
			}
			bit <<= 1;
		}
		const int End = int(State.Finish)-scroll;
		if (End<330)
		{
			Rect(End-12,105,3,41,Gold);
			Rect(End+9,105,3,41,Gold);
			Rect(End-12,103,24,4,Mint);
			Spark(End,94,White);
		}
		const int px = int(State.x)-scroll, py = 145-int(State.y);
		const int dir = State.vx<0?-1:1;
		if (State.shield>=1.f)
		{
			Disc(px,py-9,16,Color(.1f,1.f,.85f,.2f));
			for (int j=0;j<16;++j)
				Rect(px+16*FMath::Cos(j*PI/8+t),py-9+16*FMath::Sin(j*PI/8+t),1,1,Mint);
		}
		// Original lantern courier sprite. Scarf, hood and boots animate separately.
		const int stride = FMath::Abs(State.vx)>1 && int(t*10)%2 ? 2:0;
		const Color Coat = State.immunity>0 && int(t*12)%2 ? White:Violet;
		Rect(px-5-stride,py-2,4,3,Ink);
		Rect(px+1+stride,py-2,4,3,Ink);
		Rect(px-6,py-10,12,8,Plum);
		Rect(px-4,py-9,8,6,Coat);
		Rect(px-7,py-17,14,8,Coat);
		Rect(px-4,py-20,8,3,Coat);
		Rect(px-4+dir,py-16,8,6,Night);
		Rect(px-3+dir,py-14,2,2,Mint);
		Rect(px+1+dir,py-14,2,2,Mint);
		Rect(px-6,py-10,12,2,Gold);
		Rect(px-(dir>0?13:-5),py-11-stride,8,3,Gold);
		Rect(px+8*dir-2,py-7,4,5,Gold);
		Rect(px+8*dir-1,py-6,2,3,White);
		Rect(8,8,113,23,Night);
		Rect(10,10,109,19,Ink);
		for (int j=0;j<5;++j) Rect(14+j*21,13,18,6,State.health>j*20?Coral:Night);
		Rect(14,22,102,3,Night);
		Rect(14,22,102*State.shield,3,Mint);
	}

	void Preview(int id,float t) const
	{
		if (id==5)
		{
			alive::Runner Demo;
			Demo.x = 85+FMath::Fmod(t*64,1100.f);
			Demo.vx=64;
			Demo.y=32*FMath::Max(0.f,FMath::Sin(t*4));
			Demo.shield=FMath::Fmod(t*.2f,1.f);
			Run(Demo,t);
			return;
		}
		Forest(t*6,t);
		const float wave=FMath::Sin(t*2.f);
		Disc(160,133,81,Night,.16f);
		if (id==0)
		{
			Disc(160,113,80,Plum,.34f);
			Disc(160,105,80,Mint,.34f);
			Disc(160,105,74,Ink,.32f);
			Disc(160,105,27,Color(.06f,.3f,.35f),.36f);
			const int x=160+int(wave*52);
			Disc(x,93,13,Gold);
			Disc(x-4,88,4,White);
		}
		else if (id==1)
		{
			Disc(160,87,61,Ice);
			Disc(160,87,58,Ink);
			for (int n=0;n<24;++n)
				Rect(159+52*FMath::Sin(n*PI/12),86-52*FMath::Cos(n*PI/12),3,3,Mint);
			for (int n=-38;n<47;++n)
				Rect(158+n*FMath::Sin(wave),85-n*FMath::Cos(wave),5,4,n>0?Coral:White);
			Disc(160,87,6,Gold);
		}
		else if (id==2)
		{
			Rect(70,50,180,82,Ice);
			Rect(74,54,172,74,Ink);
			for (int n=0;n<80;++n)
				Rect(80+n*2,88+14*FMath::Sin(n*.1f),2,4,Mint);
			const int x=160+wave*52,y=89+14*FMath::Sin((x-80)*.05f);
			Disc(x,y,6,Gold);
			for (int n=0;n<34;++n) Rect(x+n*2,y-n*2,n<10?5:10,6,n<10?White:Violet);
		}
		else if (id==3)
		{
			const Color Pads[] = {Ice,Coral,Violet,Mint};
			for (int j=0;j<4;++j)
			{
				const int y= int(t*3)%4==j?61:80;
				Rect(49+j*58,y,47,51,Ink);
				Rect(49+j*58,y,47,42,Pads[j]);
				Rect(66+j*58,y+15,12,12,White);
			}
		}
		else
		{
			Rect(94,42,132,99,Plum);
			Rect(99,47,122,89,Ink);
			Disc(160,84,30,Night);
			Disc(160,84,25,Coral);
			for(int n=0;n<20;++n) Rect(159+n*wave,82-n*FMath::Cos(wave),4,4,White);
			for(int n=0;n<3;++n) Rect(108+n*36,119,29,6,n==0?Ice:n==1?Gold:Mint);
		}
	}
};
}

int32 UAliveGameHubWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geo,
	const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool Enabled) const
{
	const FVector2f Size = Geo.GetLocalSize();
	const bool Menu = ActiveGame == EAliveDraftGame::Menu;
	if (Menu || ActiveGame == EAliveDraftGame::Mosslight)
	{
		const float Left = Menu ? 568.f : 18.f;
		const float Right = Menu ? 36.f : 394.f;
		const float Scale = FMath::Max(.1f,FMath::Min((Size.X-Left-Right)/320.f, (Size.Y-150.f)/180.f));
		const PixelCanvas Art{Geo,Out,Layer+1,Left+(Size.X-Left-Right-320*Scale)*.5f,Size.Y*.5f-90*Scale,Scale};
		Art.Rect(-2,-2,324,184,Plum);
		Out.PushClip(FSlateClippingZone(Geo.ToPaintGeometry(FVector2f(320*Scale,180*Scale),
			FSlateLayoutTransform(FVector2f(Art.X, Art.Y)))));
		if (Menu)
		{
			int Id=0;
			for (int i=0;i<Cards.Num();++i)
			{
				if (Cards[i]->IsHovered()) { Id=i; break; }
				if (Cards[i]->HasKeyboardFocus()) Id=i;
			}
			static const TCHAR* Titles[]={TEXT("Balance Basin"),TEXT("Heading Gates"),TEXT("Precision Surgeon"),
				TEXT("Tilt Rhythm"),TEXT("Bomb Defusal"),TEXT("Mosslight")};
			Art.Preview(Id,PreviewTime);
			Out.PopClip();
			Art.Label(0,-52/Scale,FString::Printf(TEXT("0%d    /    %s"),Id+1,Titles[Id]),24,White);
			Art.Label(0,180+16/Scale,TEXT("LIVE PREVIEW     +     SELECT TO PLAY"),13,Mint);
		}
		else
		{
			Art.Run(Runner,GameTimeSeconds);
			Out.PopClip();
		}
	}
	return Super::NativePaint(Args,Geo,Cull,Out,Layer+2,Style,Enabled);
}
