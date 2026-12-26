// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/StateTree/LSStateTreeFaceTargetTask.h"
#include "StateTreeExecutionContext.h"
#include "AIController.h"
#include "GameFramework/Pawn.h"

FLSStateTreeFaceTargetTask::FLSStateTreeFaceTargetTask()
{
	bShouldCallTick = true;

#if WITH_EDITORONLY_DATA
	// 보조 Task → 상태 완료 판정에서 제외 (에디터에서 변경 가능)
	bConsideredForCompletion = false;
#endif
}

EStateTreeRunStatus FLSStateTreeFaceTargetTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	Context.GetInstanceData(*this).ElapsedTime = 0.0f;
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FLSStateTreeFaceTargetTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);

	// 추적 시간이 지나면 방향 고정
	if (InstanceData.ElapsedTime >= InstanceData.TrackDuration)
	{
		return EStateTreeRunStatus::Running;
	}
	InstanceData.ElapsedTime += DeltaTime;

	const AAIController* AIController = Cast<AAIController>(Context.GetOwner());
	APawn* Pawn = AIController ? AIController->GetPawn() : nullptr;
	const AActor* Target = InstanceData.TargetActor;
	if (!Pawn || !IsValid(Target))
	{
		return EStateTreeRunStatus::Running;
	}

	const FVector Direction = (Target->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
	if (!Direction.IsNearlyZero())
	{
		// Yaw만 일정 속도로 회전 (액터 회전은 ReplicatedMovement로 클라 전파)
		FRotator Rotation = Pawn->GetActorRotation();
		Rotation.Yaw = FMath::FixedTurn(Rotation.Yaw, Direction.Rotation().Yaw, InstanceData.TurnSpeed * DeltaTime);
		Pawn->SetActorRotation(Rotation);
	}

	return EStateTreeRunStatus::Running;
}
