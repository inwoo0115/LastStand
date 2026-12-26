// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "StateTreeTaskBase.h"
#include "LSStateTreeFaceTargetTask.generated.h"

struct FStateTreeExecutionContext;
struct FStateTreeTransitionResult;

USTRUCT()
struct FLSStateTreeFaceTargetTaskInstanceData
{
	GENERATED_BODY()

	// 바라볼 대상 (Combat Global Task의 TargetActor 바인딩)
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AActor> TargetActor = nullptr;

	// 상태 진입 후 회전하는 시간(초). 이후 방향 고정 — 타격 직전에 끝나도록 설정
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float TrackDuration = 0.6f;

	// 초당 최대 회전 각도(도)
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float TurnSpeed = 120.0f;

	// 상태 진입 후 경과 시간
	float ElapsedTime = 0.0f;
};

// 예비 동작 동안만 제한된 속도로 타깃을 향해 몸을 돌리는 Task.
// 몽타주 재생 중에는 ALSEnemyBase의 회전 추적이 멈추므로 공격 상태에 병렬로 붙여 사용. 상태 완료에는 관여하지 않음
USTRUCT(meta = (DisplayName = "LS Face Target", Category = "LastStand|AI"))
struct FLSStateTreeFaceTargetTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FLSStateTreeFaceTargetTaskInstanceData;

	FLSStateTreeFaceTargetTask();

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

protected:
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
};
