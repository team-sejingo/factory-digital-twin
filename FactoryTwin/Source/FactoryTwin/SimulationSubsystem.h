#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "HttpFwd.h"
#include "FactoryTypes.h"
#include "SimulationSubsystem.generated.h"

class AStationActor;

// 화면 모드. 데이터 출처(EDataSource)와는 다른 것: 출처는 "값이 어디서 왔나", 모드는 "지금 무엇을 그리나"
UENUM(BlueprintType)
enum class ETwinViewMode : uint8
{
	Live,
	Simulation,
	Order
};

UENUM(BlueprintType)
enum class ESimSegmentType : uint8
{
	Move,
	Wait,   // 정지 지점에 들어가려고 기다림 (StationId = 들어가려는 곳)
	Block,  // 작업은 끝났는데 다음 칸이 차서 제자리 (StationId = 서 있는 곳, block-v1만)
	Work
};

// 계산 결과의 구간 하나. [StartSec, EndSec)
USTRUCT(BlueprintType)
struct FSimSegment
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Sim") int32 AgvId = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Sim") ESimSegmentType Type = ESimSegmentType::Work;
	UPROPERTY(BlueprintReadOnly, Category = "Sim") double StartSec = 0.0;
	UPROPERTY(BlueprintReadOnly, Category = "Sim") double EndSec = 0.0;
	UPROPERTY(BlueprintReadOnly, Category = "Sim") FName StationId; // Wait·Block·Work
	UPROPERTY(BlueprintReadOnly, Category = "Sim") FName From;      // Move
    UPROPERTY(BlueprintReadOnly, Category = "Sim") bool bHasPathDistance=false;
    UPROPERTY(BlueprintReadOnly, Category = "Sim") double StartDistanceCm=0;
    UPROPERTY(BlueprintReadOnly, Category = "Sim") double EndDistanceCm=0;
	UPROPERTY(BlueprintReadOnly, Category = "Sim") FName To;        // Move
};

// AGV 대수 하나의 결과
USTRUCT(BlueprintType)
struct FSimResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Sim") int32 AgvCount = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Sim") float Throughput = 0.0f;   // 대/시간
	UPROPERTY(BlueprintReadOnly, Category = "Sim") int32 Completed = 0;       // 검사 종료 건수
	UPROPERTY(BlueprintReadOnly, Category = "Sim") TMap<FName, float> Utilization;   // 0~1
	UPROPERTY(BlueprintReadOnly, Category = "Sim") TMap<FName, float> WaitTotalSec;
	UPROPERTY(BlueprintReadOnly, Category = "Sim") TMap<FName, float> BlockTotalSec;
	UPROPERTY(BlueprintReadOnly, Category = "Sim") float MeanLapSec = -1.0f;  // 없으면 -1
	UPROPERTY(BlueprintReadOnly, Category = "Sim") TArray<FSimSegment> Timeline;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTwinModeChanged, ETwinViewMode, Mode);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnSimResultChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSimRequestStateChanged, bool, bRequesting);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSimRequestFailed, const FString&, Reason);

