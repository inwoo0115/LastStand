// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/StateTree/LSStateTreeActionScoreConsideration.h"
#include "AI/Components/LSAIActionComponent.h"
#include "StateTreeExecutionContext.h"

float FLSStateTreeActionScoreConsideration::GetScore(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& InstanceData = Context.GetInstanceData(*this);

	const ULSAIActionComponent* ActionComp = ULSAIActionComponent::FindActionComponent(Cast<AActor>(Context.GetOwner()));
	const AActor* Target = InstanceData.TargetActor;
	if (!ActionComp || !IsValid(Target))
	{
		return 0.0f;
	}

	// 쿨다운·사거리에 걸리면 후보에서 제외 (실행 중인 액션은 전이하면서 취소되므로 무시)
	if (!ActionComp->CanRunAction(InstanceData.ActionTag, InstanceData.TargetActor, true))
	{
		return 0.0f;
	}

	// 적정 거리에서 벗어난 만큼 선형 감점
	const float Distance = FVector::Dist(ActionComp->GetOwner()->GetActorLocation(), Target->GetActorLocation());
	const float OutOfRange = FMath::Max3(InstanceData.IdealMinRange - Distance, Distance - InstanceData.IdealMaxRange, 0.0f);
	float Score = 1.0f - FMath::Clamp(OutOfRange / FMath::Max(InstanceData.RangeFalloff, 1.0f), 0.0f, 1.0f);

	// 같은 패턴 연속 사용 감점
	if (InstanceData.LastActionTag.IsValid() && InstanceData.LastActionTag == InstanceData.ActionTag)
	{
		Score *= InstanceData.RepeatMultiplier;
	}

	return Score;
}
