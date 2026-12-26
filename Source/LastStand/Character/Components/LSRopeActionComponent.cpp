// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Components/LSRopeActionComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "Character/Components/LSCharacterMovementComponent.h"
#include "Character/LSPlayerCharacter.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Blueprint/UserWidget.h"
#include "Engine/GameInstance.h"

ULSRopeActionComponent::ULSRopeActionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;

	// 컴포넌트 RPC(로프 이펙트 전파)에 필요
	SetIsReplicatedByDefault(true);
}

void ULSRopeActionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// 로프 이펙트는 타 클라도 갱신
	UpdateRopeEffect(DeltaTime);

	// 프리뷰 판정은 소유 클라만 (서버/타 클라는 불필요)
	ACharacter* Character = GetOwnerCharacter();
	if (!Character || !Character->IsLocallyControlled())
	{
		// 조종권을 잃은 경우 남은 인디케이터 정리 (표시 중이 아니면 무동작)
		UpdateTargetIndicator(ELSRopeTargetType::None);
		return;
	}

	// 서버 재현 가능하도록 캐릭터 상태(눈 위치 + 컨트롤 회전)만 사용
	const FVector Start = Character->GetPawnViewLocation();
	const FVector Direction = Character->GetControlRotation().Vector();
	FindRopeTarget(Start, Direction, CurrentTarget);

	// 스윙 중에는 로프 입력이 취소로 동작하므로 숨김
	const ULSCharacterMovementComponent* CMC = GetLSMovement();
	const bool bCanShow = bShowTargetIndicator && !(CMC && CMC->IsSwinging());
	UpdateTargetIndicator(bCanShow ? CurrentTarget.Type : ELSRopeTargetType::None);

#if ENABLE_DRAW_DEBUG
	if (bDrawDebug)
	{
		DrawDebugTarget(Start, CurrentTarget);
	}
#endif
}

void ULSRopeActionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UpdateTargetIndicator(ELSRopeTargetType::None);

	Super::EndPlay(EndPlayReason);
}

bool ULSRopeActionComponent::FindRopeTarget(const FVector& Start, const FVector& Direction, FLSRopeTarget& OutTarget) const
{
	OutTarget = FLSRopeTarget();

	const ACharacter* Character = GetOwnerCharacter();
	if (!Character)
	{
		return false;
	}

	const FVector End = Start + Direction.GetSafeNormal() * MaxRange;
	OutTarget.SweepEnd = End;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(RopeTrace), false, Character);
	FHitResult Hit;
	if (!GetWorld()->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, RopeTraceChannel, FCollisionShape::MakeSphere(TraceRadius), Params))
	{
		return false;
	}

	OutTarget.SweepEnd = Hit.Location;
	OutTarget.AnchorPoint = Hit.ImpactPoint;
	OutTarget.ImpactNormal = Hit.ImpactNormal;

	// 바닥면: 맞은 지점이 착지 후보 / 벽면: 모서리 위 탐색
	const bool bFloorSurface = Hit.ImpactNormal.Z >= Character->GetCharacterMovement()->GetWalkableFloorZ();

	FVector Candidate = FVector::ZeroVector;
	bool bHasCandidate = false;
	if (bFloorSurface)
	{
		Candidate = Hit.ImpactPoint;
		bHasCandidate = true;
	}
	else
	{
		bHasCandidate = FindLedgeLanding(Hit, Candidate);
	}

	if (bHasCandidate && HasStandingRoom(Candidate, OutTarget.LandingLocation))
	{
		OutTarget.Type = ELSRopeTargetType::Landing;
		return true;
	}

	// 설 자리 없음 / 벽: 앵커가 충분히 높을 때만 스윙 (발밑 앵커 방지)
	if (OutTarget.AnchorPoint.Z - Character->GetActorLocation().Z < MinSwingHeight)
	{
		return false;
	}

	OutTarget.Type = ELSRopeTargetType::Swing;
	return true;
}

