// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/StateTree/LSStateTreeBossContextTask.h"
#include "AI/Action/LSAIActionBase.h"
#include "AI/Components/LSAIActionComponent.h"
#include "StateTreeExecutionContext.h"
#include "AIController.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

FLSStateTreeBossContextTask::FLSStateTreeBossContextTask()
{
	bShouldCallTick = true;
}

EStateTreeRunStatus FLSStateTreeBossContextTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);

	const AAIController* AIController = Cast<AAIController>(Context.GetOwner());
	InstanceData.Pawn = AIController ? AIController->GetPawn() : nullptr;
	InstanceData.ActionComp = ULSAIActionComponent::FindActionComponent(Cast<AActor>(Context.GetOwner()));

	InstanceData.HoldLocation = InstanceData.Pawn ? InstanceData.Pawn->GetActorLocation() : FVector::ZeroVector;
	InstanceData.HoldTime = 0.0f;
	InstanceData.BadPositionTime = 0.0f;
	InstanceData.bNeedReposition = false;
	InstanceData.bForceReposition = false;
	InstanceData.LastActionTag = FGameplayTag();
	InstanceData.RunningActionTag = FGameplayTag();

	// 첫 상태 선택이 올바른 값을 보도록 즉시 계산
	UpdateTargetInfo(InstanceData);

	return EStateTreeRunStatus::Running;
}

void FLSStateTreeBossContextTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.Pawn = nullptr;
	InstanceData.ActionComp = nullptr;
}

EStateTreeRunStatus FLSStateTreeBossContextTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);

	UpdateTargetInfo(InstanceData);
	UpdateActionHistory(InstanceData);
	UpdateReposition(InstanceData, DeltaTime);

	// Global Task가 종료되면 트리도 종료되므로 계속 Running 유지
	return EStateTreeRunStatus::Running;
}

void FLSStateTreeBossContextTask::UpdateTargetInfo(FInstanceDataType& InstanceData)
{
	InstanceData.TargetDistance = 0.0f;
	InstanceData.bHasLineOfSight = false;

	const APawn* Pawn = InstanceData.Pawn;
	const AActor* Target = InstanceData.TargetActor;
	if (!IsValid(Pawn) || !IsValid(Target))
	{
		return;
	}

	InstanceData.TargetDistance = FVector::Dist(Pawn->GetActorLocation(), Target->GetActorLocation());

	FCollisionQueryParams Params(SCENE_QUERY_STAT(AIBossSight), false, Pawn);
	Params.AddIgnoredActor(Target);

	InstanceData.bHasLineOfSight = !Pawn->GetWorld()->LineTraceTestByChannel(
		Pawn->GetPawnViewLocation(), Target->GetActorLocation(), InstanceData.SightChannel, Params);
}

void FLSStateTreeBossContextTask::UpdateActionHistory(FInstanceDataType& InstanceData)
{
	const ULSAIActionBase* Action = IsValid(InstanceData.ActionComp) ? InstanceData.ActionComp->GetCurrentAction() : nullptr;
	const FGameplayTag CurrentTag = Action ? Action->GetActionTag() : FGameplayTag();

	if (CurrentTag == InstanceData.RunningActionTag)
	{
		return;
	}

	// 직전 행동이 끝남 → 큰 패턴이었으면 이동 예약
	if (InstanceData.RunningActionTag.IsValid() && InstanceData.RepositionAfterActions.HasTag(InstanceData.RunningActionTag))
	{
		InstanceData.bForceReposition = true;
	}

	if (CurrentTag.IsValid())
	{
		InstanceData.LastActionTag = CurrentTag;
	}

	InstanceData.RunningActionTag = CurrentTag;
}

void FLSStateTreeBossContextTask::UpdateReposition(FInstanceDataType& InstanceData, float DeltaTime)
{
	if (!IsValid(InstanceData.Pawn) || !IsValid(InstanceData.TargetActor))
	{
		InstanceData.BadPositionTime = 0.0f;
		InstanceData.bNeedReposition = false;
		return;
	}

	// 충분히 움직였으면 새 위치로 보고 처음부터 다시 셈
	const FVector Location = InstanceData.Pawn->GetActorLocation();
	if (FVector::DistSquared2D(Location, InstanceData.HoldLocation) >= FMath::Square(InstanceData.MoveResetDistance))
	{
		InstanceData.HoldLocation = Location;
		InstanceData.HoldTime = 0.0f;
		InstanceData.BadPositionTime = 0.0f;
		InstanceData.bForceReposition = false;
	}

	InstanceData.HoldTime += DeltaTime;

	// 시야가 막히거나 적정 거리를 벗어난 상태가 이어진 시간
	const bool bBadPosition = !InstanceData.bHasLineOfSight
		|| InstanceData.TargetDistance < InstanceData.MinRange
		|| InstanceData.TargetDistance > InstanceData.MaxRange;
	InstanceData.BadPositionTime = bBadPosition ? InstanceData.BadPositionTime + DeltaTime : 0.0f;

	const bool bLeaveBadPosition = InstanceData.HoldTime >= InstanceData.MinHoldTime
		&& bBadPosition && InstanceData.BadPositionTime >= InstanceData.BadPositionDelay;
	const bool bHeldTooLong = InstanceData.MaxHoldTime > 0.0f && InstanceData.HoldTime >= InstanceData.MaxHoldTime;

	InstanceData.bNeedReposition = InstanceData.bForceReposition || bLeaveBadPosition || bHeldTooLong;
}
