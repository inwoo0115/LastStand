// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "UI/LSUISubsystem.h"
#include "LSRopeActionComponent.generated.h"

// 로프 타깃 종류
UENUM(BlueprintType)
enum class ELSRopeTargetType : uint8
{
	None    UMETA(DisplayName = "None"),
	Landing UMETA(DisplayName = "Landing"),
	Swing   UMETA(DisplayName = "Swing")
};

// 로프 판정 결과
USTRUCT(BlueprintType)
struct FLSRopeTarget
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	ELSRopeTargetType Type = ELSRopeTargetType::None;

	// 로프가 걸리는 지점 (스윕 ImpactPoint)
	UPROPERTY(BlueprintReadOnly)
	FVector AnchorPoint = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly)
	FVector ImpactNormal = FVector::ZeroVector;

	// Landing일 때만: 착지 시 캡슐 중심 위치
	UPROPERTY(BlueprintReadOnly)
	FVector LandingLocation = FVector::ZeroVector;

	// 스윕 도착 지점 (명중 시 구체가 멈춘 중심, 미명중 시 최대 사거리 지점)
	UPROPERTY(BlueprintReadOnly)
	FVector SweepEnd = FVector::ZeroVector;
};

// 컨트롤 방향 구체 스윕으로 로프 타깃(착지/스윙) 판정 + 입력 시 타입별 분기
UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class LASTSTAND_API ULSRopeActionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	ULSRopeActionComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// 시작점/방향만으로 판정 유효 타깃이면 true
	bool FindRopeTarget(const FVector& Start, const FVector& Direction, FLSRopeTarget& OutTarget) const;

	const FLSRopeTarget& GetCurrentTarget() const { return CurrentTarget; }

	// 입력 시 호출: 현재 타깃 타입별 동작 분기
	void TryRopeAction();

	// 로프 이펙트가 앵커에 연결된 상태인지 (애님 IK/기울기용)
	bool IsRopeEffectConnected() const { return bRopeEffectConnected; }

	const FLSRopeTarget& GetRopeEffectTarget() const { return RopeEffectTarget; }

