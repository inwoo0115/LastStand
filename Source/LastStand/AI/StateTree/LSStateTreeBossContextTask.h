// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "StateTreeTaskBase.h"
#include "GameplayTagContainer.h"
#include "Engine/EngineTypes.h"
#include "LSStateTreeBossContextTask.generated.h"

struct FStateTreeExecutionContext;
struct FStateTreeTransitionResult;
class APawn;
class ULSAIActionComponent;

USTRUCT()
struct FLSStateTreeBossContextTaskInstanceData
{
	GENERATED_BODY()

	// 대상 (Combat Global Task의 TargetActor 바인딩)
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AActor> TargetActor = nullptr;

	// 적정 교전 거리 최소/최대
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float MinRange = 600.0f;

	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float MaxRange = 2000.0f;

	// 위치가 나쁜 상태(시야 막힘·거리 이탈)가 이 시간 이상 이어지면 이동 필요
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float BadPositionDelay = 1.0f;

	// 한 위치에서 최소 유지 시간 — 그 전에는 위치가 나빠도 이동하지 않음
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float MinHoldTime = 3.5f;

	// 위치가 좋아도 이 시간이 지나면 한 번 이동. 0 이하면 사용 안 함
	UPROPERTY(EditAnywhere, Category = "Parameter")
	float MaxHoldTime = 10.0f;

	// 이 거리 이상 움직이면 새 위치로 보고 유지 시간을 다시 셈
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "1.0"))
	float MoveResetDistance = 200.0f;

	// 이 행동이 끝나면 유지 시간과 무관하게 이동 필요 (미사일 등 큰 패턴)
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (Categories = "AI.Action"))
	FGameplayTagContainer RepositionAfterActions;

	// 시야 판정 채널
	UPROPERTY(EditAnywhere, Category = "Parameter")
	TEnumAsByte<ECollisionChannel> SightChannel = ECC_Visibility;

	// 출력: 타깃과의 거리 (타깃 없으면 0)
	UPROPERTY(EditAnywhere, Category = "Output")
	float TargetDistance = 0.0f;

	// 출력: 타깃까지 시야 확보 여부
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bHasLineOfSight = false;

	// 출력: 이동이 필요한 상태
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bNeedReposition = false;

	// 출력: 마지막으로 실행한 행동 (반복 감점용)
	UPROPERTY(EditAnywhere, Category = "Output")
	FGameplayTag LastActionTag;

	// 런타임 캐시: 소유 폰 / 행동 컴포넌트
	UPROPERTY()
	TObjectPtr<APawn> Pawn = nullptr;

	UPROPERTY()
	TObjectPtr<ULSAIActionComponent> ActionComp = nullptr;

	// 현재 유지 중인 위치
	FVector HoldLocation = FVector::ZeroVector;

	float HoldTime = 0.0f;

	float BadPositionTime = 0.0f;

	// 직전 틱에 실행 중이던 행동 (종료 감지용)
	FGameplayTag RunningActionTag;

	bool bForceReposition = false;
};

// 보스 전투의 판단 재료(거리·시야·위치 유지 시간·직전 행동)를 계산하는 Global Task.
// Combat Global Task 아래에 두고 TargetActor를 바인딩해서 사용
USTRUCT(meta = (DisplayName = "LS Boss Context", Category = "LastStand|AI"))
struct FLSStateTreeBossContextTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FLSStateTreeBossContextTaskInstanceData;

	FLSStateTreeBossContextTask();

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

protected:
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;

	// 거리·시야 갱신
	static void UpdateTargetInfo(FInstanceDataType& InstanceData);

	// 실행 중인 행동을 관찰해 LastActionTag 기록, 큰 패턴 종료 시 이동 예약
	static void UpdateActionHistory(FInstanceDataType& InstanceData);

	// 유지 시간·위치 불량 시간으로 이동 필요 여부 판정
	static void UpdateReposition(FInstanceDataType& InstanceData, float DeltaTime);
};
