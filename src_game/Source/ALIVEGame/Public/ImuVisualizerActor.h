#pragma once

#include "CoreMinimal.h"
#include "TiltPlatformActorBase.h"
#include "HAL/CriticalSection.h"
#include "Interfaces/IPv4/IPv4Endpoint.h"
#include "Serialization/ArrayReader.h"
#include "ImuVisualizerActor.generated.h"

class FSocket;
class FUdpSocketReceiver;
using FArrayReaderPtr = TSharedPtr<FArrayReader, ESPMode::ThreadSafe>;

// Mirrors the 32-byte little-endian frame written by
// sensor_sim/fake_imu_sender.py (and, later, the STM32 firmware packet
// builder from design doc Section 3.1.1).
struct FImuFrame
{
	uint32 Seq = 0;
	uint32 TimestampMs = 0;
	float RollDeg = 0.f;
	float PitchDeg = 0.f;
	float YawDeg = 0.f;
	float AccelXg = 0.f;
	float AccelYg = 0.f;
	float AccelZg = 0.f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnImuFrameReceived, float, RollDeg, float, PitchDeg, float, YawDeg);

// Drop this actor into a level and press Play: it opens a UDP socket,
// listens for IMU frames (see fake_imu_sender.py for the wire format), and
// applies the received orientation to the tilt platform (see
// ATiltPlatformActorBase) every tick. Also broadcasts OnImuFrameReceived for
// HUD/telemetry widgets to bind to.
//
// This is the offline/no-hardware path: for the real Mosquitto/MQTT
// biometrics stream, use AFinalDemoActor instead, which is the same
// platform driven by live wearable data.
UCLASS()
class ALIVEGAME_API AImuVisualizerActor : public ATiltPlatformActorBase
{
	GENERATED_BODY()

public:
	AImuVisualizerActor();

	bool bKeyboard = false;
	virtual bool IsKeyboardSim() const override { return bKeyboard; }
	void ResetControls();
	void SetKeyboardYawStop(float Degrees) { if (bKeyboard) Device.positiveYawStop = Degrees; }

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Network")
	int32 ListenPort = 9999;

	UPROPERTY(BlueprintAssignable, Category = "ALIVE|Telemetry")
	FOnImuFrameReceived OnImuFrameReceived;

private:
	void OnSocketDataReceived(const FArrayReaderPtr& ArrayReaderPtr, const FIPv4Endpoint& Endpoint);

	alive::KeyboardDevice Device;
	double Accumulator = 0.;
	double PendingReceivedAt = 0.;
	void TickKeyboard(float DeltaSeconds);

	FSocket* ListenSocket = nullptr;
	FUdpSocketReceiver* SocketReceiver = nullptr;

	FCriticalSection FrameLock;
	alive::FrameOrder Order;
	FImuFrame PendingFrame;
	bool bHasPendingFrame = false;
};
