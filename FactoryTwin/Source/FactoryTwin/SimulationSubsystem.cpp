#include "SimulationSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "AgvActor.h"
#include "StationActor.h"
#include "SelectionSubsystem.h"
#include "SimAgvActor.h"
#include "TwinViewLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Camera/CameraActor.h"

namespace
{
	const TArray<FName>& KnownStations()
	{
		static const TArray<FName> Ids = { TEXT("LOAD"), TEXT("P1"), TEXT("P2"), TEXT("P3"), TEXT("P4"), TEXT("INSP") };
		return Ids;
	}

	bool ParseType(const FString& S, ESimSegmentType& Out)
	{
		if (S == TEXT("MOVE"))  { Out = ESimSegmentType::Move;  return true; }
		if (S == TEXT("WAIT"))  { Out = ESimSegmentType::Wait;  return true; }
		if (S == TEXT("BLOCK")) { Out = ESimSegmentType::Block; return true; }
		if (S == TEXT("WORK"))  { Out = ESimSegmentType::Work;  return true; }
		return false;
	}

	// {"P1": 0.27, ...} → TMap. 없는 칸은 건너뜀 (meanBlockTotalSec는 fifo-v1 파일에 없을 수 있음)
	void ReadNumberMap(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, TMap<FName, float>& Out)
	{
		const TSharedPtr<FJsonObject>* Map = nullptr;
		if (!Obj->TryGetObjectField(Field, Map))
		{
			return;
		}
		for (const FName& Id : KnownStations())
		{
			double V = 0.0;
			if ((*Map)->TryGetNumberField(Id.ToString(), V))
			{
				Out.Add(Id, static_cast<float>(V));
			}
		}
	}
}

void USimulationSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &USimulationSubsystem::HandleTick));
}

void USimulationSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
	if (InFlight.IsValid())
	{
		InFlight->OnProcessRequestComplete().Unbind();
		InFlight->CancelRequest();
		InFlight.Reset();
	}
	Super::Deinitialize();
}

USimulationSubsystem* USimulationSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<USimulationSubsystem>() : nullptr;
}

// ---------------- 모드 ----------------

void USimulationSubsystem::SetMode(ETwinViewMode NewMode)
{
	if (NewMode == Mode)
	{
		return;
	}
	Mode = NewMode;
	bPlaying = false;
	++RequestSerial;
    if(InFlight.IsValid())
    {
        InFlight->OnProcessRequestComplete().Unbind();
        InFlight->CancelRequest(); InFlight.Reset(); OnRequestStateChanged.Broadcast(false);
    }

	ApplyModeToWorld();
	OnModeChanged.Broadcast(Mode);
}

void USimulationSubsystem::ApplyModeToWorld()
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	const bool bSim = (Mode == ETwinViewMode::Simulation);

	// 실물 AGV는 숨기기만 한다. 실시간 구독(UDP·/state)은 그대로 살아 있어 복귀하면 최신 값이 보임
	for (TActorIterator<AAgvActor> It(World); It; ++It)
	{
        It->SetActorHiddenInGame(bSim);
        if(bSim) { LiveCollision.FindOrAdd(*It)=It->GetActorEnableCollision(); It->SetActorEnableCollision(false); }
        else if(const bool* Previous=LiveCollision.Find(*It)) It->SetActorEnableCollision(*Previous);
	}

    if(!bSim) LiveCollision.Reset();
    if(bSim)
    {
        AAgvActor* Source=nullptr;
        for(TActorIterator<AAgvActor> It(World);It;++It){Source=*It;break;}
        for(int32 Id=1;Id<=4;++Id)
        {
            bool Found=false;
            for(TActorIterator<ASimAgvActor> It(World);It;++It) if(It->SimAgvId==Id){Found=true;break;}
            if(!Found)
            {
                auto* Actor=World->SpawnActor<ASimAgvActor>();
                if(Actor){Actor->SimAgvId=Id; Actor->CopyAppearance(Source);}
            }
        }
        for(TActorIterator<ACameraActor> It(World);It;++It)
            if(It->GetName().Contains(TEXT("Overview")))
                if(auto* PC=World->GetFirstPlayerController()){PC->SetViewTarget(*It);break;}
    }
	Stations.Reset();
	for (TActorIterator<AStationActor> It(World); It; ++It)
	{
		Stations.Add(*It);
		It->SetSimOverride(bSim); // 끄면 저장소의 실제 값으로 되돌아감
	}

	if (USelectionSubsystem* Selection = GetGameInstance()->GetSubsystem<USelectionSubsystem>())
	{
		Selection->ClearSelection(); // 실물 AGV를 고른 채로 들어가면 상세 패널이 실물 값을 보여 주므로
	}

	if (bSim)
	{
		ApplyStationsAt(TimeSec);
	}
}

