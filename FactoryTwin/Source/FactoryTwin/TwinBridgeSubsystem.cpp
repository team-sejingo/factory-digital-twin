// Fill out your copyright notice in the Description page of Project Settings.

#include "TwinBridgeSubsystem.h"
#include "Sockets.h"
#include "SocketSubsystem.h"
#include "Common/UdpSocketBuilder.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "Interfaces/IPv4/IPv4Endpoint.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "FactoryStateSubsystem.h"
#include "FactoryMap.h"

// 실습 07: 정지 지점이 웹캠 맵에서 몇 mm인지 알려 준다 (Play 중 ` 키 → twin.bridge.stops)
// 기준 마커를 놓거나 MapOriginLayoutCm · LayoutCmPerMm 를 맞출 때 씀
static FAutoConsoleCommandWithWorld GTwinBridgeStopsCommand(
	TEXT("twin.bridge.stops"),
	TEXT("정지 지점 6곳의 웹캠 맵 좌표(mm)를 Output Log에 적음 (DefaultGame.ini의 맵 설정 기준)"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		const UTwinBridgeSubsystem* Bridge = UTwinBridgeSubsystem::Get(World);
		const AFactoryMap* Map = World
			? Cast<AFactoryMap>(UGameplayStatics::GetActorOfClass(World, AFactoryMap::StaticClass()))
			: nullptr;
		if (!Bridge || !Map)
		{
			UE_LOG(LogTemp, Warning, TEXT("[TwinBridge] Play 중에, FactoryMap이 있는 레벨에서 실행하세요"));
			return;
		}

		for (const TCHAR* Id : { TEXT("LOAD"), TEXT("P1"), TEXT("P2"), TEXT("P3"), TEXT("P4"), TEXT("INSP") })
		{
			if (!Map->HasStop(Id))
			{
				continue;
			}
			const FVector2D Layout = Map->WorldToLayout(Map->GetStopLocation(Id));
			const FVector2D Mm = Bridge->LayoutCmToMapMm(Layout);
			UE_LOG(LogTemp, Display, TEXT("[TwinBridge] %-4s 배치도 (%.1f, %.1f) cm → 웹캠 맵 x %.0f · y %.0f mm"),
				Id, Layout.X, Layout.Y, Mm.X, Mm.Y);
		}
	}));

// ---------------- 글자 → 언리얼 값 ----------------
namespace
{
	// 한 번에 읽는 데이터그램 크기. 규격상 한 줄은 150바이트 안쪽
	constexpr int32 MaxDatagramBytes = 2048;

	// seq가 이만큼 넘게 작아지면 늦게 온 것이 아니라 중계가 다시 켜진 것으로 본다
	constexpr int32 SeqRestartGap = 100;

	bool ParseMode(const FString& Text, EAgvMode& Out)
	{
		if (Text == TEXT("AUTO"))   { Out = EAgvMode::Auto;   return true; }
		if (Text == TEXT("MANUAL")) { Out = EAgvMode::Manual; return true; }
		return false;
	}
}

// ---------------- 생명 주기 ----------------

UTwinBridgeSubsystem* UTwinBridgeSubsystem::Get(const UObject* WorldContextObject)
{
	const UGameInstance* GameInstance = UGameplayStatics::GetGameInstance(WorldContextObject);
	return GameInstance ? GameInstance->GetSubsystem<UTwinBridgeSubsystem>() : nullptr;
}

UFactoryStateSubsystem* UTwinBridgeSubsystem::GetStore() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UFactoryStateSubsystem>() : nullptr;
}

void UTwinBridgeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	// 저장소가 먼저 만들어져 있어야 받은 값을 넣을 수 있음
	Collection.InitializeDependency<UFactoryStateSubsystem>();
	Super::Initialize(Collection);

	if (!bEnabled)
	{
		UE_LOG(LogTemp, Display, TEXT("[TwinBridge] 꺼짐 (DefaultGame.ini bEnabled=False) · AGV는 정지 지점 사이를 추정해서 그립니다"));
		return;
	}

	FIPv4Address Address;
	if (!FIPv4Address::Parse(ListenAddress, Address))
	{
		UE_LOG(LogTemp, Error, TEXT("[TwinBridge] ListenAddress를 읽지 못함: %s"), *ListenAddress);
		return;
	}

	// 논블로킹: 읽을 것이 없으면 바로 돌아온다 (게임 스레드가 멈추지 않음)
	Socket = FUdpSocketBuilder(TEXT("TwinBridge"))
		.AsNonBlocking()
		.BoundToEndpoint(FIPv4Endpoint(Address, ListenPort))
		.WithReceiveBufferSize(64 * 1024)
		.Build();

	if (!Socket)
	{
		UE_LOG(LogTemp, Error, TEXT("[TwinBridge] UDP %s:%d 을 열지 못함 (다른 프로그램이 쓰는 중?)"), *ListenAddress, ListenPort);
		return;
	}

	Buffer.SetNumUninitialized(MaxDatagramBytes);
	StartSeconds = FPlatformTime::Seconds();

	// 간격 0 = 매 프레임. 쌓인 데이터그램을 모두 읽고 끊김을 확인
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UTwinBridgeSubsystem::Tick), 0.0f);

	UE_LOG(LogTemp, Display, TEXT("[TwinBridge] 켜짐 · UDP %s:%d 에서 cam · pose · hb 를 받습니다"), *ListenAddress, ListenPort);
}

void UTwinBridgeSubsystem::Deinitialize()
{
	FTSTicker::RemoveTicker(TickerHandle);

	if (Socket)
	{
		// Play를 끝내면 포트를 돌려준다. 안 닫으면 다음 Play에서 같은 포트를 못 엶
		Socket->Close();
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);
		Socket = nullptr;
	}

	Super::Deinitialize();
}

// ---------------- 주기 ----------------

bool UTwinBridgeSubsystem::Tick(float DeltaTime)
{
	ReceiveAll();
	CheckTimeouts(FPlatformTime::Seconds());
	return true; // 계속
}

void UTwinBridgeSubsystem::ReceiveAll()
{
	if (!Socket)
	{
		return;
	}

	// 한 프레임에 너무 많이 읽지 않게 상한을 둔다 (보통 한 프레임에 0~2개)
	uint32 Pending = 0;
	for (int32 Count = 0; Count < 200 && Socket->HasPendingData(Pending); ++Count)
	{
		int32 Read = 0;
		if (!Socket->Recv(Buffer.GetData(), Buffer.Num(), Read) || Read <= 0)
		{
			break;
		}

		// 데이터그램 하나 = JSON 한 줄 (UTF-8)
		const auto Converted = StringCast<TCHAR>(reinterpret_cast<const UTF8CHAR*>(Buffer.GetData()), Read);
		HandleMessage(FString(Converted.Length(), Converted.Get()));
	}
}

void UTwinBridgeSubsystem::HandleMessage(const FString& Line)
{
	TSharedPtr<FJsonObject> Json;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Line);
	if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
	{
		WarnOnce(TEXT("JSON이 아닌 데이터그램"));
		return;
	}

	// 무엇이든 받으면 중계는 살아 있는 것
	LastPacketSeconds = FPlatformTime::Seconds();
	SetRelayLost(false);

	UFactoryStateSubsystem* Store = GetStore();
	if (!Store)
	{
		return;
	}

	FString Type;
	Json->TryGetStringField(TEXT("t"), Type);

	if (Type == TEXT("cam"))       { HandleCam(*Store, Json); }
	else if (Type == TEXT("pose")) { HandlePose(*Store, Json); }
	else if (Type == TEXT("hb"))   { HandleHeartbeat(Json); }
	else if (Type == TEXT("cmd"))  { HandleCmdReply(Json); }
	else                           { WarnOnce(FString::Printf(TEXT("t=%s"), *Type)); }
}

