#include "FinalDemoActor.h"

#include "IMQTTCoreModule.h"
#include "IMQTTClient.h"
#include "MQTTClientMessage.h"
#include "Async/Async.h"

AFinalDemoActor::AFinalDemoActor()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AFinalDemoActor::BeginPlay()
{
	Super::BeginPlay(); // sets AppStartTimeSeconds

	const FMQTTURL Url(BrokerHost, static_cast<uint32>(BrokerPort));
	MqttClient = IMQTTCoreModule::Get().GetOrCreateClient(Url);
	if (!MqttClient.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("AFinalDemoActor: failed to create MQTT client for %s:%d"), *BrokerHost, BrokerPort);
		return;
	}

	MqttClient->OnConnect().AddUObject(this, &AFinalDemoActor::HandleConnect);
	MqttClient->Connect();
}

void AFinalDemoActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (MqttClient.IsValid())
	{
		MqttClient->Disconnect();
		MqttClient.Reset();
	}

	Super::EndPlay(EndPlayReason);
}

void AFinalDemoActor::HandleConnect(EMQTTConnectReturnCode ReturnCode)
{
	// Fires on the MQTT plugin's connection thread; hop to the game thread
	// before touching actor state.
	const bool bAccepted = (ReturnCode == EMQTTConnectReturnCode::Accepted);
	TWeakObjectPtr<AFinalDemoActor> WeakThis(this);

	AsyncTask(ENamedThreads::GameThread, [WeakThis, bAccepted]()
	{
		AFinalDemoActor* StrongThis = WeakThis.Get();
		if (!StrongThis)
		{
			return;
		}

		StrongThis->ApplyConnected(bAccepted);

		if (!bAccepted)
		{
			UE_LOG(LogTemp, Error, TEXT("AFinalDemoActor: MQTT connect rejected"));
			return;
		}

		if (StrongThis->MqttClient.IsValid())
		{
			// See AliveBiometricsActor::HandleConnect for why this doesn't use
			// IMQTTClient's templated Subscribe(Topic, Callable, QoS) overload
			// (its .Next() continuation captures by reference off a parameter
			// that's already dangling by the time it runs).
			StrongThis->MqttClient->Subscribe({MakeTuple(StrongThis->BiometricsTopic, EMQTTQualityOfService::Once)})
				.Next([WeakThis](const TArray<FMQTTSubscribeResult>& Results)
				{
					AFinalDemoActor* Self = WeakThis.Get();
					if (!Self || Results.Num() == 0 || !Results[0].Subscription.IsValid())
					{
						return;
					}

					Results[0].Subscription->OnSubscriptionMessage().AddLambda(
						[WeakThis](const FMQTTClientMessage& Message)
						{
							if (AFinalDemoActor* Inner = WeakThis.Get())
							{
								Inner->HandleBiometricsMessage(Message);
							}
						});
				});
		}

		UE_LOG(LogTemp, Log, TEXT("AFinalDemoActor: connected to %s:%d, subscribed to %s"),
			*StrongThis->BrokerHost, StrongThis->BrokerPort, *StrongThis->BiometricsTopic);
	});
}

void AFinalDemoActor::HandleBiometricsMessage(const FMQTTClientMessage& Message)
{
	FAliveBiometricFrame Frame;
	if (AliveProto::DecodeBiometricFrame(Message.Payload, Frame))
	{
		FScopeLock Lock(&FrameLock);
		PendingFrame = Frame;
		ReceivedAt = FPlatformTime::Seconds();
	}
}

void AFinalDemoActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	TOptional<FAliveBiometricFrame> Frame;
	{
		FScopeLock Lock(&FrameLock);
		if (FPlatformTime::Seconds() - ReceivedAt <= InputTimeoutSeconds)
		{
			Frame = PendingFrame;
		}
		PendingFrame.Reset();
	}
	if (Frame.IsSet()) ApplyBiometricFrame(Frame.GetValue());
}

void AFinalDemoActor::ApplyConnected(bool bConnected)
{
	bIsConnected = bConnected;
}

void AFinalDemoActor::ApplyBiometricFrame(const FAliveBiometricFrame& Frame)
{
	LastFrame = Frame;

	if (Frame.bImuValid && FMath::IsFinite(Frame.ImuRoll) && FMath::IsFinite(Frame.ImuPitch)
		&& FMath::IsFinite(Frame.ImuYaw))
	{
		alive::BiometricSample Sample;
		Sample.imu_valid = true;
		Sample.imu_roll = Frame.ImuRoll;
		Sample.imu_pitch = Frame.ImuPitch;
		Sample.imu_yaw = Frame.ImuYaw;
		Sample.hr_valid = Frame.bHrValid;
		Sample.gsr_valid = Frame.bGsrValid;
		Sample.hr_bpm = Frame.HrBpm;
		Sample.gsr_conductance = Frame.GsrConductance;
		const double Elapsed = FPlatformTime::Seconds() - AppStartTimeSeconds;
		Adaptive.Receive(Sample, static_cast<uint32>(Elapsed * 1000.0));
		ApplyTiltDegrees(Frame.ImuRoll, Frame.ImuPitch, Frame.ImuYaw, Frame.TimestampMs);
	}
	else
	{
		ClearInput();
	}

	OnBiometricFrameReceived.Broadcast(Frame);
}

void AFinalDemoActor::SendHapticCommand(int32 EventId, int32 Intensity, int32 DurationMs)
{
	if (!MqttClient.IsValid() || !bIsConnected)
	{
		UE_LOG(LogTemp, Warning, TEXT("AFinalDemoActor: SendHapticCommand called while not connected"));
		return;
	}

	const TArray<uint8> Payload = AliveProto::EncodeHapticCommand(
		static_cast<uint32>(EventId), static_cast<uint32>(Intensity), static_cast<uint32>(DurationMs));

	MqttClient->Publish(HapticsTopic, Payload, EMQTTQualityOfService::AtLeastOnce);
}