// 시뮬레이션 결과를 보관하고, 가상 시계를 돌리고, "시각 t의 상태"를 계산해 준다.
// 상태를 쌓아 두지 않는다: 언제든 t만 주면 처음부터 다시 계산 → 배속·되감기가 자동으로 맞음
UCLASS(Config=Game)
class FACTORYTWIN_API USimulationSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static USimulationSubsystem* Get(const UObject* WorldContextObject);

	// ---- 모드 ----
	UFUNCTION(BlueprintCallable, Category = "Sim") void SetMode(ETwinViewMode NewMode);
	UFUNCTION(BlueprintPure, Category = "Sim") ETwinViewMode GetMode() const { return Mode; }

	// ---- 결과 불러오기 (파일·HTTP 같은 파서) ----
	UFUNCTION(BlueprintCallable, Category = "Sim") bool LoadReplayFile();
	bool ApplyJson(const FString& Body, FString& OutError);

	// 계산 서버(FastAPI)에 요청. 1~4대를 한 번에 받는다
	UFUNCTION(BlueprintCallable, Category = "Sim")
	void RequestRun(const TMap<FName, float>& StationTimes, float TravelSec = 18.0f, FName Model = TEXT("traffic-v2"));
	UFUNCTION(BlueprintPure, Category = "Sim") bool IsRequesting() const { return InFlight.IsValid(); }

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Sim")
	FString ApiBaseUrl = TEXT("http://127.0.0.1:8000");

	FString GetResultDescription() const { return ResultDescription; }
	// ---- 결과 읽기 ----
	UFUNCTION(BlueprintPure, Category = "Sim") bool HasResult() const { return Results.Num() > 0; }
	UFUNCTION(BlueprintPure, Category = "Sim") TArray<FSimResult> GetAllResults() const { return Results; }
	UFUNCTION(BlueprintCallable, Category = "Sim") void SetSelectedAgvCount(int32 Count);
	UFUNCTION(BlueprintPure, Category = "Sim") int32 GetSelectedAgvCount() const { return SelectedAgvCount; }
	UFUNCTION(BlueprintPure, Category = "Sim") bool GetResultFor(int32 AgvCount, FSimResult& Out) const;
    // Among compared cases, prefer the fewest vehicles achieving the highest throughput.
    // No positive output means there is insufficient evidence to recommend a count.
    UFUNCTION(BlueprintPure, Category = "Sim") int32 GetRecommendedAgvCount() const;
    static int32 RecommendAgvCount(const TArray<FSimResult>& Candidates);

	// ---- 가상 시계 ----
	UFUNCTION(BlueprintCallable, Category = "Sim") void Play();
	UFUNCTION(BlueprintCallable, Category = "Sim") void Pause() { bPlaying = false; }
	UFUNCTION(BlueprintCallable, Category = "Sim") void SetSpeed(float NewSpeed) { Speed = FMath::Clamp(NewSpeed, 0.1f, 64.0f); }
	UFUNCTION(BlueprintCallable, Category = "Sim") void Seek(double NewTimeSec);
	UFUNCTION(BlueprintPure, Category = "Sim") bool IsPlaying() const { return bPlaying; }
	UFUNCTION(BlueprintPure, Category = "Sim") float GetSpeed() const { return Speed; }
	UFUNCTION(BlueprintPure, Category = "Sim") double GetTimeSec() const { return TimeSec; }
	UFUNCTION(BlueprintPure, Category = "Sim") double GetDurationSec() const { return DurationSec; }

	// ---- 시각 t의 상태 ----
	// AGV 하나가 t에 들어 있는 구간. OutQueueIndex = 같은 곳에서 기다리는 줄의 몇 번째인지 (Wait만)
	bool GetAgvSegmentAt(int32 AgvId, double T, FSimSegment& Out, int32& OutQueueIndex) const;
	UFUNCTION(BlueprintPure, Category = "Sim") int32 CountCompletedAt(double T) const;
	UFUNCTION(BlueprintPure, Category = "Sim") EOperationState GetStationOperationAt(FName StationId, double T) const;

	UPROPERTY(BlueprintAssignable, Category = "Sim") FOnTwinModeChanged OnModeChanged;
	UPROPERTY(BlueprintAssignable, Category = "Sim") FOnSimResultChanged OnResultChanged;
	UPROPERTY(BlueprintAssignable, Category = "Sim") FOnSimRequestStateChanged OnRequestStateChanged;
	UPROPERTY(BlueprintAssignable, Category = "Sim") FOnSimRequestFailed OnRequestFailed;

private:
	FString ResultDescription;
	TMap<TWeakObjectPtr<AActor>, bool> LiveCollision;
	ETwinViewMode Mode = ETwinViewMode::Live;
	TArray<FSimResult> Results;
	int32 SelectedAgvCount = 3;
	TMap<int32, TArray<FSimSegment>> SelectedByAgv; // 고른 대수의 구간을 AGV별·시간순으로

	double DurationSec = 3600.0;
	double TimeSec = 0.0;
	float Speed = 8.0f;
	bool bPlaying = false;

	int32 RequestSerial = 0;   // 요청마다 1씩 증가. 답의 번호가 다르면 버림
	FHttpRequestPtr InFlight;

	UPROPERTY(Transient) TArray<TObjectPtr<AStationActor>> Stations;
	FTSTicker::FDelegateHandle TickerHandle;

	bool HandleTick(float DeltaTime);
	void RebuildIndex();
	void ApplyModeToWorld();
	void ApplyStationsAt(double T);
	void HandleRunResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnected, int32 Serial);
};
