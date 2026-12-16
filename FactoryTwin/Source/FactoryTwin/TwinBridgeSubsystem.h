// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "FactoryTypes.h"
#include "TwinBridgeSubsystem.generated.h"

class FSocket;
class FJsonObject;
class UFactoryStateSubsystem;

// 중계 끊김 상태가 바뀌었을 때 (true = 끊김, false = 다시 받는 중)
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnRelayLostChanged, bool, bLost);

// 실습 07: 트윈 PC의 중계 프로그램(웹캠 좌표 + MQTT 중계)이 UDP로 보내는 한 줄 JSON을 받는다.
//   cam  10Hz  {"t":"cam","seq":1204,"x":412.5,"y":233.0,"yaw":87.2,"ok":1}   → 저장소 ApplyAgvPose
//   pose  5Hz  {"t":"pose","seq":123,"mode":"AUTO","mv":1,"wa":2,"to":"P3","batV":11.4,"batLv":4} → ApplyAgvUpdate
//   hb    1Hz  {"t":"hb","cam":1,"mqtt":1}   중계 자체가 살아 있는지
//   cmd        {"t":"cmd","re":8,"ok":0,"why":"AGV_MOVING"}   (목요일 요청 실습에서 씀. 오늘은 로그만)
// - 스레드를 따로 두지 않고 게임 스레드에서 매 프레임 소켓에 쌓인 것을 모두 읽는다 (10Hz면 충분)
// - seq가 이전보다 작으면 늦게 온 데이터그램이라 버린다 (크게 작아지면 중계가 다시 켜진 것으로 봄)
// - 중계가 살아 있고 pose를 받은 적이 있으면 AGV의 움직임·목적지·wa·mode·배터리·연결은 pose가 주인이다.
//   /state(FactoryApiSubsystem)와 Mock은 그동안 AGV의 그 값들을 덮어쓰지 않는다
// 설정은 Config/DefaultGame.ini 의 [/Script/FactoryTwin.TwinBridgeSubsystem]
UCLASS(Config = Game)
class FACTORYTWIN_API UTwinBridgeSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// True면 UDP를 연다. False면 지금까지처럼 (웹캠 없이 정지 지점 사이를 추정해서 그림)
	UPROPERTY(Config, EditAnywhere, Category = "Twin|Bridge")
	bool bEnabled = false;

	// 중계 → 언리얼. 중계 설정 파일의 udp_port_out 과 같은 값
	UPROPERTY(Config, EditAnywhere, Category = "Twin|Bridge")
	FString ListenAddress = TEXT("127.0.0.1");

	UPROPERTY(Config, EditAnywhere, Category = "Twin|Bridge")
	int32 ListenPort = 47800;

	// 언리얼 → 중계(relay_mqtt.py). 버튼 요청을 보내는 포트
	UPROPERTY(Config, EditAnywhere, Category = "Twin|Bridge")
	int32 RequestPort = 47801;

	// cam · pose 에는 AGV 이름이 없으므로 받은 값은 이 AGV에 넣는다 (AGV는 한 대)
	UPROPERTY(Config, EditAnywhere, Category = "Twin|Bridge")
	FName AgvId = TEXT("AGV-001");

	// ---- 맵 mm → 배치도 cm (정할 것 3. 실물 맵을 받으면 숫자만 고침) ----
	// 웹캠 맵 원점(기준 마커 id 0 모서리)이 배치도에서 어디인지 (cm)
	UPROPERTY(Config, EditAnywhere, Category = "Twin|Bridge|Map")
	FVector2D MapOriginLayoutCm = FVector2D(0.0, 139.0);

	// 맵 1mm가 배치도에서 몇 cm인지. 1000mm 맵 = 142cm 배치도로 가정하면 0.142
	UPROPERTY(Config, EditAnywhere, Category = "Twin|Bridge|Map")
	float LayoutCmPerMm = 0.142f;

	// 웹캠 맵은 y가 위쪽, 배치도는 y가 아래쪽이면 True (y와 yaw 방향을 뒤집음)
	UPROPERTY(Config, EditAnywhere, Category = "Twin|Bridge|Map")
	bool bMapYUp = true;

	// 3D AGV 방향이 실제와 일정하게 어긋나면 여기서 더함 (도)
	UPROPERTY(Config, EditAnywhere, Category = "Twin|Bridge|Map")
	float YawOffsetDeg = 0.0f;

	// ---- 끊김 판정 (v0.2 6절) ----
	// 어떤 데이터그램도 이만큼 없으면 "중계 끊김"
	UPROPERTY(Config, EditAnywhere, Category = "Twin|Bridge")
	float RelayLostSeconds = 2.0f;

	// pose가 이만큼 없으면 이동 표시를 멈춤
	UPROPERTY(Config, EditAnywhere, Category = "Twin|Bridge")
	float PoseStopSeconds = 0.6f;

	// 중계는 살아 있는데 pose가 이만큼 없으면 "AGV 끊김"
	UPROPERTY(Config, EditAnywhere, Category = "Twin|Bridge")
	float PoseLostSeconds = 2.0f;

	UFUNCTION(BlueprintPure, Category = "Twin|Bridge")
	bool IsEnabled() const { return bEnabled; }

	// 소켓을 열었는지 (포트가 이미 쓰이고 있으면 false)
	UFUNCTION(BlueprintPure, Category = "Twin|Bridge")
	bool IsListening() const { return Socket != nullptr; }

	// 마지막 데이터그램에서 2초가 지났으면 true (받은 적 없으면 시작 후 2초부터 true)
	UFUNCTION(BlueprintPure, Category = "Twin|Bridge")
	bool IsRelayLost() const { return bRelayLost; }

	UFUNCTION(BlueprintPure, Category = "Twin|Bridge")
	bool HasEverReceived() const { return LastPacketSeconds > 0.0; }

	UFUNCTION(BlueprintPure, Category = "Twin|Bridge")
	double GetLastPacketSeconds() const { return LastPacketSeconds; }

	// 중계 hb의 cam 값 (웹캠을 열었는지). hb를 받은 적 없으면 true로 봄
	UFUNCTION(BlueprintPure, Category = "Twin|Bridge")
	bool IsRelayCameraOk() const { return bRelayCameraOk; }

	// 늦게 와서 버린 데이터그램 수 (확인용)
	UFUNCTION(BlueprintPure, Category = "Twin|Bridge")
	int32 GetDroppedLateCount() const { return DroppedLate; }

	// 지금 이 AGV의 실시간 값(움직임·목적지·wa·mode·배터리·연결)을 중계가 넣고 있는지.
	// true면 /state와 Mock은 그 값을 건드리지 않는다
	bool IsAgvLiveFromRelay(FName InAgvId) const;

	// 웹캠 맵 mm → 배치도 cm. AgvActor가 FactoryMap::LayoutToWorld와 함께 씀
	UFUNCTION(BlueprintPure, Category = "Twin|Bridge|Map")
	FVector2D MapMmToLayoutCm(float XMm, float YMm) const;

	// 웹캠 yaw(+x = 0도, 반시계 +) → 배치도 yaw (언리얼 yaw와 같은 방향)
	UFUNCTION(BlueprintPure, Category = "Twin|Bridge|Map")
	float MapYawToLayoutYaw(float YawDeg) const;

	// 반대 방향 (twin.bridge.stops 가 정지 지점의 mm 좌표를 알려 줄 때 씀)
	UFUNCTION(BlueprintPure, Category = "Twin|Bridge|Map")
	FVector2D LayoutCmToMapMm(FVector2D LayoutCm) const;

	UPROPERTY(BlueprintAssignable, Category = "Twin|Bridge")
	FOnRelayLostChanged OnRelayLostChanged;

	// 현장 요청을 중계로 보낸다: {"t":"req","n":1,"k":"STOP"} 또는 {"t":"req","n":2,"k":"GO","to":"P3"}
	// true는 "보냈다"일 뿐이다. 실제 결과는 /state의 mv가 바뀌는 것으로 확인한다
	bool SendRequest(const FString& Kind, const FString& To = TEXT(""));

	static UTwinBridgeSubsystem* Get(const UObject* WorldContextObject);