// ---------------- 결과 ----------------

bool USimulationSubsystem::LoadReplayFile()
{
    FString Path=FPaths::Combine(FPaths::ProjectSavedDir(),TEXT("Simulation"),TEXT("FactoryTwin_Replay.json"));
    if(!FPaths::FileExists(Path)) Path=FPaths::ProjectContentDir()/TEXT("Simulation/FactoryTwin_Replay.json");
	FString Body;
	if (!FFileHelper::LoadFileToString(Body, *Path))
	{
		OnRequestFailed.Broadcast(FString::Printf(TEXT("파일 없음: %s"), *Path));
		return false;
	}
	FString Error;
	// Old Saved replays use station snapping; use the new bundled continuous replay.
	if(!Body.Contains(TEXT("traffic-v2")))
	{
		const FString Bundled=FPaths::ProjectContentDir()/TEXT("Simulation/FactoryTwin_Replay.json");
		if(!FFileHelper::LoadFileToString(Body,*Bundled)) {OnRequestFailed.Broadcast(TEXT("연속 이동 기본 파일을 찾을 수 없음"));return false;}
	}
	if (!ApplyJson(Body, Error))
	{
		OnRequestFailed.Broadcast(Error);
		return false;
	}
	return true;
}

bool USimulationSubsystem::ApplyJson(const FString& Body, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("JSON을 읽지 못함");
		return false;
	}

	double Version = 0.0;
	if (!Root->TryGetNumberField(TEXT("schemaVersion"), Version) || Version != 1.0)
	{
		OutError = TEXT("schemaVersion이 1이 아님");
		return false;
	}

	double Duration = 3600.0;
    FString ParsedModel;
    if(!Root->TryGetStringField(TEXT("model"),ParsedModel) || (ParsedModel!=TEXT("fifo-v1") && ParsedModel!=TEXT("block-v1") && ParsedModel!=TEXT("traffic-v2")))
    {OutError=TEXT("지원하지 않는 계산 모델");return false;}
    if(!Root->TryGetNumberField(TEXT("durationSec"),Duration) || !FMath::IsFinite(Duration) || Duration<=0 || Duration>14400)
    { OutError=TEXT("durationSec은 0초 초과 14400초 이하이어야 함"); return false; }

	const TArray<TSharedPtr<FJsonValue>>* ResultValues = nullptr;
	if (!Root->TryGetArrayField(TEXT("results"), ResultValues))
	{
		OutError = TEXT("results 없음");
		return false;
	}

	// 다 읽고 검사가 끝난 뒤에만 바꾼다 (중간에 실패하면 이전 결과가 그대로 남음)
	TArray<FSimResult> Parsed;
	TSet<int32> SeenCounts;
	for (const TSharedPtr<FJsonValue>& Value : *ResultValues)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Obj))
		{
			OutError=TEXT("results 항목이 객체가 아님"); return false;
		}

		FSimResult R;
		double Num = 0.0;
        if(!(*Obj)->TryGetNumberField(TEXT("agvCount"),Num) || Num<1 || Num>4 || Num!=FMath::FloorToDouble(Num) || SeenCounts.Contains(static_cast<int32>(Num)))
        {OutError=TEXT("agvCount는 중복 없는 1~4 정수이어야 함");return false;}
        R.AgvCount=static_cast<int32>(Num); SeenCounts.Add(R.AgvCount);
        if(!(*Obj)->TryGetNumberField(TEXT("meanThroughput"),Num) || !FMath::IsFinite(Num) || Num<0)
        {OutError=TEXT("meanThroughput이 잘못됨");return false;} R.Throughput=Num;
        if(!(*Obj)->TryGetNumberField(TEXT("completed"),Num) || !FMath::IsFinite(Num) || Num<0 || Num!=FMath::FloorToDouble(Num))
        {OutError=TEXT("completed가 잘못됨");return false;} R.Completed=static_cast<int32>(Num);
        if((*Obj)->TryGetNumberField(TEXT("meanLapSec"),Num)) R.MeanLapSec=Num;

		ReadNumberMap(*Obj, TEXT("meanUtilization"), R.Utilization);
		ReadNumberMap(*Obj, TEXT("meanWaitTotalSec"), R.WaitTotalSec);
		ReadNumberMap(*Obj, TEXT("meanBlockTotalSec"), R.BlockTotalSec);

		const TArray<TSharedPtr<FJsonValue>>* Segs = nullptr;
		if ((*Obj)->TryGetArrayField(TEXT("timeline"), Segs))
		{
			for (const TSharedPtr<FJsonValue>& SegValue : *Segs)
			{
				const TSharedPtr<FJsonObject>* SegObj = nullptr;
				if (!SegValue.IsValid() || !SegValue->TryGetObject(SegObj))
				{
					OutError=TEXT("timeline 항목이 객체가 아님"); return false;
				}

				FSimSegment S;
				FString TypeText, Text;
                if(!(*SegObj)->TryGetNumberField(TEXT("agvId"),Num) || Num<1 || Num>R.AgvCount || Num!=FMath::FloorToDouble(Num))
                {OutError=TEXT("구간 agvId가 잘못됨");return false;} S.AgvId=Num;
                if(!(*SegObj)->TryGetNumberField(TEXT("startSec"),S.StartSec) || !(*SegObj)->TryGetNumberField(TEXT("endSec"),S.EndSec) || !FMath::IsFinite(S.StartSec) || !FMath::IsFinite(S.EndSec) || S.StartSec<0 || S.StartSec>=Duration)
                {OutError=TEXT("구간 시각이 잘못됨");return false;}
				if (!(*SegObj)->TryGetStringField(TEXT("type"), TypeText) || !ParseType(TypeText, S.Type))
				{
					OutError = FString::Printf(TEXT("알 수 없는 구간 종류: %s"), *TypeText);
					return false;
				}
				if (S.EndSec <= S.StartSec)
				{
					OutError = FString::Printf(TEXT("AGV %d 구간 시각이 거꾸로 (%.0f~%.0f)"), S.AgvId, S.StartSec, S.EndSec);
					return false;
				}
				if (S.Type == ESimSegmentType::Move)
				{
                    if(!(*SegObj)->TryGetStringField(TEXT("from"),Text)) Text.Empty(); S.From=FName(*Text);
                    if(!(*SegObj)->TryGetStringField(TEXT("to"),Text)) Text.Empty(); S.To=FName(*Text);
                    if(!KnownStations().Contains(S.From) || !KnownStations().Contains(S.To))
                    {OutError=TEXT("MOVE 공정 ID가 잘못됨");return false;}
				}
				else
				{
                    if(!(*SegObj)->TryGetStringField(TEXT("stationId"),Text)) Text.Empty(); S.StationId=FName(*Text);
                    if(!KnownStations().Contains(S.StationId)){OutError=TEXT("stationId가 잘못됨");return false;}
				}
                const bool HasStart=(*SegObj)->TryGetNumberField(TEXT("startDistanceCm"),S.StartDistanceCm);
                const bool HasEnd=(*SegObj)->TryGetNumberField(TEXT("endDistanceCm"),S.EndDistanceCm);
                if(HasStart!=HasEnd || (HasStart && (!FMath::IsFinite(S.StartDistanceCm) || !FMath::IsFinite(S.EndDistanceCm) || S.EndDistanceCm<S.StartDistanceCm)))
                {OutError=TEXT("경로 거리 구간이 잘못됨");return false;}
                S.bHasPathDistance=HasStart;
                if(ParsedModel==TEXT("traffic-v2") && !HasStart){OutError=TEXT("연속 이동 경로 거리 누락");return false;}
				R.Timeline.Add(S);
			}
		}
        if(R.Timeline.IsEmpty()){OutError=TEXT("timeline이 비어 있음");return false;}
        R.Timeline.Sort([](const FSimSegment& A,const FSimSegment& B){return A.StartSec<B.StartSec;});
        TMap<int32,double> Ends;
        TMap<int32,double> DistanceEnds;
        for(const auto& S:R.Timeline)
        {
            const double Expected=Ends.FindRef(S.AgvId);
            if(!FMath::IsNearlyEqual(Expected,S.StartSec,0.001)){OutError=TEXT("AGV 구간이 겹치거나 누락됨");return false;}
            Ends.Add(S.AgvId,S.EndSec);
            if(S.bHasPathDistance)
            {
                if(const double* Last=DistanceEnds.Find(S.AgvId); Last && !FMath::IsNearlyEqual(*Last,S.StartDistanceCm,0.001))
                {OutError=TEXT("AGV 경로 위치가 순간이동함");return false;}
                DistanceEnds.Add(S.AgvId,S.EndDistanceCm);
            }
        }
        for(int32 Id=1;Id<=R.AgvCount;++Id) if(!Ends.Contains(Id) || Ends[Id]<Duration)
        {OutError=TEXT("AGV timeline이 관측 종료까지 이어지지 않음");return false;}
		Parsed.Add(MoveTemp(R));
	}

	if (Parsed.Num() == 0)
	{
		OutError = TEXT("결과가 비어 있음");
		return false;
	}

    FString ModelName; Root->TryGetStringField(TEXT("model"),ModelName);
    ResultDescription=FString::Printf(TEXT("계산 조건 · %s · %.0f초\n"),ModelName==TEXT("traffic-v2")?TEXT("차량 간격 반영"):*ModelName,Duration);
    const TSharedPtr<FJsonObject>* Input=nullptr;
    if(Root->TryGetObjectField(TEXT("stationTimes"),Input))
        for(const auto& Id:KnownStations()){double V=0;if((*Input)->TryGetNumberField(Id.ToString(),V)) ResultDescription+=FString::Printf(TEXT("%s %.1f초  "),*UTwinViewLibrary::GetStationName(nullptr,Id).ToString(),V);}
	Results = MoveTemp(Parsed);
	DurationSec = Duration;
	TimeSec = 0.0;
	bPlaying = false;
	if (!Results.ContainsByPredicate([this](const FSimResult& R) { return R.AgvCount == SelectedAgvCount; }))
	{
		SelectedAgvCount = Results[0].AgvCount;
	}
	RebuildIndex();
	OnResultChanged.Broadcast();
	return true;
}

