// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "StateTreeTaskBase.h"
#include "GameplayTagContainer.h"
#include "Tags/LSGameplayTags.h"
#include "LSStateTreeStatusTagTask.generated.h"

struct FStateTreeExecutionContext;
struct FStateTreeTransitionResult;
class ULSStatComponent;

USTRUCT()
struct FLSStateTreeStatusTagTaskInstanceData
{
	GENERATED_BODY()

	// 상태가 활성인 동안 붙일 태그
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (Categories = "State"))
	FGameplayTag StatusTag = LSStateTags::State_Invincible;

	// 런타임 캐시: 태그를 붙인 스탯 컴포넌트 (이미 붙어 있었으면 null → 이탈 시 제거하지 않음)
	UPROPERTY()
	TObjectPtr<ULSStatComponent> Stat = nullptr;
};

// 상태가 활성인 동안 소유 폰의 StatComponent에 상태 태그를 붙이는 Task (예: 페이즈 전환 중 무적).
// 다른 Task와 병렬로 붙여 쓰며 상태 완료에는 관여하지 않음
USTRUCT(meta = (DisplayName = "LS Status Tag", Category = "LastStand|AI"))
struct FLSStateTreeStatusTagTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FLSStateTreeStatusTagTaskInstanceData;

	FLSStateTreeStatusTagTask();

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

protected:
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