bool UTwinBridgeSubsystem::AcceptSeq(int32& LastSeq, const TSharedPtr<FJsonObject>& Json, int32& OutSeq)
{
	double Seq = -1.0;
	if (!Json->TryGetNumberField(TEXT("seq"), Seq))
	{
		OutSeq = 0;
		return true; // seq가 없으면 순서를 따지지 않음
	}
	OutSeq = static_cast<int32>(Seq);

	// 이전보다 작거나 같으면 늦게 온 것 (UDP는 순서가 바뀔 수 있음)
	if (LastSeq >= 0 && OutSeq <= LastSeq && LastSeq - OutSeq < SeqRestartGap)
	{
		++DroppedLate;
		return false;
	}
	LastSeq = OutSeq;
	return true;
}

void UTwinBridgeSubsystem::HandleCam(UFactoryStateSubsystem& Store, const TSharedPtr<FJsonObject>& Json)
{
	FAgvPose Pose;
	Pose.AgvId = AgvId;
	if (!AcceptSeq(LastCamSeq, Json, Pose.Seq))
	{
		return;
	}

	double X = 0.0, Y = 0.0, Yaw = 0.0, Ok = 0.0;
	const bool bHasXY = Json->TryGetNumberField(TEXT("x"), X) && Json->TryGetNumberField(TEXT("y"), Y);
	Json->TryGetNumberField(TEXT("yaw"), Yaw);
	Json->TryGetNumberField(TEXT("ok"), Ok);

	// ok:0이거나 좌표가 없으면 "이번엔 못 봄". 저장소가 마지막 위치를 그대로 둔다
	Pose.bValid = bHasXY && Ok >= 1.0;
	Pose.XMm = static_cast<float>(X);
	Pose.YMm = static_cast<float>(Y);
	Pose.YawDeg = static_cast<float>(Yaw);

	Store.ApplyAgvPose(Pose); // 10Hz. 일반 방송이 아니라 OnAgvPoseChanged로만 나감
}

void UTwinBridgeSubsystem::HandlePose(UFactoryStateSubsystem& Store, const TSharedPtr<FJsonObject>& Json)
{
	int32 Seq = 0;
	if (!AcceptSeq(LastPoseSeq, Json, Seq))
	{
		return;
	}

	// 저장된 값에서 시작해 pose가 주는 필드만 덮는다 (at·적재 차체는 /state 몫이라 그대로)
	FAgvState Update;
	Store.GetAgvState(AgvId, Update);
	Update.AgvId = AgvId;

	double Number = 0.0;
	if (Json->TryGetNumberField(TEXT("mv"), Number))
	{
		Update.Motion = Number >= 1.0 ? EAgvMotion::Moving : EAgvMotion::Stopped;
	}

	FString To;
	if (Json->TryGetStringField(TEXT("to"), To) && !To.IsEmpty())
	{
		Update.NextStationId = FName(*To);
	}

	// wa · mode · 배터리는 null이면 '모름'으로 (0이나 이전 값으로 채우지 않음, v0.2)
	Update.WaitAt = Json->TryGetNumberField(TEXT("wa"), Number) ? static_cast<int32>(Number) : -1;

	FString ModeText;
	Update.Mode = EAgvMode::Unknown;
	if (Json->TryGetStringField(TEXT("mode"), ModeText) && !ParseMode(ModeText, Update.Mode))
	{
		WarnOnce(FString::Printf(TEXT("mode=%s"), *ModeText));
	}

	Update.BatteryVolt = Json->TryGetNumberField(TEXT("batV"), Number) ? static_cast<float>(Number) : 0.0f;
	Update.BatteryLevel = Json->TryGetNumberField(TEXT("batLv"), Number) ? FMath::Clamp(static_cast<int32>(Number), 0, 5) : 0;

	Update.Source = EDataSource::Observed;
	Update.SourceLink = EDataFreshness::Online; // pose가 왔다 = AGV가 살아 있다
	Update.LastReceivedSeconds = 0.0;           // 0 = 지금 받음 (저장소가 적음)

	if (!bPoseEverReceived)
	{
		UE_LOG(LogTemp, Display, TEXT("[TwinBridge] %s pose 받음 · 이제 AGV 움직임·배터리는 중계 값을 씁니다"), *AgvId.ToString());
	}
	else if (bAgvMarkedLost)
	{
		UE_LOG(LogTemp, Display, TEXT("[TwinBridge] %s pose 다시 받음"), *AgvId.ToString());
	}

	bPoseEverReceived = true;
	bMotionStoppedByTimeout = false;
	bAgvMarkedLost = false;
	LastPoseSeconds = FPlatformTime::Seconds();

	Store.ApplyAgvUpdate(Update); // 05의 "같은 값이면 방송하지 않기"가 5Hz 중 대부분을 건너뜀
}