void USimulationSubsystem::SetSelectedAgvCount(int32 Count)
{
    if(Count<1 || Count>4 || (HasResult() && !Results.ContainsByPredicate([Count](const FSimResult& R){return R.AgvCount==Count;}))) return;
	SelectedAgvCount = Count;
	RebuildIndex();
	OnResultChanged.Broadcast();
}

int32 USimulationSubsystem::GetRecommendedAgvCount() const
{
    return RecommendAgvCount(Results);
}
int32 USimulationSubsystem::RecommendAgvCount(const TArray<FSimResult>& Candidates)
{
    float BestOutput=0;int32 Count=0;
    for(const auto& R:Candidates)
    {
        if(R.AgvCount<1 || R.AgvCount>4 || !FMath::IsFinite(R.Throughput) || R.Throughput<=0)continue;
        if(R.Throughput>BestOutput+0.0001f || (FMath::IsNearlyEqual(R.Throughput,BestOutput,0.0001f) && (Count==0 || R.AgvCount<Count)))
        {BestOutput=R.Throughput;Count=R.AgvCount;}
    }
    return Count;
}

bool USimulationSubsystem::GetResultFor(int32 AgvCount, FSimResult& Out) const
{
	if (const FSimResult* Found = Results.FindByPredicate([AgvCount](const FSimResult& R) { return R.AgvCount == AgvCount; }))
	{
		Out = *Found;
		return true;
	}
	return false;
}

