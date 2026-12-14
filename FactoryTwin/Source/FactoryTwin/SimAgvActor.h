#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SimAgvActor.generated.h"

class USceneComponent;
class USkeletalMeshComponent;
class UTextRenderComponent;
class UWidgetComponent;
class UAnimationAsset;
class AFactoryMap;
struct FSimSegment;

// 시뮬레이션 전용 AGV (SIM-1 ~ SIM-4). 실물 AAgvActor와 ID·저장소를 공유하지 않는다.
// 스스로 판단하지 않고, 매 프레임 "지금 가상 시각의 구간"을 물어 그 자리에 선다.
UCLASS()
class FACTORYTWIN_API ASimAgvActor : public AActor
{
	GENERATED_BODY()

public:
	ASimAgvActor();
	void CopyAppearance(class AAgvActor* Source);
	virtual void Tick(float DeltaSeconds) override;

	// 1~4. 선택한 대수보다 크면 숨김
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sim", meta = (ClampMin = "1", ClampMax = "4"))
	int32 SimAgvId = 1;

	// 줄을 설 때 앞 차와의 간격 (배치도 cm). fifo-v1의 대기 줄을 그릴 때만 씀
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sim")
	float QueueGapCm = 30.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sim|Model")
	TObjectPtr<UAnimationAsset> MoveAnim;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sim|Model")
	TObjectPtr<UAnimationAsset> IdleAnim;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sim")
	TObjectPtr<USceneComponent> SceneRoot;

	// 블루프린트에서 Skeletal Mesh Asset = AGV_JETANK, 머티리얼을 반투명 청록으로 바꾸면 '유령'처럼 보임
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sim")
	TObjectPtr<USkeletalMeshComponent> AgvMesh;

	// "SIM-2  P2 WORK" (TextRender 기본 글꼴은 한글이 없어 영문으로 씀)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sim")
	TObjectPtr<UTextRenderComponent> Label;
	UPROPERTY(VisibleAnywhere, Category = "Sim") TObjectPtr<UWidgetComponent> ScreenLabel;

private:
	UPROPERTY(Transient)
	TObjectPtr<AFactoryMap> Map;

	int8 AnimState = -1;

	// 구간 + 가상 시각 → 경로 위 거리. bOutMoving = 바퀴를 돌릴지
	float DistanceFor(const FSimSegment& Seg, int32 QueueIndex, double T, bool& bOutMoving) const;
	void SetAnimMoving(bool bMoving);
};
