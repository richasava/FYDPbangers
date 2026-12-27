#pragma once

#include "CoreMinimal.h"
#include "TiltPlatformActorBase.h"
#include "AliveProto.h"
#include "MQTTShared.h"
#include "MQTTProtocol.h"
#include "FinalDemoActor.generated.h"

class IMQTTClient;
struct FMQTTClientMessage;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnFinalDemoFrameReceived, const FAliveBiometricFrame&, Frame);

// Same walkable/tiltable platform as AImuVisualizerActor, but driven by live
// alive.BiometricFrame protobuf frames over MQTT (Mosquitto broker) instead
// of the offline UDP simulator -- this is the real-hardware/WCL path. See
// AliveBiometricsActor for the original (non-platform) MQTT consumer this
// connection logic is based on.
UCLASS()
class ALIVEGAME_API AFinalDemoActor : public ATiltPlatformActorBase
{
	GENERATED_BODY()

public:
	AFinalDemoActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// Defaulted to localhost for testing against sensor_sim/fake_mqtt_biometrics_sender.py
	// and a local `mosquitto` broker -- point this at the real hardware
	// broker's LAN IP (e.g. 10.120.6.136) once testing against actual WCL hardware.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Network")
	FString BrokerHost = TEXT("127.0.0.1");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Network")
	int32 BrokerPort = 1883;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Network")
	FString BiometricsTopic = TEXT("alive/biometrics");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Network")
	FString HapticsTopic = TEXT("alive/haptics");

	UPROPERTY(BlueprintReadOnly, Category = "ALIVE|Network")
	bool bIsConnected = false;

	UPROPERTY(BlueprintReadOnly, Category = "ALIVE|Telemetry")
	FAliveBiometricFrame LastFrame;

	UPROPERTY(BlueprintAssignable, Category = "ALIVE|Telemetry")
	FOnFinalDemoFrameReceived OnBiometricFrameReceived;

	// Encodes and publishes an alive.HapticCommand to HapticsTopic (QoS 1,
	// matching the "at least once" contract in alive.proto).
	UFUNCTION(BlueprintCallable, Category = "ALIVE|Network")
	void SendHapticCommand(int32 EventId, int32 Intensity, int32 DurationMs);

private:
	// Coalesce continuous poses while the game thread is busy.
	FCriticalSection FrameLock;
	TOptional<FAliveBiometricFrame> PendingFrame;
	alive::FrameOrder Order;
	double NextConnect = 0.;
	double NextSubscribe = 0.;
	uint32 Session = 0;
	bool bSubscribed = false;

	void HandleBiometricsMessage(const FMQTTClientMessage& Message);
	void MaintainLink(double Now);
	void ApplyBiometricFrame(const FAliveBiometricFrame& Frame);

	// Uses the plugin's plain C++ interface (IMQTTCoreModule/IMQTTClient)
	// rather than its UMQTTClientObject Blueprint wrapper: in this engine
	// version UMQTTClientObject/UMQTTSubscriptionObject are declared without
	// the MQTTCORE_API export macro, so their methods link fine when called
	// from Blueprint (reflection-based dispatch) but fail to link when
	// called directly from another C++ module's dylib, as this one is.
	TSharedPtr<IMQTTClient, ESPMode::ThreadSafe> MqttClient;
};