void USimulationSubsystem::RebuildIndex()
{
	SelectedByAgv.Reset();
	FSimResult Selected;
	if (!GetResultFor(SelectedAgvCount, Selected))
	{
		return;
	}
	for (const FSimSegment& S : Selected.Timeline)
	{
		SelectedByAgv.FindOrAdd(S.AgvId).Add(S);
	}
	for (TPair<int32, TArray<FSimSegment>>& Pair : SelectedByAgv)
	{
		Pair.Value.Sort([](const FSimSegment& A, const FSimSegment& B) { return A.StartSec < B.StartSec; });
	}
}

// ---------------- 가상 시계 ----------------

void USimulationSubsystem::Play()
{
	if (TimeSec >= DurationSec)
	{
		TimeSec = 0.0; // 끝까지 간 뒤 다시 누르면 처음부터
	}
	bPlaying = HasResult() && Mode==ETwinViewMode::Simulation;
}

void USimulationSubsystem::Seek(double NewTimeSec)
{
	if(!FMath::IsFinite(NewTimeSec)) return;
	TimeSec = FMath::Clamp(NewTimeSec, 0.0, DurationSec);
	if(Mode==ETwinViewMode::Simulation) ApplyStationsAt(TimeSec);
	// 상태를 쌓지 않으므로 되감기에 따로 할 일이 없다. 다음 HandleTick에서 t로 다시 계산됨
}

