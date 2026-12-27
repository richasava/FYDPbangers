#include "ImuVisualizerActor.h"

#include "Common/UdpSocketBuilder.h"
#include "Common/UdpSocketReceiver.h"
#include "IPAddress.h"
#include "GameFramework/PlayerController.h"
#include "SocketSubsystem.h"

AImuVisualizerActor::AImuVisualizerActor()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AImuVisualizerActor::BeginPlay()
{
	Super::BeginPlay(); // sets AppStartTimeSeconds

	if (bKeyboard)
	{
		UE_LOG(LogTemp, Display, TEXT("ALIVE Keyboard SIM ready (no network)"));
		return;
	}

	ListenSocket = FUdpSocketBuilder(TEXT("ImuListenSocket"))
		.AsNonBlocking()
		.AsReusable()
		.BoundToPort(ListenPort)
		.WithReceiveBufferSize(2 * 1024 * 1024);

	if (!ListenSocket)
	{
		UE_LOG(LogTemp, Error, TEXT("AImuVisualizerActor: failed to bind UDP socket on port %d"), ListenPort);
		return;
	}

	SocketReceiver = new FUdpSocketReceiver(ListenSocket, FTimespan::FromMilliseconds(10), TEXT("ImuSocketReceiverThread"));
	SocketReceiver->OnDataReceived().BindUObject(this, &AImuVisualizerActor::OnSocketDataReceived);
	SocketReceiver->Start();

	UE_LOG(LogTemp, Log, TEXT("AImuVisualizerActor: listening for IMU frames on UDP port %d"), ListenPort);
}

void AImuVisualizerActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (SocketReceiver)
	{
		delete SocketReceiver;
		SocketReceiver = nullptr;
	}

	if (ListenSocket)
	{
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(ListenSocket);
		ListenSocket = nullptr;
	}

	Super::EndPlay(EndPlayReason);
}

void AImuVisualizerActor::OnSocketDataReceived(const FArrayReaderPtr& ArrayReaderPtr, const FIPv4Endpoint& Endpoint)
{
	static constexpr int32 ExpectedFrameSize = 32; // 2x uint32 + 6x float, matches fake_imu_sender.py

	if (ArrayReaderPtr->Num() != ExpectedFrameSize)
	{
		return;
	}

	FImuFrame Frame;
	*ArrayReaderPtr << Frame.Seq;
	*ArrayReaderPtr << Frame.TimestampMs;

	// FArrayReader::operator<< byte-swaps floats via the network archive on
	// big-endian platforms; Mac/Windows/Linux dev machines and the STM32 are
	// all little-endian, so a raw serialize is correct here.
	ArrayReaderPtr->Serialize(&Frame.RollDeg, sizeof(float));
	ArrayReaderPtr->Serialize(&Frame.PitchDeg, sizeof(float));
	ArrayReaderPtr->Serialize(&Frame.YawDeg, sizeof(float));
	ArrayReaderPtr->Serialize(&Frame.AccelXg, sizeof(float));
	ArrayReaderPtr->Serialize(&Frame.AccelYg, sizeof(float));
	ArrayReaderPtr->Serialize(&Frame.AccelZg, sizeof(float));

	FScopeLock Lock(&FrameLock);
	const double Received = FPlatformTime::Seconds();
	if (!Order.Accept(Frame.Seq, Received, InputTimeoutSeconds)) return;
	PendingFrame = Frame;
	PendingReceivedAt = Received;
	bHasPendingFrame = true;
}

void AImuVisualizerActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bKeyboard)
	{
		TickKeyboard(DeltaSeconds);
		return;
	}

	FImuFrame Frame;
	bool bHadFrame = false;
	{
		FScopeLock Lock(&FrameLock);
		if (bHasPendingFrame)
		{
			Frame = PendingFrame;
			bHadFrame = FPlatformTime::Seconds() - PendingReceivedAt <= InputTimeoutSeconds;
			bHasPendingFrame = false;
		}
	}

	if (!bHadFrame)
	{
		return;
	}

	if (!alive::ValidPose(Frame.RollDeg, Frame.PitchDeg, Frame.YawDeg))
	{
		ClearInput();
		return;
	}
	Frame.YawDeg = std::remainder(Frame.YawDeg, 360.f);
	ApplyTiltDegrees(Frame.RollDeg, Frame.PitchDeg, Frame.YawDeg, Frame.TimestampMs);
	OnImuFrameReceived.Broadcast(Frame.RollDeg, Frame.PitchDeg, Frame.YawDeg);
}

void AImuVisualizerActor::ResetControls()
{
	if (!bKeyboard) return;
	Device.Center();
	Device.positiveYawStop.reset();
	Device.armed = false;
	Accumulator = 0.;
	ClearInput();
}

void AImuVisualizerActor::TickKeyboard(float DeltaSeconds)
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC) return;
	const auto Down = [PC](FKey Key) { return PC->IsInputKeyDown(Key); };
	alive::Controls Keys;
	const bool Right = Down(EKeys::D) || Down(EKeys::Right);
	const bool Left = Down(EKeys::A) || Down(EKeys::Left);
	const bool Up = Down(EKeys::W) || Down(EKeys::Up);
	const bool Back = Down(EKeys::S) || Down(EKeys::Down);
	Keys.fine = Down(EKeys::LeftShift) || Down(EKeys::RightShift);
	Keys.roll = Right - Left;
	Keys.pitch = Up - Back;
	Keys.yaw = Down(EKeys::E) - Down(EKeys::Q);
	Keys.held = Right || Left || Up || Back || Down(EKeys::E) || Down(EKeys::Q);
	Keys.center = Down(EKeys::R);
	Keys.heart = Down(EKeys::H);
	Keys.skin = Down(EKeys::G);
	Keys.drop = Down(EKeys::X);
	if (PC->WasInputKeyJustPressed(EKeys::B)) Device.biometrics = !Device.biometrics;

	// Sample at 100 virtual Hz, but only publish the most recent pose to physics.
	Accumulator += FMath::Min(DeltaSeconds, 0.1f);
	bool bPublish = false;
	while (Accumulator >= 0.01)
	{
		Accumulator -= 0.01;
		bPublish = Device.Step(Keys);
		if (!bPublish)
		{
			ClearInput();
			continue;
		}
		Adaptive.Receive(Device.frame, Device.frame.timestamp_ms);
	}
	if (bPublish)
	{
		const auto& F = Device.frame;
		ApplyTiltDegrees(F.imu_roll, F.imu_pitch, F.imu_yaw, F.timestamp_ms);
		OnImuFrameReceived.Broadcast(F.imu_roll, F.imu_pitch, F.imu_yaw);
	}
}