private:
	FSocket* Socket = nullptr;
	FTSTicker::FDelegateHandle TickerHandle;
	TArray<uint8> Buffer;

	double StartSeconds = 0.0;
	double LastPacketSeconds = 0.0;
	double LastPoseSeconds = 0.0;

	int32 LastCamSeq = -1;
	int32 LastPoseSeq = -1;
	int32 DroppedLate = 0;
	int32 LastRequestN = 0; // 보낸 요청 번호 (Play마다 1부터)

	bool bRelayLost = false;
	bool bRelayCameraOk = true;
	bool bPoseEverReceived = false;
	bool bMotionStoppedByTimeout = false; // 0.6초 규칙으로 이미 멈춤 표시를 했는지
	bool bAgvMarkedLost = false;          // 2초 규칙으로 이미 AGV 끊김을 넣었는지

	// 모르는 값을 받았을 때 로그를 한 번만 남기려고
	TSet<FString> Warned;

	bool Tick(float DeltaTime);
	void ReceiveAll();
	void HandleMessage(const FString& Line);
	void HandleCam(UFactoryStateSubsystem& Store, const TSharedPtr<FJsonObject>& Json);
	void HandlePose(UFactoryStateSubsystem& Store, const TSharedPtr<FJsonObject>& Json);
	void HandleHeartbeat(const TSharedPtr<FJsonObject>& Json);
	void HandleCmdReply(const TSharedPtr<FJsonObject>& Json);
	bool AcceptSeq(int32& LastSeq, const TSharedPtr<FJsonObject>& Json, int32& OutSeq);
	void CheckTimeouts(double Now);
	void SetRelayLost(bool bLost);
	void WarnOnce(const FString& What);
	UFactoryStateSubsystem* GetStore() const;
};