bool USimulationSubsystem::HandleTick(float DeltaTime)
{
	if (Mode != ETwinViewMode::Simulation)
	{
		return true;
	}
	if (bPlaying)
	{
		TimeSec = FMath::Min(DurationSec, TimeSec + DeltaTime * Speed);
		if (TimeSec >= DurationSec)
		{
			bPlaying = false;
		}
	}
	ApplyStationsAt(TimeSec);
	return true; // false를 돌려주면 ticker에서 빠짐
}

// ---------------- 시각 t의 상태 ----------------

bool USimulationSubsystem::GetAgvSegmentAt(int32 AgvId, double T, FSimSegment& Out, int32& OutQueueIndex) const
{
	OutQueueIndex = 0;
	const TArray<FSimSegment>* Segs = SelectedByAgv.Find(AgvId);
	if (!Segs || Segs->Num() == 0)
	{
		return false;
	}

	// 구간은 수백 개라 앞에서부터 찾아도 충분하다 (느려지면 이진 탐색으로 바꿈)
	const FSimSegment* Found = &Segs->Last(); // 3,600초 뒤: 마지막 구간에 머묾
	for (const FSimSegment& S : *Segs)
	{
		if (S.StartSec <= T && T < S.EndSec)
		{
			Found = &S;
			break;
		}
	}
	Out = *Found;

	if (Out.Type == ESimSegmentType::Wait)
	{
		// 같은 곳을 나보다 먼저 기다리기 시작한 AGV 수 = 줄에서 내 앞에 선 차 수
		for (const TPair<int32, TArray<FSimSegment>>& Pair : SelectedByAgv)
		{
			if (Pair.Key == AgvId) continue;
			for (const FSimSegment& S : Pair.Value)
			{
				const bool bSameQueue = S.Type == ESimSegmentType::Wait && S.StationId == Out.StationId && S.StartSec <= T && T < S.EndSec;
				const bool bAhead = S.StartSec < Out.StartSec || (S.StartSec == Out.StartSec && Pair.Key < AgvId);
				if (bSameQueue && bAhead)
				{
					++OutQueueIndex;
				}
			}
		}
	}
	return true;
}

int32 USimulationSubsystem::CountCompletedAt(double T) const
{
	int32 Count = 0;
	for (const TPair<int32, TArray<FSimSegment>>& Pair : SelectedByAgv)
	{
		for (const FSimSegment& S : Pair.Value)
		{
			if (S.Type == ESimSegmentType::Work && S.StationId == TEXT("INSP") && S.EndSec <= T)
			{
				++Count;
			}
		}
	}
	return Count;
}

EOperationState USimulationSubsystem::GetStationOperationAt(FName StationId, double T) const
{
	bool bBlocked = false;
	for (const TPair<int32, TArray<FSimSegment>>& Pair : SelectedByAgv)
	{
		for (const FSimSegment& S : Pair.Value)
		{
			if (S.StationId != StationId || T < S.StartSec || T >= S.EndSec) continue;
			if (S.Type == ESimSegmentType::Work)  return EOperationState::Working;
			if (S.Type == ESimSegmentType::Block) bBlocked = true;
		}
	}
	// 작업은 끝났는데 AGV가 못 떠남 → DONE으로 보여 준다 (램프는 노랑 깜빡임)
	return bBlocked ? EOperationState::Complete : EOperationState::Idle;
}

