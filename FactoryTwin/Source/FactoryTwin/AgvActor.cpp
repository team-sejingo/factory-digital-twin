// Fill out your copyright notice in the Description page of Project Settings.

#include "AgvActor.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Animation/AnimationAsset.h"
#include "Engine/StaticMesh.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "FactoryMap.h"
#include "FactoryStateSubsystem.h"
#include "TwinBridgeSubsystem.h"
#include "SelectionRingComponent.h"

// Sets default values
AAgvActor::AAgvActor()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));

	// JETANK 모델: 원점 = 바닥 중앙, 앞 = -Y, 1 BU = 100cm로 들어와 있음.
	// 90도 돌려 앞을 +X에 맞추고 0.2553배로 줄이면 폭 약 22cm, 길이 약 24cm.
	AgvMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("AgvMesh"));
	AgvMesh->SetupAttachment(SceneRoot);
	AgvMesh->SetRelativeRotation(FRotator(0.0f, FactoryModel::AgvYaw, 0.0f));
	AgvMesh->SetRelativeScale3D(FVector(FactoryModel::Scale));
	AgvMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));

	// 싣고 있는 차체 (자리 표시용 흰 상자). 차대 윗면 약 15cm, 로봇팔 뒤쪽
	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(AgvMesh);
	BodyMesh->SetMobility(EComponentMobility::Movable); // 실행 중 메시를 바꾸므로
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BodyMesh->SetVisibility(false);

	for (const TCHAR* Id : { TEXT("LOAD"), TEXT("P1"), TEXT("P2"), TEXT("P3"), TEXT("P4"), TEXT("INSP") })
	{
		BodyModelByStation.Add(FName(Id), nullptr);
	}

	const float K = FactoryModel::MapToWorld;

	// 3인칭 카메라 
	FollowArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("FollowArm"));
	FollowArm->SetupAttachment(SceneRoot);
	FollowArm->SetRelativeLocation(FVector(0.0f, 0.0f, 15.0f * K));
	FollowArm->SetRelativeRotation(FRotator(-35.0f, 0.0f, 0.0f));
	FollowArm->TargetArmLength = 70.0f * K;
	FollowArm->bDoCollisionTest = false;
	FollowArm->bEnableCameraLag = true;
	FollowArm->bEnableCameraRotationLag = true;
	FollowArm->CameraRotationLagSpeed = 6.0f;
	FollowCam = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCam"));
	FollowCam->SetupAttachment(FollowArm, USpringArmComponent::SocketName);
	FollowCam->SetFieldOfView(70.0f);

	// 시점 카메라
	PovCam = CreateDefaultSubobject<UCameraComponent>(TEXT("PovCam"));
	PovCam->SetupAttachment(SceneRoot);
	PovCam->SetRelativeLocation(FVector(11.0f, 0.0f, 18.5f));
	PovCam->SetFieldOfView(80.0f);
	PovCam->SetAutoActivate(false);

	SelectionRing = CreateDefaultSubobject<USelectionRingComponent>(TEXT("SelectionRing"));
	SelectionRing->SetupAttachment(SceneRoot);
	SelectionRing->SetRelativeLocation(FVector(0.0f, 0.0f, 0.5f));
	SelectionRing->RingRadius = 18.0f * FactoryModel::MapToWorld;
}

// Called when the game starts or when spawned
void AAgvActor::BeginPlay()
{
	Super::BeginPlay();
	SetAnimMoving(false);

	Map = Cast<AFactoryMap>(UGameplayStatics::GetActorOfClass(this, AFactoryMap::StaticClass()));
	if (!Map)
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: no FactoryMap in the level"), *GetName());
	}

	ViewState = FAgvState();
	ViewState.AgvId = AgvId;
	ViewState.LastStationId = TEXT("LOAD");
	
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UFactoryStateSubsystem* Store = GameInstance->GetSubsystem<UFactoryStateSubsystem>())
		{
			Store->OnAgvChanged.AddDynamic(this, &AAgvActor::HandleAgvChanged);
			FAgvState Existing;
			if (Store->GetAgvState(AgvId, Existing))
			{
				ViewState = Existing;
			}

			// 실습 07: 웹캠 위치. 10Hz라 일반 방송(OnAgvChanged)과 따로 온다
			Store->OnAgvPoseChanged.AddDynamic(this, &AAgvActor::HandleAgvPoseChanged);
		}
	}

	ApplyState(true); 

	// 실습 07: 이미 받은 웹캠 위치가 있으면 그 자리에서 시작 (다시 Play했을 때)
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UFactoryStateSubsystem* Store = GameInstance->GetSubsystem<UFactoryStateSubsystem>())
		{
			FAgvPose ExistingPose;
			if (Store->GetAgvPose(AgvId, ExistingPose))
			{
				HandleAgvPoseChanged(ExistingPose);
			}
		}
	}

	SelectionRing->Bind(ESelectionKind::Agv, AgvId);
}

void AAgvActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UFactoryStateSubsystem* Store = GameInstance->GetSubsystem<UFactoryStateSubsystem>())
		{
			Store->OnAgvChanged.RemoveDynamic(this, &AAgvActor::HandleAgvChanged);
			Store->OnAgvPoseChanged.RemoveDynamic(this, &AAgvActor::HandleAgvPoseChanged);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AAgvActor::HandleAgvChanged(const FAgvState& NewState)
{
	if (NewState.AgvId != AgvId)
	{
		return; // 다른 AGV 소식
	}
	ViewState = NewState;
	ApplyState(false);
}

void AAgvActor::ApplyState(bool bSnap)
{
	UpdateBodyModel();

	// 실습 07: 웹캠 모드에서는 위치를 웹캠만 정한다 (정지 지점 사이 추정을 하지 않음)
	if (!Map || bCameraMode)
	{
		return;
	}

	if (ViewState.Motion == EAgvMotion::Moving && Map->HasStop(ViewState.NextStationId))
	{
		// 이동 중: 다음 정지 지점 쪽으로 추정해서 그리되, 그 지점을 지나치지 않음
		TargetDistance = Map->GetStopDistance(ViewState.NextStationId);
		bHasTarget = true;
		bTargetConfirmed = false;
	}
	else if (ViewState.Motion == EAgvMotion::Stopped && !ViewState.bAtStation && !bSnap)
	{
		// 길 중간에서 멈춤 (at이 null): 지금 그려진 자리에 그대로 선다
		TargetDistance = CurrentDistance;
		bHasTarget = true;
		bTargetConfirmed = false;
	}
	else if (ViewState.Motion == EAgvMotion::Stopped && Map->HasStop(ViewState.LastStationId))
	{
		// 현장이 도착을 확인함
		TargetDistance = Map->GetStopDistance(ViewState.LastStationId);
		bHasTarget = true;
		bTargetConfirmed = true;
	}

	if (bSnap && bHasTarget)
	{
		CurrentDistance = TargetDistance;
	}
	ApplyTransform(0.0f, true);
}

void AAgvActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bCameraMode)
	{
		TickCameraMode(DeltaSeconds); // 실습 07
		return;
	}

	if (!Map || !bHasTarget)
	{
		SetAnimMoving(false);
		return;
	}

	const float Remaining = Map->ForwardDistance(CurrentDistance, TargetDistance);
	// 데이터가 신선하지 않으면 추정 이동을 멈춤 (설계서 시나리오 D)
	const bool bMayMove = bTargetConfirmed || ViewState.Connection == EDataFreshness::Online;
	const bool bMovingNow = (Remaining > 0.01f && bMayMove);

	if (bMovingNow)
	{
		// 확인된 정지 지점: 0.5초 안쪽으로 따라잡음. 추정: 보통 속도
		const float Speed = bTargetConfirmed ? FMath::Max(MoveSpeed, Remaining / 0.5f) : MoveSpeed;
		const float Step = FMath::Min(Speed * DeltaSeconds, Remaining);
		CurrentDistance = Map->WrapDistance(CurrentDistance + Step);
	}

	SetAnimMoving(bMovingNow);
	ApplyTransform(DeltaSeconds, false);
}

// ---------------- 실습 07: 웹캠 모드 ----------------

void AAgvActor::HandleAgvPoseChanged(const FAgvPose& Pose)
{
	// ok:0(못 봄)은 위치를 바꾸지 않는다. 마지막으로 본 자리가 그대로 목표
	if (Pose.AgvId != AgvId || !Pose.bValid || !Map)
	{
		return;
	}

	const UTwinBridgeSubsystem* Bridge = UTwinBridgeSubsystem::Get(this);
	if (!Bridge)
	{
		return;
	}

	// 떨림 거르기: 3mm · 1도 안쪽으로만 바뀐 값은 무시 (첫 값은 늘 받음)
	const FVector2D Mm(Pose.XMm, Pose.YMm);
	if (bCameraMode
		&& FVector2D::Distance(Mm, LastPoseMm) < PoseDeadbandMm
		&& FMath::Abs(FMath::FindDeltaAngleDegrees(LastPoseYawDeg, Pose.YawDeg)) < 1.0f)
	{
		return;
	}
	LastPoseMm = Mm;
	LastPoseYawDeg = Pose.YawDeg;

	// 웹캠 맵 mm → 배치도 cm (Bridge 설정) → 월드 (FactoryMap)
	PoseTargetLocation = Map->LayoutToWorld(Bridge->MapMmToLayoutCm(Pose.XMm, Pose.YMm));
	PoseTargetRotation = FRotator(0.0f, Map->LayoutYawToWorldYaw(Bridge->MapYawToLayoutYaw(Pose.YawDeg)), 0.0f);

	if (!bCameraMode)
	{
		// 처음 받은 순간: 추정을 끄고 그 자리로 바로 옮김
		bCameraMode = true;
		bHasTarget = false;
		SetActorLocationAndRotation(PoseTargetLocation, PoseTargetRotation);
		UE_LOG(LogTemp, Display, TEXT("%s: 웹캠 위치 모드 (정지 지점 사이 추정을 끔)"), *GetName());
	}
}