bool ULSRopeActionComponent::FindLedgeLanding(const FHitResult& WallHit, FVector& OutCandidate) const
{
	const ACharacter* Character = GetOwnerCharacter();

	// 벽 안쪽 + 위로 올린 지점에서 명중 높이까지 아래로 탐색
	// 벽이 탐색 높이보다 높으면 시작점이 벽 내부라 명중 없음 → 모서리 없음
	const FVector WallNormal2D = FVector(WallHit.ImpactNormal.X, WallHit.ImpactNormal.Y, 0.0f).GetSafeNormal();
	const FVector DownStart = WallHit.ImpactPoint - WallNormal2D * LedgeForwardOffset + FVector::UpVector * LedgeSearchHeight;
	const FVector DownEnd = DownStart - FVector::UpVector * LedgeSearchHeight;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(RopeLedgeTrace), false, Character);
	FHitResult Hit;
	if (!GetWorld()->LineTraceSingleByChannel(Hit, DownStart, DownEnd, RopeTraceChannel, Params))
	{
		return false;
	}

	// 모서리 윗면이 걸을 수 있는 경사여야 함
	if (Hit.ImpactNormal.Z < Character->GetCharacterMovement()->GetWalkableFloorZ())
	{
		return false;
	}

	OutCandidate = Hit.ImpactPoint;
	return true;
}

bool ULSRopeActionComponent::HasStandingRoom(const FVector& Candidate, FVector& OutLandingLocation) const
{
	const ACharacter* Character = GetOwnerCharacter();
	const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const float Radius = Capsule->GetScaledCapsuleRadius();

	// 착지 시 캡슐 중심 = 바닥 + 반높이 + 여유
	const FVector Location = Candidate + FVector::UpVector * (HalfHeight + LandingClearance);

	// 캡슐 오브젝트 타입 채널로 검사 → 실제 이동 충돌과 일치
	FCollisionQueryParams Params(SCENE_QUERY_STAT(RopeLandingOverlap), false, Character);
	if (GetWorld()->OverlapBlockingTestByChannel(Location, FQuat::Identity, Capsule->GetCollisionObjectType(), FCollisionShape::MakeCapsule(Radius, HalfHeight), Params))
	{
		return false;
	}

	OutLandingLocation = Location;
	return true;
}

void ULSRopeActionComponent::TryRopeAction()
{
	// 스윙 중 재입력 = 취소
	ULSCharacterMovementComponent* CMC = GetLSMovement();
	if (CMC && CMC->IsSwinging())
	{
		CMC->RequestStopSwing();
		return;
	}

	switch (CurrentTarget.Type)
	{
	case ELSRopeTargetType::Landing:
		StartLandingJump(CurrentTarget);
		break;
	case ELSRopeTargetType::Swing:
		StartSwing(CurrentTarget);
		break;
	default:
		break;
	}
}

void ULSRopeActionComponent::StartLandingJump(const FLSRopeTarget& Target)
{
	ULSCharacterMovementComponent* CMC = GetLSMovement();
	if (!CMC || !CMC->CanRopeJump())
	{
		return;
	}

	// CMC 플래그로 서버 전달
	CMC->RequestRopeJump(Target.LandingLocation);

	// 반응성: 소유 클라 이펙트/몽타주 즉시 재생 → 서버 경유로 타 클라 전파
	StartRopeEffect(Target);
	ServerRPCStartRopeEffect(Target.Type, Target.AnchorPoint, Target.LandingLocation);
}

void ULSRopeActionComponent::StartSwing(const FLSRopeTarget& Target)
{
	ULSCharacterMovementComponent* CMC = GetLSMovement();
	if (!CMC || !CMC->CanStartSwing())
	{
		return;
	}

	// CMC 플래그 + 무브 데이터(앵커)로 서버 전달, 커스텀 무브먼트 모드에서 예측 이동
	CMC->RequestStartSwing(Target.AnchorPoint);

	StartRopeEffect(Target);
	ServerRPCStartRopeEffect(Target.Type, Target.AnchorPoint, Target.LandingLocation);
}

