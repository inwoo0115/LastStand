// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/StateTree/LSStateTreeStatusTagTask.h"
#include "Character/Components/LSStatComponent.h"
#include "Interface/LSStatComponentInterface.h"
#include "StateTreeExecutionContext.h"
#include "AIController.h"
#include "GameFramework/Pawn.h"

FLSStateTreeStatusTagTask::FLSStateTreeStatusTagTask()
{
	bShouldCallTick = false;

#if WITH_EDITORONLY_DATA
	// 보조 Task → 상태 완료 판정에서 제외 (에디터에서 변경 가능)
	bConsideredForCompletion = false;
#endif
}

EStateTreeRunStatus FLSStateTreeStatusTagTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.Stat = nullptr;

	const AAIController* AIController = Cast<AAIController>(Context.GetOwner());
	APawn* Pawn = AIController ? AIController->GetPawn() : nullptr;
	if (Pawn && Pawn->Implements<ULSStatComponentInterface>())
	{
		ULSStatComponent* Stat = Cast<ILSStatComponentInterface>(Pawn)->GetStatComponent();
		if (Stat && !Stat->HasStatusTag(InstanceData.StatusTag))
		{
			Stat->AddStatusTag(InstanceData.StatusTag);
			InstanceData.Stat = Stat;
		}
	}

	return EStateTreeRunStatus::Running;
}

void FLSStateTreeStatusTagTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);

	// 이 Task가 붙인 태그만 제거
	if (IsValid(InstanceData.Stat))
	{
		InstanceData.Stat->RemoveStatusTag(InstanceData.StatusTag);
	}

	InstanceData.Stat = nullptr;
}
