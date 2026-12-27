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

	// One handler for the actor lifetime. Resubscribing must not stack callbacks.
	MqttClient->OnMessage().AddUObject(this, &AFinalDemoActor::HandleBiometricsMessage);
	MaintainLink(FPlatformTime::Seconds());
}

void AFinalDemoActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	++Session;
	if (MqttClient.IsValid())
	{
		MqttClient->OnMessage().RemoveAll(this);
		MqttClient->Disconnect();
		MqttClient.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

void AFinalDemoActor::MaintainLink(double Now)
{
	if (!MqttClient.IsValid()) return;
	if (!MqttClient->IsConnected())
	{
		if (bIsConnected)
		{
			++Session;
			bIsConnected = bSubscribed = false;
			NextSubscribe = 0.;
			ClearInput();
			FScopeLock Lock(&FrameLock);
			PendingFrame.Reset();
		}
		if (Now >= NextConnect)
		{
			NextConnect = Now + 3.;
			MqttClient->Connect();
		}
		return;
	}
	bIsConnected = true;
	if (bSubscribed || Now < NextSubscribe) return;
	NextSubscribe = Now + 5.;
	const TWeakObjectPtr<AFinalDemoActor> Weak(this);
	MqttClient->Subscribe({MakeTuple(BiometricsTopic, EMQTTQualityOfService::Once)})
		.Next([Weak, Id=Session](const TArray<FMQTTSubscribeResult>& Results)
		{
			const bool OK = Results.Num() == 1 && Results[0].Subscription.IsValid()
				&& Results[0].ReturnCode != EMQTTSubscribeReturnCode::Failure;
			AsyncTask(ENamedThreads::GameThread,[Weak, Id, OK]()
			{
				if (auto* Self = Weak.Get(); Self && Self->Session == Id && OK)
				{
					Self->bSubscribed = true;
					UE_LOG(LogTemp, Display, TEXT("ALIVE subscribed to %s"), *Self->BiometricsTopic);
				}
			});
		});
}

void AFinalDemoActor::HandleBiometricsMessage(const FMQTTClientMessage& Message)
{
	if (Message.bRetain || !Message.Topic.Equals(BiometricsTopic, ESearchCase::CaseSensitive)) return;
	FAliveBiometricFrame Frame;
	if (AliveProto::DecodeBiometricFrame(Message.Payload, Frame))
	{
		FScopeLock Lock(&FrameLock);
		if (Order.Accept(uint32(Frame.Seq), FPlatformTime::Seconds(), InputTimeoutSeconds)) PendingFrame = Frame;
	}
}

void AFinalDemoActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const double Now = FPlatformTime::Seconds();
	MaintainLink(Now);
	TOptional<FAliveBiometricFrame> Frame;
	{
		FScopeLock Lock(&FrameLock);
		if (bIsConnected && Now - Order.received <= InputTimeoutSeconds)
		{
			Frame = PendingFrame;
		}
		PendingFrame.Reset();
	}
	if (Frame.IsSet()) ApplyBiometricFrame(Frame.GetValue());
}

void AFinalDemoActor::ApplyBiometricFrame(const FAliveBiometricFrame& Frame)
{
	LastFrame = Frame;

	LastFrame.bImuValid &= alive::ValidPose(Frame.ImuRoll, Frame.ImuPitch, Frame.ImuYaw);
	if (LastFrame.bImuValid)
	{
		alive::BiometricSample Sample;
		Sample.imu_valid = true;
		Sample.imu_roll = Frame.ImuRoll;
		Sample.imu_pitch = Frame.ImuPitch;
		Sample.imu_yaw = std::remainder(Frame.ImuYaw, 360.f);
		Sample.hr_valid = Frame.bHrValid;
		Sample.gsr_valid = Frame.bGsrValid;
		Sample.hr_bpm = Frame.HrBpm;
		Sample.gsr_conductance = Frame.GsrConductance;
		const double Elapsed = FPlatformTime::Seconds() - AppStartTimeSeconds;
		Adaptive.Receive(Sample, static_cast<uint32>(Elapsed * 1000.0));
		LastFrame.bHrValid = Adaptive.sample.hr_valid;
		LastFrame.bGsrValid = Adaptive.sample.gsr_valid;
		ApplyTiltDegrees(Frame.ImuRoll, Frame.ImuPitch, Sample.imu_yaw, Frame.TimestampMs);
	}
	else
	{
		ClearInput();
	}

	OnBiometricFrameReceived.Broadcast(LastFrame);
}

void AFinalDemoActor::SendHapticCommand(int32 EventId, int32 Intensity, int32 DurationMs)
{
	if (!MqttClient.IsValid() || !MqttClient->IsConnected() || !bInputFresh)
	{
		// A stale link must not queue haptics for later delivery.
		return;
	}

	const TArray<uint8> Payload = AliveProto::EncodeHapticCommand(
		static_cast<uint32>(EventId), static_cast<uint32>(Intensity), static_cast<uint32>(DurationMs));

	MqttClient->Publish(HapticsTopic, Payload, EMQTTQualityOfService::AtLeastOnce);
}
