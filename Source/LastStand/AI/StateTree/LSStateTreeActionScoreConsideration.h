// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "StateTreeConsiderationBase.h"
#include "GameplayTagContainer.h"
#include "LSStateTreeActionScoreConsideration.generated.h"

struct FStateTreeExecutionContext;

USTRUCT()
struct FLSStateTreeActionScoreConsiderationInstanceData
{
	GENERATED_BODY()

	// 점수를 매길 행동 (EnemyData의 Actions 키)
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (Categories = "AI.Action"))
	FGameplayTag ActionTag;

	// 대상 (Combat Global Task의 TargetActor 바인딩)
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AActor> TargetActor = nullptr;

	// 직전 행동 (Boss Context의 LastActionTag 바인딩)
	UPROPERTY(EditAnywhere, Category = "Input")
	FGameplayTag LastActionTag;

	// 이 거리 안이면 만점
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float IdealMinRange = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float IdealMaxRange = 1000.0f;

	// 적정 거리를 이만큼 벗어나면 0점 (그 사이는 선형 감소)
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "1.0"))
	float RangeFalloff = 500.0f;

	// 직전 행동과 같을 때 곱하는 값 (0이면 연속 사용 금지)
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RepeatMultiplier = 0.25f;
};

// 행동 점수(0~1): 실행 불가(쿨다운·사거리)면 0, 적정 거리일수록 높고 직전과 같은 행동이면 감점.
// 부모 상태의 Selection Behavior를 Weighted By Utility로 두고 사용. 기본 확률은 상태의 Weight로 조절
USTRUCT(meta = (DisplayName = "LS Action Score", Category = "LastStand|AI"))
struct FLSStateTreeActionScoreConsideration : public FStateTreeConsiderationCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FLSStateTreeActionScoreConsiderationInstanceData;

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

protected:
	virtual float GetScore(FStateTreeExecutionContext& Context) const override;
};