void AAgvActor::TickCameraMode(float DeltaSeconds)
{
	// 목표(마지막으로 본 자리)로 부드럽게 붙는다. 못 보는 동안에도 목표가 그대로라 그 자리에 선다
	const FVector Current = GetActorLocation();
	const FVector Next = FMath::VInterpTo(Current, PoseTargetLocation, DeltaSeconds, PoseFollowSpeed);
	const FRotator Rotation = FMath::RInterpTo(GetActorRotation(), PoseTargetRotation, DeltaSeconds, PoseFollowSpeed);
	SetActorLocationAndRotation(Next, Rotation);

	// 바퀴 애니메이션: 화면에서 실제로 움직이고 있을 때만 (목표까지 0.5cm 넘게 남음)
	bool bPoseLost = true;
	if (const UGameInstance* GameInstance = GetGameInstance())
	{
		if (const UFactoryStateSubsystem* Store = GameInstance->GetSubsystem<UFactoryStateSubsystem>())
		{
			FAgvPose Pose;
			bPoseLost = !Store->GetAgvPose(AgvId, Pose) || UFactoryStateSubsystem::IsPoseLost(Pose);
		}
	}
	const float MovingThreshold = 0.5f * FactoryModel::MapToWorld;
	SetAnimMoving(!bPoseLost && FVector::Dist2D(Next, PoseTargetLocation) > MovingThreshold);
}

void AAgvActor::ApplyTransform(float DeltaSeconds, bool bSnap)
{
	if (!Map)
	{
		return;
	}

	const FVector Location = Map->GetLocationAtDistance(CurrentDistance);
	const FRotator PathRotation = Map->GetRotationAtDistance(CurrentDistance);
	const FRotator Rotation = bSnap
		? PathRotation
		: FMath::RInterpTo(GetActorRotation(), PathRotation, DeltaSeconds, 8.0f);

	SetActorLocationAndRotation(Location, Rotation);
}

void AAgvActor::SetAnimMoving(bool bMoving)
{
	const int8 NewState = bMoving ? 1 : 0;
	if (NewState == AnimState)
	{
		return; // 바뀐 게 없으면 다시 재생하지 않음
	}
	AnimState = NewState;

	UAnimationAsset* Anim = bMoving ? MoveAnim.Get() : IdleAnim.Get();
	if (Anim)
	{
		AgvMesh->PlayAnimation(Anim, true);
	}
	else
	{
		AgvMesh->Stop();
	}
}

void AAgvActor::UseCamera(EAgvCameraMode Mode)
{
	// 이 액터가 화면 대상이면 켜져 있는 카메라가 쓰임
	const bool bPov = (Mode == EAgvCameraMode::Pov);
	PovCam->SetActive(bPov);
	FollowCam->SetActive(!bPov);
}

void AAgvActor::UpdateBodyModel()
{
	// LOAD에 서 있으면 새 차체를 실은 것: LOAD 모델(네모)로 되돌림
	// 정지 지점을 떠나면 그 공정을 마친 것: 그 공정의 모델로 바꿈
	FName StageStation = NAME_None;
	if (ViewState.Motion == EAgvMotion::Stopped && ViewState.LastStationId == TEXT("LOAD"))
	{
		StageStation = TEXT("LOAD");
	}
	else if (ViewState.Motion == EAgvMotion::Moving)
	{
		StageStation = ViewState.LastStationId;
	}

	if (UStaticMesh* Model = BodyModelByStation.FindRef(StageStation))
	{
		if (BodyMesh->GetStaticMesh() != Model)
		{
			BodyMesh->SetStaticMesh(Model);
		}
	}

	// 차체를 싣고 있고 모델이 정해졌을 때만 보임
	BodyMesh->SetVisibility(!ViewState.CarrierBodyId.IsNone() && BodyMesh->GetStaticMesh() != nullptr);
}