void USimulationSubsystem::ApplyStationsAt(double T)
{
	for (AStationActor* Station : Stations)
	{
		if (IsValid(Station))
		{
			Station->ApplySimOperation(GetStationOperationAt(Station->StationId, T));
		}
	}
}

// ---------------- 계산 서버 요청 ----------------

void USimulationSubsystem::RequestRun(const TMap<FName, float>& StationTimes, float TravelSec, FName Model)
{
    if(Mode!=ETwinViewMode::Simulation || InFlight.IsValid()) return;
    if(!FMath::IsFinite(TravelSec) || TravelSec<=0 || StationTimes.Num()!=6 || (Model!=TEXT("fifo-v1") && Model!=TEXT("block-v1") && Model!=TEXT("traffic-v2")))
    {OnRequestFailed.Broadcast(TEXT("모델과 이동 시간을 확인하세요"));return;}
    for(const auto& Id:KnownStations())
    {const float* T=StationTimes.Find(Id);if(!T || !FMath::IsFinite(*T) || *T<=0){OnRequestFailed.Broadcast(TEXT("작업 시간은 양수이어야 함"));return;}}

	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("schemaVersion"), 1);
	Root->SetStringField(TEXT("model"), Model.ToString());
	TArray<TSharedPtr<FJsonValue>> Counts;
	for (int32 N = 1; N <= 4; ++N)
	{
		Counts.Add(MakeShared<FJsonValueNumber>(N));
	}
	Root->SetArrayField(TEXT("agvCounts"), Counts);
	Root->SetNumberField(TEXT("durationSec"), 3600);
	Root->SetNumberField(TEXT("repeatCount"), 1);
	TSharedRef<FJsonObject> Times = MakeShared<FJsonObject>();
	for (const TPair<FName, float>& Pair : StationTimes)
	{
		Times->SetNumberField(Pair.Key.ToString(), Pair.Value);
	}
	Root->SetObjectField(TEXT("stationTimes"), Times);
	Root->SetNumberField(TEXT("travelTimeSec"), TravelSec);

	FString Body;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Body);
	FJsonSerializer::Serialize(Root, Writer);

	const int32 Serial = ++RequestSerial;
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(ApiBaseUrl + TEXT("/simulation/run"));
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetContentAsString(Body);
	Request->SetTimeout(30.0f);
	// 마지막 인자(Serial)는 답이 올 때 그대로 되돌려 받는 꼬리표
	Request->OnProcessRequestComplete().BindUObject(this, &USimulationSubsystem::HandleRunResponse, Serial);

	InFlight = Request;
	OnRequestStateChanged.Broadcast(true);
	if (!Request->ProcessRequest())
	{
		InFlight.Reset();
		OnRequestStateChanged.Broadcast(false);
		OnRequestFailed.Broadcast(TEXT("요청을 보내지 못함"));
	}
}

void USimulationSubsystem::HandleRunResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnected, int32 Serial)
{
	if(Request!=InFlight) return;
	InFlight.Reset();
	OnRequestStateChanged.Broadcast(false);

	// 모드를 바꿨거나 더 새 요청이 있으면, 늦게 온 이 답은 화면을 바꾸면 안 된다
	if (Serial != RequestSerial || Mode != ETwinViewMode::Simulation)
	{
		return;
	}
	if (!bConnected || !Response.IsValid())
	{
		OnRequestFailed.Broadcast(TEXT("계산 서버에 연결하지 못함 · 파일 재생은 가능"));
		return;
	}

	const int32 Code = Response->GetResponseCode();
	if (Code == 422)
	{
		OnRequestFailed.Broadcast(TEXT("입력값 확인: ") + Response->GetContentAsString().Left(200));
		return;
	}
	if (!EHttpResponseCodes::IsOk(Code))
	{
		OnRequestFailed.Broadcast(FString::Printf(TEXT("서버 오류 %d"), Code));
		return;
	}

	FString Error;
	if (!ApplyJson(Response->GetContentAsString(), Error))
	{
		OnRequestFailed.Broadcast(Error);
	}
}