void ULSRopeActionComponent::StartRopeEffect(const FLSRopeTarget& Target)
{
	const ACharacter* Character = GetOwnerCharacter();
	if (!Character || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	// 로프 종류별 몽타주
	if (ALSPlayerCharacter* Player = Cast<ALSPlayerCharacter>(GetOwner()))
	{
		if (Target.Type == ELSRopeTargetType::Swing)
		{
			Player->PlayRopeSwingMontage();
		}
		else
		{
			Player->PlayRopeJumpMontage();
		}
	}

	// 회수 중이던 이전 로프 제거
	if (RopeEffectComponent)
	{
		RopeEffectComponent->DestroyComponent();
		RopeEffectComponent = nullptr;
	}

	RopeEffectTarget = Target;
	bRopeEffectConnected = true;
	bRopeSwingConfirmed = false;
	RopeEffectElapsed = 0.0f;
	RopeAlpha = 0.0f;

	if (UNiagaraSystem* Effect = RopeEffect.LoadSynchronous())
	{
		// 파라미터 세팅 후 활성화 (bAutoDestroy = false, bAutoActivate = false)
		RopeEffectComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(Effect, Character->GetMesh(), RopeSocketName,
			FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::SnapToTarget, false, false);
	}

	if (RopeEffectComponent)
	{
		RopeEffectComponent->SetVariablePosition(TEXT("BeamEnd"), Target.AnchorPoint);
		RopeEffectComponent->SetVariableFloat(TEXT("RopeAlpha"), RopeAlpha);
		RopeEffectComponent->Activate(true);
	}
}

void ULSRopeActionComponent::UpdateRopeEffect(float DeltaTime)
{
	if (bRopeEffectConnected)
	{
		RopeEffectElapsed += DeltaTime;

		const ULSCharacterMovementComponent* CMC = GetLSMovement();
		if (CMC && CMC->IsSwinging())
		{
			bRopeSwingConfirmed = true;
		}

		if (ShouldReleaseRopeEffect())
		{
			StopRopeEffect();
		}
	}

	if (!RopeEffectComponent)
	{
		return;
	}

	RopeAlpha = FMath::FInterpConstantTo(RopeAlpha, bRopeEffectConnected ? 1.0f : 0.0f, DeltaTime,
		1.0f / (bRopeEffectConnected ? RopeLaunchTime : RopeRetractTime));
	RopeEffectComponent->SetVariableFloat(TEXT("RopeAlpha"), RopeAlpha);

	// 회수 완료
	if (!bRopeEffectConnected && RopeAlpha <= 0.0f)
	{
		RopeEffectComponent->DestroyComponent();
		RopeEffectComponent = nullptr;
	}
}

bool ULSRopeActionComponent::ShouldReleaseRopeEffect() const
{
	if (RopeEffectTarget.Type == ELSRopeTargetType::Swing)
	{
		// 입력/멀티캐스트가 스윙 모드 진입보다 빠를 수 있음 → 스윙을 확인한 뒤 꺼지면 해제, 시작되지 않으면 시간 초과로 해제
		const ULSCharacterMovementComponent* CMC = GetLSMovement();
		return bRopeSwingConfirmed ? !(CMC && CMC->IsSwinging()) : RopeEffectElapsed >= RopeSwingStartTimeout;
	}

	// Landing: 로프 점프 몽타주가 끝나면(블렌드 아웃 시작) 회수. 시간 초과는 안전장치
	const ALSPlayerCharacter* Player = Cast<ALSPlayerCharacter>(GetOwner());
	return !Player || !Player->IsRopeJumpMontageActive() || RopeEffectElapsed >= RopeLandingMaxTime;
}

void ULSRopeActionComponent::ServerRPCStartRopeEffect_Implementation(ELSRopeTargetType Type, FVector_NetQuantize Anchor, FVector_NetQuantize LandingLocation)
{
	// 조작된 값 방어: 타입과 사거리만 확인 (연출 전용이라 이동 판정과 별개)
	const bool bValidType = Type == ELSRopeTargetType::Landing || Type == ELSRopeTargetType::Swing;
	if (!bValidType || FVector::Dist(GetOwner()->GetActorLocation(), Anchor) > MaxRange + RopeEffectRangeTolerance)
	{
		return;
	}

	MulticastRPCStartRopeEffect(Type, Anchor, LandingLocation);
}

void ULSRopeActionComponent::MulticastRPCStartRopeEffect_Implementation(ELSRopeTargetType Type, FVector_NetQuantize Anchor, FVector_NetQuantize LandingLocation)
{
	// 소유 클라는 입력 시 이미 생성 → 중복 방지
	const ACharacter* Character = GetOwnerCharacter();
	if (!Character || Character->IsLocallyControlled())
	{
		return;
	}

	FLSRopeTarget Target;
	Target.Type = Type;
	Target.AnchorPoint = Anchor;
	Target.LandingLocation = LandingLocation;
	StartRopeEffect(Target);
}

void ULSRopeActionComponent::DrawDebugTarget(const FVector& Start, const FLSRopeTarget& Target) const
{
#if ENABLE_DRAW_DEBUG
	const UWorld* World = GetWorld();
	const FColor Color =
		Target.Type == ELSRopeTargetType::Landing ? FColor::Green :
		Target.Type == ELSRopeTargetType::Swing ? FColor::Blue : FColor::Red;

	// 스윕 경로 + 도착 지점 구체 (명중 여부와 무관하게 항상)
	DrawDebugLine(World, Start, Target.SweepEnd, Color, false, -1.0f, 0, 1.0f);
	DrawDebugSphere(World, Target.SweepEnd, TraceRadius, 12, Color, false, -1.0f, 0, 1.0f);

	if (Target.Type == ELSRopeTargetType::None)
	{
		return;
	}

	// 앵커 지점
	DrawDebugPoint(World, Target.AnchorPoint, 12.0f, Color, false, -1.0f);

	// 착지 캡슐
	if (Target.Type == ELSRopeTargetType::Landing)
	{
		if (const ACharacter* Character = GetOwnerCharacter())
		{
			const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
			DrawDebugCapsule(World, Target.LandingLocation, Capsule->GetScaledCapsuleHalfHeight(), Capsule->GetScaledCapsuleRadius(), FQuat::Identity, Color, false, -1.0f, 0, 1.0f);
		}
	}
#endif
}

void ULSRopeActionComponent::UpdateTargetIndicator(ELSRopeTargetType NewType)
{
	if (IndicatorType == NewType)
	{
		return;
	}

	// 데디 서버에는 UI 서브시스템이 없음
	const UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	ULSUISubsystem* Sub = GI ? GI->GetSubsystem<ULSUISubsystem>() : nullptr;
	if (!Sub)
	{
		return;
	}

	IndicatorType = NewType;

	// 이전 위젯 제거
	if (IndicatorSlotHandle.HandleId != INDEX_NONE)
	{
		Sub->RemoveWidgetFromSlot(IndicatorSlotHandle);
		IndicatorSlotHandle = FSlotHandle{};
	}

	if (NewType == ELSRopeTargetType::None)
	{
		return;
	}

	const TSoftClassPtr<UUserWidget>& WidgetClass =
		NewType == ELSRopeTargetType::Landing ? LandingIndicatorClass : SwingIndicatorClass;
	if (UClass* LoadedClass = WidgetClass.LoadSynchronous())
	{
		const FGameplayTag RopeTag = FGameplayTag::RequestGameplayTag(FName("UI.Slot.Rope"));
		IndicatorSlotHandle = Sub->InjectWidgetToSlot(RopeTag, LoadedClass);
	}
}

ACharacter* ULSRopeActionComponent::GetOwnerCharacter() const
{
	return Cast<ACharacter>(GetOwner());
}

ULSCharacterMovementComponent* ULSRopeActionComponent::GetLSMovement() const
{
	const ACharacter* Character = GetOwnerCharacter();
	return Character ? Cast<ULSCharacterMovementComponent>(Character->GetCharacterMovement()) : nullptr;
}