void UTwinBridgeSubsystem::HandleHeartbeat(const TSharedPtr<FJsonObject>& Json)
{
	double Cam = 1.0;
	Json->TryGetNumberField(TEXT("cam"), Cam);
	const bool bCamOk = Cam >= 1.0;

	if (bCamOk != bRelayCameraOk)
	{
		UE_LOG(LogTemp, Warning, TEXT("[TwinBridge] 중계 알림: 웹캠 %s"), bCamOk ? TEXT("다시 켜짐") : TEXT("꺼짐"));
	}
	bRelayCameraOk = bCamOk;
}

void UTwinBridgeSubsystem::HandleCmdReply(const TSharedPtr<FJsonObject>& Json)
{
	// 목요일: 트윈이 보낸 요청(req)의 답. 오늘은 받았다는 것만 남긴다
	double Re = 0.0, Ok = 0.0;
	FString Why;
	Json->TryGetNumberField(TEXT("re"), Re);
	Json->TryGetNumberField(TEXT("ok"), Ok);
	Json->TryGetStringField(TEXT("why"), Why);
	UE_LOG(LogTemp, Display, TEXT("[TwinBridge] 요청 답 re=%d ok=%d %s"),
		static_cast<int32>(Re), static_cast<int32>(Ok), *Why);
}

// ---------------- 요청 보내기 ----------------

bool UTwinBridgeSubsystem::SendRequest(const FString& Kind, const FString& To)
{
	if (!Socket)
	{
		return false;
	}

	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("t"), TEXT("req"));
	Json->SetNumberField(TEXT("n"), ++LastRequestN);
	Json->SetStringField(TEXT("k"), Kind);
	if (!To.IsEmpty())
	{
		Json->SetStringField(TEXT("to"), To);
	}

	FString Line;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Line);
	if (!FJsonSerializer::Serialize(Json, Writer))
	{
		return false;
	}

	const FTCHARToUTF8 Utf8(*Line);
	const FIPv4Endpoint Dest(FIPv4Address(127, 0, 0, 1), static_cast<uint16>(RequestPort));
	int32 Sent = 0;
	return Socket->SendTo(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length(), Sent, *Dest.ToInternetAddr())
		&& Sent == Utf8.Length();
}

// ---------------- 끊김 ----------------

