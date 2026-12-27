#include "AliveGameHubWidget.h"

#include "AliveArcadeMenu.h"
#include "Misc/App.h"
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

	// Five-bit rows, with adjacent pixels emitted as a single horizontal run.
	void Type(float x, float y, const TCHAR* text, float pixel, Color tint, float tracking = 1.f,
		Color bottom = Color::Transparent) const
	{
		static constexpr uint8 Rows[][7] = {
			{14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {15,16,16,16,16,16,15},
			{30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
			{15,16,16,23,17,17,15}, {17,17,17,31,17,17,17}, {31,4,4,4,4,4,31},
			{7,2,2,2,2,18,12}, {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
			{17,27,21,21,17,17,17}, {17,25,25,21,19,19,17}, {14,17,17,17,17,17,14},
			{30,17,17,30,16,16,16}, {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
			{15,16,16,14,1,1,30}, {31,4,4,4,4,4,4}, {17,17,17,17,17,17,14},
			{17,17,17,17,17,10,4}, {17,17,17,21,21,27,17}, {17,17,10,4,10,17,17},
			{17,17,10,4,4,4,4}, {31,1,2,4,8,16,31},
			{14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {30,1,1,14,16,16,31},
			{30,1,1,14,1,1,30}, {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
			{14,16,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14},
			{14,17,17,15,1,1,14}
		};
		for (; *text; ++text, x += pixel * (5.f + tracking))
		{
			const int id = *text >= 'A' && *text <= 'Z' ? *text - 'A'
				: *text >= '0' && *text <= '9' ? 26 + *text - '0' : -1;
			if (id < 0) continue;
			for (int j=0; j<7; ++j)
			{
				const uint8 Bits = Rows[id][j];
				const Color Row = bottom.A == 0 ? tint : FMath::Lerp(tint, bottom, j/6.f);
				for (int start=0; start<5;)
				{
					if (!(Bits & (16 >> start))) { ++start; continue; }
					int end = start+1;
					while (end<5 && (Bits & (16 >> end))) ++end;
					Rect(x+start*pixel, y+j*pixel, (end-start)*pixel, pixel, Row);
					start = end;
				}
			}
		}
	}

	void Glow(float x, float y, float w, float h, Color hue, float strength) const
	{
		for (int i=8; i>0; --i)
		{
			const float spread = i*i*.54f;
			hue.A = strength * (9-i) / 36.f;
			Rect(x-spread,y-spread,w+2*spread,h+2*spread,hue);
		}
	}

	void Star(float x, float y, float size, Color c) const
	{
		Rect(x-3*size,y-size*.5f,6*size,size,c);
		Rect(x-size*.5f,y-3*size,size,6*size,c);
		Rect(x-size,y-size,size*2,size*2,White);
	}

	void Sky(float t) const
	{
		for (int i=0; i<48; ++i)
		{
			const float f = i/48.f;
			Rect(0,i*15,1280,15,FMath::Lerp(Color(.004f,.005f,.026f),Color(.07f,.045f,.21f),f));
		}
		// Bands of light and distant, slowly moving ridges frame the cards.
		for (int i=0; i<160; ++i)
		{
			const int x = i*8;
			const int h = 476+int(24*FMath::Sin(i*.14f+t*.35f)+58*FMath::Cos(i*.055f));
			for (int j=0; j<7; ++j)
				Rect(x,h+j*12,8,12,Color(.06f,.54f,.62f,.025f*j));
			Rect(x,h+84,8,720-h-84,Color(.026f,.035f,.114f));
			const int y = 636+int(18*FMath::Sin(i*.21f)+23*FMath::Cos(i*.09f));
			Rect(x,y,8,720-y,Color(.009f,.017f,.057f));
		}
		for (int i=0; i<180; ++i)
		{
			const int x = (i*491+47)%1280, y = (i*i*17+43*i+19)%714;
			if (y>642 && y<678) continue;
			const float pulse = .58f+.37f*FMath::Sin(t*1.5f+i);
			Color c = (i%3==0 ? Mint : Ice);
			c.A = pulse;
			if (i%13==0) Star(x,y,1.1f+pulse,c);
			else Rect(x,y,2,2,c);
		}
		for (int i=0; i<16; ++i)
		{
			const int x = i<8 ? i*21-8 : 1288-(i-8)*21;
			const int y = 452+(i*71)%211;
			for (int j=0;j<28;++j)
			{
				const int w = 2+j+(j%7);
				Rect(x-w,y+6*j,w*2,6,Night*.51f);
			}
			Rect(x-4,y+162,8,100,Night*.51f);
		}
	}

	void Marquee(float t, bool keyboard) const
	{
		const float pulse = .5f + .5f*FMath::Sin(t*2.f);
		Glow(470,49,340,82,Violet,.12f+.025f*pulse);
		Type(475,59,TEXT("ALIVE"),10,Plum,2);
		Type(475,54,TEXT("ALIVE"),10,Color(.09f,.36f,.72f),2);
		Type(475,48,TEXT("ALIVE"),10,White,2,Mint);
		Type(489,147,TEXT("MOTION ARCADE"),3,Ice,3);
		for (int side : {-1,1})
		{
			const int x = 640+side*224;
			Glow(x-8,75,16,16,Mint,.15f);
			Star(x,84,5+pulse,Mint);
			for (int j=0;j<3;++j)
			{
				const int length = 84-j*20;
				Rect(x+(side<0?-length-30:30),73+j*10,length,4,j==0?Violet:Plum);
			}
		}
		Rect(82,68,10,10,Mint);
		Type(104,66,keyboard ? TEXT("KEYBOARD SIM") : TEXT("EXTERNAL INPUT"),2,Ice);
		Type(1094,66,TEXT("06 GAMES"),2,Ice);
		if (FApp::IsGame()) Type(1094,93,TEXT("ESC QUIT"),2,Violet);
	}

	void Selector(int index, float t) const
	{
		using namespace AliveMenu;
		const Color Accents[] = {Mint,Ice,Gold,Violet,Coral,Mint};
		for (int i=0;i<UE_ARRAY_COUNT(Games);++i)
		{
			const bool active = i==index;
			const float x=Left, y=CardY(i), w=CardWidth, h=CardHeight;
			const Color accent=Accents[i];
			if (active) Glow(x,y,w,h,accent,.22f);
			const Color Edge = active ? accent : Color(.095f,.117f,.245f);
			Rect(x+6,y,w-12,h,Edge);
			Rect(x,y+6,w,h-12,Edge);
			const Color Fill = active ? FMath::Lerp(Ink,accent,.17f) : Color(.014f,.023f,.075f);
			Rect(x+8,y+3,w-16,h-6,Fill);
			Rect(x+3,y+8,w-6,h-16,Fill);
			Rect(x+58,y+13,2,h-26,Edge);
			const FString Num = FString::Printf(TEXT("0%d"),i+1);
			Type(x+18,y+22,*Num,2,accent);
			Type(x+76,y+19,Games[i].Name,3,active ? White : Color(.60f,.71f,.91f));
			if (active)
			{
				const int CursorX = int(x-32+3*FMath::Sin(t*4));
				for (int j=-3;j<=3;++j) Rect(CursorX,y+27+j*4,(4-FMath::Abs(j))*4,4,accent);
			}
		}
		const Color accent = Accents[index];
		Glow(528,220,672,398,accent,.13f);
		Rect(528,220,672,398,accent);
		Rect(531,223,666,392,Night);
		for(int x : {528,1182}) for(int y : {220,600})
		{
			Rect(x,y==220?y:y+13,18,5,White);
			Rect(x==528?x:x+13,y,5,18,White);
		}
		Type(80,653,TEXT("ARROWS TO CHOOSE    ENTER TO PLAY"),2,Mint);
		Type(536,653,Games[index].Hint,2,White,2);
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
		Glow(226,29,26,26,Ice,.17f);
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
					Glow(x-3,y-3,6,6,Violet,.24f);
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
		Glow(px+8*dir-2,py-7,4,5,Gold,.16f);
		Rect(px+8*dir-2,py-7,4,5,Gold);
		Rect(px+8*dir-1,py-6,2,3,White);
		Rect(8,8,113,23,Night);
		Rect(10,10,109,19,Ink);
		for (int j=0;j<5;++j) Rect(14+j*21,13,18,6,State.health>j*20?Coral:Night);
		Rect(14,22,102,3,Night);
		Rect(14,22,102*State.shield,3,Mint);
	}


	void Line(int x, int y, int ex, int ey, int width, Color c) const
	{
		const int n = FMath::Max(1, FMath::Max(FMath::Abs(ex-x), FMath::Abs(ey-y)));
		for (int i=0;i<=n;++i)
			Rect(x+(ex-x)*i/n-width/2, y+(ey-y)*i/n-width/2, width,width,c);
	}

	void Plaque(int x,int y,int w,int h, Color edge, Color fill) const
	{
		Rect(x+3,y,w-6,h,edge);
		Rect(x,y+3,w,h-6,edge);
		Rect(x+4,y+1,w-8,h-2,fill);
		Rect(x+1,y+4,w-2,h-8,fill);
	}

	void Center(int x, int y, const TCHAR* label, float size, Color c) const
	{
		Type(x-(FCString::Strlen(label)*6-1)*size*.5f,y,label,size,c);
	}

	void Gate(float yaw, float target, float tolerance, float held, int stage, float t) const
	{
		Forest(0,t);
		Rect(0,0,320,180,Color(.02f,.018f,.11f,.45f));
		// A magnified sweep makes a few degrees of wrist movement easy to see.
		const auto Polar = [](float deg, float r)
		{
			const float a = FMath::DegreesToRadians(deg*2.4f);
			return FIntPoint(160+FMath::RoundToInt(r*FMath::Sin(a)),89-FMath::RoundToInt(r*FMath::Cos(a)));
		};
		Glow(110,38,100,102,Ice,.20f);
		Disc(160,93,71,Night);
		Disc(160,89,71,Plum);
		Disc(160,89,69,Ice);
		Disc(160,89,67,Ink);
		Disc(160,89,46,Color(.07f,.08f,.18f));
		Disc(160,89,44,Night);
		for (int i=-75;i<75;i+=2)
		{
			const FIntPoint p = Polar(i,61);
			const FIntPoint q = Polar(i, i%10==-5?54:58);
			Line(p.X,p.Y,q.X,q.Y,1,i%10==-5?White:Violet);
		}
		for (int i=-20;i<=20;++i)
		{
			const FIntPoint p = Polar(target+tolerance*i/20,65);
			const FIntPoint q = Polar(target+tolerance*i/20,51);
			Line(p.X,p.Y,q.X,q.Y,2,held>0 ? Mint:Gold);
		}
		const FIntPoint p = Polar(FMath::Clamp(yaw,-65.f,65.f),57);
		const FIntPoint tail = Polar(FMath::Clamp(yaw,-65.f,65.f),-24);
		Line(160,89,tail.X,tail.Y,5,Violet);
		Line(160,89,p.X,p.Y,6,Coral);
		Line(160,89,p.X,p.Y,2,White);
		Star(p.X,p.Y,1.5f,White);
		Disc(160,89,9,Plum);
		Disc(160,89,6,Gold);
		Disc(158,87,2,White);
		for (int side : {-1,1})
		{
			const int x = 160+side*110;
			const bool guide = held<=0 && side*FMath::UnwindDegrees(target-yaw)>0;
			if(guide) Glow(x-12,77,24,22,Gold,.2f);
			for (int j=0;j<2;++j)
			{
				const int tip = x+side*(j*14-2);
				for(int k : {-1,1}) Line(tip-side*10,89+k*10,tip,89,4,guide?Gold:Plum);
			}
		}
		Center(160,122,held>0?TEXT("HOLD"):TEXT("ALIGN"),1,held>0?Mint:White);
		Rect(133,133,54,3,Plum);
		Rect(133,133,54*held,3,Mint);
		for(int j=0;j<5;++j) Rect(118+17*j,166,14,4,j<stage?Mint:j==stage?Gold:Plum);
	}

	void Beat(int pad, int stage, float remaining, float flash, bool hit, float t) const
	{
		Forest(0,t);
		Rect(0,0,320,180,Color(.05f,.008f,.14f,.61f));
		const Color hues[] = {Ice,Coral,Violet,Mint};
		const int dirs[][2] = {{-1,0},{1,0},{0,-1},{0,1}};
		for(int i=0;i<54;++i)
		{
			const int h = 3+int(13*FMath::Abs(FMath::Sin(t*4+i*.28f)*FMath::Cos(i*1.6f+t)));
			Rect(27+i*5,84-h,3,h*2,Color(.12f,.09f,.37f));
		}
		for(int i=0;i<4;++i)
		{
			const int dx=dirs[i][0],dy=dirs[i][1];
			const int x=160+dx*69, y=84+dy*52;
			const bool on = i==pad;
			const Color edge = on ? White:hues[i];
			if (on)
			{
				Glow(x-22,y-22,44,44,hues[i],.64f);
				const int radius=24+int(remaining*13);
				for (int a:{-1,1}) for(int b:{-1,1})
				{
					Rect(x+a*radius-(a==1?6:0),y+b*radius,8,2,Gold);
					Rect(x+a*radius,y+b*radius-(b==1?6:0),2,8,Gold);
				}
			}
			Plaque(x-20,y-16,40,40,Plum,Night);
			Plaque(x-20,y-20,40,40,edge,on?hues[i]:Ink);
			const Color arrow=on?Night:hues[i];
			Line(x-10*dx,y-10*dy,x+10*dx,y+10*dy,5,arrow);
			for(int k:{-1,1}) Line(x+k*10*dy,y+k*10*dx,x+10*dx,y+10*dy,5,arrow);
		}
		Disc(160,84,21,Plum);
		Disc(160,84,19,Night);
		Center(160,80,flash>0?(hit?TEXT("HIT"):TEXT("MISS")):TEXT("BEAT"),1,flash>0?(hit?Mint:Coral):White);
		for(int j=0;j<8;++j) Rect(88+18*j,163,15,3,j<stage?Violet:j==stage?White:Ink);
		Rect(89,170,140,3,Ink);
		Rect(89,170,140*remaining,3,hues[pad]);
	}

	void Locks(int stage,float seconds,float hold,float yaw,float t) const
	{
		Forest(0,t);
		Rect(0,0,320,180,Color(.045f,.006f,.105f,.61f));
		const Color hot = seconds < 8 ? Coral:Gold;
		Glow(67,27,186,126,hot,.12f);
		Plaque(52,22,216,143,Plum,Night);
		Plaque(52,16,216,142,Violet,Ink);
		for(int x : {60,259}) for(int y : {24,149})
		{
			Disc(x,y,3,Violet); Rect(x-2,y,5,1,Night);
		}
		Plaque(83,23,154,42,Plum,Night);
		const int ticks = FMath::CeilToInt(FMath::Max(0.f,seconds)*10);
		const FString whole = FString::Printf(TEXT("%02d"), ticks/10);
		const FString tenth = FString::FromInt(ticks%10);
		Type(121,30,*whole,4,hot);
		Rect(170,54,4,4,hot);
		Type(181,30,*tenth,4,hot);
		for(int x : {98,221}) Disc(x,44,3,stage==4?Mint:FMath::Sin(t*7)>0?Coral:Plum);
		Disc(105,104,32,Night);
		Disc(105,104,29,Plum);
		Disc(105,104,26,Ink);
		for (int j=0;j<16;++j) Rect(104+23*FMath::Sin(j*PI/8),103-23*FMath::Cos(j*PI/8),2,2,Violet);
		// Enlarge the first few degrees of rotation. The arc and the pointer
		// use the same projection, including when relative yaw crosses zero.
		const auto DialAngle = [](float degrees)
		{
			return FMath::DegreesToRadians(FMath::Clamp(degrees,-48.f,48.f)*3.5f);
		};
		const bool aligned = stage > 0 || alive::DefusalDial::Contains(yaw);
		const Color arc = aligned ? Mint : Gold;
		for (int j=0; j<=40; ++j)
		{
			const float angle = DialAngle(FMath::Lerp(alive::DefusalDial::Low,alive::DefusalDial::High,j/40.f));
			const float dx = FMath::Sin(angle), dy = -FMath::Cos(angle);
			Line(105+FMath::RoundToInt(22*dx),104+FMath::RoundToInt(22*dy),
				105+FMath::RoundToInt(29*dx),104+FMath::RoundToInt(29*dy),2,arc);
		}
		const float a = DialAngle(stage>0 ? alive::DefusalDial::Center : yaw);
		const int px = 105+FMath::RoundToInt(24*FMath::Sin(a));
		const int py = 104-FMath::RoundToInt(24*FMath::Cos(a));
		Line(105,104,px,py,5,Night);
		Line(105,104,px,py,3,White);
		Disc(105,104,5,arc);
		Disc(px,py,2,White);
		if (!aligned)
		{
			const int sign = alive::DefusalDial::TurnRight(yaw) ? 1 : -1;
			for(int j : {-1,1}) Line(105-sign*3,119+j*4,105+sign*3,119,2,Gold);
		}
		Plaque(146,72,100,59,Plum,Night);
		for(int j=0;j<3;++j)
		{
			const int y=84+j*17;
			const Color wire = j==0?Ice:j==1?Coral:Mint;
			const bool cut = j==0 && stage>=3;
			for (int i=0;i<75;++i)
				if (!cut || FMath::Abs(i-37)>8)
					Rect(159+i,y+int(3*FMath::Sin(i*.09f+j)),1,3,wire);
			for (int x : {155,232}) Rect(x,y-4,5,10,Violet);
		}
		for (int j=0;j<4;++j)
		{
			Rect(78+j*42,141,37,6,Night);
			Rect(78+j*42,141,37*(j<stage?1.f:j==stage?hold:0.f),6,Mint);
		}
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
		Forest(FMath::Fmod(t*6.f,2048.f),t);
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
	const float Fit = FMath::Min(Size.X / AliveMenu::Width, Size.Y / AliveMenu::Height);
	const PixelCanvas Screen{Geo, Out, Layer+1, (Size.X-AliveMenu::Width*Fit)*.5f,
		(Size.Y-AliveMenu::Height*Fit)*.5f, Fit};
	Out.PushClip(FSlateClippingZone(Geo.ToPaintGeometry(FVector2f(AliveMenu::Width*Fit, AliveMenu::Height*Fit),
		FSlateLayoutTransform(FVector2f(Screen.X, Screen.Y)))));
	const bool World = ActiveGame == EAliveDraftGame::BalanceBasin || ActiveGame == EAliveDraftGame::PrecisionSurgeon;
	if (Menu)
	{
		Screen.Sky(PreviewTime);
		Screen.Marquee(PreviewTime, bKeyboardSource);
		Screen.Selector(Selection, PreviewTime);
	}
	else
	{
		const Color accent = !bSignal?Coral:bOnTarget?Mint:Ice;
		// Keep the physical play area clear. The pixel frame surrounds both scene types.
		if (World)
		{
			Screen.Rect(0,0,947,720,Color(.008f,.012f,.075f,.18f));
			for (int i=0;i<115;++i)
			{
				const int x = (i*419+77)%928, y = (i*i*17+13*i+19)%720;
				if ((x>155 && x<800 && y>62 && y<658) || (y<80 && x<645) || y>648) continue;
				if (i%7==0) Screen.Star(x,y,1.7f,Ice);
				else Screen.Rect(x,y,2,2,Violet);
			}
		}
		else
		{
			for(int j=0;j<46;++j)
				Screen.Rect(0,j*16,948,16,Color(.01f,.014f,.046f+.058f*FMath::Sin(j*.07f)));
			for(int i=0;i<115;++i) Screen.Rect(i*413%946,75+(i*i*9+i*7)%573,2,2,Violet);
			Screen.Glow(33,108,880,495,Violet,.19f);
			Screen.Plaque(26,101,894,509,Violet,Night);
		}
		Screen.Type(43,43,TEXT("ALIVE"),4,White,2,Mint);
		Screen.Star(197,57,2,Gold);
		Screen.Type(226,47,*GameTitle,3,Ice);
		if (bKeyboardSource)
			Screen.Type(745,49,bHelp?TEXT("K  HIDE KEYS"):TEXT("K  KEY GUIDE"),2,Violet,2);
		Screen.Rect(951,32,301,4,accent);
		Screen.Rect(951,684,301,4,Plum);
		Screen.Rect(951,36,2,648,Plum);
		Screen.Rect(1250,36,2,648,Plum);
		Screen.Star(983,69,2.5f,accent);
		Screen.Type(1008,60,bSignal?TEXT("MISSION"):TEXT("PAUSED"),3,accent);
		Screen.Rect(974,93,252,2,Plum);
		Screen.Type(975,642,*InputSource,2,Ice,2);
		// Show liveness only. Signal strength is not in the telemetry schema.
		Screen.Rect(1217,644,10,10,bSignal?Mint:Coral);

		const TCHAR* Cue = TEXT("");
		switch (ActiveGame)
		{
		case EAliveDraftGame::BalanceBasin:
			Cue = bOnTarget ? TEXT("ADDING TIME") : Progress > 0.f ? TEXT("TIME SAVED    ROLL BACK IN") : TEXT("ROLL INTO THE MINT CIRCLE");
			break;
		case EAliveDraftGame::PrecisionSurgeon: Cue = bOnTarget?TEXT("ON TARGET"):TEXT("TOUCH THE AMBER TARGET"); break;
		case EAliveDraftGame::HeadingGates: Cue = bOnTarget?TEXT("HOLD YOUR HEADING"):TEXT("TURN TOWARD THE GOLD ARC"); break;
		case EAliveDraftGame::TiltRhythm: Cue = TEXT("FOLLOW THE LIT ARROW"); break;
		case EAliveDraftGame::BombDefusal:
			{
				static const TCHAR* Steps[] = {TEXT("HOLD LEVEL"),TEXT("TILT LEFT"),TEXT("TILT FORWARD")};
				if (StageIndex > 0) Cue = Steps[FMath::Min(StageIndex-1,2)];
				else if (bOnTarget) Cue = TEXT("IN RANGE    HOLD STEADY");
				else if (alive::DefusalDial::TurnRight(CurrentYaw))
					Cue = bKeyboardSource ? TEXT("HOLD E TO TURN RIGHT") : TEXT("TURN RIGHT INTO THE GOLD ARC");
				else Cue = bKeyboardSource ? TEXT("TAP Q TO TURN LEFT") : TEXT("TURN LEFT INTO THE GOLD ARC");
				break;
			}
		case EAliveDraftGame::Mosslight: Cue = TEXT("PITCH UP TO JUMP"); break;
		default: break;
		}
		if (!bSignal) Cue = TEXT("WAITING FOR INPUT");
		if (bGameFinished) Cue = TEXT("M TO RETURN TO THE ARCADE");
		if (World && !bGameFinished)
		{
			const bool Surgeon = ActiveGame == EAliveDraftGame::PrecisionSurgeon;
			// Both physical scenes display the same earned fraction as the sidebar.
			const float Done = Progress;
			if (Surgeon)
			{
				// Corner marks sit outside the operating field, leaving the blade visible.
				for (int side : {-1,1}) for (int end : {-1,1})
				{
					const int x=480+side*273, y=378+end*243;
					Screen.Rect(side<0?x:x-30,y,32,3,accent);
					Screen.Rect(x,end<0?y:y-29,3,32,accent);
				}
			}
			for (int side : {-1,1})
			{
				const int x=474+side*389;
				for (int j=0;j<20;++j)
				{
					const int w = j%5==4?26:16;
					Screen.Rect(x-w*.5f,502-j*15,w,7,j+1<=Done*20?Mint:Plum*.66f);
				}
				Screen.Star(x,193,2.6f,bOnTarget?Mint:Violet);
			}
		}
		Screen.Center(470,662,Cue,3,accent);
	}

	if (!World)
	{
		const float Scale = (Menu?2.f:2.75f)*Fit;
		const PixelCanvas Art{Geo,Out,Layer+2, Screen.X+(Menu?544.f:33.f)*Fit,Screen.Y+(Menu?239.f:108.f)*Fit,Scale};
		Out.PushClip(FSlateClippingZone(Geo.ToPaintGeometry(FVector2f(320*Scale,180*Scale),
			FSlateLayoutTransform(FVector2f(Art.X, Art.Y)))));
		switch(ActiveGame)
		{
		case EAliveDraftGame::Menu: Art.Preview(Selection, PreviewTime); break;
		case EAliveDraftGame::HeadingGates: Art.Gate(CurrentYaw,HeadingTarget,6.f-2.f*CurrentStress,StageTimeSeconds,StageIndex,GameTimeSeconds); break;
		case EAliveDraftGame::TiltRhythm: Art.Beat(HighlightPad,StageIndex,1.f-StageTimeSeconds/(3.f-CurrentStress),BeatFlash,bOnTarget,GameTimeSeconds); break;
		case EAliveDraftGame::BombDefusal: Art.Locks(StageIndex,30.f-BombElapsed,FMath::Frac(Progress*4.f),CurrentYaw,GameTimeSeconds); break;
		case EAliveDraftGame::Mosslight: Art.Run(Runner,GameTimeSeconds); break;
		default: break;
		}
		Out.PopClip();
	}
	if (bGameFinished && !Menu)
	{
		const PixelCanvas Banner{Geo, Out, Layer+3, Screen.X,Screen.Y,Fit};
		const bool Lost = (ActiveGame==EAliveDraftGame::BombDefusal && StageIndex<4) ||
			(ActiveGame==EAliveDraftGame::Mosslight && Runner.health<=0);
		const Color Result = Lost ? Coral : Mint;
		Banner.Glow(215,309,510,94,Result,.32f);
		Banner.Plaque(215,309,510,94,Result,Night);
		Banner.Center(470,339,Lost?TEXT("TRY AGAIN"):TEXT("ROUND COMPLETE"),5,Result);
	}
	Out.PopClip();
	return Super::NativePaint(Args,Geo,Cull,Out,Layer+4,Style,Enabled);
}