protected:
	// 타입별 동작: Landing = 포물선 루트모션, Swing = 커스텀 무브먼트 모드
	void StartLandingJump(const FLSRopeTarget& Target);
	void StartSwing(const FLSRopeTarget& Target);

	// 벽면 명중 시 모서리 위 착지 후보 탐색
	bool FindLedgeLanding(const struct FHitResult& WallHit, FVector& OutCandidate) const;

	// 후보 지점 위에 캐릭터 캡슐이 설 수 있는지 검사
	bool HasStandingRoom(const FVector& Candidate, FVector& OutLandingLocation) const;

	void DrawDebugTarget(const FVector& Start, const FLSRopeTarget& Target) const;

	// 타깃 종류에 맞는 인디케이터 위젯으로 교체 (소유 클라 Tick, 종류가 바뀔 때만 동작)
	void UpdateTargetIndicator(ELSRopeTargetType NewType);

	// 로프 이펙트 + 투척 몽타주 시작 (데디 서버 제외 모든 머신)
	void StartRopeEffect(const FLSRopeTarget& Target);

	// 회수 시작 (실제 제거는 UpdateRopeEffect)
	void StopRopeEffect() { bRopeEffectConnected = false; }

	// 해제 조건 검사 + 발사/회수 진행률 갱신
	void UpdateRopeEffect(float DeltaTime);

	bool ShouldReleaseRopeEffect() const;

	// 소유 클라 입력 → 서버 → 타 클라 이펙트 전파
	UFUNCTION(Server, Reliable)
	void ServerRPCStartRopeEffect(ELSRopeTargetType Type, FVector_NetQuantize Anchor, FVector_NetQuantize LandingLocation);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastRPCStartRopeEffect(ELSRopeTargetType Type, FVector_NetQuantize Anchor, FVector_NetQuantize LandingLocation);

	// 최대 사거리
	UPROPERTY(EditAnywhere, Category = "Rope", meta = (ClampMin = "0.0"))
	float MaxRange = 2000.0f;

	// 스윕 구체 반지름
	UPROPERTY(EditAnywhere, Category = "Rope", meta = (ClampMin = "0.0"))
	float TraceRadius = 15.0f;

	UPROPERTY(EditAnywhere, Category = "Rope")
	TEnumAsByte<ECollisionChannel> RopeTraceChannel = ECC_Visibility;

	// 모서리 탐색: 벽 안쪽으로 들어갈 거리
	UPROPERTY(EditAnywhere, Category = "Rope|Ledge", meta = (ClampMin = "0.0"))
	float LedgeForwardOffset = 30.0f;

	// 모서리 탐색: 명중 지점 위로 탐색할 높이
	UPROPERTY(EditAnywhere, Category = "Rope|Ledge", meta = (ClampMin = "0.0"))
	float LedgeSearchHeight = 150.0f;

	// 착지 캡슐을 바닥에서 띄울 여유
	UPROPERTY(EditAnywhere, Category = "Rope|Landing", meta = (ClampMin = "0.0"))
	float LandingClearance = 5.0f;

	// 스윙 앵커가 캐릭터보다 최소 이만큼 높아야 함
	UPROPERTY(EditAnywhere, Category = "Rope|Swing", meta = (ClampMin = "0.0"))
	float MinSwingHeight = 100.0f;

	// 타깃 인디케이터 위젯 표시 (디버그 표시와 별개)
	UPROPERTY(EditAnywhere, Category = "Rope|Indicator")
	bool bShowTargetIndicator = true;

	// 로프 점프 가능 시 슬롯에 주입할 위젯
	UPROPERTY(EditDefaultsOnly, Category = "Rope|Indicator")
	TSoftClassPtr<class UUserWidget> LandingIndicatorClass;

	// 로프 스윙 가능 시 슬롯에 주입할 위젯
	UPROPERTY(EditDefaultsOnly, Category = "Rope|Indicator")
	TSoftClassPtr<class UUserWidget> SwingIndicatorClass;

	// 로프 이펙트 (Niagara Beam, User Parameter BeamEnd(Position)/RopeAlpha(Float)). 비우면 표시 안 함
	UPROPERTY(EditDefaultsOnly, Category = "Rope|Effect")
	TSoftObjectPtr<class UNiagaraSystem> RopeEffect;

	// 로프가 시작되는 메쉬 소켓
	UPROPERTY(EditDefaultsOnly, Category = "Rope|Effect")
	FName RopeSocketName = TEXT("rope_l");

	// 손 → 앵커 도달 시간
	UPROPERTY(EditAnywhere, Category = "Rope|Effect", meta = (ClampMin = "0.01"))
	float RopeLaunchTime = 0.1f;

	// 앵커 → 손 회수 시간
	UPROPERTY(EditAnywhere, Category = "Rope|Effect", meta = (ClampMin = "0.01"))
	float RopeRetractTime = 0.15f;

	// Landing: 몽타주 종료를 감지하지 못해도 이 시간이 지나면 회수 (몽타주보다 길어야 함)
	UPROPERTY(EditAnywhere, Category = "Rope|Effect", meta = (ClampMin = "0.0"))
	float RopeLandingMaxTime = 1.5f;

	// Swing: 이 시간 안에 스윙이 시작되지 않으면 회수 (서버 거부 등)
	UPROPERTY(EditAnywhere, Category = "Rope|Effect", meta = (ClampMin = "0.0"))
	float RopeSwingStartTimeout = 0.5f;

	// 서버: 앵커 거리 검증 허용 오차 (지연 동안의 이동 고려)
	UPROPERTY(EditAnywhere, Category = "Rope|Effect", meta = (ClampMin = "0.0"))
	float RopeEffectRangeTolerance = 500.0f;

	UPROPERTY(EditAnywhere, Category = "Rope|Debug")
	bool bDrawDebug = true;

	// 소유 클라가 매 틱 갱신하는 현재 타깃
	FLSRopeTarget CurrentTarget;

	// 현재 표시 중인 인디케이터 종류
	ELSRopeTargetType IndicatorType = ELSRopeTargetType::None;

	// 주입한 인디케이터 위젯 핸들 (로컬에서만 유효)
	FSlotHandle IndicatorSlotHandle;

	UPROPERTY(Transient)
	TObjectPtr<class UNiagaraComponent> RopeEffectComponent;

	FLSRopeTarget RopeEffectTarget;

	bool bRopeEffectConnected = false;

	// 이펙트 시작 후 스윙 모드 진입을 확인했는지
	bool bRopeSwingConfirmed = false;

	float RopeEffectElapsed = 0.0f;

	// 0 = 손, 1 = 앵커 도달
	float RopeAlpha = 0.0f;

private:
	class ACharacter* GetOwnerCharacter() const;

	class ULSCharacterMovementComponent* GetLSMovement() const;
};