void UTwinBridgeSubsystem::CheckTimeouts(double Now)
{
	// 받은 적이 있으면 마지막 데이터그램부터, 없으면 시작부터 잰다
	const double Since = (LastPacketSeconds > 0.0) ? LastPacketSeconds : StartSeconds;
	SetRelayLost(Now - Since >= RelayLostSeconds);

	// 중계가 죽었으면 AGV 값의 주인이 /state로 돌아가므로 여기서 손대지 않음
	if (!bPoseEverReceived || bRelayLost)
	{
		return;
	}

	// pose가 제때 오고 있거나, 이미 할 일을 다 했으면 매 프레임 저장소를 읽지 않음
	const double PoseAge = Now - LastPoseSeconds;
	if (PoseAge < PoseStopSeconds || (bMotionStoppedByTimeout && bAgvMarkedLost))
	{
		return;
	}

	UFactoryStateSubsystem* Store = GetStore();
	FAgvState Update;
	if (!Store || !Store->GetAgvState(AgvId, Update))
	{
		return;
	}

	// 0.6초: 이동 표시를 멈춤 (움직이는 중인지 모르므로 "움직인다"고 계속 보여 주지 않음)
	if (PoseAge >= PoseStopSeconds && !bMotionStoppedByTimeout)
	{
		bMotionStoppedByTimeout = true;
		if (Update.Motion == EAgvMotion::Moving)
		{
			Update.Motion = EAgvMotion::Stopped;
			Update.LastReceivedSeconds = LastPoseSeconds; // 받은 시각은 마지막 pose 그대로
			Store->ApplyAgvUpdate(Update);
		}
	}

	// 2초: AGV 끊김. 단, 중계가 1초 안에 다른 것(cam·hb)을 보내고 있을 때만
	// (중계째 죽은 경우를 AGV 끊김으로 잘못 적지 않게)
	if (PoseAge >= PoseLostSeconds && !bAgvMarkedLost && Now - LastPacketSeconds < 1.0)
	{
		bAgvMarkedLost = true;
		Update.SourceLink = EDataFreshness::Offline;
		Update.LastReceivedSeconds = LastPoseSeconds;
		Store->ApplyAgvUpdate(Update);
		UE_LOG(LogTemp, Warning, TEXT("[TwinBridge] %s 끊김 (중계는 살아 있는데 pose가 %.1f초 없음)"),
			*AgvId.ToString(), PoseLostSeconds);
	}
}

void UTwinBridgeSubsystem::SetRelayLost(bool bLost)
{
	if (bRelayLost == bLost)
	{
		return;
	}
	bRelayLost = bLost;

	if (bLost)
	{
		UE_LOG(LogTemp, Warning, TEXT("[TwinBridge] 중계 끊김 (%.1f초 동안 데이터그램 없음)"), RelayLostSeconds);
		// 중계가 다시 켜지면 seq가 1부터 다시 시작하므로 지난 번호를 잊는다
		LastCamSeq = -1;
		LastPoseSeq = -1;
		bRelayCameraOk = true;
	}
	else
	{
		UE_LOG(LogTemp, Display, TEXT("[TwinBridge] 중계에서 받는 중"));
	}
	OnRelayLostChanged.Broadcast(bLost);
}

void UTwinBridgeSubsystem::WarnOnce(const FString& What)
{
	if (!Warned.Contains(What))
	{
		Warned.Add(What);
		UE_LOG(LogTemp, Warning, TEXT("[TwinBridge] 모르는 값: %s (무시함)"), *What);
	}
}

// ---------------- 주인 · 좌표 ----------------

bool UTwinBridgeSubsystem::IsAgvLiveFromRelay(FName InAgvId) const
{
	return Socket != nullptr && InAgvId == AgvId && bPoseEverReceived && !bRelayLost;
}

FVector2D UTwinBridgeSubsystem::MapMmToLayoutCm(float XMm, float YMm) const
{
	const double X = MapOriginLayoutCm.X + XMm * LayoutCmPerMm;
	const double Y = bMapYUp
		? MapOriginLayoutCm.Y - YMm * LayoutCmPerMm
		: MapOriginLayoutCm.Y + YMm * LayoutCmPerMm;
	return FVector2D(X, Y);
}

float UTwinBridgeSubsystem::MapYawToLayoutYaw(float YawDeg) const
{
	// y를 뒤집으면 회전 방향도 뒤집힌다 (반시계 + → 언리얼 위에서 본 시계 +)
	return (bMapYUp ? -YawDeg : YawDeg) + YawOffsetDeg;
}

FVector2D UTwinBridgeSubsystem::LayoutCmToMapMm(FVector2D LayoutCm) const
{
	const double Scale = FMath::Max(LayoutCmPerMm, KINDA_SMALL_NUMBER);
	const double X = (LayoutCm.X - MapOriginLayoutCm.X) / Scale;
	const double Y = bMapYUp
		? (MapOriginLayoutCm.Y - LayoutCm.Y) / Scale
		: (LayoutCm.Y - MapOriginLayoutCm.Y) / Scale;
	return FVector2D(X, Y);
}
